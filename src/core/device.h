#pragma once
// Device discovery/checker: ALSA rawmidi probe of FM-1 identity, USB descriptor scan.

#include "fm1_sysex.h"
#include "paths.h"

#include <string>
#include <vector>

namespace fm1 {

struct PortInfo {
    std::string name;        // ALSA rawmidi port name (card name + subdevice)
    std::string devicePath;  // /dev/snd/midiC?D?
};

// List raw MIDI devices present (via /dev/snd/midiC*D* names and brief ALSA seq enumeration).
std::vector<PortInfo> listRawMidiPorts();

class AlsaMidiLink : public MidiLink {
public:
    AlsaMidiLink() = default;
    ~AlsaMidiLink() override;
    bool open(const std::string& devicePath);
    void close();
    bool isOpen() const { return fd_ >= 0; }
    bool send(const std::vector<uint8_t>& msg) override;
    bool read(std::vector<uint8_t>& msg, int timeoutMs) override;
    void drain() override;
    std::string portName() const override { return path_; }

private:
    int fd_{-1};
    std::string path_;
    std::vector<uint8_t> rx_;
};

struct UsbDeviceInfo {
    std::string vid;
    std::string pid;
    std::string product;
    bool isFm1Uboot{false};
    bool isFm1Disk{false};
};

// Scan sysfs for USB devices (WL80UBOOT 4c4a:8057 and WL82 UBOOT disk).
std::vector<UsbDeviceInfo> scanUsbDevices();

// Check the connected FM-1: try every rawmidi port with the handshake. Read-only.
struct CheckResult {
    bool found{false};
    Identity identity;
    std::string portName;
    std::string mode;        // running | loader | unknown
    uint32_t flashJedec{0};
    std::string chipSource;  // reported | unknown
    std::vector<std::string> notes;
};

CheckResult checkDevice(int perPortTimeoutMs = 700);

} // namespace fm1
