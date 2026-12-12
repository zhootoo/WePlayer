#include "wemainwindow.h"
#include "weglvideowidget.h"
#include <QAction>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenuBar>
#include <QMimeData>
#include <QPushButton>
#include <QQuickWindow>
#include <QShortcut>
#include <QSlider>
#include <QStatusBar>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

namespace
{
constexpr int ProgressSteps = 10000;
constexpr qint64 SeekStepMs = 10000;

QString droppedFilePath(const QMimeData *data)
{
    const auto urls = data->urls();
    if (urls.size() != 1 || !urls.front().isLocalFile())
        return {};
    const QString path = urls.front().toLocalFile();
    return QFileInfo(path).isFile() ? path : QString{};
}

void acceptMediaDrag(QDropEvent *event)
{
    if (event->possibleActions().testFlag(Qt::CopyAction) &&
        !droppedFilePath(event->mimeData()).isEmpty()) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    } else {
        event->ignore();
    }
}

QString formatTime(qint64 milliseconds)
{
    const qint64 seconds = std::max(qint64(0), milliseconds / 1000);
    return QStringLiteral("%1:%2:%3")
        .arg(seconds / 3600, 2, 10, QChar('0'))
        .arg(seconds / 60 % 60, 2, 10, QChar('0'))
        .arg(seconds % 60, 2, 10, QChar('0'));
}

QString playbackStateText(WePlayerController::State state)
{
    using State = WePlayerController::State;
    switch (state) {
        case State::Idle:
            return QObject::tr("打开或拖入本地媒体文件");
        case State::Loading:
            return QObject::tr("正在打开…");
        case State::Playing:
            return QObject::tr("播放中");
        case State::Paused:
            return QObject::tr("已暂停");
        case State::Seeking:
            return QObject::tr("正在跳转…");
        case State::Stopped:
            return QObject::tr("已停止");
        case State::Ended:
            return QObject::tr("播放结束");
        case State::Error:
            return QObject::tr("播放失败");
    }
    return {};
}
} // namespace

WeMainWindow::WeMainWindow(QWidget *parent)
    : QMainWindow(parent), player_(new WePlayerController(this))
{
    createInterface();
    connectControls();
    connectPlaybackSignals();
    createShortcuts();
    updateState(player_->state());
}

WeMainWindow::~WeMainWindow()
{
    // 在界面子控件销毁之前回收工作线程，避免关闭窗口时仍有播放通知。
    delete player_;
}

void WeMainWindow::createInterface()
{
    setWindowTitle(tr("WeMPlayer"));
    resize(1000, 680);
    setAcceptDrops(true);
    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    layout->setContentsMargins(8, 8, 8, 8);
    auto *videoWindow = new QQuickWindow;
    videoWindow->setFlag(Qt::WindowDoesNotAcceptFocus);
    videoWindow->setColor(Qt::black);
    auto *videoArea = QWidget::createWindowContainer(videoWindow, central);
    videoArea->setObjectName("videoWidget");
    videoArea->setMinimumSize(320, 180);
    layout->addWidget(videoArea, 1);

    auto *root = videoWindow->contentItem();
    videoWidget_ = new WeGLVideoWidget(root);
    const auto resizeVideo = [root, video = videoWidget_] { video->setSize(root->size()); };
    connect(root, &QQuickItem::widthChanged, videoWidget_, resizeVideo);
    connect(root, &QQuickItem::heightChanged, videoWidget_, resizeVideo);
    resizeVideo();
    videoWindow->installEventFilter(this);
    layout->addLayout(createTimeline(central));
    layout->addLayout(createControls(central));
    setCentralWidget(central);
    stateLabel_ = new QLabel(this);
    statusBar()->addWidget(stateLabel_, 1);

    // 防止按钮和滑块截获空格、方向键，统一由窗口播放快捷键处理。
    for (auto *widget : central->findChildren<QWidget *>())
        widget->setFocusPolicy(Qt::NoFocus);
}

QHBoxLayout *WeMainWindow::createTimeline(QWidget *parent)
{
    auto *layout = new QHBoxLayout;
    progressSlider_ = new QSlider(Qt::Horizontal, parent);
    progressSlider_->setObjectName("progressSlider");
    progressSlider_->setRange(0, ProgressSteps);
    timeLabel_ = new QLabel(parent);
    updateTimeLabel(0);
    layout->addWidget(progressSlider_, 1);
    layout->addWidget(timeLabel_);
    return layout;
}

QHBoxLayout *WeMainWindow::createControls(QWidget *parent)
{
    auto *layout = new QHBoxLayout;
    openButton_ = new QPushButton(tr("打开"), parent);
    openButton_->setObjectName("openButton");
    playButton_ = new QPushButton(tr("播放"), parent);
    playButton_->setObjectName("playButton");
    stopButton_ = new QPushButton(tr("停止"), parent);
    stopButton_->setObjectName("stopButton");
    backButton_ = new QPushButton(tr("后退 10 秒"), parent);
    forwardButton_ = new QPushButton(tr("前进 10 秒"), parent);
    muteButton_ = new QPushButton(tr("静音"), parent);
    muteButton_->setCheckable(true);
    fullscreenButton_ = new QPushButton(tr("全屏"), parent);
    volumeSlider_ = new QSlider(Qt::Horizontal, parent);
    volumeSlider_->setRange(0, 100);
    volumeSlider_->setValue(80);
    volumeSlider_->setMaximumWidth(120);
    for (auto *button : {openButton_, playButton_, stopButton_, backButton_, forwardButton_})
        layout->addWidget(button);
    layout->addStretch();
    layout->addWidget(muteButton_);
    layout->addWidget(volumeSlider_);
    layout->addWidget(fullscreenButton_);
    return layout;
}

void WeMainWindow::connectControls()
{
    auto *openAction = menuBar()->addAction(tr("打开文件"));
    openAction->setShortcut(QKeySequence::Open);
    connect(openAction, &QAction::triggered, this, &WeMainWindow::chooseFile);
    connect(openButton_, &QPushButton::clicked, this, &WeMainWindow::chooseFile);
    connect(playButton_, &QPushButton::clicked, this, &WeMainWindow::togglePlay);
    connect(stopButton_, &QPushButton::clicked, player_, &WePlayerController::stop);
    connect(backButton_, &QPushButton::clicked, this, [this] { seekRelative(-SeekStepMs); });
    connect(forwardButton_, &QPushButton::clicked, this, [this] { seekRelative(SeekStepMs); });
    connect(volumeSlider_, &QSlider::valueChanged, player_, &WePlayerController::setVolume);
    connect(muteButton_, &QPushButton::toggled, player_, &WePlayerController::setMuted);
    connect(muteButton_, &QPushButton::toggled, this,
            [this](bool muted) { muteButton_->setText(muted ? tr("取消静音") : tr("静音")); });
    connect(fullscreenButton_, &QPushButton::clicked, this, &WeMainWindow::toggleFullscreen);
    connect(videoWidget_, &WeGLVideoWidget::doubleClicked, this, &WeMainWindow::toggleFullscreen);
    connect(progressSlider_, &QSlider::sliderPressed, this, [this] { draggingProgress_ = true; });
    connect(progressSlider_, &QSlider::sliderMoved, this,
            [this](int value) { updateTimeLabel(durationMs_ * value / ProgressSteps); });
    // 拖动只更新预览时间，松开才定位，避免反复清空解码缓存。
    connect(progressSlider_, &QSlider::sliderReleased, this, [this] {
        draggingProgress_ = false;
        seekToSliderPosition();
    });
    connect(progressSlider_, &QSlider::actionTriggered, this, [this](int) {
        if (!draggingProgress_)
            seekToSliderPosition();
    });
}

void WeMainWindow::connectPlaybackSignals()
{
    connect(player_, &WePlayerController::frameReady, videoWidget_, &WeGLVideoWidget::setFrame);
    connect(player_, &WePlayerController::durationChanged, this, [this](qint64 durationMs) {
        durationMs_ = durationMs;
        updatePosition(0);
    });
    connect(player_, &WePlayerController::positionChanged, this, &WeMainWindow::updatePosition);
    connect(player_, &WePlayerController::stateChanged, this, &WeMainWindow::updateState);
    connect(player_, &WePlayerController::errorOccurred, this,
            [this](const QString &message) { stateLabel_->setText(message); });
    const auto reportRenderError = [this](const QString &message) {
        player_->stop();
        stateLabel_->setText(message);
    };
    connect(videoWidget_, &WeGLVideoWidget::renderError, this, reportRenderError);
    connect(videoWidget_->window(), &QQuickWindow::sceneGraphError, this,
            [reportRenderError](QQuickWindow::SceneGraphError, const QString &message) {
                reportRenderError(message);
            });
}

void WeMainWindow::createShortcuts()
{
    const auto addShortcut = [this](const QKeySequence &key, auto action) {
        auto *shortcut = new QShortcut(key, this);
        connect(shortcut, &QShortcut::activated, this, action);
    };
    addShortcut(QKeySequence(Qt::Key_Space), [this] { togglePlay(); });
    addShortcut(QKeySequence(Qt::Key_Left), [this] { seekRelative(-SeekStepMs); });
    addShortcut(QKeySequence(Qt::Key_Right), [this] { seekRelative(SeekStepMs); });
    addShortcut(QKeySequence(Qt::Key_Up),
                [this] { volumeSlider_->setValue(volumeSlider_->value() + 5); });
    addShortcut(QKeySequence(Qt::Key_Down),
                [this] { volumeSlider_->setValue(volumeSlider_->value() - 5); });
    addShortcut(QKeySequence(Qt::Key_M), [this] { muteButton_->toggle(); });
    addShortcut(QKeySequence(Qt::Key_F11), [this] { toggleFullscreen(); });
    addShortcut(QKeySequence(Qt::Key_Escape), [this] {
        if (isFullScreen())
            toggleFullscreen();
    });
}

void WeMainWindow::updateState(WePlayerController::State state)
{
    using State = WePlayerController::State;
    playButton_->setText(state == State::Playing ? tr("暂停") : tr("播放"));
    const bool seekEnabled = player_->canSeek();
    progressSlider_->setEnabled(seekEnabled);
    backButton_->setEnabled(seekEnabled);
    forwardButton_->setEnabled(seekEnabled);
    playButton_->setEnabled(state != State::Loading && state != State::Idle);
    stopButton_->setEnabled(state != State::Idle && state != State::Stopped);
    stateLabel_->setText(playbackStateText(state));
}

void WeMainWindow::chooseFile()
{
    const QString path =
        QFileDialog::getOpenFileName(this, tr("打开媒体文件"), {},
                                     tr("媒体文件 (*.mp4 *.mkv *.mov *.avi *.webm *.ts *.mp3 *.wav "
                                        "*.flac *.m4a *.ogg);;所有文件 (*)"));
    if (!path.isEmpty())
        openMediaWithPath(path);
}

void WeMainWindow::openMediaWithPath(const QString &path)
{
    setWindowTitle(QFileInfo(path).fileName() + " — WeMPlayer");
    player_->open(path);
}

void WeMainWindow::togglePlay()
{
    if (player_->state() == WePlayerController::State::Playing)
        player_->pause();
    else
        player_->play();
}

void WeMainWindow::toggleFullscreen()
{
    if (isFullScreen()) {
        showNormal();
        menuBar()->show();
        statusBar()->show();
    } else {
        menuBar()->hide();
        statusBar()->hide();
        showFullScreen();
    }
}

void WeMainWindow::seekRelative(qint64 offsetMs)
{
    player_->seek(player_->position() + offsetMs);
}

void WeMainWindow::seekToSliderPosition()
{
    player_->seek(durationMs_ * progressSlider_->sliderPosition() / ProgressSteps);
}

void WeMainWindow::updatePosition(qint64 positionMs)
{
    if (draggingProgress_)
        return;
    const qint64 progress = durationMs_ > 0 ? positionMs * ProgressSteps / durationMs_ : 0;
    progressSlider_->setValue(int(std::clamp(progress, qint64(0), qint64(ProgressSteps))));
    updateTimeLabel(positionMs);
}

void WeMainWindow::updateTimeLabel(qint64 positionMs)
{
    timeLabel_->setText(formatTime(positionMs) + " / " + formatTime(durationMs_));
}

bool WeMainWindow::eventFilter(QObject *watched, QEvent *event)
{
    // The native video window can receive drops directly.
    switch (event->type()) {
        case QEvent::DragEnter:
        case QEvent::DragMove:
            acceptMediaDrag(static_cast<QDropEvent *>(event));
            return true;
        case QEvent::Drop:
            dropEvent(static_cast<QDropEvent *>(event));
            return true;
        default:
            return QMainWindow::eventFilter(watched, event);
    }
}

void WeMainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    acceptMediaDrag(event);
}

void WeMainWindow::dropEvent(QDropEvent *event)
{
    const QString path = droppedFilePath(event->mimeData());
    if (path.isEmpty() || !event->possibleActions().testFlag(Qt::CopyAction)) {
        event->ignore();
        return;
    }
    // 只把文件路径交给播放器，不让拖放源执行移动或删除操作。
    event->setDropAction(Qt::CopyAction);
    event->accept();
    openMediaWithPath(path);
}
