#include "weavcodechandler.h"
#include <QByteArray>
#include <QDebug>
#include <cerrno>
#include <mutex>
#include <iostream>
#include <atomic>
#include <thread>
#include <utility>
extern "C" {
#include <libavutil/error.h>
}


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

int WeAVCodecHandler::initAVCodec()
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

    const auto openDecoder = [this, &fail](AVMediaType type, int relatedStreamIndex,
                                           int& streamIndex, AVCodecContext*& codecContext) {
        const AVCodec* decoder = nullptr;
        const int index = av_find_best_stream(mformatContext, type, -1, relatedStreamIndex, &decoder, 0);
        if (index == AVERROR_STREAM_NOT_FOUND) {
            // A recording may contain only one of the two media types.
            return 0;
        }
        if (index < 0) {
            return fail("av_find_best_stream", index);
        }

        codecContext = avcodec_alloc_context3(decoder);
        if (!codecContext) {
            return fail("avcodec_alloc_context3", AVERROR(ENOMEM));
        }

        const AVStream* stream = mformatContext->streams[index];
        // Copy codec parameters, including container-provided extradata.
        int error = avcodec_parameters_to_context(codecContext, stream->codecpar);
        if (error < 0) {
            return fail("avcodec_parameters_to_context", error);
        }
        codecContext->pkt_timebase = stream->time_base;

        error = avcodec_open2(codecContext, decoder, nullptr);
        if (error < 0) {
            return fail("avcodec_open2", error);
        }

        streamIndex = index;
        return 0;
    };

    result = openDecoder(AVMEDIA_TYPE_VIDEO, -1, mVideoStreamIndex, mVideoCodecContext);
    if (result < 0) {
        return result;
    }

    result = openDecoder(AVMEDIA_TYPE_AUDIO, mVideoStreamIndex,mAudioStreamIndex, mAudioCodecContext);
    if (result < 0) {
        return result;
    }

    if (!mVideoCodecContext && !mAudioCodecContext) {
        return fail("Finding a video or audio stream", AVERROR_STREAM_NOT_FOUND);
    }

    if(!mYUVFrame)
    {
        mYUVFrame = av_frame_alloc();
    }

    if(!mYUV420Buffer)
    {
        mYUV420Buffer = (uint8_t*)av_malloc(av_image_get_buffer_size(AV_PIX_FMT_YUV420P,mVideoCodecContext->width,mVideoCodecContext->height,1));
    }
    av_image_fill_arrays(mYUVFrame->data,mYUVFrame->linesize,mYUV420Buffer,AV_PIX_FMT_YUV420P,mVideoCodecContext->width,mVideoCodecContext->height,1);

    if (mVideoCodecContext) {
        mVideoWidth = mVideoCodecContext->width;
        mVideoHeight = mVideoCodecContext->height;
    }

    AVStream* videoStream = mformatContext->streams[mVideoStreamIndex];
    AVStream* audioStream = mformatContext->streams[mAudioStreamIndex];

    mVStreamRational = videoStream->time_base;
    mAStreamRational = audioStream->time_base;

    qDebug() << "Video Index" << mVideoStreamIndex << "Audio Index" << mAudioStreamIndex;
    qDebug()<<"V Rational: "<<videoStream->time_base.num<<" "<<videoStream->time_base.den;
    qDebug()<<"A Rational: "<<audioStream->time_base.num<<" "<<audioStream->time_base.den;
    av_dump_format(mformatContext, 0, path.constData(), 0);
    return 0;
}

void WeAVCodecHandler::startPlayVideo()
{
    startMediaProcessThreads();
}

void WeAVCodecHandler::stopPlayVideo()
{

}

void WeAVCodecHandler::startMediaProcessThreads()
{
    mThreadRunning = true;
    std::thread readFrameThread(&WeAVCodecHandler::doReadMediaFrameThread,this);
    readFrameThread.detach();

    std::thread audioDecodeThread(&WeAVCodecHandler::doAudioDecodeThread,this);
    audioDecodeThread.detach();

    std::thread videoDecodeThread(&WeAVCodecHandler::doVideoDecodeThread,this);
    videoDecodeThread.detach();
}

void WeAVCodecHandler::threadsleep(int mseconds)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(mseconds));
}

void WeAVCodecHandler::doReadMediaFrameThread()
{
    while(mThreadRunning)
    {
        mFileThreadRunning = true;
        if(mMediaPlayStatus == MediaPlayStatus::MEDIAPLAY_STATUS_PAUSE)
        {
            threadsleep(10);
            continue;
        }
        if(mVideoPktQueue.size()>600 && mAudioPktQueue.size()>1200)
        {
            threadsleep(10);
            continue;
        }

        if(!readFileEOF)
        {
            readMediaPacket();
        }
    }
}

void WeAVCodecHandler::convertAndRenderVideo(AVFrame* decodedVideoFrame, long long ppts)
{
    if(!decodedVideoFrame) return;
    if(!videoSWSCtx)
    {
        videoSWSCtx = sws_getContext(mVideoWidth,mVideoHeight,mVideoCodecContext->pix_fmt,
                                    mVideoCodecContext->width,mVideoCodecContext->height,
                                     AV_PIX_FMT_YUV420P,SWS_BICUBIC,nullptr,nullptr,nullptr);
        sws_scale(videoSWSCtx,decodedVideoFrame->data,decodedVideoFrame->linesize,0,mVideoCodecContext->height,mYUVFrame->data,decodedVideoFrame->linesize);
    }
}
void WeAVCodecHandler::convertAndPlayAudio(AVFrame* decodedAudioFrame)
{

}

void WeAVCodecHandler::readMediaPacket()
{
    PacketPtr packet{av_packet_alloc()};
    if (!packet) {
        return;
    }

    mMediaPlayStatus = MediaPlayStatus::MEDIAPLAY_STATUS_PLAYING;
    int retValue = av_read_frame(mformatContext, packet.get());
    if ( retValue< 0) {
        if(retValue == AVERROR_EOF)
        {
            readFileEOF = true;
        }
        return;
    }

    if (packet->stream_index == mAudioStreamIndex) {
        mAudioPktQueue.push(std::move(packet));
    } else if (packet->stream_index == mVideoStreamIndex) {
        mVideoPktQueue.push(std::move(packet));
    }
}

void WeAVCodecHandler::doAudioDecodeThread()
{

}

void WeAVCodecHandler::doVideoDecodeThread()
{
    if(!mformatContext)
        return;
    if(!mVideoFrame)
    {
        mVideoFrame = av_frame_alloc();
    }

    while(mThreadRunning)
    {
        mVideoThreadRunning = true;
        if(mMediaPlayStatus == MediaPlayStatus::MEDIAPLAY_STATUS_PAUSE){
            threadsleep(10);
            continue;
        }

        PacketPtr packet;
        mVideoPktQueue.wait_and_pop(packet);
        if(!packet) return;
        int retValue = avcodec_send_packet(mVideoCodecContext,packet.get());
        if(retValue !=0)
        {
            packet.reset();
            continue;
        }

        int decodeRet = avcodec_receive_frame(mVideoCodecContext, mVideoFrame);
        if(decodeRet == 0)
        {
            //渲染流程
            convertAndRenderVideo(mVideoFrame,packet->pts);
        }
    }
}

void WeAVCodecHandler::uninitVideoCodec()
{
    avcodec_free_context(&mVideoCodecContext);
    avcodec_free_context(&mAudioCodecContext);
    avformat_close_input(&mformatContext);
    mVideoStreamIndex = -1;
    mAudioStreamIndex = -1;
    mVideoWidth = 0;
    mVideoHeight = 0;
}
