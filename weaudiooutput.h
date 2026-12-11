#ifndef WEAUDIOOUTPUT_H
#define WEAUDIOOUTPUT_H

#include "wemediatypes.h"
#include <QAudioFormat>
#include <QObject>
#include <memory>

class QAudioSink;
class QIODevice;
class WeMediaPipeline;

// 所有方法在界面线程调用，集中管理设备写入、音频时钟和部分写入状态。
class WeAudioOutput : public QObject
{
    Q_OBJECT
public:
    explicit WeAudioOutput(QObject *parent = nullptr);
    ~WeAudioOutput() override;
    static QAudioFormat preferredFormat();
    bool start(const QAudioFormat &format);
    void close();
    void reset(qint64 targetMs);
    void pause();
    void resume();
    void setVolume(int percent);
    void setMuted(bool muted);
    qint64 advancePosition(WeMediaPipeline &pipeline, qint64 positionMs, qint64 elapsedMs);
    void pump(WeMediaPipeline &pipeline, qint64 positionMs);
    bool drained(const WeMediaPipeline &pipeline) const;

signals:
    void errorOccurred(const QString &message);

private:
    bool takePendingChunk(WeMediaPipeline &pipeline);
    void updateVolume();
    qint64 submittedDurationUs() const;
    qint64 timestampGapSamples() const;
    bool writeSilence(qint64 gapSamples);
    bool writePendingSamples();
    qint64 write(const char *data, qint64 byteCount);
    void discardConsumedChunk();

    QAudioFormat format_;
    std::unique_ptr<QAudioSink> sink_;
    QIODevice *device_ = nullptr;
    WeAudioChunkPtr pendingChunk_;
    qsizetype pendingOffset_ = 0;
    bool started_ = false;
    qint64 baseTimeUs_ = 0;
    qint64 submittedBytes_ = 0;
    int volumePercent_ = 80;
    bool muted_ = false;
};

#endif
