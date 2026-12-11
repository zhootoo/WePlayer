#ifndef WEMEDIAPIPELINE_H
#define WEMEDIAPIPELINE_H

#include "weffmpegutils.h"
#include "wemediatypes.h"
#include "wethreadsafequeue.h"
#include <QAudioFormat>
#include <QObject>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

class WeMediaSource;
class WeMediaDecoder;

// 管理一次播放的三个工作线程及有界队列，不操作界面、音频设备或播放时钟。
class WeMediaPipeline : public QObject
{
    Q_OBJECT
public:
    explicit WeMediaPipeline(QObject *parent = nullptr);
    ~WeMediaPipeline() override;

    void start(const QString &path, const QAudioFormat &audioFormat);
    void stop();
    void requestSeek(qint64 targetMs);
    quint64 generation() const { return generation_.load(); }
    bool videoDecoded() const { return videoDecodedGeneration_ == generation(); }
    bool audioDecoded() const { return audioDecodedGeneration_ == generation(); }
    bool videoQueueEmpty() const { return videoFrames_.empty(); }
    bool audioQueueEmpty() const { return audioChunks_.empty(); }
    bool peekVideoFrame(WeVideoFramePtr &frame) const { return videoFrames_.peek(frame); }
    bool takeVideoFrame(WeVideoFramePtr &frame) { return videoFrames_.tryPop(frame); }
    bool takeAudioChunk(WeAudioChunkPtr &chunk) { return audioChunks_.tryPop(chunk); }

signals:
    void opened(WeMediaInfo info);
    void seekCompleted(quint64 generation);
    void errorOccurred(const QString &message);

private:
    struct PacketMessage {
        enum class Kind { Data, Flush, End };
        Kind kind = Kind::Data;
        WeFFmpeg::PacketPtr packet;
        quint64 generation = 0;
        qint64 seekTargetMs = 0;
    };
    using PacketQueue = WeThreadSafeQueue<PacketMessage>;

    static int interrupt(void *opaque);
    bool cancelled(quint64 generation) const;
    void runReader(QString path);
    void readPackets(WeMediaSource &source);
    bool applyPendingSeek(WeMediaSource &source);
    void sendControlMessage(PacketMessage::Kind kind, const WeMediaSource &source,
                            quint64 generation, qint64 targetMs = 0);
    void startDecoders(const WeMediaSource &source);
    void runVideoDecoder(AVCodecContext *codec, AVRational timeBase, qint64 originUs);
    void runAudioDecoder(AVCodecContext *codec, AVRational timeBase, qint64 originUs);
    void decodePackets(WeMediaDecoder &decoder, PacketQueue &queue,
                       std::atomic<quint64> &decodedGeneration);
    void closeQueues();
    void clearQueues();
    void joinDecoders();
    void postToGui(std::function<void()> callback);
    void reportError(const QString &message);

    QAudioFormat audioFormat_;
    std::thread readerThread_;
    std::thread videoThread_;
    std::thread audioThread_;
    std::atomic<bool> stopping_{true};
    std::atomic<quint64> sessionId_{0};
    std::atomic<quint64> generation_{0};
    std::atomic<quint64> videoDecodedGeneration_{0};
    std::atomic<quint64> audioDecodedGeneration_{0};
    std::atomic<bool> seekRequested_{false};
    std::mutex controlMutex_;
    std::condition_variable controlChanged_;
    qint64 seekTargetMs_ = 0;
    PacketQueue videoPackets_{96};
    PacketQueue audioPackets_{192};
    WeThreadSafeQueue<WeVideoFramePtr> videoFrames_{8};
    WeThreadSafeQueue<WeAudioChunkPtr> audioChunks_{24};
};

#endif
