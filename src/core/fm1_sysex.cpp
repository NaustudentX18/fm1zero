#include "fm1_sysex.h"

#include "fwsc.h"
#include "sha256.h"

#include <algorithm>
#include <numeric>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <thread>

namespace fm1 {
namespace {

constexpr uint8_t kFinishCheck = 0xE0;
constexpr uint8_t kFinishWrite = 0xF0;
constexpr uint32_t kFinishCheckAddr = 0xE0000000;
constexpr uint32_t kFinishWriteAddr = 0xF0000000;
constexpr uint32_t kTable = 0xD0000000;
constexpr uint32_t kTableEnd = 0xE0000000;
constexpr uint32_t kFastChunk = 4096;
constexpr uint32_t kMaxData = 512;
constexpr uint8_t kFastCmd = 0x31;
constexpr uint8_t kCheckCmd = 0x32;
constexpr int kBlocks = 20;
constexpr int kBlk = 0x30;
constexpr int kKeep = 0x2F;

using Clock = std::chrono::steady_clock;
int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}

std::vector<uint8_t> frame(uint8_t cmd, const std::vector<uint8_t>& payload) {
    const size_t n = payload.size();
    std::vector<uint8_t> body = {0x00, 0x59, cmd, static_cast<uint8_t>(n & 0xFF), static_cast<uint8_t>((n >> 8) & 0xFF), 0};
    body.insert(body.end(), payload.begin(), payload.end());
    body.push_back(static_cast<uint8_t>(~std::accumulate(payload.begin(), payload.end(), 0) & 0xFF));
    auto packed = pack7(body);
    std::vector<uint8_t> msg;
    msg.reserve(packed.size() + 2);
    msg.push_back(0xF0);
    msg.insert(msg.end(), packed.begin(), packed.end());
    msg.push_back(0xF7);
    return msg;
}

bool parseFrame(const std::vector<uint8_t>& pkt, uint8_t& cmd, std::vector<uint8_t>& body) {
    if (pkt.size() < 2 || pkt.front() != 0xF0 || pkt.back() != 0xF7) return false;
    std::vector<uint8_t> in(pkt.begin() + 1, pkt.end() - 1);
    auto u = unpack7(in);
    if (u.size() < 7 || u[0] != 0x00 || u[1] != 0x59) return false;
    const size_t n = static_cast<size_t>(u[3] | (u[4] << 8) | (u[5] << 16));
    if (u.size() != 7 + n) return false;
    uint8_t s = 0;
    for (uint8_t b : u) s = static_cast<uint8_t>(s + b);
    s = static_cast<uint8_t>(s - u[6 + n]);  // sum of body only
    if (static_cast<uint8_t>(~s & 0xFF) != u[6 + n]) return false;
    cmd = u[2];
    body.assign(u.begin() + 6, u.begin() + 6 + static_cast<long>(n));
    return true;
}

uint16_t crc16(const uint8_t* data, size_t len) {
    uint16_t crc = 0;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        for (int b = 0; b < 8; ++b) {
            crc = (crc & 0x8000) ? static_cast<uint16_t>((crc << 1) ^ 0x1021) : static_cast<uint16_t>(crc << 1);
        }
    }
    return crc;
}

uint32_t crc32(const uint8_t* data, size_t len) {
    static uint32_t table[256];
    static bool init = false;
    if (!init) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        init = true;
    }
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

std::vector<uint8_t> sectorTable(const std::vector<uint8_t>& image, size_t off, size_t n) {
    std::vector<uint8_t> out;
    out.reserve(n * 6);
    for (size_t k = 0; k < n; ++k) {
        const size_t start = off + k * kFastChunk;
        const size_t end = std::min(image.size(), start + kFastChunk);
        const uint8_t* sec = image.data() + start;
        const size_t len = end > start ? end - start : 0;
        const uint16_t c16 = crc16(sec, len);
        const uint32_t c32 = crc32(sec, len);
        out.push_back(static_cast<uint8_t>(c16 & 0xFF));
        out.push_back(static_cast<uint8_t>(c16 >> 8));
        for (int b = 0; b < 4; ++b) out.push_back(static_cast<uint8_t>((c32 >> (b * 8)) & 0xFF));
    }
    return out;
}

bool readExactLine(const MidiLink& link, std::vector<uint8_t>& msg, int timeoutMs) {
    return const_cast<MidiLink&>(link).read(msg, timeoutMs);
}

bool isAllDigits(const std::string& s) {
    if (s.empty()) return false;
    return std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
}

} // namespace

std::vector<uint8_t> pack7(const std::vector<uint8_t>& data) {
    std::vector<uint8_t> out;
    uint32_t acc = 0;
    int nb = 0;
    for (uint8_t b : data) {
        acc |= static_cast<uint32_t>(b) << nb;
        nb += 8;
        while (nb >= 7) {
            out.push_back(static_cast<uint8_t>(acc & 0x7F));
            acc >>= 7;
            nb -= 7;
        }
    }
    if (nb > 0) out.push_back(static_cast<uint8_t>(acc & 0x7F));
    return out;
}

std::vector<uint8_t> unpack7(const std::vector<uint8_t>& s) {
    std::vector<uint8_t> out;
    uint32_t acc = 0;
    int nb = 0;
    for (uint8_t b : s) {
        acc |= static_cast<uint32_t>(b & 0x7F) << nb;
        nb += 7;
        while (nb >= 8) {
            out.push_back(static_cast<uint8_t>(acc & 0xFF));
            acc >>= 8;
            nb -= 8;
        }
    }
    return out;
}

std::vector<uint8_t> hsQueryMessage() { return {0xF0, 0x00, 0x32, 0x45, 0x00, 0x00, 0x00, 0x40, 0x7F, 0xF7}; }
std::vector<uint8_t> hsFullMessage() { return {0xF0, 0x00, 0x32, 0x45, 0x08, 0x00, 0x00, 0x40, 0x00, 0x7E, 0x01, 0xF7}; }
std::vector<uint8_t> upgradeMessage() { return {0xF0, 0x22, 0x24, 0x35, 0x7F, 0xF7}; }

bool parseIdentityReply(const std::vector<uint8_t>& msg, Identity& out) {
    out = Identity{};
    if (msg.size() < 2 || msg.front() != 0xF0 || msg.back() != 0xF7) return false;
    std::vector<uint8_t> in(msg.begin() + 1, msg.end() - 1);
    auto d = unpack7(in);
    if (d.size() != 34 || d[0] != 0x00 || d[1] != 0x59 || d[2] != 0x11) return false;
    std::string txt;
    for (size_t i = 6; i < 33 && d[i] != 0; ++i) txt.push_back(static_cast<char>(d[i]));
    const uint32_t flash = txt.size() < 24
                               ? (static_cast<uint32_t>(d[30]) << 16) | (static_cast<uint32_t>(d[31]) << 8) | d[32]
                               : 0;
    // OPEN_RE: FM1_(OFFICIAL_OPEN|COMMUNITY_\d+)
    if (txt.rfind("FM1_OFFICIAL_OPEN", 0) == 0 || txt.rfind("FM1_COMMUNITY_", 0) == 0) {
        out.valid = true;
        out.text = txt;
        out.model = "FM-1";
        out.version = 0;
        out.flashJedec = flash;
        out.open = true;
        return true;
    }
    const auto pos = txt.find('_');
    if (pos == std::string::npos || pos == 0 || !isAllDigits(txt.substr(pos + 1))) return false;
    out.valid = true;
    out.text = txt;
    out.model = txt.substr(0, pos);
    out.version = std::atoi(txt.substr(pos + 1).c_str());
    out.flashJedec = flash;
    out.loader = out.model.size() >= 4 && std::tolower(static_cast<unsigned char>(out.model[0])) == 'o' &&
                 std::tolower(static_cast<unsigned char>(out.model[1])) == 't' &&
                 std::tolower(static_cast<unsigned char>(out.model[2])) == 'a';
    return true;
}

std::vector<uint8_t> responseMessage(uint32_t addr, const std::vector<uint8_t>& data, uint8_t flags) {
    const size_t n = data.size();
    std::vector<uint8_t> body = {0x00, 0x59, 0x30, static_cast<uint8_t>((n + 8) & 0xFF), static_cast<uint8_t>(((n + 8) >> 8) & 0xFF), 0, flags};
    body.push_back(static_cast<uint8_t>(addr & 0xFF));
    body.push_back(static_cast<uint8_t>((addr >> 8) & 0xFF));
    body.push_back(static_cast<uint8_t>((addr >> 16) & 0xFF));
    body.push_back(static_cast<uint8_t>((addr >> 24) & 0xFF));
    body.push_back(static_cast<uint8_t>(n & 0xFF));
    body.push_back(static_cast<uint8_t>((n >> 8) & 0xFF));
    body.push_back(0);
    body.insert(body.end(), data.begin(), data.end());
    uint8_t s = 0;
    for (size_t i = 6; i < body.size(); ++i) s = static_cast<uint8_t>(s + body[i]);
    body.push_back(static_cast<uint8_t>(~s & 0xFF));
    auto packed = pack7(body);
    std::vector<uint8_t> msg;
    msg.reserve(packed.size() + 2);
    msg.push_back(0xF0);
    msg.insert(msg.end(), packed.begin(), packed.end());
    msg.push_back(0xF7);
    return msg;
}

bool parseReadRequest(const std::vector<uint8_t>& pkt, ReadRequest& out) {
    if (pkt.size() < 2 || pkt.front() != 0xF0 || pkt.back() != 0xF7) return false;
    std::vector<uint8_t> in(pkt.begin() + 1, pkt.end() - 1);
    auto u = unpack7(in);
    if (u.size() != 15 || u[0] != 0x00 || u[1] != 0x59 || u[2] != 0x30) return false;
    uint8_t s = 0;
    for (size_t i = 6; i < 14; ++i) s = static_cast<uint8_t>(s + u[i]);
    if (static_cast<uint8_t>(~s & 0xFF) != u[14]) return false;
    out.flags = u[6];
    out.addr = static_cast<uint32_t>(u[7]) | (static_cast<uint32_t>(u[8]) << 8) | (static_cast<uint32_t>(u[9]) << 16) | (static_cast<uint32_t>(u[10]) << 24);
    out.len = static_cast<uint32_t>(u[11]) | (static_cast<uint32_t>(u[12]) << 8) | (static_cast<uint32_t>(u[13]) << 16);
    return true;
}

bool loadPackage(const std::string& path, PackageMeta& out, std::string& error) {
    std::string rawStr;
    if (!readFileBytes(path, rawStr)) {
        error = "cannot read " + path;
        return false;
    }
    std::vector<uint8_t> raw(rawStr.begin(), rawStr.end());
    std::string product;
    if (!parsePackageIdentity(raw, product, error)) return false;
    // identity must be NAME_digits
    const auto pos = product.find('_');
    if (pos == std::string::npos || !isAllDigits(product.substr(pos + 1))) {
        error = path + ": not an FM-1 package (identity " + product + ")";
        return false;
    }
    out.product = product;
    out.image = logicalImage(raw);
    out.flags = 0;
    return true;
}

namespace {

struct Served {
    long long served{0};
    bool finished{false};
    bool lost{false};
};

// Serve device read requests until `finishAddr` is requested. Mirrors Updater.serve.
Served serve(MidiLink& link,
             const std::vector<uint8_t>& image,
             uint8_t finishAddr,
             int idleMs,
             bool loader,
             bool fast,
             const std::function<void(uint32_t, uint32_t)>& onRead,
             const std::function<void(uint32_t, uint32_t)>& onChecked,
             const InstallCallbacks& cb) {
    Served st;
    long long last = nowMs();
    while (true) {
        if (cb.cancelled && cb.cancelled()) {
            st.lost = true;
            return st;
        }
        std::vector<uint8_t> pkt;
        if (!link.read(pkt, 500)) {
            if (nowMs() - last > idleMs) return st;
            continue;
        }
        ReadRequest rq;
        if (!parseReadRequest(pkt, rq)) {
            uint8_t cmd = 0;
            std::vector<uint8_t> body;
            if (loader && onChecked && parseFrame(pkt, cmd, body) && cmd == kCheckCmd && body.size() == 4) {
                last = nowMs();
                onChecked(static_cast<uint32_t>(body[0] | (body[1] << 8)), static_cast<uint32_t>(body[2] | (body[3] << 8)));
            }
            continue;
        }
        last = nowMs();
        if (rq.addr == kFinishCheckAddr || rq.addr == kFinishWriteAddr) {
            std::vector<uint8_t> ok = {'s', 'u', 'c', 'c', 'e', 's', 's', 0};
            link.send(responseMessage(rq.addr, ok));
            if (rq.addr == (finishAddr == kFinishCheck ? kFinishCheckAddr : kFinishWriteAddr)) {
                st.finished = true;
                return st;
            }
            continue;
        }
        std::vector<uint8_t> data;
        if (loader && rq.addr >= kTable && rq.addr < kTableEnd) {
            const size_t off = rq.addr - kTable;
            const size_t k = rq.len / 6;
            if (rq.len == 0 || rq.len % 6 != 0 || rq.len > kFastChunk || off + k * kFastChunk > image.size()) {
                cb.log("bad request: table at " + std::to_string(off));
                st.lost = true;
                return st;
            }
            data = sectorTable(image, off, k);
        } else {
            const uint32_t maxData = loader ? kFastChunk : kMaxData;
            if (rq.len > maxData || static_cast<size_t>(rq.addr) + rq.len > image.size()) {
                cb.log("bad request outside package");
                st.lost = true;
                return st;
            }
            data.assign(image.begin() + rq.addr, image.begin() + rq.addr + rq.len);
        }
        if (!fast) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        if (!link.send(responseMessage(rq.addr, data, rq.flags))) {
            st.lost = true;
            return st;
        }
        ++st.served;
        if (onRead) onRead(rq.addr, rq.len);
    }
}

bool ask(MidiLink& link, const std::vector<uint8_t>& msg, int timeoutMs, Identity& ident) {
    link.drain();
    if (!link.send(msg)) return false;
    const long long end = nowMs() + timeoutMs;
    while (nowMs() < end) {
        std::vector<uint8_t> p;
        if (!link.read(p, static_cast<int>(std::max<int64_t>(1, end - nowMs())))) break;
        if (parseIdentityReply(p, ident)) return true;
    }
    return false;
}

} // namespace

InstallResult installOverLink(MidiLink& link,
                              const PackageMeta& pkg,
                              const std::string& deviceIdentity,
                              const InstallCallbacks& cb) {
    InstallResult res;
    auto log = [&](const std::string& s) {
        if (cb.log) cb.log(s);
    };
    auto step = [&](int pct, const std::string& s) {
        if (cb.progress) cb.progress(pct, s);
    };

    const std::string pkgModel = modelOf(pkg.product);
    const std::string devModel = modelOf(deviceIdentity);
    const bool devIsOpen = deviceIdentity.rfind("FM1_", 0) == 0 && deviceIdentity.find("OFFICIAL_OPEN") != std::string::npos;
    if (devModel != pkgModel && !devIsOpen) {
        res.exitCode = 6;
        res.message = "the device is " + deviceIdentity + ", the package is for " + pkg.product;
        return res;
    }

    // Step 1: running firmware -> update loader (skipped if already in loader mode)
    Identity loaderIdent;
    bool inLoader = devModel.size() >= 3 && std::tolower(static_cast<unsigned char>(devModel[0])) == 'o' &&
                    std::tolower(static_cast<unsigned char>(devModel[1])) == 't' &&
                    std::tolower(static_cast<unsigned char>(devModel[2])) == 'a';
    if (!inLoader) {
        step(0, "start");
        log("starting update on " + deviceIdentity);
        link.send(upgradeMessage());
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        const auto s1 = serve(link, pkg.image, kFinishCheck, 8000, false, false, nullptr, nullptr, cb);
        if (!s1.finished) {
            res.exitCode = 4;
            res.message = "the FM-1 stopped answering after " + std::to_string(s1.served) + " requests; nothing was written";
            return res;
        }
        step(20, "loader");
        // wait for loader identity on the link (port may re-enumerate on real hardware; caller handles re-open)
        bool gotLoader = false;
        const long long end = nowMs() + 12000;
        while (nowMs() < end) {
            Identity id;
            if (ask(link, hsQueryMessage(), 800, id)) {
                if (id.loader) {
                    loaderIdent = id;
                    gotLoader = true;
                    break;
                }
            }
        }
        if (!gotLoader) {
            res.exitCode = 5;
            res.message = "the update loader did not appear; replug the USB cable and run again";
            return res;
        }
        log("update loader " + loaderIdent.text);
    }

    // Step 2: loader reads and writes the package
    step(25, "write");
    // fast hello
    std::vector<uint8_t> helloPayload = {1, static_cast<uint8_t>(kFastChunk & 0xFF), static_cast<uint8_t>(kFastChunk >> 8)};
    bool fast = false;
    link.drain();
    if (link.send(frame(kFastCmd, helloPayload))) {
        const long long end = nowMs() + 500;
        while (nowMs() < end) {
            std::vector<uint8_t> p;
            if (!link.read(p, static_cast<int>(std::max<int64_t>(1, end - nowMs())))) break;
            uint8_t cmd = 0;
            std::vector<uint8_t> body;
            if (parseFrame(p, cmd, body) && cmd == kFastCmd && body.size() == 3 && body[0] == 1 &&
                (body[1] | (body[2] << 8)) >= kFastChunk) {
                fast = true;
                break;
            }
        }
    }
    step(fast ? 30 : 28, fast ? "write-fast" : "write-classic");
    log(fast ? "fast install (sector table)" : "classic install");

    size_t tableOff = 0;
    size_t tableN = 0;
    int lastPct = 0;
    auto onRead = [&](uint32_t addr, uint32_t len) {
        if (addr >= kTable && addr < kTableEnd) {
            tableOff = addr - kTable;
            tableN = len / 6;
        } else if (tableN > 0) {
            if (addr >= tableOff) {
                const int pct = static_cast<int>(((addr - tableOff) / kFastChunk + 1) * 100 / tableN);
                if (pct > lastPct) {
                    lastPct = std::min(99, pct);
                    step(30 + lastPct * 65 / 100, "write");
                }
            }
        } else {
            const int pct = std::min(99, static_cast<int>((static_cast<size_t>(addr) + len) * 100 / pkg.image.size()));
            if (pct > lastPct) {
                lastPct = pct;
                step(30 + pct * 65 / 100, "write");
            }
        }
    };
    auto onChecked = [&](uint32_t k, uint32_t n) {
        if (n) {
            const int pct = std::min(99, static_cast<int>(k * 100 / n));
            if (pct > lastPct) {
                lastPct = pct;
                step(30 + pct * 65 / 100, "compare");
            }
        }
    };
    link.send(upgradeMessage());
    std::this_thread::sleep_for(std::chrono::milliseconds(fast ? 60 : 250));
    const auto s2 = serve(link, pkg.image, kFinishWrite, 180000, true, fast, onRead, onChecked, cb);
    if (!s2.finished) {
        res.exitCode = 4;
        res.message = "the loader stopped answering after " + std::to_string(s2.served) +
                      " requests; replug and run again to finish";
        return res;
    }
    step(100, "reboot");
    res.exitCode = 0;
    res.message = "written " + pkg.product + "; the FM-1 restarts now — re-check its identity";
    return res;
}


bool askIdentity(MidiLink& link, Identity& ident, int timeoutMs) {
    // HS_QUERY; if the answer is only NAME_ddd, ask HS_FULL for the whole identity.
    auto tryAsk = [&](const std::vector<uint8_t>& msg, int tmo, Identity& out) {
        link.drain();
        if (!link.send(msg)) return false;
        const long long end = nowMs() + tmo;
        while (nowMs() < end) {
            std::vector<uint8_t> p;
            if (!link.read(p, static_cast<int>(std::max<int64_t>(1, end - nowMs())))) break;
            if (parseIdentityReply(p, out)) return true;
        }
        return false;
    };
    Identity first;
    if (!tryAsk(hsQueryMessage(), timeoutMs, first)) return false;
    const auto pos = first.text.find('_');
    const bool shortForm = pos != std::string::npos && first.text.size() - pos - 1 == 3 && !first.loader;
    if (shortForm) {
        Identity full;
        if (tryAsk(hsFullMessage(), std::max(200, timeoutMs * 4 / 5), full) && full.model == first.model &&
            full.text.rfind(first.text, 0) == 0) {
            ident = full;
            return true;
        }
    }
    ident = first;
    return true;
}

} // namespace fm1
