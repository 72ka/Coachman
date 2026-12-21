// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Gadget.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace gadget {

std::string kRoot = "/sys/kernel/config/usb_gadget";

bool exists(const std::string &path)
{
    struct stat st;
    return ::stat(path.c_str(), &st) == 0;
}

bool readFile(const std::string &path, std::string &out)
{
    out.clear();
    const int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0)
        return false;
    char buf[4096];
    ssize_t n;
    while ((n = ::read(fd, buf, sizeof buf)) > 0)
        out.append(buf, size_t(n));
    ::close(fd);
    while (!out.empty() && (out.back() == '\n' || out.back() == ' '))
        out.pop_back();
    return true;
}

bool writeFile(const std::string &path, const std::string &value)
{
    const int fd = ::open(path.c_str(), O_WRONLY);
    if (fd < 0)
        return false;
    const std::string v = value.empty() ? std::string("\n") : value;
    const bool ok = ::write(fd, v.data(), v.size()) == ssize_t(v.size());
    ::close(fd);
    return ok;
}

std::vector<std::string> listDir(const std::string &path)
{
    std::vector<std::string> out;
    DIR *d = ::opendir(path.c_str());
    if (!d)
        return out;
    while (dirent *e = ::readdir(d)) {
        if (std::strcmp(e->d_name, ".") && std::strcmp(e->d_name, ".."))
            out.push_back(e->d_name);
    }
    ::closedir(d);
    return out;
}

std::string firstUdc()
{
    const auto udcs = listDir("/sys/class/udc");
    return udcs.empty() ? std::string() : udcs.front();
}

std::string udcState(const std::string &udc)
{
    std::string s;
    readFile("/sys/class/udc/" + udc + "/state", s);
    return s;
}

static uint16_t readHex(const std::string &path)
{
    std::string s;
    if (!readFile(path, s) || s.empty())
        return 0;
    return uint16_t(std::strtoul(s.c_str(), nullptr, 0));
}

bool currentBinding(Binding &out)
{
    for (const auto &g : listDir(kRoot)) {
        std::string udc;
        const std::string base = kRoot + "/" + g;
        if (readFile(base + "/UDC", udc) && !udc.empty()) {
            out.gadget = g;
            out.udc = udc;
            out.vendor = readHex(base + "/idVendor");
            out.product = readHex(base + "/idProduct");
            return true;
        }
    }
    return false;
}

static std::string hex4(uint16_t v)
{
    char buf[8];
    std::snprintf(buf, sizeof buf, "0x%04x", v);
    return buf;
}

std::string Gadget::path() const
{
    return kRoot + "/" + (m_adopted.empty() ? m_name : m_adopted);
}

std::string pickExisting(const std::string &ownName)
{
    Binding bound;
    if (currentBinding(bound) && bound.gadget != ownName)
        return bound.gadget;
    const auto all = listDir(kRoot);
    for (const auto &g : all)
        if (g == "g1") // the name Android and usb-moded both use
            return g;
    for (const auto &g : all)
        if (g != ownName)
            return g;
    return std::string();
}

static bool isLink(const std::string &path)
{
    struct stat st;
    return ::lstat(path.c_str(), &st) == 0 && S_ISLNK(st.st_mode);
}

void Gadget::setAttribute(const std::string &file, const std::string &value)
{
    if (!m_adopted.empty()) {
        std::string old;
        if (readFile(path() + "/" + file, old))
            m_savedAttributes.push_back({file, old});
    }
    writeFile(path() + "/" + file, value);
}

void Gadget::makeDir(const std::string &dir)
{
    if (::mkdir((path() + "/" + dir).c_str(), 0755) == 0)
        m_madeDirs.push_back(dir);
}

bool Gadget::create(uint16_t vendor, uint16_t product, const std::string &functionType,
                    const std::string &instance, const std::string &serial, std::string &error)
{
    destroy();
    remove(m_name); // a leftover from a crash or an older version
    m_adopted = pickExisting(m_name);
    if (m_adopted.empty() && ::mkdir(path().c_str(), 0755) != 0 && errno != EEXIST) {
        error = "mkdir " + path() + ": " + std::strerror(errno);
        return false;
    }
    m_active = true;
    const std::string p = path();
    auto fail = [&](const std::string &what) {
        error = what + ": " + std::strerror(errno);
        destroy();
        return false;
    };

    // Functions can only be linked and unlinked while the gadget is unbound.
    std::string udc;
    if (readFile(p + "/UDC", udc) && !udc.empty() && !writeFile(p + "/UDC", ""))
        return fail("unbinding " + p);

    // Take every existing function out of the configurations; destroy() puts them back.
    m_config.clear();
    for (const auto &cfg : listDir(p + "/configs")) {
        const std::string cdir = "configs/" + cfg;
        if (m_config.empty() || cdir < m_config)
            m_config = cdir;
        for (const auto &e : listDir(p + "/" + cdir)) {
            const std::string link = p + "/" + cdir + "/" + e;
            char target[512];
            ssize_t n;
            if (!isLink(link) || (n = ::readlink(link.c_str(), target, sizeof target)) <= 0)
                continue;
            std::string fn(target, size_t(n));
            fn = fn.substr(fn.rfind('/') + 1);
            if (::unlink(link.c_str()) != 0)
                return fail("unlinking " + link);
            if (fn == "ffs." + instance || fn == "accessory." + instance)
                ::rmdir((p + "/functions/" + fn).c_str()); // ours, left by a crash
            else
                m_savedLinks.push_back({cdir + "/" + e, fn});
        }
    }
    if (m_config.empty()) {
        m_config = "configs/c.1";
        makeDir(m_config);
        if (!exists(p + "/" + m_config))
            return fail("mkdir config");
    }

    setAttribute("idVendor", hex4(vendor));
    setAttribute("idProduct", hex4(product));
    if (readHex(p + "/idVendor") != vendor || readHex(p + "/idProduct") != product)
        return fail("writing USB ids");
    setAttribute("bcdUSB", "0x0200");
    setAttribute("bcdDevice", "0x0100");
    for (const char *f : {"bDeviceClass", "bDeviceSubClass", "bDeviceProtocol"})
        setAttribute(f, "0x00");
    makeDir("strings/0x409");
    setAttribute("strings/0x409/manufacturer", "Coachman");
    setAttribute("strings/0x409/product", "Sailfish OS (Android Auto)");
    setAttribute("strings/0x409/serialnumber", serial);
    makeDir(m_config + "/strings/0x409");
    setAttribute(m_config + "/strings/0x409/configuration", "Android Auto");
    setAttribute(m_config + "/MaxPower", "500");

    m_function = functionType + "." + instance;
    const std::string fn = p + "/functions/" + m_function;
    if (::mkdir(fn.c_str(), 0755) != 0 && errno != EEXIST)
        return fail("creating the '" + functionType + "' gadget function");
    if (::symlink(fn.c_str(), (p + "/" + m_config + "/" + m_function).c_str()) != 0 && errno != EEXIST)
        return fail("linking the function");
    return true;
}

bool Gadget::setIds(uint16_t vendor, uint16_t product)
{
    return writeFile(path() + "/idVendor", hex4(vendor)) && writeFile(path() + "/idProduct", hex4(product));
}

bool Gadget::bind(const std::string &udc, std::string &error)
{
    if (!writeFile(path() + "/UDC", udc)) {
        error = "binding to " + udc + ": " + std::strerror(errno);
        return false;
    }
    return true;
}

void Gadget::unbind()
{
    if (m_active)
        writeFile(path() + "/UDC", "");
}

void remove(const std::string &name)
{
    const std::string p = kRoot + "/" + name;
    if (!exists(p))
        return;
    writeFile(p + "/UDC", ""); // unbind, harmless if already unbound
    // configfs wants things removed in reverse order of creation.
    for (const auto &cfg : listDir(p + "/configs")) {
        const std::string cdir = p + "/configs/" + cfg;
        for (const auto &e : listDir(cdir)) {
            const std::string link = cdir + "/" + e;
            struct stat st;
            if (::lstat(link.c_str(), &st) == 0 && S_ISLNK(st.st_mode))
                ::unlink(link.c_str());
        }
        for (const auto &lang : listDir(cdir + "/strings"))
            ::rmdir((cdir + "/strings/" + lang).c_str());
        ::rmdir(cdir.c_str());
    }
    for (const auto &f : listDir(p + "/functions"))
        ::rmdir((p + "/functions/" + f).c_str());
    for (const auto &lang : listDir(p + "/strings"))
        ::rmdir((p + "/strings/" + lang).c_str());
    ::rmdir(p.c_str());
}

bool hasFunction(const std::string &type, std::string &error)
{
    std::string base = pickExisting("");
    const bool temporary = base.empty();
    if (temporary)
        base = "coachman-probe";
    base = kRoot + "/" + base;
    if (temporary && ::mkdir(base.c_str(), 0755) != 0) {
        error = std::string("creating a gadget: ") + std::strerror(errno);
        return false;
    }
    const std::string fn = base + "/functions/" + type + ".coachman-probe";
    const bool ok = ::mkdir(fn.c_str(), 0755) == 0;
    if (ok)
        ::rmdir(fn.c_str());
    else
        error = std::strerror(errno);
    if (temporary)
        ::rmdir(base.c_str());
    return ok;
}

void Gadget::destroy()
{
    if (!m_active)
        return;
    m_active = false;
    if (m_adopted.empty()) {
        remove(m_name);
    } else {
        const std::string p = path();
        writeFile(p + "/UDC", "");
        if (!m_function.empty()) {
            ::unlink((p + "/" + m_config + "/" + m_function).c_str());
            ::rmdir((p + "/functions/" + m_function).c_str());
        }
        for (auto a = m_savedAttributes.rbegin(); a != m_savedAttributes.rend(); ++a)
            writeFile(p + "/" + a->first, a->second);
        for (auto d = m_madeDirs.rbegin(); d != m_madeDirs.rend(); ++d)
            ::rmdir((p + "/" + *d).c_str());
        for (const auto &l : m_savedLinks) {
            const int r = ::symlink((p + "/functions/" + l.second).c_str(), (p + "/" + l.first).c_str());
            static_cast<void>(r); // usb-moded relinks what it needs anyway
        }
    }
    m_adopted.clear();
    m_function.clear();
    m_config.clear();
    m_savedAttributes.clear();
    m_madeDirs.clear();
    m_savedLinks.clear();
}

} // namespace gadget
