#include "wemediasource.h"
#include <algorithm>
#include <limits>

using namespace WeFFmpeg;

WeMediaSource::~WeMediaSource()
{
    avformat_close_input(&format_);
}

void WeMediaSource::open(const QString &path, AVIOInterruptCB interrupt)
{
    format_ = avformat_alloc_context();
    if (!format_)
        throw std::runtime_error("Cannot allocate media context");

    format_->interrupt_callback = interrupt;
    const QByteArray encodedPath = path.toUtf8();
    requireSuccess(avformat_open_input(&format_, encodedPath.constData(), nullptr, nullptr),
                   QStringLiteral("Cannot open media"));
    requireSuccess(avformat_find_stream_info(format_, nullptr),
                   QStringLiteral("Cannot inspect media"));

    videoStreamIndex_ = openDecoder(AVMEDIA_TYPE_VIDEO, videoCodec_);
    audioStreamIndex_ = openDecoder(AVMEDIA_TYPE_AUDIO, audioCodec_);
    if (!videoCodec_ && !audioCodec_)
        throw std::runtime_error("No playable audio or video stream");
    originUs_ = findOriginUs();
}

int WeMediaSource::openDecoder(AVMediaType type, CodecPtr &context)
{
    const AVCodec *decoder = nullptr;
    const int index = av_find_best_stream(format_, type, -1, -1, &decoder, 0);
    if (index == AVERROR_STREAM_NOT_FOUND)
        return -1;
    requireSuccess(index, QStringLiteral("Cannot find decoder"));

    AVStream *stream = format_->streams[index];
    // 音乐封面不是按时间播放的视频轨道，不能启动视频播放时钟。
    if (type == AVMEDIA_TYPE_VIDEO && (stream->disposition & AV_DISPOSITION_ATTACHED_PIC))
        return -1;

    context.reset(avcodec_alloc_context3(decoder));
    if (!context)
        throw std::runtime_error("Cannot allocate decoder");
    requireSuccess(avcodec_parameters_to_context(context.get(), stream->codecpar),
                   QStringLiteral("Cannot copy codec parameters"));
    context->pkt_timebase = stream->time_base;
    requireSuccess(avcodec_open2(context.get(), decoder, nullptr),
                   QStringLiteral("Cannot open decoder"));
    return index;
}

qint64 WeMediaSource::findOriginUs() const
{
    if (format_->start_time != AV_NOPTS_VALUE)
        return format_->start_time;

    // 把各轨道映射到同一媒体起点，同时保留音视频原本的起始时间差。
    qint64 earliest = std::numeric_limits<qint64>::max();
    for (int index : {videoStreamIndex_, audioStreamIndex_}) {
        if (index < 0)
            continue;
        const AVStream *stream = format_->streams[index];
        if (stream->start_time != AV_NOPTS_VALUE)
            earliest = std::min(earliest,
                                av_rescale_q(stream->start_time, stream->time_base, Microseconds));
    }
    return earliest == std::numeric_limits<qint64>::max() ? 0 : earliest;
}

qint64 WeMediaSource::findDurationMs() const
{
    if (format_->duration != AV_NOPTS_VALUE && format_->duration > 0)
        return format_->duration / 1000;

    qint64 durationMs = 0;
    for (int index : {videoStreamIndex_, audioStreamIndex_}) {
        if (index < 0)
            continue;
        const AVStream *stream = format_->streams[index];
        if (stream->duration != AV_NOPTS_VALUE)
            durationMs = std::max(durationMs,
                                  av_rescale_q(stream->duration, stream->time_base, Milliseconds));
    }
    return durationMs;
}

WeMediaInfo WeMediaSource::info() const
{
    WeMediaInfo metadata;
    metadata.durationMs = findDurationMs();
    metadata.hasVideo = bool(videoCodec_);
    metadata.hasAudio = bool(audioCodec_);
    return metadata;
}

AVRational WeMediaSource::videoTimeBase() const
{
    return format_->streams[videoStreamIndex_]->time_base;
}

AVRational WeMediaSource::audioTimeBase() const
{
    return format_->streams[audioStreamIndex_]->time_base;
}

int WeMediaSource::read(AVPacket *packet)
{
    return av_read_frame(format_, packet);
}

int WeMediaSource::seek(qint64 targetMs)
{
    const qint64 timestampUs = targetMs * 1000 + originUs_;
    return avformat_seek_file(format_, -1, INT64_MIN, timestampUs, timestampUs, 0);
}
