// SPDX-License-Identifier: GPL-3.0-or-later
// Linux, Qt 6, libtorrent 2. One outstanding range per session.
#include <QLocalServer>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QPointer>
#include <QRegularExpression>
#include <libtorrent/torrent_info.hpp>
#include <sys/socket.h>
#include <unistd.h>

namespace {
class RangeReader final : public QObject
{
    QTemporaryDir directory;
    QLocalServer listener;
    QPointer<QLocalSocket> client;
    QTimer timer;
    lt::session *session;
    lt::torrent_handle handle;
    std::vector<lt::download_priority_t> saved, selected;
    qint64 offset = 0, end = 0;
    int current = 0, last = 0, pieceSize = 0;
    bool pending = false;

    void stop(const QByteArray &message = {})
    {
        auto socket = client;
        client.clear();
        timer.stop();
        try {
            // Do not overwrite a concurrent user change.
            if (!saved.empty() && handle.is_valid() && handle.get_piece_priorities() == selected)
                handle.prioritize_pieces(saved);
        } catch (...) { qWarning("Range API: priority restore failed"); }
        saved.clear(); selected.clear(); handle = {}; pending = false;
        if (socket) {
            if (!message.isEmpty()) {
                socket->write(message);
                socket->flush();
            }
            socket->disconnectFromServer();
            socket->deleteLater();
        }
    }

    void start()
    {
        if (!client || handle.is_valid()) return;
        if (!client->canReadLine()) {
            if (client->bytesAvailable() >= 128) stop("ERR syntax\n");
            return;
        }
        static const QRegularExpression request(QStringLiteral("\\A(read|select) ([0-9a-fA-F]{40}) ([0-9]{1,18}) ([0-9]{1,10})\\n\\z"));
        const auto m = request.match(QString::fromLatin1(client->readLine(129)));
        if (!m.hasMatch()) return stop("ERR syntax\n");
        const auto hash = QByteArray::fromHex(m.captured(2).toLatin1());
        handle = session->find_torrent(lt::sha1_hash(hash.constData()));
        if (!handle.is_valid()) return stop("ERR unknown\n");
        const auto ti = handle.torrent_file();
        if (!ti || ti->priv() || !ti->info_hashes().has_v1() || ti->info_hashes().has_v2())
            return stop("ERR unsupported\n");
        offset = m.captured(3).toLongLong();
        const auto length = m.captured(4).toLongLong();
        pieceSize = ti->piece_length();
        if (length < 1 || length > (512LL << 20) || offset > ti->total_size() - length
            || pieceSize <= 0 || pieceSize > (64 << 20) || ti->num_pieces() > 4000000)
            return stop("ERR bounds\n");
        end = offset + length;
        current = static_cast<int>(offset / pieceSize);
        last = static_cast<int>((end - 1) / pieceSize);
        if (m.captured(1) == QStringLiteral("select") && !handle.status({}).is_seeding) {
            saved = handle.get_piece_priorities();
            if (static_cast<int>(saved.size()) != ti->num_pieces()) return stop("ERR mask\n");
            selected.assign(saved.size(), lt::dont_download);
            for (int i = current; i <= last; ++i) selected[i] = lt::default_priority;
            handle.prioritize_pieces(selected);
            if (handle.get_piece_priorities() != selected) return stop("ERR mask\n");
        }
        timer.start(50);
        client->write("OK " + QByteArray::number(length) + "\n");
    }

    void tick()
    {
        if (!client || !handle.is_valid()) return stop();
        if (pending || client->bytesToWrite() > 0) return;
        if (offset == end) return stop();
        if (handle.status({}).errc) return stop();
        if (handle.have_piece(lt::piece_index_t{current})) {
            pending = true;
            handle.read_piece(lt::piece_index_t{current});
        }
    }

public:
    explicit RangeReader(lt::session *s) : directory(QDir::tempPath() + QStringLiteral("/qbt-range-XXXXXX")), session(s)
    {
        listener.setSocketOptions(QLocalServer::UserAccessOption);
        if (!directory.isValid() || !listener.listen(directory.filePath(QStringLiteral("range.sock")))) {
            qWarning("Range API: socket unavailable"); return;
        }
        qInfo().noquote() << QStringLiteral("QBT_RANGE_SOCKET=") + listener.fullServerName();
        connect(&timer, &QTimer::timeout, this, [this] {
            try { tick(); } catch (...) { stop(); }
        });
        connect(&listener, &QLocalServer::newConnection, this, [this] {
            auto *sock = listener.nextPendingConnection();
            if (!sock) return;
            struct ucred peer {};
            socklen_t size = sizeof(peer);
            if (client || getsockopt(static_cast<int>(sock->socketDescriptor()), SOL_SOCKET, SO_PEERCRED, &peer, &size)
                || size != sizeof(peer) || peer.uid != geteuid()) {
                sock->abort(); sock->deleteLater(); return;
            }
            client = sock;
            sock->setReadBufferSize(128);
            connect(sock, &QLocalSocket::disconnected, this, [this,sock] { if (client == sock) stop(); });
            const auto consume = [this,sock] {
                if (client != sock) return;
                try { start(); } catch (...) { stop(); }
            };
            connect(sock, &QLocalSocket::readyRead, this, consume);
            QTimer::singleShot(5000, sock, [this,sock] { if (client == sock && !timer.isActive()) stop(); });
            QTimer::singleShot(3600000, sock, [this,sock] { if (client == sock) stop(); });
            consume();
        });
    }
    ~RangeReader() override { stop(); }
    void piece(const lt::read_piece_alert *a)
    {
        if (!client || !pending || a->handle != handle || static_cast<int>(a->piece) != current) return;
        const auto begin = static_cast<int>(offset % pieceSize);
        const auto count = std::min<qint64>(end - offset, pieceSize - begin);
        if (a->error || !a->buffer || a->size < begin + count || client->write(a->buffer.get()+begin,count) != count)
            return stop();
        pending = false; offset += count; ++current;
    }
};
RangeReader *rangeReader = nullptr;
}
