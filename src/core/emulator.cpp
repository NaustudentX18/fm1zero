#include "emulator.h"

#include "fwsc.h"
#include "sha256.h"

#include <sys/wait.h>
#include <unistd.h>
#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fm1 {
namespace {

std::string shellQuote(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out.push_back(c);
    }
    out.push_back('\'');
    return out;
}

std::string readTextFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

} // namespace

bool loadPpm(const std::string& path, std::vector<uint8_t>& rgb, int& w, int& h) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::string line;
    std::getline(in, line);
    if (line != "P6") return false;
    // skip comments
    auto nextLine = [&](std::string& out) {
        while (std::getline(in, out)) {
            if (!out.empty() && out[0] != '#') return true;
        }
        return false;
    };
    std::string dims, maxv;
    if (!nextLine(dims) || !nextLine(maxv)) return false;
    std::istringstream ds(dims);
    ds >> w >> h;
    if (w <= 0 || h <= 0 || maxv != "255") return false;
    rgb.assign(static_cast<size_t>(w) * h * 3, 0);
    in.read(reinterpret_cast<char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
    return in.gcount() == static_cast<std::streamsize>(rgb.size());
}

EmuRunResult runEmuPreview(const AppPaths& paths,
                           const EmuPreviewConfig& cfg,
                           const std::function<bool()>& cancelled) {
    EmuRunResult res;
    std::string err;
    if (cfg.emuDir.empty() || !fileExists(cfg.emuDir + "/fm1-live")) {
        res.error = "emulator binary not found in " + cfg.emuDir;
        return res;
    }
    if (!fileExists(cfg.packagePath)) {
        res.error = "package not found";
        return res;
    }
    // Work dir keyed by package identity hash (short)
    std::string raw;
    readFileBytes(cfg.packagePath, raw);
    const std::string key = Sha256::hex(raw).substr(0, 12);
    // Prefer tmpfs (/dev/shm) for frames+audio to spare the SD card
    std::string base = paths.probesDir();
    if (std::filesystem::is_directory("/dev/shm")) {
        base = "/dev/shm/fm1zero-probes";
        std::error_code ec0;
        std::filesystem::create_directories(base, ec0);
    }
    const std::string work = base + "/" + key;
    std::error_code ec;
    std::filesystem::remove_all(work, ec);
    std::filesystem::create_directories(work + "/work", ec);
    if (ec) {
        res.error = "cannot create probe dir: " + ec.message();
        return res;
    }
    std::string chip = "uc25hq80";
    if (cfg.flashJedec == kJedecOld) chip = "p25q80";
    std::ostringstream cmd;
    cmd << "cd " << shellQuote(work) << " && timeout " << (cfg.ms / 100 + 90) << " "
        << shellQuote(cfg.emuDir + "/fm1-live") << " --fwsc " << shellQuote(cfg.packagePath) << " --shot " << cfg.ms
        << " --flash-chip " << chip << " --mhz " << cfg.mhz;
    if (cfg.lcdOnly) cmd << " --lcd-only";
    if (cfg.audio) cmd << " --record frames";
    cmd << " > run.log 2>&1";
    const int rc = std::system(cmd.str().c_str());
    res.log = readTextFile(work + "/run.log");
    // Parse speed from log line "N ms emulated at ... in X s wall: Yx real time"
    {
        const auto p = res.log.find("x real time");
        if (p != std::string::npos) {
            // find the number before "x real time"
            size_t b = p;
            while (b > 0 && (std::isdigit(static_cast<unsigned char>(res.log[b - 1])) || res.log[b - 1] == '.')) --b;
            res.realtime = std::atof(res.log.substr(b, p - b).c_str());
        }
    }
    // The panel frame: work/lcd.ppm (with --lcd-only), else the last recorded frame, else work/panel.ppm.
    std::vector<uint8_t> best;
    int bw = 0, bh = 0;
    {
        std::vector<uint8_t> rgb;
        int w = 0, h = 0;
        if (loadPpm(work + "/work/lcd.ppm", rgb, w, h)) {
            best = std::move(rgb);
            bw = w;
            bh = h;
        }
    }
    std::vector<std::string> frames;
    if (std::filesystem::is_directory(work + "/frames", ec)) {
        for (const auto& de : std::filesystem::directory_iterator(work + "/frames", ec)) {
            const auto name = de.path().filename().string();
            if (name.size() > 4 && name.substr(name.size() - 4) == ".ppm") frames.push_back(de.path().string());
        }
    }
    std::sort(frames.begin(), frames.end());
    res.frames = static_cast<int>(frames.size());
    if (best.empty()) {
        for (auto it = frames.rbegin(); it != frames.rend(); ++it) {
            std::vector<uint8_t> rgb;
            int w = 0, h = 0;
            if (loadPpm(*it, rgb, w, h)) {
                best = std::move(rgb);
                bw = w;
                bh = h;
                break;
            }
        }
    }
    if (best.empty()) {
        res.error = "emulator produced no frame (rc=" + std::to_string(rc) + "). " + res.log.substr(0, 300);
        return res;
    }
    res.ppm = std::move(best);
    res.width = bw;
    res.height = bh;
    // Audio: --record frames writes frames/audio.raw (44100 Hz stereo s16le)
    std::string rawAudio;
    if (cfg.audio && readFileBytes(work + "/frames/audio.raw", rawAudio) && rawAudio.size() >= 4) {
        res.audio.resize(rawAudio.size() / 2);
        std::memcpy(res.audio.data(), rawAudio.data(), res.audio.size() * 2);
    }
    res.ok = rc == 0 || !res.ppm.empty();
    // Play the firmware audio through the CPZ speaker (ES8389, card 1) unless muted.
    if (cfg.audio && !res.audio.empty()) {
        const char* dev = std::getenv("FM1ZERO_AUDIO_DEV");
        const std::string card = dev && dev[0] ? dev : "plughw:1,0";
        std::string acmd = "(aplay -q -D " + shellQuote(card) +
                           " -f S16_LE -r 44100 -c 2 -t raw " + shellQuote(work + "/frames/audio.raw") +
                           " >/dev/null 2>&1 &)";
        if (std::system(acmd.c_str()) != 0) { /* playback is best-effort */ }
    }
    return res;
}

} // namespace fm1
