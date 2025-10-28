#include "ftpro.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    FTPro w;
    w.show();
    return a.exec();
}
