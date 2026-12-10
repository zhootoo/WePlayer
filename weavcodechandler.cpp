#include "weavcodechandler.h"
#include <QByteArray>
#include <QDebug>
#include <cerrno>

extern "C" {
#include <libavutil/error.h>
}
enum class MediaPlayStatus{
    MEDIAPLAY_STATUS_PLAYING,
    MEDIAPLAY_STATUS_PAUSE,
    MEDIAPLAY_STATUS_SEEK,
    MEDIAPLAY_STATUS_STOP
};

WeAVCodecHandler::WeAVCodecHandler()
{
}

WeAVCodecHandler::~WeAVCodecHandler()
{
    uninitVideoCodec();
}

void WeAVCodecHandler::setVideoFilePath(const QString& videoPath)
{
    this->mVideoPath = videoPath;
}

QString WeAVCodecHandler::getVideoFilePath()
{
    return mVideoPath;
}

QSize WeAVCodecHandler::getMediaWidthHeight()
{
    return QSize(mVideoWidth, mVideoHeight);
}

int WeAVCodecHandler::initVideoCodec()
{
    // Discard any previous session so retries cannot reuse stale stream state.
    uninitVideoCodec();

    const auto fail = [this](const char* operation, int error) {
        char message[AV_ERROR_MAX_STRING_SIZE] = {};
        av_strerror(error, message, sizeof(message));
        qWarning() << operation << "failed:" << message << "(" << error << ")";
        uninitVideoCodec();
        return error;
    };

    if (mVideoPath.isEmpty()) {
        return fail("Opening an empty video path", AVERROR(EINVAL));
    }

    // Open the container and probe stream metadata before choosing a decoder.
    const QByteArray path = mVideoPath.toUtf8();
    int result = avformat_open_input(&mformatContext, path.constData(), nullptr, nullptr);
    if (result < 0) {
        return fail("avformat_open_input", result);
    }

    result = avformat_find_stream_info(mformatContext, nullptr);
    if (result < 0) {
        return fail("avformat_find_stream_info", result);
    }

    const AVCodec* decoder = nullptr;
    const int streamIndex = av_find_best_stream(
        mformatContext, AVMEDIA_TYPE_VIDEO, -1, -1, &decoder, 0);
    if (streamIndex < 0) {
        return fail("av_find_best_stream", streamIndex);
    }

    // Copy the stream's codec parameters, including container-provided extradata.
    const AVStream* stream = mformatContext->streams[streamIndex];
    mVideoCodecContext = avcodec_alloc_context3(decoder);
    if (!mVideoCodecContext) {
        return fail("avcodec_alloc_context3", AVERROR(ENOMEM));
    }

    result = avcodec_parameters_to_context(mVideoCodecContext, stream->codecpar);
    if (result < 0) {
        return fail("avcodec_parameters_to_context", result);
    }
    mVideoCodecContext->pkt_timebase = stream->time_base;

    result = avcodec_open2(mVideoCodecContext, decoder, nullptr);
    if (result < 0) {
        return fail("avcodec_open2", result);
    }

    // Publish stream information only after the decoder opens successfully.
    mVideoStreamIndex = streamIndex;
    mVideoWidth = mVideoCodecContext->width;
    mVideoHeight = mVideoCodecContext->height;
    av_dump_format(mformatContext,0,path.constData(),0);
    return 0;
}

void WeAVCodecHandler::uninitVideoCodec()
{
    avcodec_free_context(&mVideoCodecContext);
    avformat_close_input(&mformatContext);
    mVideoStreamIndex = -1;
    mVideoWidth = 0;
    mVideoHeight = 0;
}
