#ifndef WEMEDIATYPES_H
#define WEMEDIATYPES_H

#include <QByteArray>
#include <QMetaType>
#include <memory>

enum class WeVideoColorSpace { Bt601, Bt709 };

// 跨线程传递独立持有的数据，不把解码器内部可复用的 AVFrame 暴露给界面。
struct WeVideoFrame {
    QByteArray yPlane;
    QByteArray uPlane;
    QByteArray vPlane;
    int width = 0;
    int height = 0;
    double displayAspectRatio = 1.0;
    WeVideoColorSpace colorSpace = WeVideoColorSpace::Bt601;
    bool fullRange = false;
    qint64 presentationTimeMs = 0;
    qint64 durationMs = 40;
    quint64 generation = 0;
};
using WeVideoFramePtr = std::shared_ptr<WeVideoFrame>;
Q_DECLARE_METATYPE(WeVideoFramePtr)

struct WeAudioChunk {
    QByteArray pcm;
    qint64 presentationTimeUs = 0;
    quint64 generation = 0;
};
using WeAudioChunkPtr = std::shared_ptr<WeAudioChunk>;

struct WeMediaInfo {
    qint64 durationMs = 0;
    bool hasVideo = false;
    bool hasAudio = false;
};
Q_DECLARE_METATYPE(WeMediaInfo)

#endif
