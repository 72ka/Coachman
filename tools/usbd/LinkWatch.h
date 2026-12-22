// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Decides which USB identity to show the car, and when to try the other one: some
// cars accept the phone as a USB device and then say nothing at all.
#pragma once

#include <cstddef>
#include <cstdint>

class LinkWatch
{
public:
    enum class Action {
        None,
        Retry,    // silent car: reconnect; accessoryIds() is already the one to use
        GiveUp,   // silent after every retry: reported once per plug-in
        Unplugged // the cable is out: start over with the preferred identity
    };

    static constexpr int kMaxRetries = 3;
    static constexpr int64_t kAccessorySilenceMs = 12000;
    // As a plain phone, the car may first ask its driver whether to use Android Auto.
    static constexpr int64_t kPhoneSilenceMs = 30000;
    static constexpr int64_t kUnpluggedMs = 5000; // longer than a reconnect takes

    // canSwitch: we can appear as a phone and answer the car's accessory requests.
    void enable(bool phoneFirst, bool canSwitch)
    {
        *this = LinkWatch();
        m_canSwitch = canSwitch;
        m_phoneFirst = phoneFirst && canSwitch;
        m_accessory = !m_phoneFirst;
    }

    bool accessoryIds() const { return m_accessory; }
    int retries() const { return m_retries; }

    // The car asked for accessory mode.
    void accessoryRequested()
    {
        m_accessory = true;
        linkLost();
    }

    void linkLost() { m_silentSince = -1; }

    // The app ended the link while the car was still there.
    void sessionEnded(bool heardCar)
    {
        if (heardCar)
            m_accessory = !m_phoneFirst;
        linkLost();
    }

    // relaying: the app is connected to the car's endpoints. bytesFromCar: on this link.
    Action poll(int64_t nowMs, bool attached, bool relaying, size_t bytesFromCar)
    {
        if (attached) {
            m_detachedSince = -1;
            m_wasAttached = true;
        } else if (m_wasAttached) {
            if (m_detachedSince < 0)
                m_detachedSince = nowMs;
            if (nowMs - m_detachedSince >= kUnpluggedMs) {
                m_wasAttached = false;
                m_detachedSince = -1;
                m_retries = 0;
                m_gaveUp = false;
                m_accessory = !m_phoneFirst;
                linkLost();
                return Action::Unplugged;
            }
        }

        if (!attached || !relaying) {
            m_silentSince = -1;
            return Action::None;
        }
        if (bytesFromCar) {
            m_silentSince = -1;
            m_retries = 0;
            m_gaveUp = false;
            return Action::None;
        }
        if (m_silentSince < 0)
            m_silentSince = nowMs;
        if (m_gaveUp || nowMs - m_silentSince < (m_accessory ? kAccessorySilenceMs : kPhoneSilenceMs))
            return Action::None;
        if (m_retries >= kMaxRetries) {
            m_gaveUp = true;
            return Action::GiveUp;
        }
        ++m_retries;
        if (m_canSwitch)
            m_accessory = !m_accessory;
        linkLost();
        return Action::Retry;
    }

private:
    bool m_canSwitch = false;
    bool m_phoneFirst = false;
    bool m_accessory = true;
    bool m_wasAttached = false;
    bool m_gaveUp = false;
    int m_retries = 0;
    int64_t m_silentSince = -1;
    int64_t m_detachedSince = -1;
};
