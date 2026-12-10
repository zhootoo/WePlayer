#ifndef WEAVCODECHANDLER_H
#define WEAVCODECHANDLER_H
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
    virtual ~WeAVCodecHandler()=default;
};

#endif // WEAVCODECHANDLER_H
