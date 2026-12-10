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

private:
    QString mVideoPath;
    int mVideoWidth = 0;
    int mVideoHeight = 0;
    AVFormatContext* mformatContext = nullptr;

    AVCodecContext* mVideoCodecContext = nullptr;
    AVCodecContext* mAudioCodecContext = nullptr;

    int mVideoStreamIndex = -1;
    int mAudioStreamIndex = -1;
};

#endif // WEAVCODECHANDLER_H
