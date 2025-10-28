#include "progbar.h"

progbar::progbar(QWidget *parent)
    :QDialog(parent)
{
    setWindowTitle("传输进度");
    setMinimumWidth(400);
    setMinimumHeight(150);
    setWindowFlags(Qt::Dialog | Qt::WindowTitleHint | Qt::CustomizeWindowHint);
    QVBoxLayout *layout = new QVBoxLayout(this);

    nameLabel = new QLabel("准备传输", this);
    nameLabel->setWordWrap(true);
    layout->addWidget(nameLabel);

    sizeLabel = new QLabel("文件大小: 0 KB", this);
    layout->addWidget(sizeLabel);

    bar = new QProgressBar(this);
    bar->setRange(0, 100);
    bar->setValue(0);
    bar->setTextVisible(true);
    bar->setFormat("%p%");
    layout->addWidget(bar);

    setLayout(layout);
}

void progbar::setProgress(int value){
    bar->setValue(value);
}

void progbar::setFilename(const QString &name)
{
    nameLabel->setText("正在传输: " + name);
}

void progbar::setFilesize(qint64 size){
    QString sizeStr;
    if (size < 1024) {
        sizeStr = QString::number(size) + " B";
    } else if (size < 1024 * 1024) {
        sizeStr = QString::number(size / 1024.0, 'f', 2) + " KB";
    } else if (size < 1024 * 1024 * 1024) {
        sizeStr = QString::number(size / (1024.0 * 1024.0), 'f', 2) + " MB";
    } else {
        sizeStr = QString::number(size / (1024.0 * 1024.0 * 1024.0), 'f', 2) + " GB";
    }
    sizeLabel->setText("文件大小: " + sizeStr);
}

