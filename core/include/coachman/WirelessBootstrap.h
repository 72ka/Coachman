// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Phone side of the wireless Android Auto bootstrap, which runs over a
// Bluetooth RFCOMM link (UUID kWirelessUuid) before any video flows.
//
// Each message: u16 length (big-endian, body only) + u16 message id + protobuf body.
//
//   head unit                        phone
//   WifiVersionRequest {version} ->      (optional; strict head units lead with
//                                <-  WifiVersionResponse {ok, phone}  this)
//                                <-  WifiPingRequest, every second
//                                <-  WifiStartRequest {}  (only if the car sends none itself
//   WifiStartResponse {ip, port} ->                        for 5 s; repeated while "not yet")
//   WifiStartRequest {ip, port}  ->
//                                <-  WifiInfoRequest
//   WifiInfoResponse {ssid, key, bssid, security, ap type} ->
//   ... phone joins the car's Wi-Fi ...
//                                <-  WifiStartResponse {ip, port, status}
//                                <-  WifiConnectStatus {status}
//   ... phone opens TCP to ip:port and runs PhoneSession ...
#pragma once

#include "coachman/Bytes.h"

#include <functional>
#include <string>

namespace coachman {

struct WifiDetails
{
    std::string ssid;
    std::string key;
    std::string bssid;
    int securityMode = 0; // 8 = WPA2 personal, 1 = open, ...
    int accessPointType = 0;
    std::string headUnitIp;
    uint16_t headUnitPort = 0;
};

class WirelessBootstrap
{
public:
    struct Callbacks
    {
        std::function<void(const Bytes &)> send;
        std::function<void(const std::string &)> log;
        // Called once the head unit has said where to connect and how to join its Wi-Fi.
        std::function<void(const WifiDetails &)> ready;
        std::function<void(const std::string &)> failed;
    };

    // instanceId: a stable random id for this phone. Google's receiver library ignores
    // most messages from a phone whose version response lacks one.
    explicit WirelessBootstrap(Callbacks callbacks, std::string instanceId = "coachman")
        : m_cb(std::move(callbacks)), m_instanceId(std::move(instanceId)) {}

    // Call once a second for as long as the Bluetooth link is up.
    void tick(int64_t nowMs);

    void onBytes(const uint8_t *data, size_t size);

    // After trying to join the car's Wi-Fi. status 0 = success; negative values follow
    // the protocol's error codes (e.g. -3 wrong credentials, -11 network unavailable).
    void reportWifiResult(int status, const std::string &phoneIp);

    const WifiDetails &details() const { return m_details; }
    static Bytes encode(uint16_t id, const Bytes &body);

private:
    void handle(uint16_t id, const uint8_t *body, size_t size);
    void send(uint16_t id, const Bytes &body);

    Callbacks m_cb;
    std::string m_instanceId;
    Bytes m_buffer;
    WifiDetails m_details;
    bool m_haveStart = false;
    bool m_haveInfo = false;
    bool m_reported = false;
    bool m_versionAnswered = false; // pings start then
    bool m_phoneStarted = false;    // the car answered our WifiStartRequest
    int m_ticks = 0;                // since the version exchange
    int m_startDueAt = -1;          // tick for our next WifiStartRequest, -1 = none
    int m_firstStartAt = -1;
};

} // namespace coachman
