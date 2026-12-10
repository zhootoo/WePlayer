#include "weavcodechandler.h"
enum class MediaPlayStatus{
    MEDIAPLAY_STATUS_PLAYING,
    MEDIAPLAY_STATUS_PAUSE,
    MEDIAPLAY_STATUS_SEEK,
    MEDIAPLAY_STATUS_STOP
};

WeAVCodecHandler::WeAVCodecHandler()
{
    avformat_open_input(nullptr,nullptr,nullptr,nullptr);
}
