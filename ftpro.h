#ifndef FTPRO_H
#define FTPRO_H

#include <QWidget>
#include <QTcpSocket>
#include <QTcpServer>
#include <QCloseEvent>
#include <QHostAddress>
#include <QHostInfo>
#include <QFileDialog>
#include <QCoreApplication>
#include <QDir>
#include <QTimer>
#include <progbar.h>

#define PAYLOAD_SIZE 64*1024
#define MAGIC_HEAD 0xFEFFAABB

enum PacketType{
    TYPE_INFO = 1,
    TYPE_DATA = 2,
    TYPE_END = 3
};

enum Phase{
    PHASE_IDLE,
    PHASE_SEND,
    PHASE_RECV
};

#pragma pack(push,1)
struct PACKETHEADER{
    quint32 magic;
    quint8 type;
    quint32 packSize;
};
#pragma pack(pop)

#pragma pack(push,1)
struct FILEINFO {
    quint64 fileSize;
    quint32 nameSize;
    char name[256];
};
#pragma pack(pop)

QT_BEGIN_NAMESPACE
namespace Ui {
class FTPro;
}
QT_END_NAMESPACE

class FTPro : public QWidget
{
    Q_OBJECT

public:
    FTPro(QWidget *parent = nullptr);
    ~FTPro();

protected:
    void closeEvent(QCloseEvent *event);

private slots:
    void on_Btn_Conn_clicked();
    void NewConnection_slot();
    void Cls_slot();
    void editingFinished_slot();
    void Connected_slot();
    void Disconnected_slot();
    void Readyread_slot();
    void Byteswritten_slot(qint64 bytes);

    void on_Btn_Select_clicked();

    void on_Btn_Send_clicked();

    void on_Btn_Delete_clicked();

    void on_Btn_ChangePath_clicked();

private:
    Ui::FTPro *ui;
    QTcpSocket *srvSk;
    QTcpServer *tSrv;
    QTcpSocket *clientSk;
    static quint16 srvPort;
    QString targetIP;

    void srvStart(QHostAddress srvIP = QHostAddress::Any, quint16& port = srvPort);
    void updateStatus(bool sta);
    void updateStatus(QHostAddress peerAdd);
    QString getLocalIP();

    //send files
    Phase currentPhase;
    QList<QString> fileList;
    int currentFileIndex;
    QFile* currentSendFile;
    qint64 toWrite;
    qint64 bytesWritten;
    qint64 payloadSize;
    void startTrans();
    void sendFile(QString& fileName);
    QByteArray createPacket(quint8 type, const QByteArray& payload);
    void sendFileContent();
    progbar *progDiag;
    void updateSendProgress();

    //recv files
    QString savePath;
    qint64 bytesReceived;
    qint64 fileSize;
    QString fileName;
    QFile* currentRecvFile;
    QByteArray recvBuffer;
    void processPackets();
    bool processOnePacket();
    bool handleInfo(const QByteArray& payload);
    bool handleData(const QByteArray& payload);
    bool handleEnd();

signals:
    void dlgCls();
};
#endif // FTPRO_H
