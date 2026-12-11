#ifndef WEMEDIADECODER_H
#define WEMEDIADECODER_H

#include "weffmpegutils.h"
#include "wemediatypes.h"
#include <QAudioFormat>
#include <functional>
extern "C" {
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

// 共用 FFmpeg 的送包/收帧协议；子类只处理视频转换或音频重采样。
class WeMediaDecoder
{
public:
    using Cancellation = std::function<bool()>;
    WeMediaDecoder(AVCodecContext *codec, AVRational timeBase, qint64 originUs);
    virtual ~WeMediaDecoder() = default;
    void decode(const AVPacket *packet, quint64 generation, const Cancellation &cancelled);
    void flush(qint64 targetMs, quint64 generation);

protected:
    virtual void processFrame(AVFrame *frame) = 0;
    virtual void resetConversion() {}
    virtual void drainConversion(const Cancellation &) {}
    qint64 frameTimeUs(const AVFrame *frame) const;

    AVCodecContext *codec_;
    AVRational timeBase_;
    qint64 originUs_;
    quint64 generation_ = 0;
    qint64 targetUs_ = 0;
    qint64 nextPresentationTimeUs_ = 0;

private:
    void receiveFrames(const Cancellation &cancelled);
    WeFFmpeg::FramePtr decodedFrame_;
};

class WeVideoDecoder final : public WeMediaDecoder
{
public:
    using FrameConsumer = std::function<void(WeVideoFramePtr)>;
    WeVideoDecoder(AVCodecContext *codec, AVRational timeBase, qint64 originUs,
                   FrameConsumer consumer);
    ~WeVideoDecoder() override;

private:
    void processFrame(AVFrame *frame) override;
    WeVideoFramePtr convertFrame(const AVFrame *frame);

    SwsContext *scaler_ = nullptr;
    FrameConsumer consumeFrame_;
};

class WeAudioDecoder final : public WeMediaDecoder
{
public:
    using ChunkConsumer = std::function<void(WeAudioChunkPtr)>;
    WeAudioDecoder(AVCodecContext *codec, AVRational timeBase, qint64 originUs,
                   const QAudioFormat &outputFormat, ChunkConsumer consumer);
    ~WeAudioDecoder() override;

private:
    void processFrame(AVFrame *frame) override;
    void resetConversion() override;
    void drainConversion(const Cancellation &cancelled) override;
    void configureResampler(const AVFrame *frame);
    int convertSamples(const uint8_t **input, int sampleCount);
    void trimBeforeSeekTarget(WeAudioChunk &chunk, int sampleCount) const;

    QAudioFormat outputFormat_;
    AVSampleFormat outputSampleFormat_;
    SwrContext *resampler_ = nullptr;
    AVChannelLayout inputLayout_{};
    int inputSampleRate_ = 0;
    int inputSampleFormat_ = -1;
    ChunkConsumer consumeChunk_;
};

#endif
