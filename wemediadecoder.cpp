#include "wemediadecoder.h"
#include <algorithm>

using namespace WeFFmpeg;

namespace
{
AVSampleFormat sampleFormat(const QAudioFormat &format)
{
    switch (format.sampleFormat()) {
        case QAudioFormat::Float:
            return AV_SAMPLE_FMT_FLT;
        case QAudioFormat::Int32:
            return AV_SAMPLE_FMT_S32;
        case QAudioFormat::UInt8:
            return AV_SAMPLE_FMT_U8;
        default:
            return AV_SAMPLE_FMT_S16;
    }
}
} // namespace

WeMediaDecoder::WeMediaDecoder(AVCodecContext *codec, AVRational timeBase, qint64 originUs)
    : codec_(codec), timeBase_(timeBase), originUs_(originUs), decodedFrame_(av_frame_alloc())
{
    if (!decodedFrame_)
        throw std::runtime_error("Cannot allocate decoded frame");
}

void WeMediaDecoder::decode(const AVPacket *packet, quint64 generation,
                            const Cancellation &cancelled)
{
    generation_ = generation;
    int result = avcodec_send_packet(codec_, packet);
    // EAGAIN 表示必须先取走已有帧，再重新提交同一个包，不能直接丢包。
    if (result == AVERROR(EAGAIN)) {
        receiveFrames(cancelled);
        if (cancelled())
            return;
        result = avcodec_send_packet(codec_, packet);
    }
    if (cancelled())
        return;
    if (result != AVERROR_EOF)
        requireSuccess(result, QStringLiteral("Cannot submit packet"));
    receiveFrames(cancelled);

    // 空包排空解码器后，还需输出重采样器里尚未形成完整输出块的尾部样本。
    if (!packet && !cancelled())
        drainConversion(cancelled);
}

void WeMediaDecoder::receiveFrames(const Cancellation &cancelled)
{
    while (!cancelled()) {
        const int result = avcodec_receive_frame(codec_, decodedFrame_.get());
        if (result == AVERROR(EAGAIN) || result == AVERROR_EOF)
            return;
        requireSuccess(result, QStringLiteral("Cannot decode frame"));
        processFrame(decodedFrame_.get());
        av_frame_unref(decodedFrame_.get());
    }
}

void WeMediaDecoder::flush(qint64 targetMs, quint64 generation)
{
    avcodec_flush_buffers(codec_);
    av_frame_unref(decodedFrame_.get());
    generation_ = generation;
    targetUs_ = targetMs * 1000;
    nextPresentationTimeUs_ = targetUs_;
    resetConversion();
}

qint64 WeMediaDecoder::frameTimeUs(const AVFrame *frame) const
{
    return frame->best_effort_timestamp == AV_NOPTS_VALUE
               ? nextPresentationTimeUs_
               : mediaTimeUs(frame->best_effort_timestamp, timeBase_, originUs_);
}

WeVideoDecoder::WeVideoDecoder(AVCodecContext *codec, AVRational timeBase, qint64 originUs,
                               FrameConsumer consumer)
    : WeMediaDecoder(codec, timeBase, originUs), consumeFrame_(std::move(consumer))
{
}

WeVideoDecoder::~WeVideoDecoder()
{
    sws_freeContext(scaler_);
}

void WeVideoDecoder::processFrame(AVFrame *frame)
{
    const qint64 presentationTimeUs = frameTimeUs(frame);
    const qint64 durationUs =
        frame->duration > 0 ? av_rescale_q(frame->duration, timeBase_, Microseconds) : 40000;
    nextPresentationTimeUs_ = presentationTimeUs + durationUs;

    // 定位通常从更早的关键帧开始解码，只向界面交付目标时间之后的画面。
    if (presentationTimeUs < targetUs_)
        return;
    auto output = convertFrame(frame);
    output->presentationTimeMs = std::max(qint64(0), presentationTimeUs / 1000);
    output->durationMs = std::max(qint64(1), durationUs / 1000);
    output->generation = generation_;
    consumeFrame_(std::move(output));
}

WeVideoFramePtr WeVideoDecoder::convertFrame(const AVFrame *frame)
{
    if (frame->width <= 0 || frame->height <= 0)
        throw std::runtime_error("Invalid video dimensions");

    auto output = std::make_shared<WeVideoFrame>();
    output->width = frame->width;
    output->height = frame->height;
    const int chromaWidth = (frame->width + 1) / 2;
    const int chromaHeight = (frame->height + 1) / 2;
    output->yPlane.resize(qsizetype(frame->width) * frame->height);
    output->uPlane.resize(qsizetype(chromaWidth) * chromaHeight);
    output->vPlane.resize(qsizetype(chromaWidth) * chromaHeight);
    uint8_t *planes[] = {reinterpret_cast<uint8_t *>(output->yPlane.data()),
                         reinterpret_cast<uint8_t *>(output->uPlane.data()),
                         reinterpret_cast<uint8_t *>(output->vPlane.data()), nullptr};
    int strides[] = {frame->width, chromaWidth, chromaWidth, 0};
    scaler_ = sws_getCachedContext(
        scaler_, frame->width, frame->height, static_cast<AVPixelFormat>(frame->format),
        frame->width, frame->height, AV_PIX_FMT_YUV420P, SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!scaler_)
        throw std::runtime_error("Cannot initialize video conversion");

    output->fullRange = frame->color_range == AVCOL_RANGE_JPEG;
    output->colorSpace =
        frame->colorspace == AVCOL_SPC_BT709 ? WeVideoColorSpace::Bt709 : WeVideoColorSpace::Bt601;
    const int colorSpace =
        output->colorSpace == WeVideoColorSpace::Bt709 ? SWS_CS_ITU709 : SWS_CS_ITU601;
    requireSuccess(sws_setColorspaceDetails(scaler_, sws_getCoefficients(colorSpace),
                                            output->fullRange, sws_getCoefficients(colorSpace),
                                            output->fullRange, 0, 1 << 16, 1 << 16),
                   QStringLiteral("Cannot configure video color space"));
    if (sws_scale(scaler_, frame->data, frame->linesize, 0, frame->height, planes, strides) <= 0)
        throw std::runtime_error("Video conversion failed");

    AVRational pixelAspectRatio = frame->sample_aspect_ratio;
    if (pixelAspectRatio.num <= 0 || pixelAspectRatio.den <= 0)
        pixelAspectRatio = codec_->sample_aspect_ratio;
    const double pixelAspect =
        pixelAspectRatio.num > 0 && pixelAspectRatio.den > 0 ? av_q2d(pixelAspectRatio) : 1.0;
    output->displayAspectRatio = double(frame->width) / frame->height * pixelAspect;
    return output;
}

WeAudioDecoder::WeAudioDecoder(AVCodecContext *codec, AVRational timeBase, qint64 originUs,
                               const QAudioFormat &outputFormat, ChunkConsumer consumer)
    : WeMediaDecoder(codec, timeBase, originUs), outputFormat_(outputFormat),
      outputSampleFormat_(sampleFormat(outputFormat)), consumeChunk_(std::move(consumer))
{
}

WeAudioDecoder::~WeAudioDecoder()
{
    resetConversion();
}

void WeAudioDecoder::resetConversion()
{
    swr_free(&resampler_);
    av_channel_layout_uninit(&inputLayout_);
    inputSampleRate_ = 0;
    inputSampleFormat_ = -1;
}

void WeAudioDecoder::configureResampler(const AVFrame *frame)
{
    if (resampler_ && frame->sample_rate == inputSampleRate_ &&
        frame->format == inputSampleFormat_ &&
        av_channel_layout_compare(&inputLayout_, &frame->ch_layout) == 0)
        return;

    resetConversion();
    inputSampleRate_ = frame->sample_rate;
    inputSampleFormat_ = frame->format;
    requireSuccess(av_channel_layout_copy(&inputLayout_, &frame->ch_layout),
                   QStringLiteral("Cannot copy audio layout"));
    AVChannelLayout outputLayout{};
    av_channel_layout_default(&outputLayout, outputFormat_.channelCount());
    const int result = swr_alloc_set_opts2(
        &resampler_, &outputLayout, outputSampleFormat_, outputFormat_.sampleRate(), &inputLayout_,
        static_cast<AVSampleFormat>(inputSampleFormat_), inputSampleRate_, 0, nullptr);
    av_channel_layout_uninit(&outputLayout);
    requireSuccess(result, QStringLiteral("Cannot allocate audio conversion"));
    requireSuccess(swr_init(resampler_), QStringLiteral("Cannot initialize audio conversion"));
}

void WeAudioDecoder::processFrame(AVFrame *frame)
{
    configureResampler(frame);
    if (frame->best_effort_timestamp != AV_NOPTS_VALUE) {
        // 重采样器可能缓存输入样本，输出块的时间戳需要扣除这段延迟。
        const qint64 delayUs = av_rescale_q(swr_get_delay(resampler_, inputSampleRate_),
                                            AVRational{1, inputSampleRate_}, Microseconds);
        nextPresentationTimeUs_ = frameTimeUs(frame) - delayUs;
    }
    convertSamples(const_cast<const uint8_t **>(frame->extended_data), frame->nb_samples);
}

int WeAudioDecoder::convertSamples(const uint8_t **input, int sampleCount)
{
    const int sampleRate = outputFormat_.sampleRate();
    const int capacity =
        int(av_rescale_rnd(swr_get_delay(resampler_, inputSampleRate_) + sampleCount, sampleRate,
                           inputSampleRate_, AV_ROUND_UP));
    if (capacity <= 0)
        return 0;

    auto chunk = std::make_shared<WeAudioChunk>();
    chunk->pcm.resize(qsizetype(capacity) * outputFormat_.bytesPerFrame());
    auto *buffer = reinterpret_cast<uint8_t *>(chunk->pcm.data());
    const int convertedSamples = swr_convert(resampler_, &buffer, capacity, input, sampleCount);
    requireSuccess(convertedSamples, QStringLiteral("Audio conversion failed"));
    chunk->pcm.resize(qsizetype(convertedSamples) * outputFormat_.bytesPerFrame());
    chunk->presentationTimeUs = nextPresentationTimeUs_;
    chunk->generation = generation_;
    nextPresentationTimeUs_ +=
        av_rescale_q(convertedSamples, AVRational{1, sampleRate}, Microseconds);
    trimBeforeSeekTarget(*chunk, convertedSamples);
    if (!chunk->pcm.isEmpty())
        consumeChunk_(std::move(chunk));
    return convertedSamples;
}

void WeAudioDecoder::trimBeforeSeekTarget(WeAudioChunk &chunk, int sampleCount) const
{
    // 音频块可能跨过定位点，按完整采样帧裁剪，防止播放目标之前的声音。
    const int sampleRate = outputFormat_.sampleRate();
    const qint64 trimSamples = std::clamp<qint64>(
        av_rescale_rnd(targetUs_ - chunk.presentationTimeUs, sampleRate, 1000000, AV_ROUND_UP), 0,
        sampleCount);
    chunk.pcm.remove(0, trimSamples * outputFormat_.bytesPerFrame());
    chunk.presentationTimeUs += av_rescale_q(trimSamples, AVRational{1, sampleRate}, Microseconds);
}

void WeAudioDecoder::drainConversion(const Cancellation &cancelled)
{
    if (resampler_)
        while (!cancelled() && convertSamples(nullptr, 0) > 0) {
        }
}
