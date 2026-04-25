#pragma once

#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>

namespace probe {

class HttpReportServer : public QObject {
    Q_OBJECT
public:
    explicit HttpReportServer(QObject* parent = nullptr);
    bool start(quint16 port);

private slots:
    void onNewConnection();

private:
    void handleClient(QTcpSocket* socket);
    QByteArray buildResponse(int statusCode, const QByteArray& statusText, const QByteArray& body, const QByteArray& contentType);

    QTcpServer* m_server;
};

} // namespace probe
