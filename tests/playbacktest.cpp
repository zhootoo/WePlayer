#include "wemainwindow.h"
#include "weplayercontroller.h"
#include "wethreadsafequeue.h"
#include "wevideowidget.h"
#include <QAudioDevice>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QMediaDevices>
#include <QMimeData>
#include <QProcess>
#include <QPushButton>
#include <QSignalSpy>
#include <QSlider>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>
#include <atomic>
#include <chrono>
#include <future>

class PlaybackTest : public QObject
{
    Q_OBJECT
private:
    QTemporaryDir directory_;
    QString videoPath_, audioVideoPath_, audioPath_, offsetVideoPath_, oddSizeVideoPath_;
    bool generateMediaFixture(const QStringList &args, const QString &file)
    {
        QProcess process;
        process.start(QStandardPaths::findExecutable("ffmpeg"),
                      QStringList{"-hide_banner", "-loglevel", "error", "-y"} + args +
                          QStringList{file});
        if (!process.waitForFinished(20000)) {
            process.kill();
            process.waitForFinished();
            return false;
        }
        if (process.exitCode())
            qWarning().noquote() << process.readAllStandardError();
        return process.exitStatus() == QProcess::NormalExit && !process.exitCode();
    }
private slots:
    void initTestCase()
    {
        QVERIFY(directory_.isValid());
        QVERIFY2(!QStandardPaths::findExecutable("ffmpeg").isEmpty(),
                 "ffmpeg CLI is required to generate playback fixtures");
        videoPath_ = directory_.filePath("video.mp4");
        audioVideoPath_ = directory_.filePath(QString::fromUtf8("音视频.mp4"));
        audioPath_ = directory_.filePath("audio.wav");
        offsetVideoPath_ = directory_.filePath("offset.ts");
        oddSizeVideoPath_ = directory_.filePath("odd.mkv");
        QVERIFY(
            generateMediaFixture({"-f", "lavfi", "-i", "testsrc2=size=320x180:rate=25", "-t", "2.4",
                                  "-c:v", "libx264", "-bf", "3", "-g", "25", "-pix_fmt", "yuv420p"},
                                 videoPath_));
        QVERIFY(generateMediaFixture({"-i", videoPath_, "-f", "lavfi", "-i",
                                      "sine=frequency=440:sample_rate=44100", "-t", "2.4", "-c:v",
                                      "copy", "-c:a", "aac"},
                                     audioVideoPath_));
        QVERIFY(generateMediaFixture({"-f", "lavfi", "-i", "sine=frequency=440:sample_rate=32000",
                                      "-t", "1.2", "-c:a", "pcm_s16le"},
                                     audioPath_));
        QVERIFY(generateMediaFixture(
            {"-i", videoPath_, "-c", "copy", "-output_ts_offset", "5", "-f", "mpegts"},
            offsetVideoPath_));
        QVERIFY(generateMediaFixture({"-f", "lavfi", "-i", "testsrc=size=321x181:rate=15", "-t",
                                      "0.6", "-c:v", "ffv1", "-pix_fmt", "yuv444p"},
                                     oddSizeVideoPath_));
    }
    void queueCancellationAndBackpressure()
    {
        WeThreadSafeQueue<std::unique_ptr<int>> queue(1);
        QVERIFY(queue.push(std::make_unique<int>(1)));
        auto producer =
            std::async(std::launch::async, [&] { return queue.push(std::make_unique<int>(2)); });
        const bool blocked =
            producer.wait_for(std::chrono::milliseconds(30)) == std::future_status::timeout;
        std::unique_ptr<int> value;
        const bool popped = queue.waitAndPop(value);
        const bool pushed = producer.get();
        QVERIFY(blocked);
        QVERIFY(popped);
        QCOMPARE(*value, 1);
        QVERIFY(pushed);
        queue.clear();
        auto consumer = std::async(std::launch::async, [&] {
            std::unique_ptr<int> result;
            return queue.waitAndPop(result);
        });
        queue.close();
        QVERIFY(!consumer.get());
        queue.reset();
        std::atomic<bool> cancel{false};
        QVERIFY(queue.push(std::make_unique<int>(3)));
        auto cancelled = std::async(std::launch::async, [&] {
            return queue.push(std::make_unique<int>(4), [&] { return cancel.load(); });
        });
        cancel = true;
        queue.wake();
        QVERIFY(!cancelled.get());
        queue.close();
    }
    void videoControls()
    {
        WePlayerController player;
        QSignalSpy errors(&player, &WePlayerController::errorOccurred);
        QSignalSpy frames(&player, &WePlayerController::frameReady);
        player.open(videoPath_);
        QTRY_VERIFY_WITH_TIMEOUT(player.position() >= 300, 5000);
        QVERIFY(errors.isEmpty());
        QVERIFY(frames.size() > 3);
        player.pause();
        QCOMPARE(player.state(), WePlayerController::State::Paused);
        const auto paused = player.position();
        QTest::qWait(180);
        QCOMPARE(player.position(), paused);
        frames.clear();
        player.seek(1500);
        QTRY_COMPARE_WITH_TIMEOUT(player.state(), WePlayerController::State::Paused, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(!frames.isEmpty(), 3000);
        auto preview = qvariant_cast<WeVideoFramePtr>(frames.last().at(0));
        QVERIFY(preview);
        QVERIFY(preview->presentationTimeMs >= 1500 && preview->presentationTimeMs < 1600);
        QCOMPARE(player.position(), qint64(1500));
        QTest::qWait(100);
        QCOMPARE(player.position(), qint64(1500));
        player.play();
        QTRY_COMPARE_WITH_TIMEOUT(player.state(), WePlayerController::State::Ended, 4000);
        QVERIFY(errors.isEmpty());
        player.play();
        QTRY_VERIFY_WITH_TIMEOUT(player.position() >= 100, 4000);
        player.stop();
        QCOMPARE(player.position(), qint64(0));
        QCOMPARE(player.state(), WePlayerController::State::Stopped);
        player.play();
        QTRY_VERIFY_WITH_TIMEOUT(player.position() >= 100, 4000);
    }
    void audioVideoControls()
    {
        if (QMediaDevices::defaultAudioOutput().isNull())
            QSKIP("No audio output device");
        WePlayerController player;
        QSignalSpy errors(&player, &WePlayerController::errorOccurred);
        QSignalSpy finished(&player, &WePlayerController::playbackFinished);
        player.open(audioVideoPath_);
        QTRY_VERIFY_WITH_TIMEOUT(player.position() >= 300 || !errors.isEmpty(), 5000);
        QVERIFY2(errors.isEmpty(),
                 errors.isEmpty() ? "" : qPrintable(errors.first().at(0).toString()));
        player.pause();
        const auto paused = player.position();
        QTest::qWait(180);
        QCOMPARE(player.position(), paused);
        player.setVolume(25);
        player.setMuted(true);
        player.setMuted(false);
        player.seek(1700);
        QTRY_COMPARE_WITH_TIMEOUT(player.state(), WePlayerController::State::Paused, 3000);
        QCOMPARE(player.position(), qint64(1700));
        player.play();
        QTRY_VERIFY_WITH_TIMEOUT(!finished.isEmpty() || !errors.isEmpty(), 5000);
        QVERIFY2(errors.isEmpty(),
                 errors.isEmpty() ? "" : qPrintable(errors.first().at(0).toString()));
        QCOMPARE(player.state(), WePlayerController::State::Ended);
        QVERIFY(player.position() >= 2250);
        player.seek(400);
        QTRY_COMPARE_WITH_TIMEOUT(player.state(), WePlayerController::State::Playing, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(player.position() >= 500 && player.position() < 1500, 3000);
        QVERIFY(errors.isEmpty());
    }
    void audioOnly()
    {
        if (QMediaDevices::defaultAudioOutput().isNull())
            QSKIP("No audio output device");
        WePlayerController player;
        QSignalSpy errors(&player, &WePlayerController::errorOccurred);
        player.open(audioPath_);
        QTRY_COMPARE_WITH_TIMEOUT(player.state(), WePlayerController::State::Ended, 5000);
        QVERIFY(errors.isEmpty());
        QVERIFY(player.position() >= 1100);
    }
    void timestampsAndOddDimensions()
    {
        WePlayerController player;
        QSignalSpy frames(&player, &WePlayerController::frameReady);
        QSignalSpy errors(&player, &WePlayerController::errorOccurred);
        player.open(offsetVideoPath_);
        QTRY_VERIFY_WITH_TIMEOUT(player.position() >= 200, 4000);
        QVERIFY(player.position() < 1500);
        player.seek(1200);
        QTRY_VERIFY_WITH_TIMEOUT(player.state() == WePlayerController::State::Playing &&
                                     player.position() >= 1300,
                                 4000);
        QVERIFY(errors.isEmpty());
        player.open(oddSizeVideoPath_);
        QTRY_COMPARE_WITH_TIMEOUT(player.state(), WePlayerController::State::Ended, 4000);
        auto frame = qvariant_cast<WeVideoFramePtr>(frames.last().at(0));
        QVERIFY(frame);
        QCOMPARE(frame->width, 321);
        QCOMPARE(frame->height, 181);
        QCOMPARE(frame->uPlane.size(), qsizetype(161 * 91));
        QVERIFY(errors.isEmpty());
    }
    void rapidSeekSwitchClose()
    {
        WePlayerController player;
        QSignalSpy errors(&player, &WePlayerController::errorOccurred);
        for (int iteration = 0; iteration < 5; ++iteration) {
            player.open(videoPath_);
            QTRY_COMPARE_WITH_TIMEOUT(player.state(), WePlayerController::State::Playing, 3000);
            for (int i = 0; i < 30; ++i)
                player.seek((i % 2) ? 1600 : 200);
            QTRY_COMPARE_WITH_TIMEOUT(player.state(), WePlayerController::State::Playing, 3000);
            QTRY_VERIFY_WITH_TIMEOUT(player.position() >= 1650, 3000);
            player.pause();
            player.seek(300);
            player.stop();
            QCOMPARE(player.state(), WePlayerController::State::Stopped);
        }
        QVERIFY(errors.isEmpty());
        for (int i = 0; i < 10; ++i) {
            WePlayerController temporary;
            temporary.open(videoPath_);
        }
    }
    void failedOpenRecovery()
    {
        WePlayerController player;
        QSignalSpy errors(&player, &WePlayerController::errorOccurred);
        player.open(directory_.filePath("missing.mp4"));
        QTRY_COMPARE_WITH_TIMEOUT(player.state(), WePlayerController::State::Error, 3000);
        QCOMPARE(errors.size(), 1);
        QFile broken(directory_.filePath("broken.mp4"));
        QVERIFY(broken.open(QIODevice::WriteOnly));
        broken.write("not a media file");
        broken.close();
        player.open(broken.fileName());
        QTRY_COMPARE_WITH_TIMEOUT(player.state(), WePlayerController::State::Error, 3000);
        player.open(videoPath_);
        QTRY_VERIFY_WITH_TIMEOUT(player.position() >= 100, 3000);
        QCOMPARE(errors.size(), 2);
    }
    void openGLPlanes()
    {
        WeVideoWidget widget;
        QSignalSpy errors(&widget, &WeVideoWidget::renderError);
        widget.resize(400, 300);
        widget.show();
        QVERIFY(QTest::qWaitForWindowExposed(&widget));
        auto frame = std::make_shared<WeVideoFrame>();
        frame->width = 321;
        frame->height = 181;
        frame->displayAspectRatio = 321.0 / 181;
        frame->yPlane = QByteArray(321 * 181, char(81));
        frame->uPlane = QByteArray(161 * 91, char(90));
        frame->vPlane = QByteArray(161 * 91, char(240));
        widget.setFrame(frame);
        const QImage image = widget.grabFramebuffer();
        QVERIFY2(errors.isEmpty(),
                 errors.isEmpty() ? "" : qPrintable(errors.first().at(0).toString()));
        QVERIFY(!image.isNull());
        const QColor center = image.pixelColor(image.width() / 2, image.height() / 2);
        QVERIFY(center.red() > 220 && center.green() < 30 && center.blue() < 30);
        const QColor border = image.pixelColor(image.width() / 2, 2);
        QVERIFY(border.red() < 5 && border.green() < 5 && border.blue() < 5);
        widget.setFrame({});
        const QImage cleared = widget.grabFramebuffer();
        QVERIFY(cleared.pixelColor(cleared.width() / 2, cleared.height() / 2).red() < 5);
    }
    void windowControlsAndDrop()
    {
        WeMainWindow window;
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *player = window.findChild<WePlayerController *>();
        QVERIFY(player);
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(videoPath_)});
        QDragEnterEvent enter(QPoint(20, 20), Qt::CopyAction, &mime, Qt::LeftButton,
                              Qt::NoModifier);
        QApplication::sendEvent(&window, &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(QPointF(20, 20), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&window, &drop);
        QVERIFY(drop.isAccepted());
        QTRY_VERIFY_WITH_TIMEOUT(player->position() >= 150, 3000);
        QVERIFY(QFile::exists(videoPath_));
        QTest::mouseClick(window.findChild<QPushButton *>("playButton"), Qt::LeftButton);
        QCOMPARE(player->state(), WePlayerController::State::Paused);
        QTest::keyClick(&window, Qt::Key_Space);
        QTRY_COMPARE_WITH_TIMEOUT(player->state(), WePlayerController::State::Playing, 1000);
        QTest::keyClick(&window, Qt::Key_F11);
        QTRY_VERIFY(window.isFullScreen());
        QTest::keyClick(&window, Qt::Key_Escape);
        QTRY_VERIFY(!window.isFullScreen());
        QTest::mouseClick(window.findChild<QPushButton *>("stopButton"), Qt::LeftButton);
        QCOMPARE(player->state(), WePlayerController::State::Stopped);
        QCOMPARE(player->position(), qint64(0));
    }
    void existingLocalMedia()
    {
        const QString file = QStringLiteral(JCM_SOURCE_DIR "/test.mp4");
        if (!QFileInfo::exists(file))
            QSKIP("Optional local test.mp4 is absent");
        if (QMediaDevices::defaultAudioOutput().isNull())
            QSKIP("No audio output device");
        WePlayerController player;
        QSignalSpy errors(&player, &WePlayerController::errorOccurred);
        QSignalSpy frames(&player, &WePlayerController::frameReady);
        player.open(file);
        QTRY_VERIFY_WITH_TIMEOUT(player.position() >= 500, 5000);
        player.pause();
        player.seek(8000);
        QTRY_COMPARE_WITH_TIMEOUT(player.state(), WePlayerController::State::Paused, 4000);
        QTRY_VERIFY_WITH_TIMEOUT(
            !frames.isEmpty() &&
                qvariant_cast<WeVideoFramePtr>(frames.last().at(0))->presentationTimeMs >= 8000,
            4000);
        player.seek(player.duration() - 1500);
        player.play();
        QTRY_COMPARE_WITH_TIMEOUT(player.state(), WePlayerController::State::Ended, 6000);
        QVERIFY2(errors.isEmpty(),
                 errors.isEmpty() ? "" : qPrintable(errors.first().at(0).toString()));
    }
};
QTEST_MAIN(PlaybackTest)
#include "playbacktest.moc"
