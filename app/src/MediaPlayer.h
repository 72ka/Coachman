// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Follows and controls the phone's music apps over MPRIS (session D-Bus).
// Picks the one that is playing, or else the last one that was.
#pragma once

#include "CarScreen.h" // NowPlaying

#include <QDBusConnection>
#include <QDBusContext>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QVariantMap>

class QNetworkAccessManager;

class MediaPlayer : public QObject, protected QDBusContext
{
    Q_OBJECT
public:
    MediaPlayer(const QDBusConnection &bus, QNetworkAccessManager *net, QObject *parent = nullptr);

    const NowPlaying &nowPlaying() const { return m_shown; }

public slots:
    void playPause();
    void next();
    void previous();
    void refreshPosition(); // MPRIS does not announce it

signals:
    void changed(const NowPlaying &np);
    void artChanged(const QImage &art); // null while there is none
    void logLine(const QString &line);

private slots:
    void onOwnerChanged(const QString &name, const QString &before, const QString &after);
    void onPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &gone);
    void onSeeked(qlonglong positionUs);

private:
    struct Player
    {
        QString owner;
        QString identity;
        QVariantMap props;    // org.mpris.MediaPlayer2.Player
        qint64 positionMs = -1;
        qint64 lastPlayed = 0; // for choosing one; larger is later
    };

    void add(const QString &service, const QString &owner);
    void remove(const QString &service);
    void fetch(const QString &service);
    void apply(const QString &service, const QVariantMap &props);
    QString serviceOfSender() const;
    void choose();
    void publish();
    void loadArt(const QString &url);
    void call(const QString &method);

    QDBusConnection m_bus;
    QNetworkAccessManager *m_net;
    QHash<QString, Player> m_players;
    QString m_current;
    NowPlaying m_shown;
    QString m_artUrl;
    qint64 m_order = 0;
};
