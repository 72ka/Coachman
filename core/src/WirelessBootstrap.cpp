// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "coachman/WirelessBootstrap.h"

#include "coachman/Ids.h"
#include "coachman/Protobuf.h"

namespace coachman {

Bytes WirelessBootstrap::encode(uint16_t id, const Bytes &body)
{
    Bytes out;
    out.reserve(body.size() + 4);
    putU16(out, uint16_t(body.size()));
    putU16(out, id);
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

void WirelessBootstrap::send(uint16_t id, const Bytes &body)
{
    if (m_cb.send)
        m_cb.send(encode(id, body));
}

void WirelessBootstrap::onBytes(const uint8_t *data, size_t size)
{
    append(m_buffer, data, size);
    size_t pos = 0;
    while (m_buffer.size() - pos >= 4) {
        const size_t len = getU16(m_buffer.data() + pos);
        const uint16_t id = getU16(m_buffer.data() + pos + 2);
        if (m_buffer.size() - pos < 4 + len)
            break;
        handle(id, m_buffer.data() + pos + 4, len);
        pos += 4 + len;
    }
    m_buffer.erase(m_buffer.begin(), m_buffer.begin() + long(pos));
}

void WirelessBootstrap::handle(uint16_t id, const uint8_t *body, size_t size)
{
    PbReader r(body, size);
    PbField f;

    switch (id) {
    case WifiMsg::StartRequest:
        while (r.next(f)) {
            if (f.number == 1)
                m_details.headUnitIp = f.asString();
            else if (f.number == 2)
                m_details.headUnitPort = uint16_t(f.varint);
        }
        if (!m_details.headUnitPort)
            m_details.headUnitPort = kWirelessDefaultPort;
        if (m_cb.log)
            m_cb.log("head unit listens on " + m_details.headUnitIp + ":" + std::to_string(m_details.headUnitPort));
        m_haveStart = true;
        send(WifiMsg::InfoRequest, Bytes());
        break;

    case WifiMsg::InfoResponse:
        while (r.next(f)) {
            switch (f.number) {
            case 1: m_details.ssid = f.asString(); break;
            case 2: m_details.key = f.asString(); break;
            case 3: m_details.bssid = f.asString(); break;
            case 4: m_details.securityMode = int(f.varint); break;
            case 5: m_details.accessPointType = int(f.varint); break;
            default: break;
            }
        }
        if (m_cb.log)
            m_cb.log("car Wi-Fi: \"" + m_details.ssid + "\" (" + m_details.bssid + ")");
        m_haveInfo = true;
        break;

    case WifiMsg::VersionRequest: {
        int huMajor = 0, huMinor = 0, channelType = -1;
        while (r.next(f)) {
            if (f.number == 1)
                huMajor = int(f.varint);
            else if (f.number == 2)
                huMinor = int(f.varint);
            else if (f.number == 3)
                channelType = int(f.varint);
        }
        if (m_cb.log)
            m_cb.log("car WPP version " + std::to_string(huMajor) + "." + std::to_string(huMinor)
                     + "; answering 6.1");
        // Strict head units withhold WifiStartRequest until they get a version
        // response, so an unanswered WifiVersionRequest stalls the whole bootstrap.
        // Reply with what the official phone sends: major 6, minor 1, status 0
        // (success, field 4), echoing the car's Wi-Fi channel type if it gave one.
        PbWriter resp;
        resp.int64(1, 6).int64(2, 1).int64(4, 0);
        if (channelType >= 0)
            resp.int64(5, channelType);
        send(WifiMsg::VersionResponse, resp.data());
        // Head units that open with a version request often then go quiet and wait
        // for the phone to ask first. Prompt it with our own (empty) WifiStartRequest;
        // it replies with a WifiStartResponse carrying its AAP server address.
        if (!m_haveStart)
            send(WifiMsg::StartRequest, Bytes());
        return;
    }

    case WifiMsg::StartResponse: {
        // The head unit's answer to the WifiStartRequest we sent after the version
        // exchange: ip_address (1), port (2), status (3).
        std::string ip;
        uint16_t port = 0;
        int status = 0;
        while (r.next(f)) {
            if (f.number == 1)
                ip = f.asString();
            else if (f.number == 2)
                port = uint16_t(f.varint);
            else if (f.number == 3)
                status = int(f.varint);
        }
        if (status != 0) {
            if (m_cb.log)
                m_cb.log("head unit declined our WifiStartRequest (status " + std::to_string(status) + ")");
            return;
        }
        m_details.headUnitIp = ip;
        m_details.headUnitPort = port ? port : kWirelessDefaultPort;
        if (m_cb.log)
            m_cb.log("head unit accepted our start, AAP server " + ip + ":"
                     + std::to_string(m_details.headUnitPort));
        m_haveStart = true;
        send(WifiMsg::InfoRequest, Bytes());
        break;
    }

    case WifiMsg::PingRequest:
        send(WifiMsg::PingResponse, Bytes(body, body + size));
        return;

    default:
        if (m_cb.log)
            m_cb.log("bootstrap message " + std::to_string(id) + " ignored (" + hexDump(body, size) + ")");
        return;
    }

    if (r.error() && m_cb.failed)
        m_cb.failed("malformed bootstrap message " + std::to_string(id));
    else if (m_haveStart && m_haveInfo && !m_reported && m_cb.ready)
        m_cb.ready(m_details);
}

void WirelessBootstrap::reportWifiResult(int status, const std::string &phoneIp)
{
    m_reported = true;
    PbWriter start;
    if (!phoneIp.empty())
        start.string(1, phoneIp);
    start.int64(2, 0).int64(3, status);
    send(WifiMsg::StartResponse, start.data());

    PbWriter connect;
    connect.int64(1, status);
    send(WifiMsg::ConnectStatus, connect.data());
}

} // namespace coachman
