#pragma once
// SHA-256 (FIPS 180-4) and small hex helpers.

#include <cstdint>
#include <string>

namespace fm1 {

class Sha256 {
public:
    Sha256();
    void update(const void* data, size_t len);
    void update(const std::string& s) { update(s.data(), s.size()); }
    std::string hexDigest();  // finalizes

    static std::string hex(const std::string& data) {
        Sha256 s;
        s.update(data);
        return s.hexDigest();
    }

private:
    void transform(const uint8_t* block);
    uint32_t h_[8];
    uint64_t bits_{0};
    uint8_t buf_[64];
    size_t bufLen_{0};
};

} // namespace fm1
