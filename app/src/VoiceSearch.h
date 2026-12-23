// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Turns one spoken request into text with Speech Note (org.mkiol.Speech), which does it on
// the phone, without a network. Either Speech Note listens to the phone's microphone, or
// the car's microphone is recorded here and Speech Note gets the recording.
#pragma once

#include "coachman/VoiceRecorder.h"

#include <QDBusConnection>
#include <QElapsedTimer>
#include <QObject>
#include <QVariantList>

#include <functional>
#include <memory>

class QTimer;

class VoiceSearch : public QObject
{
    Q_OBJECT
public:
    enum class State { Idle, Starting, Listening, Thinking };

    struct CarMicrophone // all required
    {
        std::function<bool()> available;
        std::function<void()> open; // onCarMicrophone follows
        std::function<void()> close;
    };

    VoiceSearch(const QDBusConnection &bus, CarMicrophone car, QObject *parent = nullptr);
    ~VoiceSearch() override;

    State state() const { return m_state; }
    void start(bool preferCarMicrophone);
    void finishNow(); // the speaker is done
    void cancel();

    void onCarMicrophone(bool open, const coachman::AudioConfig &config);
    void onCarSamples(const uint8_t *samples, size_t size);

    void resetCar() { m_carFailed = false; } // another car, or the same one again

signals:
    void stateChanged();
    void microphoneClosed(); // no longer listening: there may be sound again
    void heard(const QString &soFar);
    void level(double level); // 0…1
    void finished(const QString &text);
    void failed(const QString &message);
    void logLine(const QString &line);

private slots:
    void onIntermediate(const QString &text, const QString &lang, int task);
    void onText(const QString &text, const QString &lang, int task);
    void onFileDone(int task);
    void onCurrentTask(int task);
    void onError(int code);
    void onTick();

private:
    void call(const QString &method, const QVariantList &args,
              const std::function<void(bool ok, const QVariant &reply, const QString &error)> &answer);
    void askState();
    void startTask(const QString &method, const QVariantList &args, State next);
    void onReady();
    void listenOnPhone();
    void recognize();
    void setState(State s);
    void closeMicrophone();
    void end();
    void fail(const QString &message, const QString &why);
    void succeed();

    QDBusConnection m_bus;
    CarMicrophone m_car;
    QTimer *m_tick;
    QElapsedTimer m_since; // the start of this state
    QElapsedTimer m_keptAlive;
    State m_state = State::Idle;
    int m_run = 0; // answers to an earlier one are ignored
    bool m_wantsCar = false;
    bool m_carFailed = false; // do not wait for it again; until the next connection
    bool m_usesCar = false;
    bool m_carOpen = false;   // or asked to open
    bool m_microphoneOpen = false;
    bool m_asking = false;    // whether Speech Note is ready
    bool m_ready = false;
    qint64 m_askedMs = 0;
    int m_task = -1;
    bool m_taskEnded = false;
    std::unique_ptr<coachman::VoiceRecorder> m_recorder;
    QString m_file;
    QString m_text;
    QString m_partial;
};
