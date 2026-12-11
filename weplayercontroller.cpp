#include "weplayercontroller.h"
#include "weaudiooutput.h"
#include "wemediapipeline.h"
#include <QMetaObject>
#include <algorithm>

namespace
{
constexpr int UpdateIntervalMs = 10;
constexpr qint64 VideoLeadToleranceMs = 10;
} // namespace

WePlayerController::WePlayerController(QObject *parent)
    : QObject(parent), pipeline_(new WeMediaPipeline(this)), audioOutput_(new WeAudioOutput(this))
{
    qRegisterMetaType<WeVideoFramePtr>();
    monotonicClock_.start();
    updateTimer_.setInterval(UpdateIntervalMs);
    updateTimer_.setTimerType(Qt::PreciseTimer);
    connect(&updateTimer_, &QTimer::timeout, this, &WePlayerController::updatePlayback);
    connect(pipeline_, &WeMediaPipeline::opened, this, &WePlayerController::handleOpened);
    connect(pipeline_, &WeMediaPipeline::seekCompleted, this,
            &WePlayerController::handleSeekCompleted);
    connect(pipeline_, &WeMediaPipeline::errorOccurred, this, &WePlayerController::reportError);
    connect(audioOutput_, &WeAudioOutput::errorOccurred, this, &WePlayerController::reportError);
}

WePlayerController::~WePlayerController()
{
    shutdown();
}

void WePlayerController::setState(State state)
{
    if (state_ != state) {
        state_ = state;
        emit stateChanged(state);
    }
}

void WePlayerController::shutdown()
{
    updateTimer_.stop();
    ++sessionId_;
    pipeline_->stop();
    audioOutput_->close();
    mediaInfo_ = {};
}

void WePlayerController::reportError(const QString &message)
{
    const quint64 sessionId = sessionId_;
    // 延后清理，避免在音频设备自身的信号调用栈里直接销毁它。
    QMetaObject::invokeMethod(
        this,
        [this, sessionId, message] {
            if (sessionId != sessionId_)
                return;
            shutdown();
            setState(State::Error);
            emit errorOccurred(message);
        },
        Qt::QueuedConnection);
}

void WePlayerController::open(const QString &path)
{
    const QString newPath = path;
    shutdown();
    filePath_ = newPath;
    durationMs_ = 0;
    resumeAfterSeek_ = true;
    previewRequested_ = false;
    audioFormat_ = WeAudioOutput::preferredFormat();
    resetPosition(0);
    emit frameReady({});
    emit durationChanged(0);
    setState(State::Loading);
    pipeline_->start(filePath_, audioFormat_);
}

void WePlayerController::handleOpened(WeMediaInfo info)
{
    mediaInfo_ = info;
    durationMs_ = info.durationMs;
    if (info.hasAudio && !audioOutput_->start(audioFormat_))
        return;
    emit durationChanged(durationMs_);
    lastUpdateMs_ = monotonicClock_.elapsed();
    setState(State::Playing);
    updateTimer_.start();
}

void WePlayerController::resetPosition(qint64 targetMs)
{
    audioOutput_->reset(targetMs);
    positionMs_ = targetMs;
    videoEndMs_ = targetMs;
    lastUpdateMs_ = monotonicClock_.elapsed();
    emit positionChanged(positionMs_);
}

void WePlayerController::play()
{
    if (state_ == State::Stopped || state_ == State::Ended || state_ == State::Error) {
        if (!filePath_.isEmpty())
            open(filePath_);
        return;
    }
    if (state_ == State::Seeking) {
        resumeAfterSeek_ = true;
        return;
    }
    if (state_ != State::Paused)
        return;
    lastUpdateMs_ = monotonicClock_.elapsed();
    audioOutput_->resume();
    setState(State::Playing);
}

void WePlayerController::pause()
{
    if (state_ == State::Seeking) {
        resumeAfterSeek_ = false;
        return;
    }
    if (state_ != State::Playing)
        return;
    updatePlayback();
    if (state_ == State::Ended)
        return;
    audioOutput_->pause();
    setState(State::Paused);
}

void WePlayerController::stop()
{
    shutdown();
    positionMs_ = 0;
    emit positionChanged(0);
    emit frameReady({});
    setState(filePath_.isEmpty() ? State::Idle : State::Stopped);
}

bool WePlayerController::canSeek() const
{
    return durationMs_ > 0 && (state_ == State::Playing || state_ == State::Paused ||
                               state_ == State::Seeking || state_ == State::Ended);
}

void WePlayerController::seek(qint64 milliseconds)
{
    if (!canSeek())
        return;
    const qint64 targetMs = std::clamp(milliseconds, qint64(0), durationMs_);
    if (state_ != State::Seeking)
        resumeAfterSeek_ = state_ != State::Paused;
    setState(State::Seeking);
    pipeline_->requestSeek(targetMs);
    previewRequested_ = true;
    resetPosition(targetMs);
}

void WePlayerController::handleSeekCompleted(quint64 generation)
{
    if (generation != pipeline_->generation())
        return;
    lastUpdateMs_ = monotonicClock_.elapsed();
    setState(resumeAfterSeek_ ? State::Playing : State::Paused);
    if (resumeAfterSeek_)
        audioOutput_->resume();
}

void WePlayerController::setVolume(int percent)
{
    audioOutput_->setVolume(percent);
}

void WePlayerController::setMuted(bool muted)
{
    audioOutput_->setMuted(muted);
}

void WePlayerController::updatePlayback()
{
    const qint64 nowMs = monotonicClock_.elapsed();
    const qint64 elapsedMs = nowMs - lastUpdateMs_;
    lastUpdateMs_ = nowMs;
    if (state_ != State::Playing && state_ != State::Paused)
        return;
    if (state_ == State::Playing) {
        positionMs_ = audioOutput_->advancePosition(*pipeline_, positionMs_, elapsedMs);
        audioOutput_->pump(*pipeline_, positionMs_);
    }
    presentVideoFrame();
    if (durationMs_ > 0)
        positionMs_ = std::min(positionMs_, durationMs_);
    emit positionChanged(positionMs_);
    finishPlaybackIfDrained();
}

void WePlayerController::presentVideoFrame()
{
    WeVideoFramePtr candidate;
    WeVideoFramePtr nextFrame;
    while (pipeline_->peekVideoFrame(nextFrame)) {
        if (nextFrame->generation != pipeline_->generation()) {
            pipeline_->takeVideoFrame(nextFrame);
            continue;
        }
        if (!previewRequested_ &&
            (state_ != State::Playing ||
             nextFrame->presentationTimeMs > positionMs_ + VideoLeadToleranceMs))
            break;
        pipeline_->takeVideoFrame(candidate);
        // 暂停定位只显示一帧预览；播放时跳过落后帧，显示最新到期的画面。
        if (previewRequested_) {
            previewRequested_ = false;
            break;
        }
    }
    if (candidate) {
        videoEndMs_ = candidate->presentationTimeMs + candidate->durationMs;
        emit frameReady(candidate);
    }
}

void WePlayerController::finishPlaybackIfDrained()
{
    const qint64 finalFrameEndMs =
        durationMs_ > 0 ? std::min(videoEndMs_, durationMs_) : videoEndMs_;
    const bool videoDrained =
        !mediaInfo_.hasVideo || (pipeline_->videoDecoded() && pipeline_->videoQueueEmpty() &&
                                 positionMs_ + 1 >= finalFrameEndMs);
    // EOF 只表示文件读完；解码缓存、音频设备和末帧显示均结束后才算播放完成。
    if (state_ == State::Playing && videoDrained && audioOutput_->drained(*pipeline_)) {
        audioOutput_->pause();
        setState(State::Ended);
        emit playbackFinished();
    }
}
