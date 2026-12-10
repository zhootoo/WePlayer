#include "wemainwindow.h"
#include "ui_wemainwindow.h"
#include "weavcodechandler.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QMimeData>
#include <QStatusBar>
#include <QUrl>

namespace {
QString droppedFilePath(const QMimeData *mimeData)
{
    const auto urls = mimeData->urls();
    if (urls.size() != 1 || !urls.front().isLocalFile()) {
        return {};
    }

    const QString path = urls.front().toLocalFile();
    return QFileInfo(path).isFile() ? path : QString{};
}
}

WeMainWindow::WeMainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::WeMainWindow)
    , mediaHandler(std::make_shared<WeAVCodecHandler>())
{
    ui->setupUi(this);
    setAcceptDrops(true);
}

WeMainWindow::~WeMainWindow()
{
    delete ui;
}

void WeMainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->possibleActions().testFlag(Qt::CopyAction)
        && !droppedFilePath(event->mimeData()).isEmpty()) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    } else {
        event->ignore();
    }
}

void WeMainWindow::dropEvent(QDropEvent *event)
{
    const QString path = droppedFilePath(event->mimeData());
    if (path.isEmpty() || !event->possibleActions().testFlag(Qt::CopyAction)) {
        event->ignore();
        return;
    }

    // Opening a file must leave the drag source in place.
    event->setDropAction(Qt::CopyAction);
    event->accept();
    openMediaWithPath(path);
}

void WeMainWindow::openMediaWithPath(const QString &path)
{
    const QString fileName = QFileInfo(path).fileName();
    mediaHandler->setVideoFilePath(path);
    const int result = mediaHandler->initVideoCodec();
    if (result < 0) {
        statusBar()->showMessage(tr("Could not open video: %1 (error %2)").arg(fileName).arg(result));
        return;
    }

    const QSize size = mediaHandler->getMediaWidthHeight();
    statusBar()->showMessage(tr("Opened %1 (%2 × %3)").arg(fileName).arg(size.width()).arg(size.height()));
}
