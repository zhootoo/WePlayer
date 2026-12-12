#ifndef WEGLVIDEOWIDGET_H
#define WEGLVIDEOWIDGET_H

#include "wemediatypes.h"
#include <QQuickFramebufferObject>

class WeGLVideoWidget : public QQuickFramebufferObject
{
    Q_OBJECT
public:
    // 在创建 QApplication 和第一个 Quick 窗口之前调用。
    static void configureGraphics();

    explicit WeGLVideoWidget(QQuickItem *parent = nullptr);
    void setFrame(WeVideoFramePtr frame);

signals:
    void renderError(const QString &message);
    void doubleClicked();

protected:
    Renderer *createRenderer() const override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    class VideoRenderer;
    WeVideoFramePtr videoFrame_;
};

#endif
