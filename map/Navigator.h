// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Finds places (Photon), gets routes to them (OSRM at FOSSGIS) and follows them.
// Both run on OpenStreetMap data, without an account. Used by the phone's pages and
// by the car screen.
#pragma once

#include "MapView.h"

#include <QSettings>
#include <QVariantList>

class QNetworkAccessManager;
class QTimer;

// What the car screen says during a drive.
struct NavState
{
    bool active = false;
    RouteStep::Turn turn = RouteStep::Turn::Straight;
    QString distance;  // to the turn
    QString text;
    QString then;      // the turn soon after it, if any
    QString minutes, arrival, left;
    QString message;   // instead of all this: "Finding a route…"
    QString speed;     // "35 mph"
};

class Navigator : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool navigating READ navigating NOTIFY changed)
    Q_PROPERTY(bool hasFix READ hasFix NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString destination READ destination NOTIFY changed)
    Q_PROPERTY(bool demo READ demo WRITE setDemo NOTIFY changed)
    Q_PROPERTY(bool searching READ searching NOTIFY resultsChanged)
    Q_PROPERTY(QString searchMessage READ searchMessage NOTIFY resultsChanged)
    Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged)
    Q_PROPERTY(QVariantList places READ places NOTIFY placesChanged) // home, work, then recent ones
public:
    // A place is a map with name, detail, lat and lon; in places(), kind too: home, work or recent.
    Navigator(const QString &tileDir, QNetworkAccessManager *net, QSettings *settings, QObject *parent = nullptr);

    MapView *map() { return &m_map; }
    bool navigating() const { return m_follower.active(); }
    bool hasFix() const { return m_map.hasFix(); }
    QString message() const { return m_message; }
    QString destination() const { return m_destination.value(QStringLiteral("name")).toString(); }
    bool demo() const { return m_demo; }
    void setDemo(bool on);
    bool searching() const { return m_searching; }
    QString searchMessage() const { return m_searchMessage; }
    QVariantList results() const { return m_results; }
    QVariantList places() const;
    NavState state() const;

    Q_INVOKABLE void search(const QString &text);
    Q_INVOKABLE void go(const QVariantMap &place);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void save(const QString &kind, const QVariantMap &place); // home or work
    Q_INVOKABLE void forget(const QVariantMap &place);

    // Tests feed a server's answers in directly.
    void useRoute(const QByteArray &osrm);
    static QVariantList parsePhoton(const QByteArray &json);
    static QString distanceText(double metres, bool miles);

public slots:
    void setPosition(double lat, double lon, double accuracy, double course, double speed);

signals:
    void changed();
    void resultsChanged();
    void placesChanged();
    void logLine(const QString &line);

private:
    void applyFix(const LatLon &pos, double accuracy, double course, double speed);
    void requestRoute();
    void demoStep();
    void setMessage(const QString &text);
    void prefetchAlong();

    QNetworkAccessManager *m_net;
    QSettings *m_settings;
    RouteFollower m_follower;
    TileStore m_tiles;
    MapView m_map;
    QTimer *m_demoTimer;

    LatLon m_pos;
    double m_course = -1, m_speed = -1, m_accuracy = 0;
    QVariantMap m_destination;
    bool m_wantRoute = false; // as soon as there is a position
    int m_routeRequest = 0;
    bool m_routing = false;
    qint64 m_lastRouteMs = 0;
    QString m_message;
    bool m_demo = false;
    double m_demoAlong = 0;

    int m_searchRequest = 0;
    bool m_searching = false;
    QString m_searchMessage;
    QVariantList m_results;
};
