#ifndef WEAVCODECHANDLER_H
#define WEAVCODECHANDLER_H
#include <QString>
#include <QSize>
#include <QObject>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
#include <libavutil/imgutils.h>
}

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
    void startMediaProcessThreads();
    void doReadMediaFrameThread();
    void doAudioDecodeThread();
    void doVideoDecodeThread();

private:
    QString mVideoPath;
    int mVideoWidth = 0;
    int mVideoHeight = 0;

    int mVideoStreamIndex = -1;
    int mAudioStreamIndex = -1;

    AVFormatContext* mformatContext = nullptr;

    AVCodecContext* mVideoCodecContext = nullptr;
    AVCodecContext* mAudioCodecContext = nullptr;

    AVRational mVStreamRational;
    AVRational mAStreamRational;
};

#endif // WEAVCODECHANDLER_H
