// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Copies bytes between the USB link to the car and the Coachman app's socket,
// one thread per direction. The USB side may be two endpoint files (FunctionFS)
// or one file (the kernel's /dev/usb_accessory); both directions block.
#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <thread>

class Relay
{
public:
    // carIn: read data from the car; carOut: write data to the car; app: connected socket.
    // The relay does not own carIn/carOut; it owns and closes app.
    // Every Android Auto frame goes to the car as one write, hence one USB transfer, as the
    // official phone does: some head units parse exactly one frame per transfer.
    // packetSize: if non-zero, a frame that is a multiple of it is followed by an empty write
    // (a zero-length packet), without which the car could not tell where the transfer ends.
    Relay(int carIn, int carOut, int app, std::function<void(const std::string &)> log, size_t packetSize = 0);
    ~Relay();

    void start();
    // Shuts the app socket down so the app-side thread ends. The car-side thread ends
    // when its read fails, which happens once the car side is closed or disabled.
    void stop();
    bool finished() const { return m_done.load(); }
    size_t bytesFromCar() const { return m_fromCar.load(); }
    size_t bytesToCar() const { return m_toCar.load(); }

private:
    void carToApp();
    void appToCar();
    void end(const std::string &why);

    int m_carIn;
    int m_carOut;
    int m_app;
    size_t m_packet;
    std::function<void(const std::string &)> m_log;
    std::thread m_a, m_b;
    std::atomic<bool> m_done{false};
    std::atomic<size_t> m_fromCar{0}, m_toCar{0};
};
