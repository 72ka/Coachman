// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "MediaPlayer.h"

#include <QBuffer>
#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QFile>
#include <QImageReader>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

namespace {
const QString kPrefix = QStringLiteral("org.mpris.MediaPlayer2.");
const QString kPath = QStringLiteral("/org/mpris/MediaPlayer2");
const QString kRootIf = QStringLiteral("org.mpris.MediaPlayer2");
const QString kPlayerIf = QStringLiteral("org.mpris.MediaPlayer2.Player");
const QString kPropsIf = QStringLiteral("org.freedesktop.DBus.Properties");
constexpr qint64 kMaxArtBytes = 8 * 1024 * 1024;

QVariantMap toMap(const QVariant &v)
{
    if (v.userType() == qMetaTypeId<QDBusArgument>()) {
        QVariantMap map;
        v.value<QDBusArgument>() >> map;
        return map;
    }
    return v.toMap();
}

QString toText(const QVariant &v) // a string or a list of them
{
    if (v.userType() == qMetaTypeId<QDBusArgument>()) {
        QStringList list;
        v.value<QDBusArgument>() >> list;
        return list.join(QStringLiteral(", "));
    }
    return v.type() == QVariant::StringList ? v.toStringList().join(QStringLiteral(", ")) : v.toString();
}

// Reads the picture no larger than the car can use.
QImage readArt(QIODevice *device)
{
    QImageReader reader(device);
    const QSize size = reader.size();
    if (size.width() > 600 || size.height() > 600)
        reader.setScaledSize(size.scaled(600, 600, Qt::KeepAspectRatio));
    return reader.read();
}
} // namespace

MediaPlayer::MediaPlayer(const QDBusConnection &bus, QNetworkAccessManager *net, QObject *parent)
    : QObject(parent), m_bus(bus), m_net(net)
{
    m_bus.connect(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                  QStringLiteral("org.freedesktop.DBus"), QStringLiteral("NameOwnerChanged"), this,
                  SLOT(onOwnerChanged(QString, QString, QString)));
    // Without a service name, these match every player; serviceOfSender() tells which.
    m_bus.connect(QString(), kPath, kPropsIf, QStringLiteral("PropertiesChanged"), this,
                  SLOT(onPropertiesChanged(QString, QVariantMap, QStringList)));
    m_bus.connect(QString(), kPath, kPlayerIf, QStringLiteral("Seeked"), this, SLOT(onSeeked(qlonglong)));

    if (!m_bus.isConnected())
        return;
    const QStringList names = m_bus.interface()->registeredServiceNames();
    for (const QString &name : names)
        if (name.startsWith(kPrefix))
            add(name, m_bus.interface()->serviceOwner(name));
}

void MediaPlayer::onOwnerChanged(const QString &name, const QString &, const QString &after)
{
    if (!name.startsWith(kPrefix))
        return;
    remove(name);
    if (!after.isEmpty())
        add(name, after);
}

void MediaPlayer::add(const QString &service, const QString &owner)
{
    Player p;
    p.owner = owner;
    p.identity = service.mid(kPrefix.size());
    m_players.insert(service, p);

    QDBusMessage msg = QDBusMessage::createMethodCall(service, kPath, kPropsIf, QStringLiteral("Get"));
    msg << kRootIf << QStringLiteral("Identity");
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(msg, 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, service](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QDBusVariant> r = *w;
        if (r.isError() || !m_players.contains(service) || r.value().variant().toString().isEmpty())
            return;
        m_players[service].identity = r.value().variant().toString();
        publish();
    });
    fetch(service);
}

void MediaPlayer::remove(const QString &service)
{
    if (m_players.remove(service))
        choose();
}

void MediaPlayer::fetch(const QString &service)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(service, kPath, kPropsIf, QStringLiteral("GetAll"));
    msg << kPlayerIf;
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(msg, 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, service](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QVariantMap> r = *w;
        if (r.isError())
            emit logLine(QStringLiteral("Music: %1 does not answer: %2").arg(service, r.error().message()));
        else
            apply(service, r.value());
    });
}

QString MediaPlayer::serviceOfSender() const
{
    const QString owner = message().service();
    for (auto it = m_players.constBegin(); it != m_players.constEnd(); ++it)
        if (it->owner == owner)
            return it.key();
    return QString();
}

void MediaPlayer::onPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &gone)
{
    const QString service = serviceOfSender();
    if (service.isEmpty() || interface != kPlayerIf)
        return;
    if (!gone.isEmpty())
        fetch(service); // changed, without the new value
    apply(service, changed);
}

void MediaPlayer::onSeeked(qlonglong positionUs)
{
    const QString service = serviceOfSender();
    if (service.isEmpty())
        return;
    m_players[service].positionMs = positionUs / 1000;
    publish();
}

void MediaPlayer::apply(const QString &service, const QVariantMap &changed)
{
    const auto it = m_players.find(service);
    if (it == m_players.end())
        return;
    const QString before = toMap(it->props.value(QStringLiteral("Metadata"))).value(QStringLiteral("xesam:title")).toString();
    const bool wasPlaying = it->props.value(QStringLiteral("PlaybackStatus")).toString() == QLatin1String("Playing");
    for (auto c = changed.constBegin(); c != changed.constEnd(); ++c) {
        // Converted once: reading a QDBusArgument uses it up.
        it->props.insert(c.key(), c.key() == QLatin1String("Metadata") ? QVariant(toMap(c.value())) : c.value());
    }
    const QVariantMap meta = it->props.value(QStringLiteral("Metadata")).toMap();
    if (meta.value(QStringLiteral("xesam:title")).toString() != before)
        it->positionMs = -1;
    const bool playing = it->props.value(QStringLiteral("PlaybackStatus")).toString() == QLatin1String("Playing");
    if (playing && !wasPlaying)
        it->lastPlayed = ++m_order;
    choose();
    if (service == m_current)
        refreshPosition();
}

void MediaPlayer::choose()
{
    QString best;
    bool bestPlaying = false;
    qint64 bestOrder = -1;
    for (auto it = m_players.constBegin(); it != m_players.constEnd(); ++it) {
        const bool playing = it->props.value(QStringLiteral("PlaybackStatus")).toString() == QLatin1String("Playing");
        if (best.isEmpty() || (playing && !bestPlaying) || (playing == bestPlaying && it->lastPlayed > bestOrder)) {
            best = it.key();
            bestPlaying = playing;
            bestOrder = it->lastPlayed;
        }
    }
    if (best != m_current) {
        m_current = best;
        emit logLine(best.isEmpty() ? QStringLiteral("Music: no player running")
                                    : QStringLiteral("Music: following %1").arg(m_players[best].identity));
        refreshPosition();
    }
    publish();
}

void MediaPlayer::publish()
{
    NowPlaying np;
    QString artUrl;
    const auto it = m_players.constFind(m_current);
    if (it != m_players.constEnd()) {
        const QVariantMap meta = it->props.value(QStringLiteral("Metadata")).toMap();
        np.available = true;
        np.playing = it->props.value(QStringLiteral("PlaybackStatus")).toString() == QLatin1String("Playing");
        np.canNext = it->props.value(QStringLiteral("CanGoNext"), true).toBool();
        np.canPrevious = it->props.value(QStringLiteral("CanGoPrevious"), true).toBool();
        np.player = it->identity;
        np.title = toText(meta.value(QStringLiteral("xesam:title")));
        np.artist = toText(meta.value(QStringLiteral("xesam:artist")));
        if (np.artist.isEmpty())
            np.artist = toText(meta.value(QStringLiteral("xesam:albumArtist")));
        np.album = toText(meta.value(QStringLiteral("xesam:album")));
        np.lengthMs = qMax<qint64>(0, meta.value(QStringLiteral("mpris:length")).toLongLong() / 1000);
        np.positionMs = it->positionMs;
        artUrl = meta.value(QStringLiteral("mpris:artUrl")).toString();
    }
    if (np != m_shown) {
        m_shown = np;
        emit changed(np);
    }
    loadArt(artUrl);
}

void MediaPlayer::refreshPosition()
{
    if (m_current.isEmpty())
        return;
    const QString service = m_current;
    QDBusMessage msg = QDBusMessage::createMethodCall(service, kPath, kPropsIf, QStringLiteral("Get"));
    msg << kPlayerIf << QStringLiteral("Position");
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(msg, 3000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, service](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QDBusVariant> r = *w;
        const auto it = m_players.find(service);
        if (r.isError() || it == m_players.end())
            return;
        const qint64 ms = r.value().variant().toLongLong() / 1000;
        // Some players leave it at 0 all the time: then it is unknown.
        it->positionMs = ms > 0 ? ms : -1;
        publish();
    });
}

void MediaPlayer::loadArt(const QString &url)
{
    if (url == m_artUrl)
        return;
    m_artUrl = url;
    const QUrl u(url);
    if (u.isLocalFile() || url.startsWith(QLatin1Char('/'))) {
        QFile file(u.isLocalFile() ? u.toLocalFile() : url);
        emit artChanged(file.open(QIODevice::ReadOnly) ? readArt(&file) : QImage());
        return;
    }
    emit artChanged(QImage());
    if (!m_net || (u.scheme() != QLatin1String("https") && u.scheme() != QLatin1String("http")))
        return;
    QNetworkRequest req(u);
    req.setAttribute(QNetworkRequest::FollowRedirectsAttribute, true);
    QNetworkReply *reply = m_net->get(req);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64) {
        if (got > kMaxArtBytes)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, url] {
        reply->deleteLater();
        if (url != m_artUrl || reply->error() != QNetworkReply::NoError)
            return; // another song by now, or no picture
        QByteArray data = reply->readAll();
        QBuffer buffer(&data);
        buffer.open(QIODevice::ReadOnly);
        const QImage art = readArt(&buffer);
        if (!art.isNull())
            emit artChanged(art);
    });
}

void MediaPlayer::call(const QString &method)
{
    if (m_current.isEmpty())
        return;
    auto *w = new QDBusPendingCallWatcher(
        m_bus.asyncCall(QDBusMessage::createMethodCall(m_current, kPath, kPlayerIf, method), 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, method](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (w->isError())
            emit logLine(QStringLiteral("Music: %1 failed: %2").arg(method, w->error().message()));
    });
}

void MediaPlayer::playPause()
{
    call(QStringLiteral("PlayPause"));
}

void MediaPlayer::next()
{
    call(QStringLiteral("Next"));
}

void MediaPlayer::previous()
{
    call(QStringLiteral("Previous"));
}
