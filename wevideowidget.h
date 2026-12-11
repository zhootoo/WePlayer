#ifndef WEVIDEOWIDGET_H
#define WEVIDEOWIDGET_H

#include "wemediatypes.h"
#include <QOpenGLBuffer>
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>

// 仅在界面线程中操作 OpenGL，解码线程只负责提交独立持有的 YUV 数据。
class WeVideoWidget : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core
{
    Q_OBJECT
public:
    explicit WeVideoWidget(QWidget *parent = nullptr);
    ~WeVideoWidget() override;
    void setFrame(WeVideoFramePtr frame);

signals:
    void renderError(const QString &message);
    void doubleClicked();

protected:
    void initializeGL() override;
    void paintGL() override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    void releaseResources();
    bool createShaderProgram();
    void createVertexBuffer();
    void createTextures();
    void bindFrameTextures();
    void applyVideoViewport(int framebufferWidth, int framebufferHeight);
    void updateColorConversion();

    WeVideoFramePtr videoFrame_;
    std::unique_ptr<QOpenGLShaderProgram> program_;
    QOpenGLBuffer vertexBuffer_{QOpenGLBuffer::VertexBuffer};
    QOpenGLVertexArrayObject vertexArray_;
    GLuint textures_[3]{};
    bool functionsInitialized_ = false;
    bool ready_ = false;
    bool textureDirty_ = false;
};

#endif
