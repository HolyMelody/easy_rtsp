#include "HttpReportServer.h"

#include <QDebug>
#include <QFile>
#include <QCoreApplication>
#include <QDir>

namespace probe {

HttpReportServer::HttpReportServer(QObject* parent)
    : QObject(parent), m_server(new QTcpServer(this)) {
    connect(m_server, &QTcpServer::newConnection, this, &HttpReportServer::onNewConnection);
}

bool HttpReportServer::start(quint16 port) {
    if (!m_server->listen(QHostAddress::LocalHost, port)) {
        qCritical() << "HTTP Report Server failed to start:" << m_server->errorString();
        return false;
    }
    qInfo() << "HTTP Report Server started on http://127.0.0.1:" << port;
    return true;
}

void HttpReportServer::onNewConnection() {
    while (m_server->hasPendingConnections()) {
        QTcpSocket* socket = m_server->nextPendingConnection();
        handleClient(socket);
    }
}

QByteArray HttpReportServer::buildResponse(int statusCode, const QByteArray& statusText, const QByteArray& body, const QByteArray& contentType) {
    QByteArray header;
    header += "HTTP/1.1 " + QByteArray::number(statusCode) + " " + statusText + "\r\n";
    header += "Content-Type: " + contentType + "; charset=utf-8\r\n";
    header += "Cache-Control: no-cache, no-store, must-revalidate\r\n";
    header += "Pragma: no-cache\r\n";
    header += "Expires: 0\r\n";
    header += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    header += "Connection: close\r\n";
    header += "\r\n";
    return header + body;
}

void HttpReportServer::handleClient(QTcpSocket* socket) {
    if (!socket) return;

    // Read whatever is available (best-effort simple HTTP)
    socket->waitForReadyRead(50);
    const QByteArray req = socket->readAll();

    // Very small router
    QByteArray path = "/";
    const int firstLineEnd = req.indexOf("\r\n");
    if (firstLineEnd > 0) {
        const QByteArray firstLine = req.left(firstLineEnd);
        const QList<QByteArray> parts = firstLine.split(' ');
        if (parts.size() >= 2) {
            path = parts[1];
        }
    }

    if (path == "/" || path == "/index.html") {
        const QString exeDir = QCoreApplication::applicationDirPath();
        const QString reportPath = QDir(exeDir).filePath("protocol_lab_report.html");

        QFile f(reportPath);
        if (!f.open(QIODevice::ReadOnly)) {
            const QByteArray body = "<html><body><h2>protocol_lab_report.html not found</h2><p>Expected at: " + reportPath.toUtf8() + "</p></body></html>";
            socket->write(buildResponse(404, "Not Found", body, "text/html"));
        } else {
            const QByteArray body = f.readAll();
            socket->write(buildResponse(200, "OK", body, "text/html"));
        }
    } else if (path == "/health") {
        socket->write(buildResponse(200, "OK", "ok", "text/plain"));
    } else {
        socket->write(buildResponse(404, "Not Found", "not found", "text/plain"));
    }

    socket->flush();
    socket->disconnectFromHost();
    socket->deleteLater();
}

} // namespace probe
