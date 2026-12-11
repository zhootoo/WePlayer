#ifndef WEPLAYERCONTROLLER_H
#define WEPLAYERCONTROLLER_H

#include "wemediatypes.h"
#include <QAudioFormat>
#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

class WeMediaPipeline;
class WeAudioOutput;

// 界面线程中的播放控制器：只维护状态、同步时钟和画面调度。
class WePlayerController : public QObject
{
    Q_OBJECT
public:
    enum class State { Idle, Loading, Playing, Paused, Seeking, Stopped, Ended, Error };
    Q_ENUM(State)
    explicit WePlayerController(QObject *parent = nullptr);
    ~WePlayerController() override;

    void open(const QString &path);
    void play();
    void pause();
    void stop();
    void seek(qint64 milliseconds);
    void setVolume(int percent);
    void setMuted(bool muted);
    State state() const { return state_; }
    qint64 position() const { return positionMs_; }
    qint64 duration() const { return durationMs_; }
    bool canSeek() const;

signals:
    void stateChanged(WePlayerController::State state);
    void durationChanged(qint64 milliseconds);
    void positionChanged(qint64 milliseconds);
    void frameReady(WeVideoFramePtr frame);
    void errorOccurred(const QString &message);
    void playbackFinished();

private:
    void setState(State state);
    void shutdown();
    void handleOpened(WeMediaInfo info);
    void handleSeekCompleted(quint64 generation);
    void reportError(const QString &message);
    void resetPosition(qint64 targetMs);
    void updatePlayback();
    void presentVideoFrame();
    void finishPlaybackIfDrained();

    WeMediaPipeline *pipeline_;
    WeAudioOutput *audioOutput_;
    State state_ = State::Idle;
    QString filePath_;
    WeMediaInfo mediaInfo_;
    QAudioFormat audioFormat_;
    qint64 durationMs_ = 0;
    qint64 positionMs_ = 0;
    qint64 videoEndMs_ = 0;
    qint64 lastUpdateMs_ = 0;
    quint64 sessionId_ = 0;
    bool resumeAfterSeek_ = true;
    bool previewRequested_ = false;
    QElapsedTimer monotonicClock_;
    QTimer updateTimer_;
};

#endif
