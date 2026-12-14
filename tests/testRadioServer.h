/********************************************************************
**  TrackDeck, a Nulloy fork
**
**  This program can be distributed under the terms of the GNU
**  General Public License version 3.0 as published by the Free
**  Software Foundation and appearing in the file LICENSE.GPL3
**  included in the packaging of this file.
**
*********************************************************************/

// A tiny internet radio station for the tests, on 127.0.0.1: an endless WAV
// tone sent in real time the way Icecast and SHOUTcast stations send it, with
// the station's name in the headers and the "now playing" title (ICY
// metadata) in the stream for players that ask for it. No real station is
// contacted.

#ifndef TEST_RADIO_SERVER_H
#define TEST_RADIO_SERVER_H

#include <QDataStream>
#include <QMap>
#include <QPair>
#include <QPointer>
#include <QStringList>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <cmath>

class TestRadioServer : public QObject
{
    Q_OBJECT

public:
    static const int Rate = 22050; // mono, 16-bit
    static const int MetaInt = 8192;

    QString stationName = "Test Radio";
    QString title = "Test Artist - First Song";
    QString streamUrl; // sent with the title (ICY StreamUrl) when set: an artwork address
    // other things this server answers, by path: content type and body
    QMap<QString, QPair<QByteArray, QByteArray>> files;
    int requests = 0;
    QStringList paths; // every request's path, with its query, in order

    explicit TestRadioServer(QObject *parent = nullptr) : QObject(parent)
    {
        connect(&m_server, &QTcpServer::newConnection, this, &TestRadioServer::onConnection);
        m_server.listen(QHostAddress::LocalHost);
    }

    QString url(const QString &path = "/live") const
    {
        return QString("http://127.0.0.1:%1%2").arg(m_server.serverPort()).arg(path);
    }

    // a station file (.pls) that points at this station
    QByteArray pls() const
    {
        return QString("[playlist]\nNumberOfEntries=1\nFile1=%1\nTitle1=%2\nLength1=-1\nVersion=2\n")
            .arg(url(), stationName)
            .toUtf8();
    }

    ~TestRadioServer()
    {
        for (Client *c : m_clients) {
            if (c->timer) {
                c->timer->stop();
            }
            if (c->socket) {
                c->socket->disconnect(this);
                c->socket->abort();
            }
            delete c;
        }
        m_clients.clear();
    }

    // ends every listener's connection, as a station going off air does
    void stopAll()
    {
        const QList<Client *> clients = m_clients; // disconnecting removes them
        for (Client *c : clients) {
            if (c->socket) {
                c->socket->disconnectFromHost();
            }
        }
    }

private:
    struct Client
    {
        QPointer<QTcpSocket> socket;
        QByteArray request;
        bool started = false;
        bool meta = false;
        qint64 sinceMeta = 0;
        qint64 sample = 0;
        QString sentTitle;
        QTimer *timer = nullptr;
    };
    QTcpServer m_server;
    QList<Client *> m_clients;

    void onConnection()
    {
        while (QTcpSocket *socket = m_server.nextPendingConnection()) {
            Client *c = new Client;
            c->socket = socket;
            m_clients << c;
            connect(socket, &QTcpSocket::readyRead, this, [this, c]() { onRead(c); });
            connect(socket, &QTcpSocket::disconnected, this, [this, c]() {
                if (c->timer) {
                    c->timer->stop();
                    c->timer->deleteLater();
                }
                m_clients.removeAll(c);
                if (c->socket) {
                    c->socket->deleteLater();
                }
                delete c;
            });
        }
    }

    void onRead(Client *c)
    {
        c->request += c->socket->readAll();
        if (c->started || !c->request.contains("\r\n\r\n")) {
            return;
        }
        c->started = true;
        ++requests;
        c->meta = c->request.toLower().contains("icy-metadata: 1");

        // the station file, as a station's web site offers it, and other files
        QString path = QString::fromUtf8(c->request.split(' ').value(1));
        paths << path;
        path = path.section('?', 0, 0);
        QPair<QByteArray, QByteArray> file;
        if (path == "/listen.pls") {
            file = qMakePair(QByteArray("audio/x-scpls"), pls());
        } else if (files.contains(path)) {
            file = files.value(path);
        }
        if (!file.first.isEmpty()) {
            c->socket->write("HTTP/1.0 200 OK\r\nContent-Type: " + file.first +
                             "\r\nContent-Length: " + QByteArray::number(file.second.size()) +
                             "\r\n\r\n" + file.second);
            c->socket->disconnectFromHost();
            return;
        }

        QByteArray head = "HTTP/1.0 200 OK\r\n"
                          "Content-Type: audio/x-wav\r\n"
                          "icy-name: " + stationName.toUtf8() + "\r\n"
                          "icy-genre: Test\r\n"
                          "icy-br: 352\r\n";
        if (c->meta) {
            head += "icy-metaint: " + QByteArray::number(MetaInt) + "\r\n";
        }
        head += "\r\n";
        c->socket->write(head);

        // a WAV header for a stream with no end
        QByteArray wav;
        QDataStream out(&wav, QIODevice::WriteOnly);
        out.setByteOrder(QDataStream::LittleEndian);
        out.writeRawData("RIFF", 4);
        out << (quint32)0xFFFFFFF0;
        out.writeRawData("WAVEfmt ", 8);
        out << (quint32)16 << (quint16)1 << (quint16)1 << (quint32)Rate << (quint32)(Rate * 2)
            << (quint16)2 << (quint16)16;
        out.writeRawData("data", 4);
        out << (quint32)0xFFFFFFCC;
        send(c, wav);

        // half a second up front, then in real time
        sendAudio(c, Rate / 2);
        c->timer = new QTimer(this);
        connect(c->timer, &QTimer::timeout, this, [this, c]() { sendAudio(c, Rate / 20); });
        c->timer->start(50);
    }

    void sendAudio(Client *c, int samples)
    {
        if (!c->socket) {
            return;
        }
        QByteArray pcm(samples * 2, '\0');
        qint16 *s = reinterpret_cast<qint16 *>(pcm.data());
        for (int i = 0; i < samples; ++i, ++c->sample) {
            s[i] = qint16(0.3 * 32767 * std::sin(2 * M_PI * 440 * c->sample / Rate));
        }
        send(c, pcm);
    }

    // audio, with a metadata block after every MetaInt bytes for players that asked
    void send(Client *c, const QByteArray &data)
    {
        if (!c->meta) {
            c->socket->write(data);
            return;
        }
        int done = 0;
        while (done < data.size()) {
            int n = int(qMin<qint64>(data.size() - done, MetaInt - c->sinceMeta));
            c->socket->write(data.constData() + done, n);
            done += n;
            c->sinceMeta += n;
            if (c->sinceMeta == MetaInt) {
                c->sinceMeta = 0;
                QByteArray block;
                QString now = title + streamUrl;
                if (now != c->sentTitle) {
                    c->sentTitle = now;
                    block = "StreamTitle='" + title.toUtf8() + "';";
                    if (!streamUrl.isEmpty()) {
                        block += "StreamUrl='" + streamUrl.toUtf8() + "';";
                    }
                    block.append(QByteArray((16 - block.size() % 16) % 16, '\0'));
                }
                c->socket->write(QByteArray(1, char(block.size() / 16)) + block);
            }
        }
    }
};

#endif
