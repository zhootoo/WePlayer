#ifndef WEAVCODECHANDLER_H
#define WEAVCODECHANDLER_H
#include <QString>
#include <QSize>
#include <QObject>
#include <atomic>
#include <memory>
#include "wethreadsafequeue.h"
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
#include <libavutil/imgutils.h>
}
enum class MediaPlayStatus{
    MEDIAPLAY_STATUS_PLAYING,
    MEDIAPLAY_STATUS_PAUSE,
    MEDIAPLAY_STATUS_SEEK,
    MEDIAPLAY_STATUS_STOP
};
class WeAVCodecHandler
{
public:
    explicit WeAVCodecHandler();
    virtual ~WeAVCodecHandler();

    WeAVCodecHandler(const WeAVCodecHandler&) = delete;
    WeAVCodecHandler& operator=(const WeAVCodecHandler&) = delete;

    void setVideoFilePath(const QString& path);
    QString getVideoFilePath();

    QSize getMediaWidthHeight();
    int initAVCodec();
    void uninitVideoCodec();
    void startPlayVideo();
    void stopPlayVideo();

private:
    struct PacketDeleter
    {
        void operator()(AVPacket* packet) const noexcept
        {
            av_packet_free(&packet);
        }
    };

    using PacketPtr = std::unique_ptr<AVPacket, PacketDeleter>;

    void startMediaProcessThreads();
    void doReadMediaFrameThread();
    void doAudioDecodeThread();
    void doVideoDecodeThread();
    void threadsleep(int mseconds);
    void readMediaPacket();
    void convertAndRenderVideo(AVFrame* decodedVideoFrame, long long ppts);
    void convertAndPlayAudio(AVFrame* decodedAudioFrame);

private:
    QString mVideoPath;
    int mVideoWidth = 0;
    int mVideoHeight = 0;

    int mVideoStreamIndex = -1;
    int mAudioStreamIndex = -1;

    std::atomic<bool> mThreadRunning{false};
    std::atomic<bool> mFileThreadRunning{false};
    std::atomic<bool> mVideoThreadRunning{false};
    std::atomic<bool> mAudioThreadRunning{false};

    bool readFileEOF = false;

    MediaPlayStatus mMediaPlayStatus = MediaPlayStatus::MEDIAPLAY_STATUS_STOP;

    AVFormatContext* mformatContext = nullptr;

    AVCodecContext* mVideoCodecContext = nullptr;
    AVCodecContext* mAudioCodecContext = nullptr;

    AVFrame* mVideoFrame = nullptr;
    AVFrame* mYUVFrame = nullptr;
    AVFrame* mAudioFrame = nullptr;
    uint8_t* mYUV420Buffer=nullptr;

    SwrContext* audioSWRCtx = nullptr;
    SwsContext* videoSWSCtx = nullptr;

    AVRational mVStreamRational;
    AVRational mAStreamRational;

    WeThreadSafeQueue<PacketPtr> mAudioPktQueue;
    WeThreadSafeQueue<PacketPtr> mVideoPktQueue;
};

#endif // WEAVCODECHANDLER_H
