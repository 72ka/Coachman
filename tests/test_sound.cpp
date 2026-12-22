// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Takes sound from a real PulseAudio, started by with-pulseaudio.sh.
#include "CarSound.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QProcess>

#include <cstdio>
#include <functional>

static int g_failures = 0;
#define CHECK(x)                                                          \
    do {                                                                  \
        if (!(x)) {                                                       \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);      \
            ++g_failures;                                                 \
        }                                                                 \
    } while (0)

static bool waitFor(const std::function<bool()> &ok, int ms = 6000)
{
    QElapsedTimer t;
    t.start();
    while (!ok() && t.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents | QEventLoop::AllEvents, 20);
    return ok();
}

static void pass(int ms)
{
    waitFor([] { return false; }, ms);
}

static QString pactl(const QStringList &args)
{
    QProcess p;
    p.start(QStringLiteral("pactl"), args);
    p.waitForFinished();
    return QString::fromUtf8(p.readAllStandardOutput());
}

// Which output each stream is on, by the output's name.
static QStringList outputs()
{
    QHash<QString, QString> names;
    for (const QString &line : pactl({"list", "short", "sinks"}).split('\n', QString::SkipEmptyParts))
        names.insert(line.section('\t', 0, 0), line.section('\t', 1, 1));
    QStringList out;
    for (const QString &line : pactl({"list", "short", "sink-inputs"}).split('\n', QString::SkipEmptyParts))
        out << names.value(line.section('\t', 1, 1));
    out.sort();
    return out;
}

// Plays a steady sample value, so what arrives can be checked.
struct Player
{
    QProcess p;
    explicit Player(const QString &role = QString())
    {
        QStringList args{"--playback", "--raw", "--format=s16le", "--rate=48000", "--channels=2",
                         "--device=sink.primary_output", "--latency-msec=50"};
        if (!role.isEmpty())
            args << "--property=media.role=" + role;
        p.start(QStringLiteral("pacat"), args);
        p.waitForStarted();
        p.write(QByteArray(48000 * 4 * 30, 0x11)); // 30 s of 0x1111
    }
    ~Player()
    {
        p.kill();
        p.waitForFinished();
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QString primary = QStringLiteral("sink.primary_output"), car = QStringLiteral("coachman");
    qint64 bytes = 0, loud = 0;
    const auto listen = [&](CarSound &s) {
        QObject::connect(&s, &CarSound::pcm, [&](const QByteArray &b) {
            bytes += b.size();
            for (int i = 0; i + 1 < b.size(); i += 2)
                loud += b[i] == 0x11 && b[i + 1] == 0x11 ? 2 : 0;
        });
        QObject::connect(&s, &CarSound::logLine, [](const QString &l) { std::printf("  %s\n", qPrintable(l)); });
    };

    {
        Player music, call(QStringLiteral("phone"));
        CHECK(waitFor([&] { return outputs() == QStringList({primary, primary}); }));
        CarSound s;
        listen(s);
        s.start(48000, 2);
        CHECK(waitFor([&] { return loud > 48000; }));
        CHECK(s.streams() == 1);
        CHECK(outputs() == QStringList({car, primary})); // the call stays

        // It comes at the speed it plays, whole.
        bytes = loud = 0;
        QElapsedTimer t;
        t.start();
        pass(2000);
        const double expected = t.elapsed() * 192.0;
        std::printf("  %.0f%% of real time, %.1f%% of it music\n", 100 * bytes / expected, 100.0 * loud / bytes);
        CHECK(bytes > expected * 0.9 && bytes < expected * 1.1);
        CHECK(loud > bytes * 0.99);

        // Sailfish's policy takes the music back to the speaker: it returns to the car.
        const QString id = pactl({"list", "short", "sink-inputs"}).section('\t', 0, 0);
        pactl({"move-sink-input", id, primary});
        CHECK(waitFor([&] { return outputs() == QStringList({car, primary}); }));

        // The next song is a new stream.
        Player next;
        CHECK(waitFor([&] { return outputs() == QStringList({car, car, primary}); }));

        s.stop();
        CHECK(outputs() == QStringList({primary, primary, primary})); // none left on sink.null
        CHECK(!pactl({"list", "short", "sinks"}).contains(car));

        s.start(44100, 1); // another car
        CHECK(waitFor([&] { return outputs() == QStringList({car, car, primary}); }));
        s.stopLater(200);
        s.start(44100, 1);
        pass(400);
        CHECK(s.isRunning()); // the car came back in time
        s.stopLater(100);
        CHECK(waitFor([&] { return !s.isRunning(); }));
        CHECK(outputs() == QStringList({primary, primary, primary}));
    }
    {
        // An earlier run crashed: its output is still there, with the music on it.
        const QString pipe = QString::fromLocal8Bit(qgetenv("XDG_RUNTIME_DIR")) + "/coachman-sound";
        pactl({"load-module", "module-pipe-sink", "sink_name=coachman", "file=" + pipe, "format=s16le", "rate=48000",
               "channels=2", "use_system_clock_for_timing=yes"});
        Player music;
        CHECK(waitFor([&] { return outputs() == QStringList({primary}); }));
        pactl({"move-sink-input", pactl({"list", "short", "sink-inputs"}).section('\t', 0, 0), car});
        CarSound s;
        listen(s);
        loud = 0;
        s.start(48000, 2);
        CHECK(waitFor([&] { return loud > 48000; }));
        s.stop();
        CHECK(outputs() == QStringList({primary}));
        CHECK(!pactl({"list", "short", "sinks"}).contains(car));
    }
    std::printf("%d failed\n", g_failures);
    return g_failures ? 1 : 0;
}
