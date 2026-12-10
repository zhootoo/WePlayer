#include "jcmainwindow.h"
#include "ui_jcmainwindow.h"

JCMainWindow::JCMainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::JCMainWindow)
{
    ui->setupUi(this);
}

JCMainWindow::~JCMainWindow()
{
    delete ui;
}
