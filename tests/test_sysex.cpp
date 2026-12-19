// Host unit tests for the FM-1 USB-MIDI SysEx installer (src/core/fm1_sysex.*).
// Vectors are generated from the python reference (fm1_install.py) pack7/unpack7,
// response/parse_request, parse_identity, frame/parse_frame.
#include "fm1_sysex.h"
#include "fwsc.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace fm1;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)
#define CHECK_EQ_HEX(actual, expected_hex) do { \
    const std::string _a = toHex(actual); \
    const std::string _e = (expected_hex); \
    if (_a != _e) { std::printf("FAIL %s:%d: hex mismatch\n  got:      %s\n  expected: %s\n", __FILE__, __LINE__, _a.c_str(), _e.c_str()); ++failures; } \
} while (0)

static std::string toHex(const std::vector<uint8_t>& b) {
    static const char* d = "0123456789abcdef";
    std::string s;
    s.reserve(b.size() * 2);
    for (uint8_t v : b) { s.push_back(d[v >> 4]); s.push_back(d[v & 0x0F]); }
    return s;
}

static std::vector<uint8_t> fromHex(const std::string& hex) {
    std::vector<uint8_t> out;
    if (hex.size() % 2 != 0) return out;
    auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    out.reserve(hex.size() / 2);
    for (size_t i = 0; i < hex.size(); i += 2) {
        const int hi = nib(hex[i]), lo = nib(hex[i + 1]);
        if (hi < 0 || lo < 0) return {};
        out.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
    return out;
}

// ---- message construction helpers mirroring the wire format (validated against vectors below) ----

static std::vector<uint8_t> packFrame(uint8_t cmd, const std::vector<uint8_t>& payload) {
    const size_t n = payload.size();
    std::vector<uint8_t> body = {0x00, 0x59, cmd, static_cast<uint8_t>(n & 0xFF),
                                 static_cast<uint8_t>((n >> 8) & 0xFF), 0};
    body.insert(body.end(), payload.begin(), payload.end());
    uint8_t s = 0;
    for (uint8_t b : payload) s = static_cast<uint8_t>(s + b);
    body.push_back(static_cast<uint8_t>(~s));
    auto packed = pack7(body);
    std::vector<uint8_t> msg;
    msg.reserve(packed.size() + 2);
    msg.push_back(0xF0);
    msg.insert(msg.end(), packed.begin(), packed.end());
    msg.push_back(0xF7);
    return msg;
}

static bool decodeFrame(const std::vector<uint8_t>& msg, uint8_t& cmd, std::vector<uint8_t>& body) {
    if (msg.size() < 2 || msg.front() != 0xF0 || msg.back() != 0xF7) return false;
    const std::vector<uint8_t> in(msg.begin() + 1, msg.end() - 1);
    const auto u = unpack7(in);
    if (u.size() < 7 || u[0] != 0x00 || u[1] != 0x59) return false;
    const size_t n = static_cast<size_t>(u[3] | (u[4] << 8) | (u[5] << 16));
    if (u.size() != 7 + n) return false;
    uint8_t s = 0;
    for (size_t i = 6; i < 6 + n; ++i) s = static_cast<uint8_t>(s + u[i]);
    if (static_cast<uint8_t>(~s) != u[6 + n]) return false;
    cmd = u[2];
    body.assign(u.begin() + 6, u.begin() + 6 + static_cast<long>(n));
    return true;
}

struct DecodedResponse {
    bool ok{false};
    uint8_t flags{0};
    uint32_t addr{0};
    uint32_t len{0};
    std::vector<uint8_t> data;
};

static DecodedResponse decodeResponse(const std::vector<uint8_t>& msg) {
    DecodedResponse r;
    if (msg.size() < 2 || msg.front() != 0xF0 || msg.back() != 0xF7) return r;
    const std::vector<uint8_t> in(msg.begin() + 1, msg.end() - 1);
    const auto u = unpack7(in);
    if (u.size() < 15 || u[0] != 0x00 || u[1] != 0x59 || u[2] != 0x30) return r;
    const size_t len16 = static_cast<size_t>(u[3] | (u[4] << 8) | (u[5] << 16));
    const size_t n = static_cast<size_t>(u[11] | (u[12] << 8) | (u[13] << 16));
    if (len16 != n + 8) return r;
    if (u.size() != 15 + n) return r;
    uint8_t s = 0;
    for (size_t i = 6; i < 14 + n; ++i) s = static_cast<uint8_t>(s + u[i]);
    if (static_cast<uint8_t>(~s) != u[14 + n]) return r;
    r.ok = true;
    r.flags = u[6];
    r.addr = static_cast<uint32_t>(u[7]) | (static_cast<uint32_t>(u[8]) << 8) |
             (static_cast<uint32_t>(u[9]) << 16) | (static_cast<uint32_t>(u[10]) << 24);
    r.len = static_cast<uint32_t>(n);
    r.data.assign(u.begin() + 14, u.begin() + 14 + static_cast<long>(n));
    return r;
}

// ---- exact vectors from the python reference ----

static const char* HS_QUERY_HEX = "f0003245000000407ff7";
static const char* HS_FULL_HEX  = "f000324508000040007e01f7";
static const char* UPGRADE_HEX  = "f02224357ff7";
static const char* FAST_HELLO_HEX = "f0003245190000400000203807f7";

static const char* IDENT_RUN_HEX = "f000324558010000234d5a447915270c1c0000000000000000000000000000000000004c05464239f7";
static const char* IDENT_LOADER_HEX = "f0003245580100403774423531562d4c2f3962600100000000000000000000000000000000002022f7";
static const char* IDENT_OPEN_HEX = "f000324558010000234d627c7a6448512443120562746b1328451c01000000000000001404462205f7";
static const char* IDENT_COMM_HEX = "f000324558010000234d627c1a74295326551c2522156b1719000000000000000000001404462223f7";
static const char* IDENT_PLAIN_HEX = "f000324558010000234d5a447915270c1c0000000000000000000000000000000000000000002003f7";
static const char* IDENT_23F_HEX = "f000324558010000234d5a447915464c19346a583903270e1831644c2153464d1b00004c05466203f7";
static const char* IDENT_LONG24_Z_HEX = "f000324558010000234d5a440924681022450c1d42144952254c1a397a046a571c31700000002021f7";
static const char* IDENT_LONG24_F_HEX = "f000324558010000234d5a440924681022450c1d42144952254c1a397a046a571c31704c05464217f7";
static const char* IDENT_BADMAGIC_HEX = "f000324958010000234d5a447915270c1c0000000000000000000000000000000000004c05464239f7";
static const char* IDENT_SHORT_HEX = "f000324550000000234d5a447915270c1c0000f7";
static const char* IDENT_BADTEXT1_HEX = "f000324558010000234d5a4479154c58310000000000000000000000000000000000000000002022f7";
static const char* IDENT_BADTEXT2_HEX = "f000324558010000234d5a4401000000000000000000000000000000000000000000000000004003f7";
static const char* IDENT_BADTEXT3_HEX = "f0003245580100402f3962600100000000000000000000000000000000000000000000000000403ff7";

static const char* REQ_FINISH0_HEX = "f00032414100000000000000000e0000001f00f7";
static const char* REQ_FINISH8_HEX = "f00032414100000000000000000e0100001700f7";
static const char* REQ_MIX_HEX = "f00032414100004000782c5111414604002401f7";
static const char* REQ_512_HEX = "f0003241410000000000000000004000007d01f7";
static const char* REQ_FLAGS_FF_HEX = "f0003241410000407f6f7d36757d3d73556100f7";
static const char* BAD_CHECKSUM_REQ_HEX = "f00032414100000000000000000e0000001e00f7";
static const char* BAD_MAGIC_REQ_HEX = "f00030414100004000782c5111414604002401f7";
static const char* REQ_WRONG_CMD_HEX = "f00032454100000000000000000e0000001f00f7";
static const char* SHORT_REQ_HEX = "f0003241290000000000000000701ff7";

static const char* RESP_EMPTY_HEX = "f0003241410000000000000000000000007f01f7";  // responseMessage(0, {}, 0)
static const char* RESP_EMPTY_E0_HEX = "f00032414100000000000000000e0000001f00f7";  // responseMessage(0xE0000000, {}, 0)
static const char* RESP_EMPTY_F5_HEX = "f00032414100004002782c5111010000006601f7";
static const char* RESP_12345678_HEX = "f00032416100004002782c5111410000005e5b7a7d2e15f7";
static const char* RESP_SUCCESS_HEX = "f00032410101000000000000000e010000736a0d1b566c5c39003c00f7";
static const char* RESP_76543210_HEX = "f000324149000000001064503217000000016203f7";

static const char* kPackVectors[][2] = {
    {"", ""},
    {"00", "0000"},
    {"7f", "7f00"},
    {"ff", "7f01"},
    {"80", "0001"},
    {"005911", "00324500"},
    {"000102030405060708090a0b0c0d0e0f", "000208184020010307102450300143060e1e00"},
    {"000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f202122232425262728292a2b2c2d2e2f303132333435363738393a3b3c3d3e3f",
     "000208184020010307102450300143060e1e40082162040a152c5c401143460d1c3a7878012408112348143172044a142a56306962650b1831644c2153464d1b3872685943270f1f3f00"},
    {"000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f202122232425262728292a2b2c2d2e2f303132333435363738393a3b3c3d3e3f404142434445464748494a4b4c4d4e4f505152535455565758595a5b5c5d5e5f606162636465666768696a6b6c6d6e6f707172737475767778797a7b7c7d7e7f808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9fa0a1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebfc0c1c2c3c4c5c6c7c8c9cacbcccdcecfd0d1d2d3d4d5d6d7d8d9dadbdcdddedfe0e1e2e3e4e5e6e7e8e9eaebecedeeeff0f1f2f3f4f5f6f7f8f9fafbfcfdfeff",
     "000208184020010307102450300143060e1e40082162040a152c5c401143460d1c3a7878012408112348143172044a142a56306962650b1831644c2153464d1b3872685943270f1f3f00051234085122460e214a246912264d1c3d02154a5429542a593a052b162d5b387572750b58306246112b666c193469542d63564d5b377062491b472e1d3b77706553370f5f3e7e7e010c28702042050d1e44185162450c1b3a7c08322449132956347912664c1a37726c6973275021450e255a54695328532a5d4a352b572f6146153b166d5a366f624d2b772e5e3d7d7e051c587061440b1b3e0c3932654b1937767c1974685227532e6d7a356c59356f665d5b776f60430b1f4e3c3973675127573e1d7b766e5f430f2f7e3c7a756d5f471f5f7e7d7c7b7b7f0f"},
    {"464d2d315f393138", "461a3509732b4e183800"},
    {"0b30557a9fc4e90e33587da2c7ec11365b80a5caef14395e83a8cdf2173c6186abd0f51a3f6489aed3f81d42678cb1d6fb20456a8fb4d9fe23486d92b7dc01264b7095badf04294e7398bde2072c51769bc0e50a2f54799ec3e80d32577ca1c6eb10355a",
     "0b605452771371740e66606a27743176116c6c02585472771472781a08353379177804333815747a1a7e104b6875347c1d041d631856757d200a297b4836367f23103513791677002616412b29773702291c4d43595778032c22595b093839052f28657339187a06322e710b6a783a08353401"},
};

// ---- Fake FM-1 device over an in-memory MidiLink ----

class FakeDeviceLink : public MidiLink {
public:
    enum class Phase { Running, Check, Loader, Write, Done };

    explicit FakeDeviceLink(std::vector<uint8_t> image, Phase start = Phase::Running)
        : image_(std::move(image)), phase_(start) {}

    bool send(const std::vector<uint8_t>& msg) override {
        sent_.push_back(msg);

        if (msg == hsQueryMessage()) {
            ++hsQueries_;
            if (phase_ == Phase::Running) push(fromHex(IDENT_RUN_HEX));
            else if (phase_ == Phase::Loader) push(fromHex(IDENT_LOADER_HEX));
            return true;
        }
        if (msg == hsFullMessage()) {
            ++hsFulls_;
            if (phase_ == Phase::Running) push(fromHex(IDENT_RUN_HEX));
            else if (phase_ == Phase::Loader) push(fromHex(IDENT_LOADER_HEX));
            return true;
        }
        if (msg == upgradeMessage()) {
            ++upgrades_;
            if (phase_ == Phase::Running) {
                // Running firmware: ask the host for the finish-check "success" magic at 0xE0000000.
                phase_ = Phase::Check;
                queueRequest(0, 0xE0000000u, 8);
            } else if (phase_ == Phase::Loader) {
                // Loader: start reading the image in MAXDATA-sized chunks.
                phase_ = Phase::Write;
                nextAddr_ = 0;
                queueNextChunkOrFinish();
            } else {
                errors_.push_back("UPGRADE in unexpected phase");
            }
            return true;
        }

        uint8_t cmd = 0;
        std::vector<uint8_t> body;
        if (!decodeFrame(msg, cmd, body)) {
            errors_.push_back("host sent an unparseable frame");
            return true;
        }
        if (cmd == 0x31) {
            fastHelloSeen_ = true;
            fastHelloHex_ = toHex(msg);
            // Classic mode: deliberately do not answer FAST_HELLO.
            return true;
        }
        if (cmd != 0x30 || body.size() < 8) {
            errors_.push_back("unexpected host frame cmd=" + std::to_string(cmd));
            return true;
        }

        const uint8_t flags = body[0];
        const uint32_t addr = static_cast<uint32_t>(body[1]) | (static_cast<uint32_t>(body[2]) << 8) |
                              (static_cast<uint32_t>(body[3]) << 16) | (static_cast<uint32_t>(body[4]) << 24);
        const uint32_t n = static_cast<uint32_t>(body[5]) | (static_cast<uint32_t>(body[6]) << 8) |
                           (static_cast<uint32_t>(body[7]) << 16);
        std::vector<uint8_t> data(body.begin() + 8, body.end());
        if (data.size() != n) {
            errors_.push_back("response length field does not match payload");
            return true;
        }

        if (phase_ == Phase::Check) {
            if (addr != 0xE0000000u || n != 8 || data != std::vector<uint8_t>{'s','u','c','c','e','s','s',0}) {
                errors_.push_back("check phase: unexpected read response");
            }
            if (!pendingRequests_.empty()) {
                pendingRequests_.pop_front();
            } else {
                errors_.push_back("check phase: response without a pending request");
            }
            ++finishCheckAnswers_;
            phase_ = Phase::Loader;
            return true;
        }
        if (phase_ == Phase::Write) {
            if (pendingRequests_.empty()) {
                errors_.push_back("write phase: response without a pending request");
                return true;
            }
            const auto rq = pendingRequests_.front();
            pendingRequests_.pop_front();
            if (addr != rq.first || n != rq.second) {
                errors_.push_back("write phase: response does not match the pending request");
            }
            if (flags != 0) {
                errors_.push_back("write phase: unexpected response flags");
            }
            if (addr == 0xF0000000u) {
                if (!(n == 8 && data == std::vector<uint8_t>{'s','u','c','c','e','s','s',0})) {
                    errors_.push_back("finish-write: unexpected payload");
                }
                ++finishWriteAnswers_;
                phase_ = Phase::Done;
                return true;
            }
            if (n == 0 || n > 512) {
                errors_.push_back("write phase: chunk length outside MAXDATA 512");
            }
            if (static_cast<size_t>(addr) + n > image_.size()) {
                errors_.push_back("write phase: request outside the image");
            } else {
                if (addr != nextAddr_) {
                    errors_.push_back("write phase: chunks not requested in order");
                }
                if (data != std::vector<uint8_t>(image_.begin() + addr, image_.begin() + addr + n)) {
                    errors_.push_back("write phase: served bytes differ from the image");
                }
                if (served_.size() < static_cast<size_t>(addr) + n) served_.resize(static_cast<size_t>(addr) + n);
                std::copy(data.begin(), data.end(), served_.begin() + addr);
                requestLog_.push_back({addr, n});
            }
            nextAddr_ = addr + n;
            ++chunksAnswered_;
            queueNextChunkOrFinish();
            return true;
        }
        errors_.push_back("response in unexpected phase");
        return true;
    }

    bool read(std::vector<uint8_t>& msg, int timeoutMs) override {
        std::unique_lock<std::mutex> lk(mu_);
        if (!cv_.wait_for(lk, std::chrono::milliseconds(std::max(0, timeoutMs)),
                          [&] { return !rx_.empty(); })) {
            return false;
        }
        msg = rx_.front();
        rx_.pop_front();
        return true;
    }

    void drain() override {
        std::lock_guard<std::mutex> lk(mu_);
        rx_.clear();
    }

    std::string portName() const override { return "fake:fm1"; }

    const std::vector<uint8_t>& served() const { return served_; }
    const std::vector<std::pair<uint32_t, uint32_t>>& requestLog() const { return requestLog_; }
    const std::vector<std::string>& errors() const { return errors_; }
    const std::vector<std::vector<uint8_t>>& sent() const { return sent_; }
    Phase phase() const { return phase_; }
    long hsQueries() const { return hsQueries_; }
    long hsFulls() const { return hsFulls_; }
    long upgrades() const { return upgrades_; }
    long finishCheckAnswers() const { return finishCheckAnswers_; }
    long finishWriteAnswers() const { return finishWriteAnswers_; }
    long chunksAnswered() const { return chunksAnswered_; }
    bool fastHelloSeen() const { return fastHelloSeen_; }
    const std::string& fastHelloHex() const { return fastHelloHex_; }

private:
    void push(const std::vector<uint8_t>& msg) {
        {
            std::lock_guard<std::mutex> lk(mu_);
            rx_.push_back(msg);
        }
        cv_.notify_all();
    }

    void queueRequest(uint8_t flags, uint32_t addr, uint32_t len) {
        pendingRequests_.push_back({addr, len});
        std::vector<uint8_t> payload = {
            flags,
            static_cast<uint8_t>(addr & 0xFF), static_cast<uint8_t>((addr >> 8) & 0xFF),
            static_cast<uint8_t>((addr >> 16) & 0xFF), static_cast<uint8_t>((addr >> 24) & 0xFF),
            static_cast<uint8_t>(len & 0xFF), static_cast<uint8_t>((len >> 8) & 0xFF),
            static_cast<uint8_t>((len >> 16) & 0xFF)};
        push(packFrame(0x30, payload));
    }

    void queueNextChunkOrFinish() {
        if (nextAddr_ < image_.size()) {
            const uint32_t remaining = static_cast<uint32_t>(image_.size() - nextAddr_);
            const uint32_t n = std::min<uint32_t>(512, remaining);
            queueRequest(0, nextAddr_, n);
        } else {
            queueRequest(0, 0xF0000000u, 8);
        }
    }

    std::vector<uint8_t> image_;
    Phase phase_{Phase::Running};
    size_t nextAddr_{0};
    std::vector<uint8_t> served_;
    std::vector<std::pair<uint32_t, uint32_t>> requestLog_;
    std::deque<std::pair<uint32_t, uint32_t>> pendingRequests_;
    std::vector<std::string> errors_;
    std::vector<std::vector<uint8_t>> sent_;
    long hsQueries_{0};
    long hsFulls_{0};
    long upgrades_{0};
    long finishCheckAnswers_{0};
    long finishWriteAnswers_{0};
    long chunksAnswered_{0};
    bool fastHelloSeen_{false};
    std::string fastHelloHex_;
    std::deque<std::vector<uint8_t>> rx_;
    std::mutex mu_;
    std::condition_variable cv_;
};

static void testPack7Vectors() {
    for (const auto& v : kPackVectors) {
        const auto in = fromHex(v[0]);
        const auto expected = fromHex(v[1]);
        const auto packed = pack7(in);
        CHECK_EQ_HEX(packed, v[1]);
        CHECK(packed == expected);
        const auto unpacked = unpack7(packed);
        CHECK(unpacked == in);
        // unpack7 of the expected wire bytes also yields the input
        CHECK(unpack7(expected) == in);
    }
    // unpack7 ignores the high bit of every byte (7-bit carrier)
    const std::vector<uint8_t> polluted = {0x80, 0xFF, 0x00};
    CHECK(unpack7(polluted) == unpack7({0x00, 0x7F, 0x00}));
}

static void testMessageConstants() {
    CHECK_EQ_HEX(hsQueryMessage(), HS_QUERY_HEX);
    CHECK_EQ_HEX(hsFullMessage(), HS_FULL_HEX);
    CHECK_EQ_HEX(upgradeMessage(), UPGRADE_HEX);
    // helper sanity: frame(0x31, [1, 0, 16]) matches python FAST_HELLO
    CHECK_EQ_HEX(packFrame(0x31, {1, 0, 16}), FAST_HELLO_HEX);
    uint8_t cmd = 0;
    std::vector<uint8_t> body;
    CHECK(decodeFrame(packFrame(0x31, {1, 0, 16}), cmd, body));
    CHECK(cmd == 0x31 && body == std::vector<uint8_t>({1, 0, 16}));
}

static void testIdentityReply() {
    Identity id;

    CHECK(parseIdentityReply(fromHex(IDENT_RUN_HEX), id));
    CHECK(id.valid);
    CHECK(id.text == "FM-1_918");
    CHECK(id.model == "FM-1");
    CHECK(id.version == 918);
    CHECK(id.flashJedec == 0xB36014u);
    CHECK(!id.loader);
    CHECK(!id.open);

    CHECK(parseIdentityReply(fromHex(IDENT_LOADER_HEX), id));
    CHECK(id.valid);
    CHECK(id.text == "ota-fm1_918");
    CHECK(id.model == "ota-fm1");
    CHECK(id.version == 918);
    CHECK(id.flashJedec == 0u);
    CHECK(id.loader);
    CHECK(!id.open);

    CHECK(parseIdentityReply(fromHex(IDENT_OPEN_HEX), id));
    CHECK(id.valid);
    CHECK(id.text == "FM1_OFFICIAL_OPEN");
    CHECK(id.model == "FM-1");
    CHECK(id.version == 0);
    CHECK(id.flashJedec == 0x856014u);
    CHECK(!id.loader);
    CHECK(id.open);

    CHECK(parseIdentityReply(fromHex(IDENT_COMM_HEX), id));
    CHECK(id.valid);
    CHECK(id.text == "FM1_COMMUNITY_2");
    CHECK(id.model == "FM-1");
    CHECK(id.version == 0);
    CHECK(id.flashJedec == 0x856014u);
    CHECK(!id.loader);
    CHECK(id.open);

    CHECK(parseIdentityReply(fromHex(IDENT_PLAIN_HEX), id));
    CHECK(id.valid && id.text == "FM-1_918" && id.model == "FM-1" && id.version == 918);
    CHECK(id.flashJedec == 0u && !id.loader && !id.open);

    // 22-char text + flash bytes 30..32 -> flash JEDEC still read (text len < 24)
    CHECK(parseIdentityReply(fromHex(IDENT_23F_HEX), id));
    CHECK(id.valid && id.text == "FM-1_12345678901234567" && id.model == "FM-1" && id.flashJedec == 0xB36014u);

    // 24-char text with zero padding: flash ignored (0), text parses
    CHECK(parseIdentityReply(fromHex(IDENT_LONG24_Z_HEX), id));
    CHECK(id.valid && id.text == "FM-1ABCDEFGHIJKLMNOP_918" && id.model == "FM-1ABCDEFGHIJKLMNOP" && id.version == 918 && id.flashJedec == 0u);
    // 24-char text followed by nonzero flash bytes: bytes are absorbed into the text -> invalid (reference behavior)
    CHECK(!parseIdentityReply(fromHex(IDENT_LONG24_F_HEX), id));

    // malformed replies
    CHECK(!parseIdentityReply(fromHex(IDENT_BADMAGIC_HEX), id));
    CHECK(!parseIdentityReply(fromHex(IDENT_SHORT_HEX), id));
    CHECK(!parseIdentityReply(fromHex(IDENT_BADTEXT1_HEX), id));
    CHECK(!parseIdentityReply(fromHex(IDENT_BADTEXT2_HEX), id));
    CHECK(!parseIdentityReply(fromHex(IDENT_BADTEXT3_HEX), id));
    CHECK(!parseIdentityReply({}, id));
    CHECK(!parseIdentityReply({0xF0, 0xF7}, id));
    CHECK(!parseIdentityReply(std::vector<uint8_t>{0xF0, 0x00, 0x01, 0xF7}, id));  // not F0/F7 packed body

    Identity untouched;
    CHECK(parseIdentityReply(fromHex(IDENT_RUN_HEX), untouched));
    CHECK(!parseIdentityReply({1, 2, 3}, untouched));
    CHECK(!untouched.valid && untouched.text.empty());  // parser resets out on failure
}

static void testReadRequest() {
    ReadRequest rq;
    CHECK_EQ_HEX(packFrame(0x30, {0, 0, 0, 0, 0xE0, 0, 0, 0}), REQ_FINISH0_HEX);
    CHECK(parseReadRequest(fromHex(REQ_FINISH0_HEX), rq));
    CHECK(rq.flags == 0 && rq.addr == 0xE0000000u && rq.len == 0u);
    CHECK(parseReadRequest(fromHex(REQ_FINISH8_HEX), rq));
    CHECK(rq.flags == 0 && rq.addr == 0xE0000000u && rq.len == 8u);
    CHECK(parseReadRequest(fromHex(REQ_MIX_HEX), rq));
    CHECK(rq.flags == 1 && rq.addr == 0x12345678u && rq.len == 0x1234u);
    CHECK(parseReadRequest(fromHex(REQ_512_HEX), rq));
    CHECK(rq.flags == 0 && rq.addr == 0u && rq.len == 512u);
    CHECK(parseReadRequest(fromHex(REQ_FLAGS_FF_HEX), rq));
    CHECK(rq.flags == 0xFF && rq.addr == 0xDEADBEEFu && rq.len == 0xABCDEFu);

    // checksum validation
    CHECK(!parseReadRequest(fromHex(BAD_CHECKSUM_REQ_HEX), rq));
    CHECK(!parseReadRequest(fromHex(BAD_MAGIC_REQ_HEX), rq));
    CHECK(!parseReadRequest(fromHex(REQ_WRONG_CMD_HEX), rq));
    CHECK(!parseReadRequest(fromHex(SHORT_REQ_HEX), rq));
    CHECK(!parseReadRequest({}, rq));
    CHECK(!parseReadRequest({0xF0, 0x00, 0x01, 0xF7}, rq));
    CHECK(!parseReadRequest(std::vector<uint8_t>{0x00, 0x01, 0x02}, rq));  // missing F0/F7

    // responseMessage -> parseReadRequest round-trip when the response carries no data (15-byte read request shape)
    CHECK_EQ_HEX(responseMessage(0xE0000000u, {}, 0), RESP_EMPTY_E0_HEX);
    CHECK_EQ_HEX(responseMessage(0x12345678u, {}, 5), RESP_EMPTY_F5_HEX);
    CHECK(parseReadRequest(responseMessage(0xE0000000u, {}), rq));
    CHECK(rq.flags == 0 && rq.addr == 0xE0000000u && rq.len == 0u);
    CHECK(parseReadRequest(responseMessage(0x12345678u, {}, 5), rq));
    CHECK(rq.flags == 5 && rq.addr == 0x12345678u && rq.len == 0u);
    const uint32_t addrs[] = {0u, 1u, 0x7FFFFFFFu, 0x80000000u, 0xDEADBEEFu, 0xFFFFFFFFu};
    const uint8_t flagVals[] = {0u, 1u, 0x7Fu, 0x80u, 0xFFu};
    for (uint32_t a : addrs) {
        for (uint8_t f : flagVals) {
            CHECK(parseReadRequest(responseMessage(a, {}, f), rq));
            CHECK(rq.addr == a && rq.flags == f && rq.len == 0u);
        }
    }
}

static void testResponseMessage() {
    CHECK_EQ_HEX(responseMessage(0xE0000000u, {'s','u','c','c','e','s','s',0}, 0), RESP_SUCCESS_HEX);
    CHECK_EQ_HEX(responseMessage(0x12345678u, {0xDE, 0xAD, 0xBE, 0xEF}, 5), RESP_12345678_HEX);
    CHECK_EQ_HEX(responseMessage(0x76543210u, {0x01}, 0), RESP_76543210_HEX);
    CHECK_EQ_HEX(responseMessage(0u, {}, 0), RESP_EMPTY_HEX);

    // decode + validate header fields, length, flags and checksum
    auto d = decodeResponse(fromHex(RESP_SUCCESS_HEX));
    CHECK(d.ok && d.flags == 0 && d.addr == 0xE0000000u && d.len == 8);
    CHECK(d.data == std::vector<uint8_t>({'s','u','c','c','e','s','s',0}));
    d = decodeResponse(fromHex(RESP_12345678_HEX));
    CHECK(d.ok && d.flags == 5 && d.addr == 0x12345678u && d.len == 4);
    CHECK(d.data == std::vector<uint8_t>({0xDE, 0xAD, 0xBE, 0xEF}));
    d = decodeResponse(fromHex(RESP_76543210_HEX));
    CHECK(d.ok && d.flags == 0 && d.addr == 0x76543210u && d.len == 1 && d.data.size() == 1 && d.data[0] == 0x01);

    // generated responses: sizes across the 8-bit/16-bit length boundaries and varied payloads
    const size_t lens[] = {0, 1, 2, 7, 8, 255, 256, 257, 512};
    for (size_t n : lens) {
        std::vector<uint8_t> payload(n);
        for (size_t i = 0; i < n; ++i) payload[i] = static_cast<uint8_t>((i * 37 + 11) & 0xFF);
        const uint8_t flags = static_cast<uint8_t>(n & 0x7F);
        const uint32_t addr = 0x12340000u + static_cast<uint32_t>(n * 0x101);
        const auto msg = responseMessage(addr, payload, flags);
        d = decodeResponse(msg);
        CHECK(d.ok);
        CHECK(d.flags == flags && d.addr == addr && d.len == n && d.data == payload);
        // length header field (u[3..5]) must equal n + 8
        const auto u = unpack7(std::vector<uint8_t>(msg.begin() + 1, msg.end() - 1));
        const size_t len16 = static_cast<size_t>(u[3]) | (static_cast<size_t>(u[4]) << 8) | (static_cast<size_t>(u[5]) << 16);
        CHECK(len16 == n + 8);
        CHECK(u[2] == 0x30 && u[0] == 0x00 && u[1] == 0x59);

        // corrupting any single byte of body or checksum must fail validation
        if (n > 0) {
            auto bad = msg;
            // flip a payload bit by rebuilding from decoded body and re-packing without fixing checksum
            auto ub = unpack7(std::vector<uint8_t>(msg.begin() + 1, msg.end() - 1));
            ub[14 + n / 2] ^= 0x01;
            auto packedBad = pack7(ub);
            bad.assign(1, 0xF0);
            bad.insert(bad.end(), packedBad.begin(), packedBad.end());
            bad.push_back(0xF7);
            CHECK(!decodeResponse(bad).ok);
        }
        {
            auto ub = unpack7(std::vector<uint8_t>(msg.begin() + 1, msg.end() - 1));
            ub.back() ^= 0x01;  // checksum byte
            auto packedBad = pack7(ub);
            std::vector<uint8_t> bad;
            bad.push_back(0xF0);
            bad.insert(bad.end(), packedBad.begin(), packedBad.end());
            bad.push_back(0xF7);
            CHECK(!decodeResponse(bad).ok);
        }
    }
}

static std::string slurp(const std::string& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

static void testInstallOverLinkSession(const std::string& pkgPath) {
    const std::string rawStr = slurp(pkgPath);
    CHECK(!rawStr.empty());
    if (rawStr.empty()) {
        std::printf("FAIL cannot read package %s\n", pkgPath.c_str());
        ++failures;
        return;
    }
    const std::vector<uint8_t> raw(rawStr.begin(), rawStr.end());
    PackageMeta meta;
    std::string err;
    CHECK(loadPackage(pkgPath, meta, err));
    if (meta.image.empty()) {
        std::printf("FAIL loadPackage(%s): %s\n", pkgPath.c_str(), err.c_str());
        ++failures;
        return;
    }
    // loadPackage derives the same product name and logical image as the reference helpers
    std::string product;
    CHECK(parsePackageIdentity(raw, product, err));
    CHECK(meta.product == product);
    CHECK(meta.image == logicalImage(raw));
    CHECK(modelOf(meta.product) == std::string("FM-1"));
    std::printf("package %s: product=%s image=%zu bytes\n", pkgPath.c_str(), meta.product.c_str(), meta.image.size());

    FakeDeviceLink link(meta.image);

    std::vector<std::string> logs;
    std::vector<std::pair<int, std::string>> progress;
    int cancelChecks = 0;
    InstallCallbacks cb;
    cb.log = [&](const std::string& s) { logs.push_back(s); };
    cb.progress = [&](int pct, const std::string& stage) { progress.push_back({pct, stage}); };
    cb.cancelled = [&]() { ++cancelChecks; return false; };

    const auto res = installOverLink(link, meta, "FM-1_918", cb);

    CHECK(res.exitCode == 0);
    CHECK(res.message.find(meta.product) != std::string::npos);
    CHECK(link.errors().empty());
    for (const auto& e : link.errors()) std::printf("  device error: %s\n", e.c_str());
    CHECK(link.phase() == FakeDeviceLink::Phase::Done);

    // protocol traffic
    CHECK(link.hsQueries() >= 1);
    CHECK(link.upgrades() == 2);
    CHECK(link.finishCheckAnswers() == 1);
    CHECK(link.finishWriteAnswers() == 1);
    CHECK(link.fastHelloSeen());
    CHECK(link.fastHelloHex() == FAST_HELLO_HEX);

    // chunks: MAXDATA 512, strictly in order until the whole image was served
    const size_t expectedChunks = (meta.image.size() + 511) / 512;
    CHECK(link.chunksAnswered() == static_cast<long>(expectedChunks));
    CHECK(link.requestLog().size() == expectedChunks);
    size_t expectedAddr = 0;
    for (size_t i = 0; i < link.requestLog().size(); ++i) {
        const auto& rq = link.requestLog()[i];
        CHECK(rq.first == expectedAddr);
        const size_t expectedLen = std::min<size_t>(512, meta.image.size() - expectedAddr);
        CHECK(rq.second == expectedLen);
        CHECK(rq.second <= 512);
        expectedAddr += rq.second;
    }
    CHECK(expectedAddr == meta.image.size());

    // assembled payloads equal the package's logical image
    CHECK(link.served().size() == meta.image.size());
    CHECK(link.served() == meta.image);
    size_t firstDiff = 0;
    bool foundDiff = false;
    for (size_t i = 0; i < std::min(link.served().size(), meta.image.size()); ++i) {
        if (link.served()[i] != meta.image[i]) { firstDiff = i; foundDiff = true; break; }
    }
    if (foundDiff) std::printf("  first served/image difference at byte %zu\n", firstDiff);
    CHECK(!foundDiff);

    // callbacks: classic mode chosen (FAST_HELLO unanswered), final 100/reboot
    CHECK(!progress.empty());
    if (!progress.empty()) {
        CHECK(progress.front().first == 0 && progress.front().second == "start");
        CHECK(progress.back().first == 100 && progress.back().second == "reboot");
    }
    bool sawClassic = false, sawLoader = false;
    for (const auto& p : progress) {
        if (p.second == "write-classic") sawClassic = true;
        if (p.second == "loader" && p.first == 20) sawLoader = true;
    }
    CHECK(sawClassic);
    CHECK(sawLoader);
    CHECK(cancelChecks >= 1);
    bool sawStartLog = false, sawLoaderLog = false, sawClassicLog = false;
    for (const auto& s : logs) {
        if (s == "starting update on FM-1_918") sawStartLog = true;
        if (s == "update loader ota-fm1_918") sawLoaderLog = true;
        if (s == "classic install") sawClassicLog = true;
    }
    CHECK(sawStartLog);
    CHECK(sawLoaderLog);
    CHECK(sawClassicLog);

    // the first two host frames are the UPGRADE command; FAST_HELLO was transmitted during the loader phase
    const auto& sent = link.sent();
    CHECK(!sent.empty());
    if (!sent.empty()) {
        CHECK_EQ_HEX(sent[0], UPGRADE_HEX);
        bool foundHello = false;
        for (const auto& m : sent) if (toHex(m) == FAST_HELLO_HEX) foundHello = true;
        CHECK(foundHello);
    }
}

static void testWrongModel() {
    PackageMeta meta;
    meta.product = "FM-1_970";
    meta.image.assign(1024, 0xAA);
    FakeDeviceLink link(meta.image);
    InstallCallbacks cb;
    int logs = 0;
    cb.log = [&](const std::string&) { ++logs; };
    const auto res = installOverLink(link, meta, "SMK-37_001", cb);
    CHECK(res.exitCode == 6);
    CHECK(res.message.find("FM-1_970") != std::string::npos);
    CHECK(link.sent().empty());
    CHECK(logs == 0);
    CHECK(link.requestLog().empty());
}

int main() {
    testPack7Vectors();
    testMessageConstants();
    testIdentityReply();
    testReadRequest();
    testResponseMessage();

    const char* envPkg = std::getenv("FM1ZERO_TEST_PKG");
    const std::string pkgPath = (envPkg && envPkg[0]) ? envPkg : "/tmp/zp12.fwsc";
    testInstallOverLinkSession(pkgPath);
    testWrongModel();

    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("ALL SYSEX TESTS PASSED\n");
    return 0;
}
