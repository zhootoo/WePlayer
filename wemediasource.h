#ifndef WEMEDIASOURCE_H
#define WEMEDIASOURCE_H

#include "weffmpegutils.h"
#include "wemediatypes.h"

// 仅由读取线程操作；解码上下文必须在对应解码线程退出后才销毁。
class WeMediaSource
{
public:
    WeMediaSource() = default;
    ~WeMediaSource();
    WeMediaSource(const WeMediaSource &) = delete;
    WeMediaSource &operator=(const WeMediaSource &) = delete;

    void open(const QString &path, AVIOInterruptCB interrupt);
    int read(AVPacket *packet);
    int seek(qint64 targetMs);
    WeMediaInfo info() const;
    AVCodecContext *videoCodec() const { return videoCodec_.get(); }
    AVCodecContext *audioCodec() const { return audioCodec_.get(); }
    int videoStreamIndex() const { return videoStreamIndex_; }
    int audioStreamIndex() const { return audioStreamIndex_; }
    AVRational videoTimeBase() const;
    AVRational audioTimeBase() const;
    qint64 originUs() const { return originUs_; }

private:
    int openDecoder(AVMediaType type, WeFFmpeg::CodecPtr &context);
    qint64 findOriginUs() const;
    qint64 findDurationMs() const;

    AVFormatContext *format_ = nullptr;
    WeFFmpeg::CodecPtr videoCodec_;
    WeFFmpeg::CodecPtr audioCodec_;
    int videoStreamIndex_ = -1;
    int audioStreamIndex_ = -1;
    qint64 originUs_ = 0;
};

#endif
