#ifndef JCMAINWINDOW_H
#define JCMAINWINDOW_H

#include <QMainWindow>

QT_BEGIN_NAMESPACE
namespace Ui {
class JCMainWindow;
}
QT_END_NAMESPACE

class JCMainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit JCMainWindow(QWidget *parent = nullptr);
    ~JCMainWindow() override;

private:
    Ui::JCMainWindow *ui;
};
#endif // JCMAINWINDOW_H
