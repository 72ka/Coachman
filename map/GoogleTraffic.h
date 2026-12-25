// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Live traffic by reading Google Maps' public "preview/directions" endpoint, logged
// out and without an API key. This is the approach of Vela Maps (github.com/
// PimpinPumpkin/Vela, GPL-3.0); the request shape (the opaque `pb` string, the
// endpoint, the browser identity) is Vela's, and Vela publishes it as a public,
// auto-updating calibration.json we fetch — so when Google changes its format and
// Vela fixes the calibration, this follows without a new Coachman build.
//
// It is fragile by nature: Google can change the format or refuse a logged-out
// request (a consent wall) at any time. On any failure we simply report "no factor"
// and the free-flow OSRM time stands. Off by default.
#pragma once

#include "Geo.h"

#include <QObject>
#include <QString>
#include <QVector>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

class GoogleTraffic : public QObject
{
    Q_OBJECT
public:
    explicit GoogleTraffic(QObject *parent = nullptr);

    // A stretch of slow traffic along Google's route: where it starts and how long it
    // runs, in metres, and how bad (1 slow .. 3 heavy).
    struct Jam
    {
        double start = 0, length = 0;
        int level = 0;
    };

    // Asks Google for the driving time origin->dest and calls back with the ratio
    // in-traffic / free-flow (≈1 in light traffic, >1 when slow), clamped to [0.5, 4],
    // plus the congested stretches. Calls back with factor 0 on any failure (no change
    // should be applied then). Only one request runs at a time; a newer call supersedes.
    void factorFor(const LatLon &origin, const LatLon &dest,
                   const std::function<void(double factor, const QVector<Jam> &jams)> &done);

    // Fetches Vela's calibration.json so the request shape stays current. Safe to call
    // at startup and whenever the feature is switched on; it updates in the background.
    void refreshCalibration();

signals:
    void logLine(const QString &line);

private:
    struct Calibration
    {
        int version;
        QString directionsEndpoint;
        QString directionsPb;   // template with {OLAT}{OLNG}{DLAT}{DLNG}{MODE}
        QString sessionWarmUrl;
        QString userAgent;
        QString secChUa;
    };

    static Calibration defaults();
    void warm(const std::function<void()> &then);
    QNetworkReply *get(const QString &url, bool navigation);
    double parse(const QByteArray &body, QVector<Jam> &jams) const; // factor; 0 = unusable, 1 = no live traffic

    QNetworkAccessManager *m_net; // our own, so the Google session cookies stay here
    Calibration m_cal;
    bool m_warmed = false;
    int m_request = 0;
};
