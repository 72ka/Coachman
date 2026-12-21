// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Relay.h"

#include "coachman/Frame.h"

#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

namespace {
constexpr size_t kChunk = 16384; // a multiple of every bulk max-packet size

bool writeAll(int fd, const char *p, size_t n)
{
    while (n) {
        const ssize_t w = ::write(fd, p, n);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        p += w;
        n -= size_t(w);
    }
    return true;
}
} // namespace

Relay::Relay(int carIn, int carOut, int app, std::function<void(const std::string &)> log, size_t packetSize)
    : m_carIn(carIn), m_carOut(carOut), m_app(app), m_packet(packetSize), m_log(std::move(log))
{
}

Relay::~Relay()
{
    stop();
    if (m_a.joinable())
        m_a.join();
    if (m_b.joinable())
        m_b.join();
    ::close(m_app);
}

void Relay::start()
{
    m_a = std::thread(&Relay::carToApp, this);
    m_b = std::thread(&Relay::appToCar, this);
}

void Relay::stop()
{
    ::shutdown(m_app, SHUT_RDWR);
}

void Relay::end(const std::string &why)
{
    if (!m_done.exchange(true) && m_log)
        m_log(why);
    ::shutdown(m_app, SHUT_RDWR); // wakes the other direction if it waits on the app
}

void Relay::carToApp()
{
    char buf[kChunk];
    for (;;) {
        const ssize_t n = ::read(m_carIn, buf, sizeof buf);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            end(n == 0 ? "car closed the link" : std::string("car link: ") + std::strerror(errno));
            return;
        }
        m_fromCar += size_t(n);
        if (!writeAll(m_app, buf, size_t(n))) {
            end("app went away");
            return;
        }
    }
}

void Relay::appToCar()
{
    char buf[kChunk];
    std::vector<uint8_t> pending;
    for (;;) {
        const ssize_t n = ::read(m_app, buf, sizeof buf);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            end("app closed the link");
            return;
        }
        pending.insert(pending.end(), buf, buf + n);
        size_t pos = 0;
        while (const size_t len = coachman::frameLength(pending.data() + pos, pending.size() - pos)) {
            bool ok = writeAll(m_carOut, reinterpret_cast<const char *>(pending.data()) + pos, len);
            if (ok && m_packet && len % m_packet == 0)
                ok = ::write(m_carOut, buf, 0) >= 0;
            if (!ok) {
                end(std::string("writing to the car: ") + std::strerror(errno));
                return;
            }
            pos += len;
            m_toCar += len;
        }
        pending.erase(pending.begin(), pending.begin() + long(pos));
    }
}
