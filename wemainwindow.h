#ifndef WEMAINWINDOW_H
#define WEMAINWINDOW_H

#include <QMainWindow>

QT_BEGIN_NAMESPACE
namespace Ui {
class WeMainWindow;
}
QT_END_NAMESPACE

class WeMainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit WeMainWindow(QWidget *parent = nullptr);
    ~WeMainWindow() override;

private:
    Ui::WeMainWindow *ui;
};
#endif // WEMAINWINDOW_H
