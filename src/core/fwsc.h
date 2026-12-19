#pragma once
// FM-1 firmware (.fwsc) container helpers: identity markers, logical image, JEDEC ids.

#include <cstdint>
#include <string>
#include <vector>

namespace fm1 {

constexpr uint32_t kJedecOld = 0x856014;  // Puya P25Q80
constexpr uint32_t kJedecNew = 0xB36014;  // UCUN UC25HQ80

constexpr int kMarkerBlocks = 20;
constexpr int kMarkerBlockSize = 0x30;
constexpr int kMarkerKeep = 0x2F;
constexpr uint8_t kMarkerEmpty = 0x7D;

struct PackageInfo {
    bool valid{false};
    std::string product;          // identity, e.g. "FM-1_918"
    std::string model;            // "FM-1"
    uint32_t logicalSize{0};
    bool hasFeluccaLoader{false};
    std::string error;
};

// Extract the product identity from the 20 marker blocks (as fm1_install.product_of).
bool parsePackageIdentity(const std::vector<uint8_t>& raw, std::string& product, std::string& error);

// Package without the marker bytes: the image the device reads during an update.
std::vector<uint8_t> logicalImage(const std::vector<uint8_t>& raw);

PackageInfo inspectPackage(const std::vector<uint8_t>& raw);

inline const char* modelOf(const std::string& identity) {
    const auto pos = identity.find('_');
    const auto s = pos == std::string::npos ? identity : identity.substr(0, pos);
    static char buf[16];
    const auto n = s.size() < sizeof(buf) - 1 ? s.size() : sizeof(buf) - 1;
    for (size_t i = 0; i < n; ++i) buf[i] = static_cast<char>(s[i]);
    buf[n] = '\0';
    return buf;
}

inline const char* flashPartName(uint32_t jedec) {
    switch (jedec) {
        case kJedecOld: return "Puya P25Q80 (old chip)";
        case kJedecNew: return "UCUN UC25HQ80 (new chip)";
        default: return nullptr;
    }
}

} // namespace fm1
