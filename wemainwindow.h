#ifndef WEMAINWINDOW_H
#define WEMAINWINDOW_H

#include "weplayercontroller.h"
#include <QMainWindow>

class QDragEnterEvent;
class QDropEvent;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QSlider;
class WeGLVideoWidget;

class WeMainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit WeMainWindow(QWidget *parent = nullptr);
    ~WeMainWindow() override;
    void openMediaWithPath(const QString &path);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void createInterface();
    QHBoxLayout *createTimeline(QWidget *parent);
    QHBoxLayout *createControls(QWidget *parent);
    void connectControls();
    void connectPlaybackSignals();
    void createShortcuts();
    void chooseFile();
    void togglePlay();
    void toggleFullscreen();
    void seekRelative(qint64 offsetMs);
    void seekToSliderPosition();
    void updateState(WePlayerController::State state);
    void updatePosition(qint64 positionMs);
    void updateTimeLabel(qint64 positionMs);

    WePlayerController *player_;
    WeGLVideoWidget *videoWidget_ = nullptr;
    QPushButton *openButton_ = nullptr;
    QPushButton *playButton_ = nullptr;
    QPushButton *stopButton_ = nullptr;
    QPushButton *backButton_ = nullptr;
    QPushButton *forwardButton_ = nullptr;
    QPushButton *muteButton_ = nullptr;
    QPushButton *fullscreenButton_ = nullptr;
    QSlider *progressSlider_ = nullptr;
    QSlider *volumeSlider_ = nullptr;
    QLabel *timeLabel_ = nullptr;
    QLabel *stateLabel_ = nullptr;
    qint64 durationMs_ = 0;
    bool draggingProgress_ = false;
};

#endif
