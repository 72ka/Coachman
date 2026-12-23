// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The search by voice, with a pretend Speech Note. Needs a D-Bus session of its own.
#include "CarScreen.h"
#include "VoiceQuery.h"
#include "VoiceSearch.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

#include <cmath>
#include <cstdio>

static int g_failed = 0;
#define CHECK(c) \
    do { \
        if (!(c)) { \
            ++g_failed; \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
        } \
    } while (0)

static bool waitFor(const std::function<bool()> &done, int ms = 5000)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) {
        if (done())
            return true;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    return false;
}

// As its interface in dbus/org.mkiol.Speech.xml says.
class FakeSpeechNote : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mkiol.Speech")
    Q_PROPERTY(int State READ state)
public:
    int state()
    {
        return --busyFor >= 0 ? 2 : m_state;
    }
    int m_state = 3;
    int busyFor = 0;
    int task = 10;
    bool refuses = false;
    QStringList calls;
    QByteArray file;
    QStringList says{QStringLiteral("Find Joe Patti's.")};
    bool answers = true;

    void text()
    {
        for (const QString &s : says) {
            emit SttIntermediateTextDecoded(s.left(5), "en", task);
            emit SttTextDecoded(s, "en", task);
        }
        emit CurrentTaskPropertyChanged(-1);
    }

public slots:
    int SttStartListen(int mode, const QString &lang, const QString &out)
    {
        calls << QStringLiteral("listen %1%2%3").arg(mode).arg(lang, out);
        if (refuses)
            return -1;
        ++task;
        emit CurrentTaskPropertyChanged(task);
        if (answers)
            QTimer::singleShot(150, this, [this] { text(); });
        return task;
    }
    int SttStopListen(int t)
    {
        calls << QStringLiteral("stop");
        QTimer::singleShot(50, this, [this] { text(); });
        return t == task ? 0 : 1;
    }
    int SttTranscribeFile(const QString &path, const QString &lang, const QString &out, const QVariantMap &)
    {
        calls << QStringLiteral("file") + lang + out;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            return -1;
        file = f.readAll();
        ++task;
        QTimer::singleShot(150, this, [this] {
            for (const QString &s : says)
                emit SttTextDecoded(s, "en", task);
            emit SttFileTranscribeFinished(task);
            emit CurrentTaskPropertyChanged(-1);
        });
        return task;
    }
    int Cancel(int t)
    {
        calls << QStringLiteral("cancel");
        return t == task ? 0 : 1;
    }
    int KeepAliveTask(int t)
    {
        calls << QStringLiteral("alive");
        return t == task ? 10000 : 0;
    }

signals:
    void SttIntermediateTextDecoded(const QString &text, const QString &lang, int task);
    void SttTextDecoded(const QString &text, const QString &lang, int task);
    void SttFileTranscribeFinished(int task);
    void CurrentTaskPropertyChanged(int task);
};

struct Outcome
{
    QString text, message, heard;
    int closed = 0;
    void watch(VoiceSearch *v)
    {
        QObject::connect(v, &VoiceSearch::finished, [this](const QString &t) { text = t; });
        QObject::connect(v, &VoiceSearch::failed, [this](const QString &m) { message = m; });
        QObject::connect(v, &VoiceSearch::heard, [this](const QString &t) { heard = t; });
        QObject::connect(v, &VoiceSearch::microphoneClosed, [this] { ++closed; });
        QObject::connect(v, &VoiceSearch::logLine, [](const QString &l) { std::printf("  %s\n", qPrintable(l)); });
    }
    bool over() const { return !text.isEmpty() || !message.isEmpty(); }
    void clear() { *this = Outcome(); }
};

static void testQueries()
{
    const QVariantList places{QVariantMap{{"kind", "home"}, {"name", "250 Brent Lane"}},
                              QVariantMap{{"kind", "recent"}, {"name", "Joe Patti's Seafood"}}};
    using Kind = VoiceQuery::Kind;
    const auto is = [&](const char *spoken, Kind kind, int index, const char *text = "") {
        const VoiceQuery q = VoiceQuery::understand(QString::fromUtf8(spoken), places);
        const bool ok = q.kind == kind && q.index == index && q.text == QString::fromUtf8(text);
        if (!ok)
            std::printf("\"%s\": %d %d \"%s\"\n", spoken, int(q.kind), q.index, qPrintable(q.text));
        CHECK(ok);
    };
    is("", Kind::Nothing, -1);
    is(" [BLANK_AUDIO] ", Kind::Nothing, -1);
    is("(wind blowing) .", Kind::Nothing, -1);
    is("Never mind.", Kind::Cancel, -1);
    is("Cancel", Kind::Cancel, -1);
    is("gas", Kind::Category, 0);
    is("Take me to the nearest gas station, please.", Kind::Category, 0);
    is("Find a gas station near me.", Kind::Category, 0);
    is("food", Kind::Category, 1);
    is("find me somewhere to eat", Kind::Category, 1);
    is("Where's the closest coffee shop?", Kind::Category, 2);
    is("caf\u00e9", Kind::Category, 2);
    is("grocery stores nearby", Kind::Category, 3);
    is("I need a place to park", Kind::Category, 4);
    is("hotels on the way", Kind::Category, 5);
    is("Navigate home.", Kind::Place, 0);
    is("take me home", Kind::Place, 0);
    is("Go to my house", Kind::Place, 0);
    is("drive to work", Kind::Unset, -1, "work");
    is("Directions to Joe Pattis seafood", Kind::Place, 1);
    is("Navigate to 1600 Pennsylvania Avenue.", Kind::Search, -1, "1600 Pennsylvania Avenue");
    is("Okay, take me to Pensacola Beach.", Kind::Search, -1, "Pensacola Beach");
    is("Starbucks near me", Kind::Search, -1, "Starbucks");
    is("Search for hotels in Destin", Kind::Search, -1, "hotels in Destin");
    is("Home Depot", Kind::Search, -1, "Home Depot");
    is("The Next Door Grill", Kind::Search, -1, "The Next Door Grill");
    is("the next gas station", Kind::Category, 0);
    is("Find", Kind::Search, -1, "Find");
    is("Gone Fishing Bait Shop", Kind::Search, -1, "Gone Fishing Bait Shop");
    is("Driveway Street", Kind::Search, -1, "Driveway Street");
}

static coachman::Bytes spoken() // 1 s of quiet, 2 s of voice, 2 s of quiet
{
    coachman::Bytes out;
    for (int i = 0; i < 5 * 16000; ++i) {
        const bool voice = i >= 16000 && i < 48000;
        const int v = int((i * 7919) % 101) - 50 + (voice ? int(4000 * std::sin(i * 0.07)) : 0);
        out.push_back(uint8_t(v));
        out.push_back(uint8_t(v >> 8));
    }
    return out;
}

static void testSearch(FakeSpeechNote &note)
{
    QDBusConnection server = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "note");
    bool offers = false;
    QStringList car;
    VoiceSearch v(QDBusConnection::sessionBus(), {[&] { return offers; }, [&] { car << "open"; }, [&] { car << "close"; }});
    Outcome o;
    o.watch(&v);
    using State = VoiceSearch::State;

    // Speech Note is not installed.
    v.start(true);
    CHECK(v.state() == State::Starting);
    CHECK(waitFor([&] { return o.over(); }));
    CHECK(o.message.contains("Speech Note") && o.closed == 1 && v.state() == State::Idle);

    CHECK(server.registerObject("/", &note, QDBusConnection::ExportAllContents) && server.registerService("org.mkiol.Speech"));
    // Without a language; then busy at first, and listening with the phone's microphone.
    o.clear();
    note.m_state = 1;
    v.start(true);
    CHECK(waitFor([&] { return o.over(); }) && o.message.contains("language"));
    o.clear();
    note.m_state = 3;
    note.busyFor = 2;
    v.start(true);
    CHECK(waitFor([&] { return v.state() == State::Listening; }));
    CHECK(o.closed == 0);
    CHECK(waitFor([&] { return o.over(); }));
    CHECK(o.text == "Find Joe Patti's." && o.message.isEmpty() && o.closed == 1);
    CHECK(note.calls == QStringList{"listen 2"} && car.isEmpty());

    // Nothing said, no model, and too late.
    o.clear();
    note.says.clear();
    v.start(false);
    CHECK(waitFor([&] { return o.over(); }) && o.text.isEmpty() && o.message == "Nothing heard");
    o.clear();
    note.says = QStringList{"gas"};
    note.refuses = true;
    v.start(false);
    CHECK(waitFor([&] { return o.over(); }) && !o.message.isEmpty());
    note.refuses = false;

    // Stopped by hand, kept alive, cancelled.
    o.clear();
    note.calls.clear();
    note.answers = false;
    v.start(false);
    CHECK(waitFor([&] { return v.state() == State::Listening; }));
    CHECK(waitFor([&] { return note.calls.contains("alive"); }));
    v.finishNow();
    CHECK(waitFor([&] { return o.over(); }) && o.text == "gas" && note.calls.contains("stop"));
    o.clear();
    note.calls.clear();
    v.start(false);
    CHECK(waitFor([&] { return v.state() == State::Listening; }));
    v.cancel();
    CHECK(v.state() == State::Idle && o.closed == 1);
    CHECK(waitFor([&] { return note.calls.contains("cancel"); }) && !o.over());
    note.calls.clear();
    v.start(false); // cancelled while the request is on its way
    CHECK(waitFor([&] { return note.calls.contains("listen 2"); }));
    v.cancel();
    CHECK(waitFor([&] { return note.calls.contains("cancel"); }));
    note.answers = true;

    // The car's microphone.
    const coachman::AudioConfig format{16000, 16, 1};
    const coachman::Bytes pcm = spoken();
    offers = true;
    o.clear();
    note.calls.clear();
    note.says = QStringList{"take me to", "Pensacola Beach"};
    v.start(true);
    CHECK(waitFor([&] { return !car.isEmpty(); }));
    v.onCarMicrophone(true, format);
    CHECK(v.state() == State::Starting);
    size_t at = 0;
    for (; at < pcm.size() && v.state() != State::Thinking; at += 640)
        v.onCarSamples(pcm.data() + at, 640);
    CHECK(v.state() == State::Thinking && at < pcm.size() && o.closed == 1);
    CHECK((car == QStringList{"open", "close"}));
    CHECK(waitFor([&] { return o.over(); }) && o.text == "take me to Pensacola Beach");
    CHECK(note.calls == QStringList{"file"} && note.file.startsWith("RIFF") && note.file.size() > int(at) - 640);
    CHECK(QDir(qEnvironmentVariable("XDG_RUNTIME_DIR")).entryList({"coachman-voice*"}).isEmpty());

    // Silent, then refused: the phone's microphone does it, at once the next time.
    o.clear();
    car.clear();
    note.calls.clear();
    v.start(true);
    CHECK(waitFor([&] { return !car.isEmpty(); }));
    v.onCarMicrophone(true, format);
    CHECK(waitFor([&] { return o.over(); }, 8000) && !o.text.isEmpty());
    CHECK((car == QStringList{"open", "close"}) && note.calls == QStringList{"listen 2"});
    o.clear();
    car.clear();
    v.start(true);
    CHECK(waitFor([&] { return o.over(); }) && car.isEmpty());
    v.resetCar();
    o.clear();
    v.start(true);
    CHECK(waitFor([&] { return !car.isEmpty(); }));
    v.onCarMicrophone(false, format);
    CHECK(waitFor([&] { return o.over(); }) && !o.text.isEmpty() && car == QStringList{"open"});
}

static void testScreen(const QDir &out)
{
    QTemporaryDir temp;
    QSettings settings(temp.path() + "/settings.ini", QSettings::IniFormat);
    settings.setValue("map/colours", 2);
    Navigator nav(temp.path() + "/tiles", nullptr, &settings);
    CarScreen screen;
    const QSize size(800, 480);
    screen.setNavigator(&nav);
    screen.setDisplay(size, QSize(0, 0), size);
    using Page = CarScreen::Page;
    using Voice = CarScreen::Voice;
    QImage image(size, QImage::Format_RGB32);
    const auto shot = [&](const char *name) {
        screen.paint(&image);
        CHECK(image.save(out.filePath(name)));
    };
    const auto press = [&](CarScreen::Button b) {
        const QPointF c = screen.buttonRect(b).center();
        screen.touch(CarScreen::Touch::Down, int(c.x()), int(c.y()));
        screen.touch(CarScreen::Touch::Up, int(c.x()), int(c.y()));
    };
    int starts = 0, ends = 0, cancels = 0;
    QObject::connect(&screen, &CarScreen::voiceStart, [&] {
        ++starts;
        screen.setVoice(Voice::Starting);
    });
    QObject::connect(&screen, &CarScreen::voiceFinish, [&] { ++ends; });
    QObject::connect(&screen, &CarScreen::voiceCancel, [&] { ++cancels; });
    nav.setPosition(30.42, -87.21, 6, 90, 20); // while driving

    for (bool bottom : {false, true}) {
        screen.setMenuAtBottom(bottom);
        for (Page page : {Page::Home, Page::Maps, Page::Places, Page::Keyboard, Page::Results}) {
            screen.setPage(page);
            const QRectF r = screen.buttonRect(CarScreen::Speak);
            CHECK(!r.isEmpty());
            for (int b = CarScreen::NavHome; b < CarScreen::Key0 + 40; ++b)
                if (b != CarScreen::Speak && b != CarScreen::OpenMap)
                    CHECK(!screen.buttonRect(CarScreen::Button(b)).intersects(r));
            shot(qPrintable(QStringLiteral("speak-%1%2.png").arg(int(page)).arg(bottom ? "-bottom" : "")));
        }
        starts = ends = cancels = 0;
        screen.setPage(Page::Maps);
        press(CarScreen::Speak);
        CHECK(screen.page() == Page::Voice && starts == 1);
        shot(bottom ? "voice-starting-bottom.png" : "voice-starting.png");
        screen.setVoice(Voice::Listening);
        for (int i = 0; i < 5; ++i)
            screen.setVoiceLevel(0.8);
        shot(bottom ? "voice-listening-bottom.png" : "voice-listening.png");
        screen.setHeard("take me to pensa");
        press(CarScreen::Speak);
        CHECK(ends == 1);
        screen.setVoice(Voice::Thinking);
        shot(bottom ? "voice-thinking-bottom.png" : "voice-thinking.png");
        screen.voiceDone("Take me to Pensacola Beach.");
        CHECK(screen.page() == Page::Results && cancels == 0);
        shot(bottom ? "voice-results-bottom.png" : "voice-results.png");
        press(CarScreen::Speak);
        CHECK(starts == 2);
        screen.voiceFailed("Install Speech Note on the phone first");
        shot(bottom ? "voice-failed-bottom.png" : "voice-failed.png");
        press(CarScreen::Speak);
        CHECK(starts == 3 && screen.page() == Page::Voice);
        press(CarScreen::Back);
        CHECK(cancels == 1 && screen.page() == Page::Results);
        screen.voiceDone("gas"); // too late
        CHECK(screen.page() == Page::Results);
    }

    // The button on the steering wheel, on any page.
    starts = ends = cancels = 0;
    screen.setPage(Page::Music);
    CHECK(screen.key(84, true) && screen.key(84, false) && starts == 1 && screen.page() == Page::Voice);
    screen.setVoice(Voice::Listening);
    CHECK(screen.key(231, true) && ends == 1);
    screen.voiceDone("never mind");
    CHECK(screen.page() == Page::Music && cancels == 0);
    screen.key(84, true);
    screen.voiceDone("the nearest gas station");
    CHECK(screen.page() == Page::Results && nav.searching());
    screen.key(84, true);
    screen.voiceDone("take me home");
    CHECK(screen.page() == Page::Voice);
    nav.save("home", {{"name", "250 Brent Lane"}, {"lat", 30.47}, {"lon", -87.23}});
    press(CarScreen::Speak);
    screen.voiceDone("take me home");
    CHECK(screen.page() == Page::Plan && nav.plan().place == "250 Brent Lane");
    screen.key(84, true);
    screen.setPage(Page::Home);
    CHECK(cancels == 1 && !nav.plan().active);
    CHECK(!CarScreen().key(84, true)); // no map, no search
}

int main(int argc, char **argv)
{
    QTemporaryDir runtime;
    qputenv("XDG_RUNTIME_DIR", runtime.path().toUtf8());
    QGuiApplication app(argc, argv);
    const QDir out(argc > 1 ? argv[1] : ".");
    out.mkpath(".");
    FakeSpeechNote note;
    testQueries();
    testSearch(note);
    testScreen(out);
    std::printf("%d failed\n", g_failed);
    return g_failed ? 1 : 0;
}

#include "test_voicesearch.moc"
