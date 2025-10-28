#ifndef PROGBAR_H
#define PROGBAR_H

#include <QDialog>
#include <QWidget>
#include <QProgressBar>
#include <QLabel>
#include <QVBoxLayout>

class progbar : public QDialog
{
    Q_OBJECT
public:
    progbar(QWidget *parent = nullptr);
    void setProgress(int value);
    void setFilename(const QString& name);
    void setFilesize(qint64 size);
private:
    QProgressBar *bar;
    QLabel *nameLabel;
    QLabel *sizeLabel;
};

#endif // PROGBAR_H
