#include "weaudiooutput.h"
#include "weffmpegutils.h"
#include "wemediapipeline.h"
#include <QAudioDevice>
#include <QAudioSink>
#include <QIODevice>
#include <QMediaDevices>
#include <algorithm>

namespace
{
constexpr qint64 AudioBufferUs = 100000;
constexpr qint64 DrainToleranceUs = 1000;
constexpr qint64 TimestampToleranceMs = 10;
constexpr int MaximumWritesPerTick = 16;
} // namespace

WeAudioOutput::WeAudioOutput(QObject *parent) : QObject(parent)
{
}

WeAudioOutput::~WeAudioOutput()
{
    close();
}

QAudioFormat WeAudioOutput::preferredFormat()
{
    const auto device = QMediaDevices::defaultAudioOutput();
    QAudioFormat format = device.preferredFormat();
    if (format.isValid()) {
        auto int16Format = format;
        int16Format.setSampleFormat(QAudioFormat::Int16);
        if (device.isFormatSupported(int16Format))
            format = int16Format;
    }
    return format;
}

bool WeAudioOutput::start(const QAudioFormat &format)
{
    close();
    format_ = format;
    sink_ = std::make_unique<QAudioSink>(QMediaDevices::defaultAudioOutput(), format_);
    sink_->setBufferSize(format_.bytesForDuration(AudioBufferUs));
    updateVolume();
    device_ = sink_->start();
    if (!device_ || sink_->error() != QtAudio::NoError) {
        emit errorOccurred(tr("Cannot start audio output"));
        return false;
    }
    connect(sink_.get(), &QAudioSink::stateChanged, this, [this](QtAudio::State state) {
        if (state == QtAudio::StoppedState && sink_->error() != QtAudio::NoError)
            emit errorOccurred(tr("Audio output device failed"));
    });
    return true;
}

void WeAudioOutput::close()
{
    if (sink_) {
        disconnect(sink_.get(), nullptr, this, nullptr);
        sink_->reset();
        sink_.reset();
    }
    device_ = nullptr;
    pendingChunk_.reset();
    pendingOffset_ = 0;
    submittedBytes_ = 0;
    started_ = false;
}

void WeAudioOutput::reset(qint64 targetMs)
{
    pendingChunk_.reset();
    pendingOffset_ = 0;
    submittedBytes_ = 0;
    started_ = false;
    baseTimeUs_ = targetMs * 1000;
    if (sink_) {
        sink_->reset();
        device_ = sink_->start();
        sink_->suspend();
        if (!device_ || sink_->error() != QtAudio::NoError)
            emit errorOccurred(tr("Cannot reset audio output"));
    }
}

void WeAudioOutput::pause()
{
    if (sink_)
        sink_->suspend();
}

void WeAudioOutput::resume()
{
    if (sink_)
        sink_->resume();
}

void WeAudioOutput::setVolume(int percent)
{
    volumePercent_ = std::clamp(percent, 0, 100);
    updateVolume();
}

void WeAudioOutput::setMuted(bool muted)
{
    muted_ = muted;
    updateVolume();
}

void WeAudioOutput::updateVolume()
{
    if (sink_)
        sink_->setVolume(muted_ ? 0 : volumePercent_ / 100.0);
}

qint64 WeAudioOutput::submittedDurationUs() const
{
    return format_.durationForBytes(submittedBytes_);
}

bool WeAudioOutput::drained(const WeMediaPipeline &pipeline) const
{
    return !sink_ || (pipeline.audioDecoded() && pipeline.audioQueueEmpty() && !pendingChunk_ &&
                      sink_->processedUSecs() + DrainToleranceUs >= submittedDurationUs());
}

bool WeAudioOutput::takePendingChunk(WeMediaPipeline &pipeline)
{
    while (!pendingChunk_ || pendingChunk_->generation != pipeline.generation()) {
        pendingChunk_.reset();
        pendingOffset_ = 0;
        if (!pipeline.takeAudioChunk(pendingChunk_))
            return false;
    }
    return true;
}

qint64 WeAudioOutput::advancePosition(WeMediaPipeline &pipeline, qint64 positionMs,
                                      qint64 elapsedMs)
{
    if (!sink_)
        return positionMs + elapsedMs;

    takePendingChunk(pipeline);
    const bool outputDrained = drained(pipeline);
    if (started_ && !outputDrained) {
        // 采用设备已处理的样本时间，而非已提交的字节数，避免缓冲延迟造成音画偏移。
        const qint64 playedUs = std::min(sink_->processedUSecs(), submittedDurationUs());
        return std::max(positionMs, (baseTimeUs_ + playedUs) / 1000);
    }
    // 首块音频尚未解码时等待；有起始偏移或音轨结束时才使用单调时钟推进。
    if (outputDrained || (pendingChunk_ && pendingChunk_->presentationTimeUs / 1000 > positionMs))
        return positionMs + elapsedMs;
    return positionMs;
}

qint64 WeAudioOutput::timestampGapSamples() const
{
    const qint64 expectedUs = baseTimeUs_ + submittedDurationUs();
    const qint64 actualUs =
        pendingChunk_->presentationTimeUs + format_.durationForBytes(pendingOffset_);
    return av_rescale_rnd(actualUs - expectedUs, format_.sampleRate(), 1000000, AV_ROUND_NEAR_INF);
}

qint64 WeAudioOutput::write(const char *data, qint64 byteCount)
{
    const qint64 written = device_->write(data, byteCount);
    if (written < 0)
        emit errorOccurred(tr("Audio output write failed"));
    if (written > 0)
        submittedBytes_ += written;
    return written;
}

bool WeAudioOutput::writeSilence(qint64 gapSamples)
{
    const qint64 bytesPerFrame = format_.bytesPerFrame();
    const qint64 byteCount =
        std::min(gapSamples, sink_->bytesFree() / bytesPerFrame) * bytesPerFrame;
    if (!byteCount)
        return false;
    const char silenceValue = format_.sampleFormat() == QAudioFormat::UInt8 ? char(128) : char(0);
    const QByteArray silence(byteCount, silenceValue);
    return write(silence.constData(), silence.size()) > 0;
}

void WeAudioOutput::discardConsumedChunk()
{
    if (pendingOffset_ == pendingChunk_->pcm.size())
        pendingChunk_.reset();
}

bool WeAudioOutput::writePendingSamples()
{
    qint64 byteCount =
        std::min<qint64>(sink_->bytesFree(), pendingChunk_->pcm.size() - pendingOffset_);
    byteCount -= byteCount % format_.bytesPerFrame();
    if (byteCount <= 0)
        return false;
    const qint64 written = write(pendingChunk_->pcm.constData() + pendingOffset_, byteCount);
    if (written <= 0)
        return false;
    pendingOffset_ += written;
    discardConsumedChunk();
    return true;
}

void WeAudioOutput::pump(WeMediaPipeline &pipeline, qint64 positionMs)
{
    if (!sink_ || !device_)
        return;
    // 限制单次写入工作量，既利用设备空闲缓冲，也避免阻塞界面事件处理。
    for (int iteration = 0; iteration < MaximumWritesPerTick && sink_->bytesFree() > 0;
         ++iteration) {
        if (!takePendingChunk(pipeline))
            break;
        if (!started_) {
            if (pendingChunk_->presentationTimeUs / 1000 > positionMs + TimestampToleranceMs)
                break;
            baseTimeUs_ = pendingChunk_->presentationTimeUs;
            started_ = true;
        }

        // 时间戳不连续时补静音或裁剪重叠样本，不能直接拼接而让音轨提前或落后。
        const qint64 gapSamples = timestampGapSamples();
        const qint64 toleranceSamples = format_.sampleRate() * TimestampToleranceMs / 1000;
        if (gapSamples > toleranceSamples) {
            if (!writeSilence(gapSamples))
                break;
            continue;
        }
        if (gapSamples < -toleranceSamples) {
            const qint64 remainingSamples =
                (pendingChunk_->pcm.size() - pendingOffset_) / format_.bytesPerFrame();
            pendingOffset_ += std::min(-gapSamples, remainingSamples) * format_.bytesPerFrame();
            discardConsumedChunk();
            if (!pendingChunk_)
                continue;
        }
        if (!writePendingSamples())
            break;
    }
}
