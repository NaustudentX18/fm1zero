#include "fwsc.h"
#include <algorithm>

namespace fm1 {

bool parsePackageIdentity(const std::vector<uint8_t>& raw, std::string& product, std::string& error) {
    product.clear();
    if (raw.size() < static_cast<size_t>(kMarkerBlocks * kMarkerBlockSize)) {
        error = "not an FM-1 package (too short)";
        return false;
    }
    for (int i = 0; i < kMarkerBlocks; ++i) {
        const uint8_t m = raw[static_cast<size_t>(i * kMarkerBlockSize + kMarkerKeep)];
        if (m == kMarkerEmpty || m == 0) {
            continue;
        }
        const char c = static_cast<char>((m - i - 1) & 0xFF);
        if (c < 32 || c > 126) {
            error = "package identity contains non-printable bytes";
            return false;
        }
        product.push_back(c);
    }
    if (product.empty()) {
        error = "package has no identity markers";
        return false;
    }
    return true;
}

std::vector<uint8_t> logicalImage(const std::vector<uint8_t>& raw) {
    if (raw.size() < static_cast<size_t>(kMarkerBlocks * kMarkerBlockSize)) {
        return raw;
    }
    std::vector<uint8_t> out;
    out.reserve(raw.size() - static_cast<size_t>(kMarkerBlocks));
    for (int i = 0; i < kMarkerBlocks; ++i) {
        const auto b = static_cast<size_t>(i * kMarkerBlockSize);
        out.insert(out.end(), raw.begin() + static_cast<long>(b), raw.begin() + static_cast<long>(b + kMarkerKeep));
    }
    out.insert(out.end(), raw.begin() + kMarkerBlocks * kMarkerBlockSize, raw.end());
    return out;
}

PackageInfo inspectPackage(const std::vector<uint8_t>& raw) {
    PackageInfo info;
    info.logicalSize = raw.size() >= static_cast<size_t>(kMarkerBlocks * kMarkerBlockSize)
                           ? static_cast<uint32_t>(raw.size() - kMarkerBlocks)
                           : static_cast<uint32_t>(raw.size());
    if (!parsePackageIdentity(raw, info.product, info.error)) {
        return info;
    }
    info.model = modelOf(info.product);
    static const char* kMark = "FELUCCA-LOADER-1";
    for (size_t i = 0; i + 16 <= raw.size(); ++i) {
        if (raw[i] == 'F' && std::equal(kMark, kMark + 16, raw.begin() + static_cast<long>(i))) {
            info.hasFeluccaLoader = true;
            break;
        }
    }
    info.valid = true;
    return info;
}

} // namespace fm1
