#include "wemainwindow.h"
#include "ui_wemainwindow.h"

WeMainWindow::WeMainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::WeMainWindow)
{
    ui->setupUi(this);
}

WeMainWindow::~WeMainWindow()
{
    delete ui;
}
