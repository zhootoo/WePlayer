#ifndef WEFFMPEGUTILS_H
#define WEFFMPEGUTILS_H

#include <QString>
#include <memory>
#include <stdexcept>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
}

namespace WeFFmpeg
{
constexpr AVRational Microseconds{1, 1000000};
constexpr AVRational Milliseconds{1, 1000};

inline QString errorText(int error)
{
    char buffer[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(error, buffer, sizeof(buffer));
    return QString::fromUtf8(buffer);
}

// 失败在工作线程边界统一转成错误信号，RAII 负责释放中途已申请的资源。
inline void requireSuccess(int result, const QString &operation)
{
    if (result < 0)
        throw std::runtime_error((operation + ": " + errorText(result)).toStdString());
}

inline qint64 mediaTimeUs(qint64 timestamp, AVRational timeBase, qint64 originUs)
{
    return av_rescale_q(timestamp, timeBase, Microseconds) - originUs;
}

struct PacketDeleter {
    void operator()(AVPacket *packet) const { av_packet_free(&packet); }
};
struct FrameDeleter {
    void operator()(AVFrame *frame) const { av_frame_free(&frame); }
};
struct CodecDeleter {
    void operator()(AVCodecContext *codec) const { avcodec_free_context(&codec); }
};
using PacketPtr = std::unique_ptr<AVPacket, PacketDeleter>;
using FramePtr = std::unique_ptr<AVFrame, FrameDeleter>;
using CodecPtr = std::unique_ptr<AVCodecContext, CodecDeleter>;
} // namespace WeFFmpeg

#endif
