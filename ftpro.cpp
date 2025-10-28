#include "ftpro.h"
#include "ui_ftpro.h"

#include <QDebug>

quint16 FTPro::srvPort = 54321;
FTPro::FTPro(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::FTPro)
{
    ui->setupUi(this);

    ui->Ed_Port->setText(QString::number(srvPort));
    ui->Lb_Status->setVisible(false);

    srvSk = new QTcpSocket(this);
    tSrv = new QTcpServer(this);
    clientSk = new QTcpSocket(this);

    currentPhase = Phase::PHASE_IDLE;
    currentSendFile = nullptr;
    payloadSize = PAYLOAD_SIZE;

    savePath = QCoreApplication::applicationDirPath() + "/received_files/";
    QDir().mkpath(savePath);
    bytesReceived = 0;
    toWrite = 0;
    currentFileIndex = 0;
    currentRecvFile = nullptr;
    progDiag = nullptr;

    connect(tSrv,&QTcpServer::newConnection,this,&FTPro::NewConnection_slot);
    connect(this,&FTPro::dlgCls,this,&FTPro::Cls_slot);
    connect(ui->Ed_Port,&QLineEdit::editingFinished,this,&FTPro::editingFinished_slot);
    connect(tSrv,&QTcpServer::acceptError,[=](QAbstractSocket::SocketError error){
        qDebug()<<"server err: "<<error<<tSrv->errorString();
    });
    connect(srvSk,&QTcpSocket::disconnected,this,&FTPro::Disconnected_slot);
    connect(srvSk,&QTcpSocket::readyRead,this,&FTPro::Readyread_slot);
    connect(clientSk,&QTcpSocket::bytesWritten,this,&FTPro::Byteswritten_slot);
    connect(clientSk,&QTcpSocket::connected,this,&FTPro::Connected_slot);
    connect(clientSk,&QTcpSocket::errorOccurred,[=](QAbstractSocket::SocketError error){
        qDebug()<<"clientSk err: "<<error<<tSrv->errorString();
    });

    connect(ui->list_Sel,&QListWidget::itemClicked,this,[=](){
        ui->Btn_Delete->setEnabled(true);
    });

    this->setWindowTitle("文件传输工具v1.0 by 乔 | 本机: " + getLocalIP());

    srvStart();
}

FTPro::~FTPro()
{
    delete ui;
    if(currentSendFile){
        currentSendFile->close();
        delete currentSendFile;
    }
    if(currentRecvFile){
        currentRecvFile->close();
        delete currentRecvFile;
    }
    if(progDiag){
        progDiag->deleteLater();
        progDiag = nullptr;
    }
}

void FTPro::srvStart(QHostAddress srvIP, quint16& port){
    if(tSrv->listen(srvIP, port)){
        qDebug()<<"now server listening";
    }
}

void FTPro::editingFinished_slot(){
    srvPort = ui->Ed_Port->text().toUInt();
    tSrv->close();
    srvStart();
}

void FTPro::on_Btn_Conn_clicked()
{
    if(clientSk->state() == QAbstractSocket::ConnectedState){
        clientSk->abort();
    }
    targetIP = ui->Ed_IP->text();
    clientSk->connectToHost(targetIP, srvPort);
    if(!clientSk->waitForConnected(4000)){
        updateStatus(false);
    }
}

void FTPro::Connected_slot(){
    updateStatus(true);
}

void FTPro::Disconnected_slot(){
    ui->Lb_Status->setText("连接已断开");
    ui->Lb_Status->setStyleSheet("color: red");
}

void FTPro::Readyread_slot(){
    if (!srvSk || srvSk->state() != QAbstractSocket::ConnectedState) {
        qDebug() << "Warning: Readyread_slot called but socket is not connected";
        return;
    }

    qint64 available = srvSk->bytesAvailable();
    qDebug() << "Readyread_slot triggered, bytesAvailable: " << available;

    if (available <= 0) {
        qDebug() << "Warning: No data available to read";
        return;
    }

    QByteArray newData = srvSk->readAll();
    if (newData.isEmpty()) {
        qDebug() << "Warning: readAll() returned empty data";
        return;
    }

    qDebug() << "Read " << newData.size() << " bytes from socket";
    recvBuffer.append(newData);
    processPackets();
}

void FTPro::processPackets(){
    bool processed;
    do{
        processed = processOnePacket();
    }while(processed);
}

bool FTPro::processOnePacket(){
    try {
        qDebug() << "start process one pack, recvBuffer size: " << recvBuffer.size();
        if(recvBuffer.size() < sizeof(PACKETHEADER)){
            qDebug() << "recv pack too small for header: " << recvBuffer.size() << " bytes";
            return false;
        }
        const PACKETHEADER* pHeader = reinterpret_cast<const PACKETHEADER*>(recvBuffer.constData());
        if(pHeader->magic != MAGIC_HEAD){
            int pos = -1;
            for(int i=1;i<recvBuffer.size() - sizeof(quint32);i++){
                if(*reinterpret_cast<const quint32*>(recvBuffer.constData()+i) == MAGIC_HEAD){
                    pos = i;
                    qDebug() << "Found magic number at offset " << pos;
                    break;
                }
            }
            if(pos != -1){
                recvBuffer.remove(0, pos);
                if(recvBuffer.size() < sizeof(PACKETHEADER)){
                    qDebug()<<"recv pack too small";
                    return false;
                }
                pHeader = reinterpret_cast<const PACKETHEADER*>(recvBuffer.constData());
            }
            else{
                recvBuffer.clear();
                qDebug()<<"invalid header";
                return false;
            }
        }

        if (pHeader->type != TYPE_INFO && pHeader->type != TYPE_DATA && pHeader->type != TYPE_END) {
            qDebug() << "Invalid packet type: " << pHeader->type;
            recvBuffer.remove(0, 1); // 移除一个字节并继续尝试
            return true;
        }

        quint32 processSize = sizeof(PACKETHEADER)+pHeader->packSize;
        if(recvBuffer.size() < processSize){
            qDebug() << "Incomplete packet: have " << recvBuffer.size()
            << " bytes, need " << processSize << " bytes";
            return false;
        }

        bool result = false;
        QByteArray payload = recvBuffer.mid(sizeof(PACKETHEADER), pHeader->packSize);
        switch (pHeader->type) {
        case TYPE_INFO:
            result = handleInfo(payload);
            if (!result) {
                qDebug() << "Failed to handle info packet";
            }
            break;
        case TYPE_DATA:
            result = handleData(payload);
            if (!result) {
                qDebug() << "Failed to handle data packet";
            }
            break; // fall
        case TYPE_END:
            result = handleEnd();
            if (!result) {
                qDebug() << "Failed to handle end packet";
            }
            break;
        }

        recvBuffer.remove(0, processSize);
        qDebug() << "Removed " << processSize << " bytes, buffer now has "
                 << recvBuffer.size() << " bytes";
        return true;
    } catch (const std::exception& e) {
        qDebug() << "Exception while processing packet: " << e.what();
        if (!recvBuffer.isEmpty()) {
            recvBuffer.remove(0, 1);
        }
        return !recvBuffer.isEmpty();
    } catch (...){
        qDebug() << "Unknown exception while processing packet";
        if (!recvBuffer.isEmpty()) {
            recvBuffer.remove(0, 1);
        }
        return !recvBuffer.isEmpty();
    }
}

bool FTPro::handleInfo(const QByteArray& payload){
    qDebug() << "Handling info packet, size: " << payload.size();
    if(payload.size() < sizeof(FILEINFO)){
        qDebug()<<"invalid info pack";
        return false;
    }
    try {
        if (currentRecvFile) {
            currentRecvFile->close();
            delete currentRecvFile;
            currentRecvFile = nullptr;
        }
        const FILEINFO* pInfo = reinterpret_cast<const FILEINFO*>(payload.constData());
        fileSize = pInfo->fileSize;
        fileName = QString::fromUtf8(pInfo->name, pInfo->nameSize);
        bytesReceived = 0;
        qDebug() << "File info: size=" << fileSize << ", name=" << fileName;
        if(!savePath.endsWith("/")&&!savePath.endsWith("\\")){
            savePath += "/";
        }
        QString fullPath = savePath + fileName;
        currentRecvFile = new QFile(fullPath);
        if (!currentRecvFile->open(QIODevice::WriteOnly)) {
            qDebug() << "Failed to open file for writing: " << currentRecvFile->errorString();
            delete currentRecvFile;
            currentRecvFile = nullptr;
            return false;
        }
        currentPhase = PHASE_RECV;
        ui->Lb_Status->setText("开始接收文件: " + fileName);
        ui->Lb_Status->setStyleSheet("color: blue");
        ui->Lb_Status->setVisible(true);

        qDebug() << "INFO packet processed successfully, ready to receive file data";
        return true;

    } catch (const std::exception& e) {
        qDebug() << "Exception in handleInfoPacket: " << e.what();
        return false;
    }
}

bool FTPro::handleData(const QByteArray& payload){
    qDebug() << "Handling data packet, size: " << payload.size();
    if (!currentRecvFile) {
        qDebug() << "Error: No file open for writing";
        return false;
    }
    if (!currentRecvFile->isOpen()) {
        qDebug() << "Error: File not open";
        return false;
    }
    if (currentPhase != PHASE_RECV) {
        qDebug() << "Error: Not in receiving phase";
        return false;
    }
    if (payload.isEmpty()) {
        qDebug() << "Warning: Empty data payload";
        return true; // 空包是合法的，不做处理
    }
    qint64 ret = currentRecvFile->write(payload);
    if(ret != payload.size()){
        qDebug() << "Failed to write all data: wrote " << ret
                 << " of " << payload.size() << " bytes: " << currentRecvFile->errorString();
        return false;
    }
    bytesReceived += ret;
    qDebug() << "File progress: " << bytesReceived << "/" << fileSize
             << " (" << (bytesReceived * 100 / fileSize) << "%)";
    if (bytesReceived >= fileSize) {
        qDebug() << "File received completely";
        ui->Lb_Status->setText("文件数据接收完成：" + fileName + "，等待结束标记");
        ui->Lb_Status->setStyleSheet("color: green");
        ui->Lb_Status->setVisible(true);
    }

    return true;
}

bool FTPro::handleEnd(){
    qDebug() << "Handling end packet";
    if (currentRecvFile) {
        qDebug() << "File received: " << bytesReceived << "/" << fileSize << " bytes";
        if (bytesReceived < fileSize) {
            qDebug() << "Warning: Incomplete file transfer, received only "
                     << bytesReceived << " of " << fileSize << " bytes";
        }
        currentRecvFile->close();
        delete currentRecvFile;
        currentRecvFile = nullptr;
    }
    bytesReceived = 0;
    fileSize = 0;
    fileName.clear();
    currentPhase = PHASE_IDLE;
    qDebug() << "Transfer completed";
    ui->Lb_Status->setText("传输完成");
    ui->Lb_Status->setStyleSheet("color: green");
    ui->Lb_Status->setVisible(true);
    return true;
}

void FTPro::Byteswritten_slot(qint64 bytes){
    bytesWritten += bytes;
    toWrite -= bytes;
    qDebug()<<"bytesWritten "<<bytesWritten<<" toWrite "<<toWrite<<" state "<<clientSk->state();

    if(toWrite <= 0){  //当前包发送完成
        //qDebug()<<"currentPhase "<<currentPhase<<" currentSendFile "<<currentSendFile->isOpen(); 空指针
        toWrite = 0;
        if(currentPhase == PHASE_SEND && currentSendFile && currentSendFile->isOpen()){
            qDebug()<<"start send next content block from signal";
            sendFileContent();
        }
        else if(currentPhase == PHASE_SEND && !currentSendFile){
            qDebug()<<"end pack sent, start next file";
            startTrans();
        }
    }
}

void FTPro::startTrans(){
    if(currentFileIndex >= fileList.size()){
        qDebug()<<"files all done";
        currentPhase = PHASE_IDLE;
        if(progDiag){
            progDiag->deleteLater();
            progDiag = nullptr;
        }
        ui->Lb_Status->setText("传输完成");
        ui->Lb_Status->setStyleSheet("color: green");
        ui->Lb_Status->setVisible(true);
        return;
    }
    if(clientSk->state() != QAbstractSocket::ConnectedState) {
        qDebug()<<"Client socket not connected, aborting transfer";
        currentPhase = PHASE_IDLE;
        return;
    }
    qDebug() << "Starting to send file: " << fileList[currentFileIndex];
    sendFile(fileList[currentFileIndex]);
}

void FTPro::sendFile(QString& fileName){
    if(currentSendFile){
        currentSendFile->close();
        delete currentSendFile;
        currentSendFile = nullptr;
    }
    currentSendFile = new QFile(fileName);
    if(!currentSendFile->open(QIODevice::ReadOnly)){
        delete currentSendFile;
        currentSendFile = nullptr;
        return;
    }

    QFileInfo qFInfo(fileName);
    QByteArray nameData = qFInfo.fileName().toUtf8();
    FILEINFO myInfo;
    myInfo.fileSize = qFInfo.size();
    myInfo.nameSize = nameData.size();
    memset(myInfo.name,0,sizeof(myInfo.name));
    memcpy(myInfo.name, nameData.constData(), qMin(static_cast<qint32>(sizeof(myInfo.name) - 1), nameData.size()));

    if (progDiag) {
        progDiag->deleteLater();
    }
    progDiag = new progbar(this);
    progDiag->setFilename(qFInfo.fileName());
    progDiag->setFilesize(qFInfo.size());
    progDiag->setProgress(0);
    progDiag->show();

    QByteArray payload(reinterpret_cast<const char*>(&myInfo), sizeof(myInfo));
    QByteArray packet = createPacket(TYPE_INFO, payload);
    toWrite = packet.size();
    bytesWritten = 0;

    currentPhase = PHASE_SEND;

    qint64 ret = clientSk->write(packet);
    qDebug()<<"write ret "<<ret;
    if(ret != packet.size()){
        qDebug()<<"send info error";
        currentSendFile->close();
        delete currentSendFile;
        currentSendFile = nullptr;
        currentPhase = Phase::PHASE_IDLE;
        return;
    }
}

QByteArray FTPro::createPacket(quint8 type, const QByteArray& payload){
    QByteArray packet;

    PACKETHEADER header;
    header.magic = MAGIC_HEAD;
    header.type = type;
    header.packSize = payload.size();

    packet.append(reinterpret_cast<const char*>(&header), sizeof(PACKETHEADER));
    packet.append(payload);
    return packet;
}

void FTPro::sendFileContent(){
    if (!currentSendFile) {
        qDebug() << "No file avaliable for reading";
        return;
    }
    if (!currentSendFile->isOpen()) {
        qDebug() << "File is not open";
        return;
    }
    if (currentSendFile->atEnd()) {
        qDebug() << "End of file reached";
        currentSendFile->close();
        delete currentSendFile;
        currentSendFile = nullptr;
        QByteArray endPack = createPacket(TYPE_END, QByteArray());
        qint64 ret = clientSk->write(endPack);
        qDebug() << "End packet sent, bytes: " << ret;
        clientSk->flush();
        currentFileIndex++;
        toWrite = endPack.size();
        bytesWritten = 0;
        QTimer::singleShot(100, this, &FTPro::startTrans);
        return;
    }

    qint64 toRead = qMin(payloadSize, currentSendFile->size()-currentSendFile->pos());
    qDebug()<<"toRead: "<<toRead;
    QByteArray content = currentSendFile->read(toRead);
    if(content.isEmpty()){
        qDebug()<<"read file empty: "<<currentSendFile->errorString();
        if(currentSendFile->atEnd()){
            qDebug() << "Reached end of file";
            currentSendFile->close();
            delete currentSendFile;
            currentSendFile = nullptr;
            QByteArray endPack = createPacket(TYPE_END, QByteArray());
            clientSk->write(endPack);
            clientSk->flush();
            currentFileIndex++;
            toWrite = endPack.size();
            bytesWritten = 0;
            QTimer::singleShot(100, this, &FTPro::startTrans);
        }
        return;
    }
    QByteArray pack = createPacket(TYPE_DATA, content);
    toWrite = pack.size();
    bytesWritten = 0;
    updateSendProgress();

    qint64 ret = clientSk->write(pack);
    qDebug() << "Content packet sent, bytes: " << ret << "/" << pack.size();
    if(ret != pack.size()){
        qDebug()<<"content send error";
    }
    clientSk->flush();
    QTimer::singleShot(50, this, &FTPro::sendFileContent);
}

void FTPro::updateSendProgress(){
    if(!currentSendFile || !progDiag){
        return;
    }
    qint64 fileSize = currentSendFile->size();
    qint64 bytesSent = currentSendFile->pos();
    if (fileSize <= 0) {
        return;
    }
    int progress = static_cast<int>((bytesSent * 100) / fileSize);
    progDiag->setProgress(progress);
}

void FTPro::NewConnection_slot(){
    if(srvSk){
        srvSk->disconnect();
    }
    srvSk = tSrv->nextPendingConnection();
    connect(srvSk,&QTcpSocket::disconnected,this,&FTPro::Disconnected_slot);
    connect(srvSk,&QTcpSocket::readyRead,this,&FTPro::Readyread_slot);
    if(srvSk->state() == QAbstractSocket::ConnectedState){
        updateStatus(srvSk->peerAddress());
    }
    qDebug() << "New connection from: " << srvSk->peerAddress().toString();
    recvBuffer.clear();
}

void FTPro::closeEvent(QCloseEvent *event){
    emit dlgCls();
    event->accept();
}

void FTPro::Cls_slot(){
    if(srvSk->state() == QAbstractSocket::ConnectedState){
        srvSk->disconnectFromHost();
    }
    if(tSrv->isListening()){
        tSrv->close();
    }
}

void FTPro::updateStatus(bool sta){
    if(sta){
        ui->Lb_Status->setText(QString("连接成功！"));
        ui->Lb_Status->setStyleSheet("color: green");
    }else{
        ui->Lb_Status->setText(QString("连接失败！"));
        ui->Lb_Status->setStyleSheet("color: red");
    }
    ui->Lb_Status->setVisible(true);
}

void FTPro::updateStatus(QHostAddress peerAdd){
    QString peerIP = peerAdd.toString();
    if(peerAdd.protocol() == QAbstractSocket::IPv6Protocol && peerIP.startsWith("::ffff:")){
        peerIP = peerIP.mid(7);
    }
    ui->Lb_Status->setText("已连接至" + peerIP);
    ui->Lb_Status->setStyleSheet("color: green");
    ui->Lb_Status->setVisible(true);
}

void FTPro::on_Btn_Select_clicked()
{
    QString filter = "所有文件(*.*)";
    QList<QString> tmpList = QFileDialog::getOpenFileNames(this,"请选择要发送的文件",QCoreApplication::applicationDirPath(),filter);
    ui->list_Sel->addItems(tmpList);
}

QString FTPro::getLocalIP(){
    QHostInfo hostIf = QHostInfo::fromName(QHostInfo::localHostName());
    QList<QHostAddress> addrList = hostIf.addresses();
    QString localIP = "";
    foreach(QHostAddress aHost, addrList){
        if(aHost.protocol() == QAbstractSocket::IPv4Protocol){
            localIP += aHost.toString() + " | ";

        }
    }
    return localIP;
}

void FTPro::on_Btn_Send_clicked()
{
    fileList.clear();
    for(int i=0;i<ui->list_Sel->count();i++){
        fileList.append(ui->list_Sel->item(i)->text());
    }
    if(fileList.isEmpty() || !clientSk->isValid()) return;
    currentFileIndex = 0;
    qDebug()<<"start sending";
    startTrans();
}

void FTPro::on_Btn_Delete_clicked()
{
    ui->list_Sel->takeItem(ui->list_Sel->currentRow());
    if(ui->list_Sel->count() == 0){
        ui->Btn_Delete->setEnabled(false);
    }
}


void FTPro::on_Btn_ChangePath_clicked()
{
    savePath = QFileDialog::getExistingDirectory(this,"请选择要保存的位置",QCoreApplication::applicationDirPath());
    qDebug()<<"change savePath: "<<savePath;
}

