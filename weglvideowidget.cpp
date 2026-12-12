#include "weglvideowidget.h"

#include <QMatrix3x3>
#include <QMouseEvent>
#include <QOpenGLBuffer>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QPointer>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QVector3D>

class WeGLVideoWidget::VideoRenderer : public QQuickFramebufferObject::Renderer,
                                       protected QOpenGLFunctions_3_3_Core
{
public:
    ~VideoRenderer() override;

protected:
    void synchronize(QQuickFramebufferObject *item) override;
    void render() override;

private:
    void initialize();
    void reportError(const QString &message);
    bool createShaderProgram();
    bool createVertexBuffer();
    void createTextures();
    void bindFrameTextures();
    void applyVideoViewport(int framebufferWidth, int framebufferHeight);
    void updateColorConversion();

    QQuickWindow *window_ = nullptr;
    QPointer<WeGLVideoWidget> item_;
    WeVideoFramePtr videoFrame_;
    std::unique_ptr<QOpenGLShaderProgram> program_;
    QOpenGLBuffer vertexBuffer_{QOpenGLBuffer::VertexBuffer};
    QOpenGLVertexArrayObject vertexArray_;
    GLuint textures_[3]{};
    QSize textureSize_;
    bool initializationAttempted_ = false;
    bool ready_ = false;
    bool textureDirty_ = false;
};

void WeGLVideoWidget::configureGraphics()
{
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
#ifndef Q_OS_MACOS
    if (qEnvironmentVariableIsEmpty("QSG_RENDER_LOOP"))
        qputenv("QSG_RENDER_LOOP", "threaded");
#endif

    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setSwapInterval(1);
    QSurfaceFormat::setDefaultFormat(format);
}

WeGLVideoWidget::WeGLVideoWidget(QQuickItem *parent) : QQuickFramebufferObject(parent)
{
    setAcceptedMouseButtons(Qt::LeftButton);
    setMirrorVertically(true);
}

void WeGLVideoWidget::setFrame(WeVideoFramePtr frame)
{
    videoFrame_ = std::move(frame);
    update();
}

QQuickFramebufferObject::Renderer *WeGLVideoWidget::createRenderer() const
{
    return new VideoRenderer;
}

void WeGLVideoWidget::mousePressEvent(QMouseEvent *event)
{
    event->accept();
}

void WeGLVideoWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        emit doubleClicked();
        event->accept();
    } else {
        QQuickFramebufferObject::mouseDoubleClickEvent(event);
    }
}

WeGLVideoWidget::VideoRenderer::~VideoRenderer()
{
    if (ready_ && QOpenGLContext::currentContext())
        glDeleteTextures(3, textures_);
}

void WeGLVideoWidget::VideoRenderer::synchronize(QQuickFramebufferObject *item)
{
    auto *videoItem = static_cast<WeGLVideoWidget *>(item);
    item_ = videoItem;
    window_ = videoItem->window();
    // 此时 GUI 线程被阻塞，只交接共享帧引用。
    if (videoFrame_ != videoItem->videoFrame_) {
        videoFrame_ = videoItem->videoFrame_;
        textureDirty_ = true;
    }
}

void WeGLVideoWidget::VideoRenderer::reportError(const QString &message)
{
    // 在 GUI 线程检查 item 是否仍然存在，并通知播放器。
    QMetaObject::invokeMethod(
        window_,
        [item = item_, message] {
            if (item)
                emit item->renderError(message);
        },
        Qt::QueuedConnection);
}

void WeGLVideoWidget::VideoRenderer::initialize()
{
    initializationAttempted_ = true;
    if (!initializeOpenGLFunctions()) {
        reportError(tr("OpenGL 3.3 is unavailable"));
        return;
    }
    if (!createShaderProgram())
        return;
    if (!createVertexBuffer()) {
        reportError(tr("OpenGL vertex buffer initialization failed"));
        return;
    }
    createTextures();
    ready_ = true;
}

bool WeGLVideoWidget::VideoRenderer::createShaderProgram()
{
    program_ = std::make_unique<QOpenGLShaderProgram>();
    const char *vertex = R"GLSL(#version 330 core
layout(location=0) in vec2 position;
layout(location=1) in vec2 texcoord;
out vec2 uv;
void main() { uv = texcoord; gl_Position = vec4(position,0.0,1.0); }
)GLSL";
    const char *fragment = R"GLSL(#version 330 core
in vec2 uv;
out vec4 color;
uniform sampler2D planeY;
uniform sampler2D planeU;
uniform sampler2D planeV;
uniform mat3 conversion;
uniform vec3 offset;
void main() {
    vec3 yuv = vec3(texture(planeY,uv).r,texture(planeU,uv).r,texture(planeV,uv).r);
    color = vec4(conversion * (yuv + offset),1.0);
}
)GLSL";
    if (!program_->addShaderFromSourceCode(QOpenGLShader::Vertex, vertex) ||
        !program_->addShaderFromSourceCode(QOpenGLShader::Fragment, fragment) ||
        !program_->link()) {
        reportError(tr("OpenGL shader failed: %1").arg(program_->log()));
        return false;
    }
    return true;
}

bool WeGLVideoWidget::VideoRenderer::createVertexBuffer()
{
    if (!vertexArray_.create() || !vertexBuffer_.create())
        return false;
    vertexArray_.bind();
    // 图像首行位于顶部，纹理坐标需与 OpenGL 的纵轴方向相反。
    const GLfloat vertices[] = {-1, -1, 0, 1, 1, -1, 1, 1, -1, 1, 0, 0, 1, 1, 1, 0};
    vertexBuffer_.bind();
    vertexBuffer_.allocate(vertices, sizeof(vertices));
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat),
                          reinterpret_cast<void *>(2 * sizeof(GLfloat)));
    vertexArray_.release();
    vertexBuffer_.release();
    return true;
}

void WeGLVideoWidget::VideoRenderer::createTextures()
{
    glGenTextures(3, textures_);
    for (GLuint texture : textures_) {
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
}

void WeGLVideoWidget::VideoRenderer::applyVideoViewport(int framebufferWidth, int framebufferHeight)
{
    int videoWidth = framebufferWidth;
    int videoHeight = qRound(framebufferWidth / videoFrame_->displayAspectRatio);
    if (videoHeight > framebufferHeight) {
        videoHeight = framebufferHeight;
        videoWidth = qRound(framebufferHeight * videoFrame_->displayAspectRatio);
    }
    glViewport((framebufferWidth - videoWidth) / 2, (framebufferHeight - videoHeight) / 2,
               videoWidth, videoHeight);
}

void WeGLVideoWidget::VideoRenderer::bindFrameTextures()
{
    const QSize frameSize(videoFrame_->width, videoFrame_->height);
    const bool resizeTextures = textureSize_ != frameSize;
    const QByteArray *planes[] = {&videoFrame_->yPlane, &videoFrame_->uPlane, &videoFrame_->vPlane};
    // YUV 每行不一定按四字节对齐，显式指定以支持奇数宽度。
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (int plane = 0; plane < 3; ++plane) {
        glActiveTexture(GL_TEXTURE0 + plane);
        glBindTexture(GL_TEXTURE_2D, textures_[plane]);
        if (textureDirty_) {
            const int width = plane ? (frameSize.width() + 1) / 2 : frameSize.width();
            const int height = plane ? (frameSize.height() + 1) / 2 : frameSize.height();
            if (resizeTextures) {
                glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE,
                             planes[plane]->constData());
            } else {
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RED, GL_UNSIGNED_BYTE,
                                planes[plane]->constData());
            }
        }
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    textureSize_ = frameSize;
    textureDirty_ = false;
}

void WeGLVideoWidget::VideoRenderer::updateColorConversion()
{
    // BT.601/BT.709 以及全/限幅范围使用不同矩阵，避免亮度和颜色失真。
    const bool bt709 = videoFrame_->colorSpace == WeVideoColorSpace::Bt709;
    const float lumaScale = videoFrame_->fullRange ? 1.f : 255.f / 219.f;
    const float chromaScale = videoFrame_->fullRange ? 1.f : 255.f / 224.f;
    QMatrix3x3 matrix;
    matrix(0, 0) = lumaScale;
    matrix(0, 1) = 0;
    matrix(0, 2) = (bt709 ? 1.5748f : 1.402f) * chromaScale;
    matrix(1, 0) = lumaScale;
    matrix(1, 1) = (bt709 ? -.187324f : -.344136f) * chromaScale;
    matrix(1, 2) = (bt709 ? -.468124f : -.714136f) * chromaScale;
    matrix(2, 0) = lumaScale;
    matrix(2, 1) = (bt709 ? 1.8556f : 1.772f) * chromaScale;
    matrix(2, 2) = 0;
    program_->setUniformValue("conversion", matrix);
    program_->setUniformValue("offset", QVector3D(videoFrame_->fullRange ? 0.f : -16.f / 255.f,
                                                  -128.f / 255.f, -128.f / 255.f));
}

void WeGLVideoWidget::VideoRenderer::render()
{
    if (!initializationAttempted_)
        initialize();

    if (ready_) {
        const QSize size = framebufferObject()->size();
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_BLEND);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_STENCIL_TEST);
        glDisable(GL_CULL_FACE);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);

        if (videoFrame_) {
            applyVideoViewport(size.width(), size.height());
            bindFrameTextures();
            program_->bind();
            program_->setUniformValue("planeY", 0);
            program_->setUniformValue("planeU", 1);
            program_->setUniformValue("planeV", 2);
            updateColorConversion();
            vertexArray_.bind();
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            vertexArray_.release();
            program_->release();
        }
    }
    QQuickOpenGLUtils::resetOpenGLState();
}
