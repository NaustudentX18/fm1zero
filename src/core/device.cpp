#include "device.h"

#include "fwsc.h"

#include <alsa/asoundlib.h>
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fm1 {
namespace {

long long nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

std::string readText(const std::string& path) {
    std::ifstream in(path);
    std::string s;
    std::getline(in, s);
    return trim(s);
}

} // namespace

std::vector<PortInfo> listRawMidiPorts() {
    std::vector<PortInfo> out;
    DIR* dir = opendir("/dev/snd");
    if (!dir) return out;
    std::vector<std::string> paths;
    while (auto* e = readdir(dir)) {
        const std::string n = e->d_name;
        if (n.rfind("midiC", 0) == 0) paths.push_back("/dev/snd/" + n);
    }
    closedir(dir);
    std::sort(paths.begin(), paths.end());
    for (const auto& p : paths) {
        PortInfo info;
        info.devicePath = p;
        info.name = p;
        out.push_back(info);
    }
    return out;
}

AlsaMidiLink::~AlsaMidiLink() { close(); }

bool AlsaMidiLink::open(const std::string& devicePath) {
    close();
    fd_ = ::open(devicePath.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd_ < 0) return false;
    path_ = devicePath;
    rx_.clear();
    return true;
}

void AlsaMidiLink::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

bool AlsaMidiLink::send(const std::vector<uint8_t>& msg) {
    if (fd_ < 0 || msg.empty()) return false;
    size_t off = 0;
    const long long end = nowMs() + 2000;
    while (off < msg.size() && nowMs() < end) {
        const ssize_t n = ::write(fd_, msg.data() + off, msg.size() - off);
        if (n > 0) {
            off += static_cast<size_t>(n);
            continue;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            struct pollfd pfd{fd_, POLLOUT, 0};
            ::poll(&pfd, 1, 20);
            continue;
        }
        if (errno == EINTR) continue;
        return false;
    }
    return off == msg.size();
}

void AlsaMidiLink::drain() {
    if (fd_ < 0) return;
    uint8_t buf[512];
    while (::read(fd_, buf, sizeof(buf)) > 0) {}
    rx_.clear();
}

bool AlsaMidiLink::read(std::vector<uint8_t>& msg, int timeoutMs) {
    if (fd_ < 0) return false;
    const long long end = nowMs() + std::max(0, timeoutMs);
    while (true) {
        // Already have a complete message buffered?
        for (size_t i = 0; i < rx_.size(); ++i) {
            if (rx_[i] == 0xF7 && rx_[0] == 0xF0 && i >= 1) {
                msg.assign(rx_.begin(), rx_.begin() + static_cast<long>(i + 1));
                rx_.erase(rx_.begin(), rx_.begin() + static_cast<long>(i + 1));
                return true;
            }
            if (rx_[0] != 0xF0) {
                rx_.erase(rx_.begin());
                --i;
            }
        }
        const long long left = end - nowMs();
        if (left <= 0) return false;
        struct pollfd pfd{fd_, POLLIN, 0};
        const int pr = ::poll(&pfd, 1, static_cast<int>(std::min<long long>(left, 50)));
        if (pr > 0 && (pfd.revents & POLLIN)) {
            uint8_t buf[1024];
            const ssize_t n = ::read(fd_, buf, sizeof(buf));
            if (n > 0) rx_.insert(rx_.end(), buf, buf + n);
            else if (n < 0 && errno != EAGAIN && errno != EINTR) return false;
        }
    }
}

std::vector<UsbDeviceInfo> scanUsbDevices() {
    std::vector<UsbDeviceInfo> out;
    const std::filesystem::path root("/sys/bus/usb/devices");
    std::error_code ec;
    if (!std::filesystem::exists(root, ec)) return out;
    for (const auto& de : std::filesystem::directory_iterator(root, ec)) {
        const auto vid = readText((de.path() / "idVendor").string());
        const auto pid = readText((de.path() / "idProduct").string());
        if (vid.empty() || pid.empty()) continue;
        UsbDeviceInfo info;
        info.vid = vid;
        info.pid = pid;
        info.product = readText((de.path() / "product").string());
        std::string vlow = vid, plow = pid;
        std::transform(vlow.begin(), vlow.end(), vlow.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        std::transform(plow.begin(), plow.end(), plow.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (vlow == "4c4a" && plow == "8057") info.isFm1Uboot = true;  // WL80UBOOT1.00 ROM download mode
        std::string prod = info.product;
        if (prod.find("WL82") != std::string::npos || prod.find("WL80") != std::string::npos) {
            info.isFm1Disk = true;
            info.isFm1Uboot = true;
        }
        out.push_back(info);
    }
    return out;
}

CheckResult checkDevice(int perPortTimeoutMs) {
    CheckResult res;
    const auto ports = listRawMidiPorts();
    for (const auto& port : ports) {
        AlsaMidiLink link;
        if (!link.open(port.devicePath)) {
            res.notes.push_back("cannot open " + port.devicePath);
            continue;
        }
        Identity id;
        if (askIdentity(link, id, perPortTimeoutMs)) {
            res.found = true;
            res.identity = id;
            res.portName = port.name;
            res.mode = id.loader ? "loader" : "running";
            res.flashJedec = id.flashJedec;
            res.chipSource = id.flashJedec ? "reported" : "unknown";
            return res;
        }
        res.notes.push_back("no FM-1 answer on " + port.devicePath);
    }
    // No MIDI port answered: check for ROM download mode USB device
    for (const auto& u : scanUsbDevices()) {
        if (u.isFm1Uboot) {
            res.found = true;
            res.mode = "download";
            res.chipSource = "unknown";
            res.notes.push_back("FM-1 in ROM download mode (WL80UBOOT): chip can be read by the rescue tool only");
            return res;
        }
    }
    if (ports.empty()) res.notes.push_back("no USB-MIDI device present (plug the FM-1 into the USB-A port with a data cable)");
    return res;
}

} // namespace fm1
