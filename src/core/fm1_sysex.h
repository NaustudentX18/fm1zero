#pragma once
// FM-1 USB-MIDI SysEx protocol (port of fm1_install.py core): packing, identity, installer.

#include "paths.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace fm1 {

// ---- 7-bit SysEx codec (fm1_install.py pack7/unpack7) ----
std::vector<uint8_t> pack7(const std::vector<uint8_t>& data);
std::vector<uint8_t> unpack7(const std::vector<uint8_t>& data);

struct Identity {
    bool valid{false};
    std::string text;      // FM-1_918
    std::string model;     // FM-1
    int version{0};
    uint32_t flashJedec{0};
    bool loader{false};    // model starts with "ota-"
    bool open{false};      // M-VAVE FM1_OFFICIAL_OPEN / FM1_COMMUNITY_n
};

std::vector<uint8_t> hsQueryMessage();
std::vector<uint8_t> hsFullMessage();
std::vector<uint8_t> upgradeMessage();
bool parseIdentityReply(const std::vector<uint8_t>& msg, Identity& out);

// SysEx message that answers a device read request (fm1_install.response)
std::vector<uint8_t> responseMessage(uint32_t addr, const std::vector<uint8_t>& data, uint8_t flags = 0);

struct ReadRequest {
    uint8_t flags{0};
    uint32_t addr{0};
    uint32_t len{0};
};
bool parseReadRequest(const std::vector<uint8_t>& msg, ReadRequest& out);

// ---- MIDI transport abstraction (ALSA rawmidi in production, fake in tests) ----
class MidiLink {
public:
    virtual ~MidiLink() = default;
    virtual bool send(const std::vector<uint8_t>& msg) = 0;
    // Wait up to timeoutMs for one SysEx message (F0..F7). Returns false on timeout/error.
    virtual bool read(std::vector<uint8_t>& msg, int timeoutMs) = 0;
    virtual void drain() {}
    virtual std::string portName() const = 0;
};

// Send HS_QUERY (and HS_FULL if needed) on a link; returns true and fills ident when answered.
bool askIdentity(MidiLink& link, Identity& ident, int timeoutMs = 800);

struct PackageMeta {
    std::string product;
    std::vector<uint8_t> image;  // logical image
    uint8_t flags{0};
};

// Parse a .fwsc file into installable metadata (identity + logical image + 20 UFW flags).
bool loadPackage(const std::string& path, PackageMeta& out, std::string& error);

struct InstallCallbacks {
    std::function<void(const std::string&)> log;
    std::function<void(int percent, const std::string& stage)> progress;
    std::function<bool()> cancelled;
};

struct InstallResult {
    int exitCode{0};      // 0 ok, 1 cancelled, 2 bad pkg, 3 not found, 4 lost, 5 timeout, 6 wrong model
    std::string message;
};

// Run one install attempt against an open link (device already answering).
// expectIdentity: optional expected device identity prefix check ("FM-1_").
InstallResult installOverLink(MidiLink& link,
                              const PackageMeta& pkg,
                              const std::string& deviceIdentity,
                              const InstallCallbacks& cb);
} // namespace fm1
