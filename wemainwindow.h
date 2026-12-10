#ifndef WEMAINWINDOW_H
#define WEMAINWINDOW_H

#include <QMainWindow>
#include <memory>

class QDragEnterEvent;
class QDropEvent;

QT_BEGIN_NAMESPACE
namespace Ui {
class WeMainWindow;
}
QT_END_NAMESPACE
class WeAVCodecHandler;
class WeMainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit WeMainWindow(QWidget *parent = nullptr);
    ~WeMainWindow() override;

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private slots:
    void openMediaWithPath(const QString& path);

private:
    Ui::WeMainWindow *ui;
    std::shared_ptr<WeAVCodecHandler> mediaHandler;
};
#endif // WEMAINWINDOW_H
