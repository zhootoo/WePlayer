#include "wemediapipeline.h"
#include "wemediadecoder.h"
#include "wemediasource.h"
#include <QMetaObject>
#include <chrono>

WeMediaPipeline::WeMediaPipeline(QObject *parent) : QObject(parent)
{
}

WeMediaPipeline::~WeMediaPipeline()
{
    stop();
}

void WeMediaPipeline::start(const QString &path, const QAudioFormat &audioFormat)
{
    stop();
    audioFormat_ = audioFormat;
    stopping_ = false;
    seekRequested_ = false;
    ++generation_;
    videoDecodedGeneration_ = 0;
    audioDecodedGeneration_ = 0;
    videoPackets_.reset();
    audioPackets_.reset();
    videoFrames_.reset();
    audioChunks_.reset();
    readerThread_ = std::thread(&WeMediaPipeline::runReader, this, path);
}

void WeMediaPipeline::stop()
{
    stopping_ = true;
    ++sessionId_;
    // 先唤醒所有等待者，再等待线程退出，避免满队列和空队列相互阻塞。
    closeQueues();
    controlChanged_.notify_all();
    if (readerThread_.joinable())
        readerThread_.join();
    clearQueues();
}

void WeMediaPipeline::closeQueues()
{
    videoPackets_.close();
    audioPackets_.close();
    videoFrames_.close();
    audioChunks_.close();
}

void WeMediaPipeline::clearQueues()
{
    videoPackets_.clear();
    audioPackets_.clear();
    videoFrames_.clear();
    audioChunks_.clear();
}

void WeMediaPipeline::joinDecoders()
{
    if (videoThread_.joinable())
        videoThread_.join();
    if (audioThread_.joinable())
        audioThread_.join();
}

int WeMediaPipeline::interrupt(void *opaque)
{
    // 本地文件只在停止时中断 IO；连续定位时中断 AVIO 会留下读取错误。
    return static_cast<WeMediaPipeline *>(opaque)->stopping_;
}

bool WeMediaPipeline::cancelled(quint64 generation) const
{
    return stopping_ || generation != generation_.load();
}

void WeMediaPipeline::postToGui(std::function<void()> callback)
{
    const quint64 sessionId = sessionId_.load();
    QMetaObject::invokeMethod(
        this,
        [this, sessionId, callback = std::move(callback)] {
            // 换文件或停止后，旧线程已经排队的通知不能改变当前播放状态。
            if (!stopping_ && sessionId == sessionId_)
                callback();
        },
        Qt::QueuedConnection);
}

void WeMediaPipeline::reportError(const QString &message)
{
    if (!stopping_)
        postToGui([this, message] { emit errorOccurred(message); });
}

void WeMediaPipeline::runReader(QString path)
{
    WeMediaSource source;
    try {
        source.open(path, {&WeMediaPipeline::interrupt, this});
        const WeMediaInfo metadata = source.info();
        if (metadata.hasAudio && !audioFormat_.isValid())
            throw std::runtime_error("No audio output device available");
        postToGui([this, metadata] { emit opened(metadata); });
        startDecoders(source);
        readPackets(source);
    } catch (const std::exception &error) {
        reportError(QString::fromUtf8(error.what()));
    }

    closeQueues();
    // source 持有解码上下文，必须等两个解码线程退出后才能离开本函数。
    joinDecoders();
}

void WeMediaPipeline::startDecoders(const WeMediaSource &source)
{
    if (source.videoCodec())
        videoThread_ = std::thread(&WeMediaPipeline::runVideoDecoder, this, source.videoCodec(),
                                   source.videoTimeBase(), source.originUs());
    if (source.audioCodec())
        audioThread_ = std::thread(&WeMediaPipeline::runAudioDecoder, this, source.audioCodec(),
                                   source.audioTimeBase(), source.originUs());
}

void WeMediaPipeline::requestSeek(qint64 targetMs)
{
    {
        std::lock_guard<std::mutex> lock(controlMutex_);
        seekTargetMs_ = targetMs;
        ++generation_;
        seekRequested_ = true;
    }
    // 代次先变更，再清空输出；仍在解码的旧数据会被取消谓词拒绝入队。
    videoFrames_.clear();
    audioChunks_.clear();
    videoPackets_.wake();
    audioPackets_.wake();
    controlChanged_.notify_all();
}

bool WeMediaPipeline::applyPendingSeek(WeMediaSource &source)
{
    if (!seekRequested_)
        return false;
    qint64 targetMs;
    quint64 generation;
    {
        std::lock_guard<std::mutex> lock(controlMutex_);
        targetMs = seekTargetMs_;
        generation = generation_;
        seekRequested_ = false;
    }
    const int result = source.seek(targetMs);
    if (result < 0 && seekRequested_)
        return true;
    WeFFmpeg::requireSuccess(result, QStringLiteral("Cannot seek media"));

    videoPackets_.clear();
    audioPackets_.clear();
    // 刷新消息走同一队列，保证解码器先清理旧状态，再消费新定位点的包。
    sendControlMessage(PacketMessage::Kind::Flush, source, generation, targetMs);
    postToGui([this, generation] {
        if (generation == generation_)
            emit seekCompleted(generation);
    });
    return true;
}

void WeMediaPipeline::sendControlMessage(PacketMessage::Kind kind, const WeMediaSource &source,
                                         quint64 generation, qint64 targetMs)
{
    const auto isCancelled = [this, generation] { return cancelled(generation); };
    if (source.videoCodec())
        videoPackets_.push(PacketMessage{kind, {}, generation, targetMs}, isCancelled);
    if (source.audioCodec())
        audioPackets_.push(PacketMessage{kind, {}, generation, targetMs}, isCancelled);
}

void WeMediaPipeline::readPackets(WeMediaSource &source)
{
    bool reachedEnd = false;
    while (!stopping_) {
        if (applyPendingSeek(source))
            reachedEnd = false;
        if (seekRequested_)
            continue;
        if (reachedEnd) {
            // EOF 后保留读取线程，允许用户从末尾重新定位，不忙等消耗 CPU。
            std::unique_lock<std::mutex> lock(controlMutex_);
            controlChanged_.wait(lock, [this] { return stopping_ || seekRequested_; });
            continue;
        }

        const quint64 generation = generation_.load();
        WeFFmpeg::PacketPtr packet(av_packet_alloc());
        if (!packet)
            throw std::runtime_error("Cannot allocate packet");
        const int result = source.read(packet.get());
        if (cancelled(generation) || seekRequested_)
            continue;
        if (result == AVERROR(EAGAIN)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            continue;
        }
        if (result == AVERROR_EOF) {
            sendControlMessage(PacketMessage::Kind::End, source, generation);
            reachedEnd = true;
            continue;
        }
        WeFFmpeg::requireSuccess(result, QStringLiteral("Cannot read media"));
        const int streamIndex = packet->stream_index;
        PacketMessage message{PacketMessage::Kind::Data, std::move(packet), generation, 0};
        const auto isCancelled = [this, generation] { return cancelled(generation); };
        if (streamIndex == source.videoStreamIndex())
            videoPackets_.push(std::move(message), isCancelled);
        else if (streamIndex == source.audioStreamIndex())
            audioPackets_.push(std::move(message), isCancelled);
    }
}

void WeMediaPipeline::decodePackets(WeMediaDecoder &decoder, PacketQueue &queue,
                                    std::atomic<quint64> &decodedGeneration)
{
    PacketMessage message;
    while (!stopping_ && queue.waitAndPop(message)) {
        const quint64 generation = message.generation;
        if (cancelled(generation))
            continue;
        try {
            if (message.kind == PacketMessage::Kind::Flush) {
                decoder.flush(message.seekTargetMs, generation);
                continue;
            }
            const bool endOfStream = message.kind == PacketMessage::Kind::End;
            decoder.decode(endOfStream ? nullptr : message.packet.get(), generation,
                           [this, generation] { return cancelled(generation); });
            if (endOfStream && !cancelled(generation))
                decodedGeneration = generation;
        } catch (const std::exception &error) {
            if (!cancelled(generation)) {
                reportError(QString::fromUtf8(error.what()));
                return;
            }
        }
    }
}

void WeMediaPipeline::runVideoDecoder(AVCodecContext *codec, AVRational timeBase, qint64 originUs)
{
    try {
        WeVideoDecoder decoder(codec, timeBase, originUs, [this](WeVideoFramePtr frame) {
            const quint64 generation = frame->generation;
            videoFrames_.push(std::move(frame),
                              [this, generation] { return cancelled(generation); });
        });
        decodePackets(decoder, videoPackets_, videoDecodedGeneration_);
    } catch (const std::exception &error) {
        reportError(QString::fromUtf8(error.what()));
    }
}

void WeMediaPipeline::runAudioDecoder(AVCodecContext *codec, AVRational timeBase, qint64 originUs)
{
    try {
        WeAudioDecoder decoder(
            codec, timeBase, originUs, audioFormat_, [this](WeAudioChunkPtr chunk) {
                const quint64 generation = chunk->generation;
                audioChunks_.push(std::move(chunk),
                                  [this, generation] { return cancelled(generation); });
            });
        decodePackets(decoder, audioPackets_, audioDecodedGeneration_);
    } catch (const std::exception &error) {
        reportError(QString::fromUtf8(error.what()));
    }
}
