// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Drives through Zürich on stored tiles, checks the guidance and saves pictures.
//   coachman-map-test <tests/data> <directory for the pictures>
#include "CarScreen.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QTemporaryDir>

#include <cstdio>

static int g_failed = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        if (!(cond)) {                                                         \
            ++g_failed;                                                        \
            std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #cond);     \
        }                                                                      \
    } while (0)

template <typename F> static bool waitFor(F done, int ms = 20000)
{
    QElapsedTimer t;
    t.start();
    while (!done() && t.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    return done();
}

static QByteArray read(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

static void testGeo()
{
    LatLon a, b;
    a.lat = 30.4213; a.lon = -87.2169; // Pensacola
    b.lat = 30.6954; b.lon = -88.0399; // Mobile
    CHECK(qAbs(distanceMetres(a, b) - 84500) < 1500);
    const LatLon back = fromWorld(toWorld(a));
    CHECK(qAbs(back.lat - a.lat) < 1e-9 && qAbs(back.lon - a.lon) < 1e-9);
    CHECK(turnAngle(350, 10) == 20 && turnAngle(10, 350) == -20);
    CHECK(Navigator::distanceText(100, true) == "350 ft" && Navigator::distanceText(3000, true) == "1.9 mi");
    CHECK(Navigator::distanceText(430, false) == "450 m" && Navigator::distanceText(25000, false) == "25 km");
}

static void testTile(const QDir &data)
{
    VectorTile t;
    CHECK(VectorTile::decode(qUncompress(read(data.filePath("tiles/14/8580/5737"))), &t));
    CHECK(!t.fills[VectorTile::Water].isEmpty() && !t.fills[VectorTile::Building].isEmpty());
    CHECK(t.roads[VectorTile::Minor].size() > 100);
    bool found = false;
    for (const VectorTile::RoadName &n : t.names)
        found = found || n.text == QString::fromUtf8("Bahnhofstrasse");
    CHECK(found);
    // Broken data must do no harm.
    const QByteArray whole = qUncompress(read(data.filePath("tiles/14/8580/5737")));
    for (int cut = 1; cut < whole.size(); cut += whole.size() / 23) {
        VectorTile u, v;
        VectorTile::decode(whole.left(cut), &u);
        VectorTile::decode(whole.mid(cut), &v);
    }
}

static void testFollower(const Route &route)
{
    CHECK(route.steps.size() > 5 && route.steps.first().turn == RouteStep::Turn::Depart);
    CHECK(route.steps.last().turn == RouteStep::Turn::Arrive);
    CHECK(qAbs(route.metres() - 3515) < 20);
    RouteFollower f;
    f.start(route);
    double last = 0;
    for (double m = 0; m < route.metres() - 30; m += 13) {
        double course;
        LatLon p = fromWorld(route.at(m, &course));
        p.lat += 0.00005; // GPS is never quite right
        f.update(p, 8, course);
        CHECK(f.onRoute() && !f.offRoute());
        CHECK(f.along() >= last - 12 && qAbs(f.along() - m) < 20);
        last = f.along();
        CHECK(f.next() && f.metresToNext() >= 0);
    }
    CHECK(!f.arrived());
    f.update(fromWorld(route.line.last()), 8, -1);
    CHECK(f.arrived());

    f.start(route);
    LatLon away = fromWorld(route.at(900));
    away.lat += 0.002;
    for (int i = 0; i < 3; ++i)
        f.update(away, 8, -1);
    CHECK(f.offRoute());
    f.update(fromWorld(route.at(1500)), 8, -1); // and back again further on
    CHECK(!f.offRoute() && qAbs(f.along() - 1500) < 5);
    QString error;
    CHECK(Route::fromOsrm("{\"code\":\"NoRoute\",\"message\":\"Impossible\"}", &error).isEmpty() && error == "Impossible");
    CHECK(Route::fromOsrm("junk", &error).isEmpty() && !error.isEmpty());
}

static void testPlaces(QSettings *settings, Navigator *nav)
{
    const QVariantList found = Navigator::parsePhoton(
        "{\"features\":[{\"geometry\":{\"coordinates\":[-87.21,30.42]},\"properties\":{\"name\":\"Joe's\","
        "\"housenumber\":\"12\",\"street\":\"Main Street\",\"city\":\"Pensacola\",\"state\":\"Florida\"}},"
        "{\"geometry\":{\"coordinates\":[1,2]},\"properties\":{\"housenumber\":\"5\",\"street\":\"Oak Road\"}},"
        "{\"geometry\":{\"coordinates\":[1]},\"properties\":{\"name\":\"broken\"}}]}");
    CHECK(found.size() == 2);
    CHECK(found[0].toMap()["name"] == "Joe's" && found[0].toMap()["detail"] == "12 Main Street, Pensacola, Florida");
    CHECK(found[0].toMap()["lat"].toDouble() == 30.42 && found[1].toMap()["name"] == "5 Oak Road");
    nav->go(found[0].toMap());
    nav->go(found[1].toMap());
    nav->go(found[0].toMap()); // moves to the front, once
    nav->save("home", found[1].toMap());
    settings->sync();
    CHECK(nav->places().size() == 3);
    CHECK(nav->places()[0].toMap()["kind"] == "home" && nav->places()[1].toMap()["name"] == "Joe's");
    nav->stop();
    CHECK(nav->destination().isEmpty() && nav->message().isEmpty());
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    const QDir data(argc > 1 ? argv[1] : "tests/data"), out(argc > 2 ? argv[2] : ".");
    out.mkpath(".");
    const QByteArray osrm = read(data.filePath("osrm-zurich.json"));
    testGeo();
    testTile(data);
    QString error;
    const Route route = Route::fromOsrm(osrm, &error);
    CHECK(!route.isEmpty());
    testFollower(route);

    QTemporaryDir temp;
    QSettings settings(temp.path() + "/settings.ini", QSettings::IniFormat);
    Navigator nav(data.filePath("tiles"), nullptr, &settings);
    testPlaces(&settings, &nav);

    CarScreen screen;
    const QSize size(800, 480);
    screen.setNavigator(&nav);
    screen.setDisplay(size, QSize(0, 0), size);
    QImage image(size, QImage::Format_RGB32);
    const auto save = [&](const char *name) { CHECK(image.save(out.filePath(name))); };
    const auto press = [&](CarScreen::Button b) {
        const QPointF c = screen.buttonRect(b).center();
        screen.touch(CarScreen::Touch::Down, int(c.x()), int(c.y()));
        screen.touch(CarScreen::Touch::Up, int(c.x()), int(c.y()));
    };
    // Paints as in the car until the ground for this place is there.
    const auto settle = [&](double seconds) {
        for (int i = 0; i < 12; ++i) {
            nav.map()->advanceBy(seconds / 12);
            screen.paint(&image);
        }
        CHECK(waitFor([&] {
            screen.paint(&image);
            return nav.map()->groundReady();
        }));
    };

    screen.setPage(CarScreen::Page::Maps);
    screen.paint(&image); // nothing known yet: must not crash
    save("map-waiting.png");
    double course = 0;
    LatLon at = fromWorld(route.at(700, &course));
    nav.setPosition(at.lat, at.lon, 6, -1, 0);
    settle(6);
    save("map-parked.png");

    press(CarScreen::WhereTo);
    CHECK(screen.page() == CarScreen::Page::Places);
    screen.paint(&image);
    save("map-places.png");
    press(CarScreen::BackToMap);

    nav.go({{"name", "Hottingerplatz"}, {"lat", 47.369}, {"lon", 8.556}});
    CHECK(!nav.message().isEmpty() && !nav.navigating());
    screen.paint(&image);
    save("map-finding.png");
    nav.useRoute(osrm);
    CHECK(nav.navigating() && nav.state().active && !nav.state().text.isEmpty());

    QElapsedTimer clock;
    int frames = 0;
    double painting = 0;
    for (double m = 700; m < 2100; m += 12) {
        at = fromWorld(route.at(m, &course));
        nav.setPosition(at.lat, at.lon, 5, course, 12);
        for (int i = 0; i < 4; ++i) {
            nav.map()->advanceBy(0.25);
            clock.start();
            screen.paint(&image);
            painting += double(clock.nsecsElapsed()) / 1e6;
            ++frames;
            QCoreApplication::processEvents();
        }
        if (m == 1048) {
            settle(0.1);
            save("map-driving.png");
        }
    }
    std::printf("%.1f ms per frame of the moving map\n", painting / frames);
    settle(0.1);
    save("map-driving-2.png");

    screen.touch(CarScreen::Touch::Down, 600, 200);
    screen.touch(CarScreen::Touch::Move, 560, 260);
    screen.touch(CarScreen::Touch::Move, 520, 300);
    screen.touch(CarScreen::Touch::Up, 520, 300);
    CHECK(!nav.map()->following());
    settle(0.1);
    save("map-panned.png");
    press(CarScreen::ZoomOut);
    press(CarScreen::Recenter);
    CHECK(nav.map()->following());
    settle(6);

    at = fromWorld(route.line.last());
    nav.setPosition(at.lat, at.lon, 5, -1, 0);
    CHECK(!nav.navigating() && !nav.message().isEmpty()); // arrived
    nav.useRoute(osrm);
    CHECK(nav.navigating());
    press(CarScreen::EndRoute);
    CHECK(!nav.navigating());
    std::printf("%d failed\n", g_failed);
    return g_failed ? 1 : 0;
}
