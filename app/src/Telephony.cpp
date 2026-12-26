// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Telephony.h"

#include <QContact>
#include <QContactDetailFilter>
#include <QContactDisplayLabel>
#include <QContactFavorite>
#include <QContactFetchHint>
#include <QContactFilter>
#include <QContactManager>
#include <QContactSortOrder>
#include <QContactName>
#include <QContactPhoneNumber>
#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFileInfo>
#include <QMap>
#include <QPair>
#include <QTimer>
#include <QVector>

QTCONTACTS_USE_NAMESPACE

namespace {
const QString kService = QStringLiteral("org.ofono");
const QString kManager = QStringLiteral("org.ofono.Manager");
const QString kVoiceMgr = QStringLiteral("org.ofono.VoiceCallManager");
const QString kVoiceCall = QStringLiteral("org.ofono.VoiceCall");
const QString kCallVolume = QStringLiteral("org.ofono.CallVolume");

// a(oa{sv}) — a list of (object path, properties) — as oFono returns for GetModems/GetCalls.
QVector<QPair<QString, QVariantMap>> readObjectList(const QDBusMessage &reply)
{
    QVector<QPair<QString, QVariantMap>> out;
    if (reply.arguments().isEmpty())
        return out;
    const QDBusArgument arg = reply.arguments().first().value<QDBusArgument>();
    arg.beginArray();
    while (!arg.atEnd()) {
        arg.beginStructure();
        QDBusObjectPath path;
        QVariantMap props;
        arg >> path >> props;
        arg.endStructure();
        out.append({path.path(), props});
    }
    arg.endArray();
    return out;
}
} // namespace

Telephony::Telephony(QObject *parent)
    : QObject(parent), m_bus(QDBusConnection::systemBus()), m_tick(new QTimer(this))
{
    m_tick->setInterval(1000);
    connect(m_tick, &QTimer::timeout, this, &Telephony::onTick);
    findModem();
}

void Telephony::findModem()
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, QStringLiteral("/"), kManager,
                                                    QStringLiteral("GetModems"));
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage reply = w->reply();
        if (reply.type() == QDBusMessage::ErrorMessage) {
            emit logLine(QStringLiteral("Phone: oFono not reachable: ") + reply.errorMessage());
            return;
        }
        const auto modems = readObjectList(reply);
        if (modems.isEmpty()) {
            emit logLine(QStringLiteral("Phone: no modem"));
            return;
        }
        useModem(modems.first().first); // one modem is the normal case
    });
}

void Telephony::useModem(const QString &modem)
{
    m_modem = modem;
    emit logLine(QStringLiteral("Phone: using modem ") + modem);
    m_bus.connect(kService, modem, kVoiceMgr, QStringLiteral("CallAdded"), this,
                  SLOT(onCallAdded(QDBusObjectPath, QVariantMap)));
    m_bus.connect(kService, modem, kVoiceMgr, QStringLiteral("CallRemoved"), this,
                  SLOT(onCallRemoved(QDBusObjectPath)));
    refreshCalls();
}

void Telephony::refreshCalls()
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, m_modem, kVoiceMgr, QStringLiteral("GetCalls"));
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage reply = w->reply();
        if (reply.type() == QDBusMessage::ErrorMessage)
            return;
        const auto calls = readObjectList(reply);
        if (!calls.isEmpty() && m_call.isEmpty())
            adopt(calls.first().first, calls.first().second);
    });
}

void Telephony::onCallAdded(const QDBusObjectPath &path, const QVariantMap &props)
{
    if (m_call.isEmpty()) // one call at a time is all this screen handles
        adopt(path.path(), props);
}

void Telephony::onCallRemoved(const QDBusObjectPath &path)
{
    if (path.path() == m_call)
        clearCall();
}

void Telephony::adopt(const QString &callPath, const QVariantMap &props)
{
    m_call = callPath;
    m_bus.connect(kService, callPath, kVoiceCall, QStringLiteral("PropertyChanged"), this,
                  SLOT(onCallPropertyChanged(QString, QDBusVariant)));
    applyProps(props);
}

void Telephony::clearCall()
{
    if (!m_call.isEmpty())
        m_bus.disconnect(kService, m_call, kVoiceCall, QStringLiteral("PropertyChanged"), this,
                         SLOT(onCallPropertyChanged(QString, QDBusVariant)));
    m_call.clear();
    m_name.clear();
    m_number.clear();
    m_lookedUp.clear();
    setState(State::None); // stops the timer and emits changed
}

QVector<Telephony::Entry> Telephony::favorites()
{
    QVector<Entry> out;
    if (!m_contacts)
        m_contacts = new QContactManager(QStringLiteral("org.nemomobile.contacts.sqlite"), 0, QMap<QString, QString>{{QStringLiteral("nonprivileged"), QStringLiteral("true")}}, this);
    // Read all contacts and keep the favourites: the backend's favourite filter is
    // unreliable, so decide from the fetched detail instead. A hint keeps it light.
    QContactFetchHint hint;
    hint.setDetailTypesHint(QList<QContactDetail::DetailType>()
                            << QContactName::Type << QContactPhoneNumber::Type
                            << QContactFavorite::Type << QContactDisplayLabel::Type);
    emit logLine(QStringLiteral("Phone: contacts via '%1' (available: %2)")
                     .arg(m_contacts->managerName(), QContactManager::availableManagers().join(QLatin1Char(','))));
    const QList<QContact> all = m_contacts->contacts(QContactFilter(), QList<QContactSortOrder>(), hint);
    if (all.isEmpty()) { // nothing read: show why (error code + whether we can reach the DB)
        emit logLine(QStringLiteral("Phone: no contacts, manager error %1").arg(int(m_contacts->error())));
        for (const QString &home : {QStringLiteral("/home/defaultuser"), QStringLiteral("/home/nemo")}) {
            const QFileInfo priv(home + QStringLiteral("/.local/share/system/privileged/Contacts/qtcontacts-sqlite/contacts.db"));
            const QFileInfo plain(home + QStringLiteral("/.local/share/system/Contacts/qtcontacts-sqlite/contacts.db"));
            if (priv.exists())
                emit logLine(QStringLiteral("Phone: privileged DB readable=%1").arg(priv.isReadable()));
            if (plain.exists())
                emit logLine(QStringLiteral("Phone: non-privileged DB readable=%1").arg(plain.isReadable()));
        }
    }
    for (const QContact &c : all) {
        if (!c.detail<QContactFavorite>().isFavorite())
            continue;
        const QList<QContactPhoneNumber> nums = c.details<QContactPhoneNumber>();
        if (nums.isEmpty())
            continue;
        Entry e;
        e.name = c.detail<QContactDisplayLabel>().label();
        if (e.name.isEmpty()) {
            const QContactName n = c.detail<QContactName>();
            e.name = (n.firstName() + QLatin1Char(' ') + n.lastName()).trimmed();
        }
        e.number = nums.first().number();
        if (e.name.isEmpty())
            e.name = e.number;
        out.append(e);
    }
    emit logLine(QStringLiteral("Phone: %1 of %2 contacts are favourites with a number")
                     .arg(out.size()).arg(all.size()));
    return out;
}

void Telephony::dial(const QString &number)
{
    if (m_modem.isEmpty() || number.isEmpty())
        return;
    emit logLine(QStringLiteral("Phone: dialing ") + number);
    QDBusMessage m = QDBusMessage::createMethodCall(kService, m_modem, kVoiceMgr, QStringLiteral("Dial"));
    m << number << QString(); // number, default caller-id
    m_bus.asyncCall(m);
}

QString Telephony::contactName(const QString &number)
{
    if (number.isEmpty())
        return QString();
    if (!m_contacts)
        m_contacts = new QContactManager(QStringLiteral("org.nemomobile.contacts.sqlite"), 0, QMap<QString, QString>{{QStringLiteral("nonprivileged"), QStringLiteral("true")}}, this);
    QContactDetailFilter f;
    f.setDetailType(QContactPhoneNumber::Type, QContactPhoneNumber::FieldNumber);
    f.setValue(number);
    f.setMatchFlags(QContactFilter::MatchPhoneNumber); // tolerant of spacing and country code
    const QList<QContact> hits = m_contacts->contacts(f);
    if (hits.isEmpty())
        return QString();
    QString label = hits.first().detail<QContactDisplayLabel>().label();
    if (label.isEmpty()) {
        const QContactName n = hits.first().detail<QContactName>();
        label = (n.firstName() + QLatin1Char(' ') + n.lastName()).trimmed();
    }
    return label;
}

void Telephony::applyProps(const QVariantMap &props)
{
    if (props.contains(QStringLiteral("LineIdentification")))
        m_number = props.value(QStringLiteral("LineIdentification")).toString();
    if (props.contains(QStringLiteral("Name")))
        m_name = props.value(QStringLiteral("Name")).toString();
    // The network rarely sends a name; fill it from the phone's contacts, once per number.
    if (m_name.isEmpty() && !m_number.isEmpty() && m_number != m_lookedUp) {
        m_lookedUp = m_number;
        const QString found = contactName(m_number);
        if (!found.isEmpty())
            m_name = found;
    }
    const QString s = props.value(QStringLiteral("State")).toString();
    State next = m_state;
    if (s == QLatin1String("incoming") || s == QLatin1String("waiting"))
        next = State::Incoming;
    else if (s == QLatin1String("dialing") || s == QLatin1String("alerting"))
        next = State::Dialing;
    else if (s == QLatin1String("active") || s == QLatin1String("held"))
        next = State::Active;
    else if (s == QLatin1String("disconnected"))
        next = State::None;
    if (!s.isEmpty())
        setState(next);
    else
        emit changed(); // name/number only
}

void Telephony::onCallPropertyChanged(const QString &name, const QDBusVariant &value)
{
    if (name == QLatin1String("State"))
        applyProps({{QStringLiteral("State"), value.variant()}});
    else if (name == QLatin1String("LineIdentification")) {
        m_number = value.variant().toString();
        emit changed();
    } else if (name == QLatin1String("Name")) {
        m_name = value.variant().toString();
        emit changed();
    }
}

void Telephony::setState(State s)
{
    if (s == m_state) {
        emit changed(); // name/number may still have changed
        return;
    }
    m_state = s;
    if (s == State::Active) {
        m_seconds = 0;
        m_tick->start();
    } else {
        m_tick->stop();
        if (s == State::None) {
            m_seconds = 0;
            m_muted = false;
        }
    }
    emit changed();
}

void Telephony::onTick()
{
    ++m_seconds;
    emit ticked();
}

void Telephony::answer()
{
    if (m_call.isEmpty())
        return;
    m_bus.asyncCall(QDBusMessage::createMethodCall(kService, m_call, kVoiceCall, QStringLiteral("Answer")));
}

void Telephony::hangup()
{
    if (m_call.isEmpty())
        return;
    m_bus.asyncCall(QDBusMessage::createMethodCall(kService, m_call, kVoiceCall, QStringLiteral("Hangup")));
}

void Telephony::toggleMute()
{
    if (m_modem.isEmpty())
        return;
    const bool next = !m_muted;
    QDBusMessage m = QDBusMessage::createMethodCall(kService, m_modem, kCallVolume, QStringLiteral("SetProperty"));
    m << QStringLiteral("Muted") << QVariant::fromValue(QDBusVariant(next));
    m_bus.asyncCall(m);
    m_muted = next; // optimistic; a PropertyChanged would confirm it
    emit changed();
}
