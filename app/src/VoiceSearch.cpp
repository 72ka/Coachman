// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "VoiceSearch.h"

#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QFile>
#include <QStandardPaths>
#include <QTimer>

namespace {
const QString kService = QStringLiteral("org.mkiol.Speech");
const QString kPath = QStringLiteral("/");

// Speech Note's State property.
constexpr int kUnknown = 0;
constexpr int kNotConfigured = 1;
constexpr int kBusy = 2;

constexpr int kReadyMs = 20000;     // it may have to be started first
constexpr int kCarMs = 3500;        // for the car's microphone to send something
constexpr int kListenMs = 25000;    // Speech Note itself gives up after 10 seconds of silence
constexpr int kThinkMs = 45000;     // the first time it also loads its model
constexpr int kKeepAliveMs = 3000;  // it drops a task after 10 seconds without a sign of us
constexpr int kLastWordsMs = 500;   // text may follow the end of the task
constexpr int kOneSentence = 2; // a mode of listening
} // namespace

VoiceSearch::VoiceSearch(const QDBusConnection &bus, CarMicrophone car, QObject *parent)
    : QObject(parent), m_bus(bus), m_car(std::move(car)), m_tick(new QTimer(this))
{
    m_tick->setInterval(100);
    connect(m_tick, &QTimer::timeout, this, &VoiceSearch::onTick);
    const auto listen = [this](const char *signal, const char *slot) {
        m_bus.connect(kService, kPath, kService, QLatin1String(signal), this, slot);
    };
    listen("SttIntermediateTextDecoded", SLOT(onIntermediate(QString, QString, int)));
    listen("SttTextDecoded", SLOT(onText(QString, QString, int)));
    listen("SttFileTranscribeFinished", SLOT(onFileDone(int)));
    listen("CurrentTaskPropertyChanged", SLOT(onCurrentTask(int)));
    listen("ErrorOccured", SLOT(onError(int)));
}

VoiceSearch::~VoiceSearch()
{
    if (!m_file.isEmpty())
        QFile::remove(m_file);
}

void VoiceSearch::call(const QString &method, const QVariantList &args,
                       const std::function<void(bool, const QVariant &, const QString &)> &answer)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kService, method);
    m.setArguments(args);
    if (method == QLatin1String("Get"))
        m = QDBusMessage::createMethodCall(kService, kPath, QStringLiteral("org.freedesktop.DBus.Properties"), method)
            << kService << args.value(0);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(m, kReadyMs), this);
    const int run = m_run;
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, run, answer] {
        watcher->deleteLater();
        const QDBusMessage reply = watcher->reply();
        if (run != m_run || !answer)
            return;
        if (reply.type() == QDBusMessage::ErrorMessage) {
            answer(false, QVariant(), reply.errorName() + QStringLiteral(": ") + reply.errorMessage());
            return;
        }
        QVariant value = reply.arguments().value(0);
        if (value.userType() == qMetaTypeId<QDBusVariant>())
            value = value.value<QDBusVariant>().variant();
        answer(true, value, QString());
    });
}

void VoiceSearch::setState(State s)
{
    m_since.start();
    if (s == m_state)
        return;
    m_state = s;
    emit stateChanged();
}

void VoiceSearch::start(bool preferCarMicrophone)
{
    if (m_state != State::Idle)
        return;
    ++m_run;
    m_wantsCar = preferCarMicrophone && !m_carFailed && m_car.available();
    m_usesCar = m_carOpen = false;
    m_microphoneOpen = true; // from now on the caller keeps the sound down
    m_task = -1;
    m_taskEnded = false;
    m_asking = m_ready = false;
    m_text.clear();
    m_partial.clear();
    m_recorder.reset();
    setState(State::Starting);
    m_tick->start();
    askState();
}

// Asking for this also starts Speech Note's service, if it is installed.
void VoiceSearch::askState()
{
    m_asking = true;
    m_askedMs = m_since.elapsed();
    call(QStringLiteral("Get"), {QStringLiteral("State")}, [this](bool ok, const QVariant &reply, const QString &error) {
        m_asking = false;
        if (!ok) {
            fail(tr("Install Speech Note on the phone first"), error);
            return;
        }
        const int state = reply.toInt();
        if (state == kNotConfigured)
            fail(tr("Download a language in Speech Note first"), QStringLiteral("it has no models"));
        else if (state != kUnknown && state != kBusy)
            onReady();
        // or else onTick asks again
    });
}

void VoiceSearch::onReady()
{
    m_ready = true;
    if (!m_wantsCar) {
        listenOnPhone();
        return;
    }
    m_usesCar = m_carOpen = true;
    m_since.start();
    m_car.open();
}

void VoiceSearch::listenOnPhone()
{
    m_usesCar = false;
    m_since.start();
    // An empty language is the one chosen in Speech Note.
    startTask(QStringLiteral("SttStartListen"), {kOneSentence, QString(), QString()}, State::Listening);
}

void VoiceSearch::startTask(const QString &method, const QVariantList &args, State next)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kService, method);
    m.setArguments(args);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(m, kReadyMs), this);
    const int run = m_run;
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, run, next] {
        watcher->deleteLater();
        const QDBusMessage reply = watcher->reply();
        const bool ok = reply.type() != QDBusMessage::ErrorMessage;
        const int task = ok ? reply.arguments().value(0, -1).toInt() : -1;
        if (run != m_run) {
            if (task >= 0) // cancelled before it began
                call(QStringLiteral("Cancel"), {task}, nullptr);
        } else if (task < 0) {
            fail(tr("Speech Note could not listen"),
                 ok ? QStringLiteral("no task; has it a speech-to-text model?") : reply.errorName() + QStringLiteral(": ") + reply.errorMessage());
        } else {
            m_task = task;
            m_taskEnded = false;
            m_keptAlive.start();
            setState(next);
        }
    });
}

void VoiceSearch::onCarMicrophone(bool open, const coachman::AudioConfig &config)
{
    if (!m_carOpen || m_state != State::Starting)
        return;
    if (open) {
        m_recorder.reset(new coachman::VoiceRecorder(config));
        return; // it counts once it sends something
    }
    m_carOpen = false;
    m_carFailed = true;
    emit logLine(QStringLiteral("Voice: the car does not lend its microphone; using the phone's"));
    listenOnPhone();
}

void VoiceSearch::onCarSamples(const uint8_t *samples, size_t size)
{
    using Recorder = coachman::VoiceRecorder;
    if (!m_recorder || !m_carOpen)
        return;
    if (m_state == State::Starting)
        setState(State::Listening);
    if (m_state != State::Listening)
        return;
    const Recorder::State s = m_recorder->feed(samples, size);
    emit level(m_recorder->level());
    if (s == Recorder::State::Done)
        recognize();
    else if (s == Recorder::State::Nothing)
        fail(tr("Nothing heard"), QStringLiteral("no voice in %1 s from the car").arg(m_recorder->seconds(), 0, 'f', 1));
}

void VoiceSearch::recognize()
{
    const coachman::Bytes wav = m_recorder->wav();
    emit logLine(QStringLiteral("Voice: %1 s recorded in the car").arg(m_recorder->seconds(), 0, 'f', 1));
    m_recorder.reset();
    // In memory, if the system has such a place, and gone as soon as it is read.
    QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (dir.isEmpty())
        dir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    m_file = dir + QStringLiteral("/coachman-voice.wav");
    QFile::remove(m_file);
    QFile f(m_file);
    const bool written = f.open(QIODevice::WriteOnly) && f.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
                         && f.write(reinterpret_cast<const char *>(wav.data()), qint64(wav.size())) == qint64(wav.size());
    f.close();
    if (!written) {
        fail(tr("Speech Note could not listen"), m_file + QStringLiteral(": ") + f.errorString());
        return;
    }
    setState(State::Thinking);
    closeMicrophone();
    startTask(QStringLiteral("SttTranscribeFile"), {m_file, QString(), QString(), QVariantMap()}, State::Thinking);
}

void VoiceSearch::finishNow()
{
    if (m_state != State::Listening)
        return;
    if (m_usesCar) {
        if (m_recorder && m_recorder->finish() == coachman::VoiceRecorder::State::Done)
            recognize();
        else
            fail(tr("Nothing heard"), QStringLiteral("stopped at once"));
        return;
    }
    call(QStringLiteral("SttStopListen"), {m_task}, nullptr);
    setState(State::Thinking);
}

void VoiceSearch::cancel()
{
    if (m_state == State::Idle)
        return;
    emit logLine(QStringLiteral("Voice: cancelled"));
    end();
}

void VoiceSearch::closeMicrophone()
{
    if (m_carOpen) {
        m_carOpen = false;
        m_car.close();
    }
    if (m_microphoneOpen) {
        m_microphoneOpen = false;
        emit microphoneClosed();
    }
}

void VoiceSearch::end()
{
    const int task = m_task;
    const bool running = m_task >= 0 && !m_taskEnded;
    ++m_run;
    m_task = -1;
    m_tick->stop();
    m_recorder.reset();
    if (running)
        call(QStringLiteral("Cancel"), {task}, nullptr);
    if (!m_file.isEmpty())
        QFile::remove(m_file);
    m_file.clear();
    closeMicrophone();
    setState(State::Idle);
}

void VoiceSearch::fail(const QString &message, const QString &why)
{
    emit logLine(QStringLiteral("Voice: %1 (%2)").arg(message, why));
    end();
    emit failed(message);
}

void VoiceSearch::succeed()
{
    const QString text = m_text.simplified();
    if (text.isEmpty()) {
        fail(tr("Nothing understood"), QStringLiteral("Speech Note gave no text"));
        return;
    }
    emit logLine(QStringLiteral("Voice: understood %1 characters").arg(text.size())); // the log may be shared
    m_taskEnded = true; // or about to
    end();
    emit finished(text);
}

void VoiceSearch::onIntermediate(const QString &text, const QString &, int task)
{
    if (task != m_task || m_state == State::Idle || text.isEmpty())
        return;
    m_partial = text;
    emit heard((m_text + QLatin1Char(' ') + text).simplified());
}

void VoiceSearch::onText(const QString &text, const QString &, int task)
{
    if (task != m_task || m_state == State::Idle)
        return;
    m_text += QLatin1Char(' ') + text;
    m_partial.clear();
    emit heard(m_text.simplified());
    if (!m_usesCar)
        succeed(); // one sentence is all there is
}

void VoiceSearch::onFileDone(int task)
{
    if (task != m_task || m_state != State::Thinking || !m_usesCar)
        return;
    m_taskEnded = true;
    succeed();
}

void VoiceSearch::onCurrentTask(int task)
{
    if (m_task < 0 || task == m_task || m_state == State::Idle || m_taskEnded)
        return;
    m_taskEnded = true; // onTick sees to it, if no more text comes
    m_since.start();
}

void VoiceSearch::onError(int code)
{
    if (m_state == State::Idle || (m_task < 0 && m_state == State::Listening))
        return;
    fail(code == 1 ? tr("Speech Note cannot use the microphone") : tr("Speech Note could not listen"),
         QStringLiteral("its error %1").arg(code));
}

void VoiceSearch::onTick()
{
    const qint64 ms = m_since.elapsed();
    if (m_task >= 0 && !m_taskEnded && m_keptAlive.elapsed() >= kKeepAliveMs) {
        m_keptAlive.start();
        call(QStringLiteral("KeepAliveTask"), {m_task}, nullptr);
    }
    if (m_taskEnded && ms >= kLastWordsMs) {
        if (m_text.isEmpty())
            m_text = m_partial;
        if (m_text.simplified().isEmpty())
            fail(tr("Nothing heard"), QStringLiteral("Speech Note stopped without text"));
        else
            succeed();
        return;
    }
    switch (m_state) {
    case State::Idle:
        break;
    case State::Starting:
        if (m_usesCar && ms >= kCarMs) {
            emit logLine(QStringLiteral("Voice: nothing comes from the car's microphone; using the phone's"));
            m_carFailed = true;
            m_recorder.reset();
            if (m_carOpen) {
                m_carOpen = false;
                m_car.close();
            }
            listenOnPhone();
        } else if (!m_ready && ms >= kReadyMs) {
            fail(tr("Speech Note does not answer"), QStringLiteral("not ready in time"));
        } else if (!m_ready && !m_asking && ms - m_askedMs >= 400) {
            askState();
        }
        break;
    case State::Listening:
        if (ms >= kListenMs)
            fail(tr("Nothing heard"), QStringLiteral("too long"));
        break;
    case State::Thinking:
        if (ms >= kThinkMs)
            fail(tr("That took too long"), QStringLiteral("no text in time"));
        break;
    }
}
