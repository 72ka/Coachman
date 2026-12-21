// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A USB gadget built through configfs (/sys/kernel/config/usb_gadget).
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace gadget {

extern std::string kRoot; // /sys/kernel/config/usb_gadget (tests point it elsewhere)

bool exists(const std::string &path);
bool readFile(const std::string &path, std::string &out);
bool writeFile(const std::string &path, const std::string &value);
std::vector<std::string> listDir(const std::string &path);
std::string firstUdc();
std::string udcState(const std::string &udc);

struct Binding
{
    std::string gadget; // name of the gadget that held the port before us
    std::string udc;
    uint16_t vendor = 0;
    uint16_t product = 0;
};
// The gadget currently bound to a UDC (usb-moded's), if any.
bool currentBinding(Binding &out);

// Tears down a configfs gadget directory by name (unbinds, then removes its
// configs, functions and strings in the order configfs requires).
void remove(const std::string &name);

// The gadget to borrow: the bound one, else g1, else any that is not ownName.
// Empty if there is none.
std::string pickExisting(const std::string &ownName);

// Whether the kernel has a gadget function type ("ffs", "accessory").
bool hasFunction(const std::string &type, std::string &error);

// Turns the USB port into an accessory. If the phone already has a gadget
// (Sailfish's g1), it is reconfigured in place and restored by destroy(),
// rather than a second gadget being created beside it. That matters on Android
// kernels with CONFIG_USB_CONFIGFS_UEVENT:
//   - some allow only one gadget (ENOMEM for the next one);
//   - in others (seen in android12-5.10) android_setup() looks at the *first*
//     gadget ever created, not the bound one. With g1 unbound it swallows every
//     control request, so a second gadget binds fine but never enumerates.
// Removing g1 is no way out: that kernel keeps a pointer to its device.
class Gadget
{
public:
    explicit Gadget(std::string name) : m_name(std::move(name)) {}

    std::string path() const;
    // functionType: "ffs" or "accessory"; instance becomes functions/<type>.<instance>
    bool create(uint16_t vendor, uint16_t product, const std::string &functionType,
                const std::string &instance, const std::string &serial, std::string &error);
    bool setIds(uint16_t vendor, uint16_t product);
    bool bind(const std::string &udc, std::string &error);
    void unbind();
    void destroy();
    const std::string &adopted() const { return m_adopted; } // empty if the gadget is our own

private:
    void setAttribute(const std::string &file, const std::string &value);
    void makeDir(const std::string &dir);

    std::string m_name;
    std::string m_adopted;
    std::string m_function;
    std::string m_config; // "configs/b.1"
    bool m_active = false;
    // What to put back in an adopted gadget; paths are relative to it.
    std::vector<std::pair<std::string, std::string>> m_savedAttributes; // file, value
    std::vector<std::pair<std::string, std::string>> m_savedLinks;      // link, function
    std::vector<std::string> m_madeDirs;
};

} // namespace gadget
