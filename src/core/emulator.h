#pragma once
// Emulator preview: launch vendored fm1-live/fm1-emu binaries, capture frames + audio.

#include "catalog.h"
#include "paths.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace fm1 {

struct EmuPreviewConfig {
    std::string emuDir;       // directory containing fm1-live / fm1-emu
    std::string packagePath;  // .fwsc path
    uint32_t flashJedec{0};   // device chip (selects --flash-chip)
    int ms{2500};             // emulated ms to record
    int mhz{240};
    bool audio{true};
    bool lcdOnly{true};
};

struct EmuRunResult {
    bool ok{false};
    std::string error;
    std::vector<uint8_t> ppm;      // one 240x240 RGB frame (P6)
    int width{0};
    int height{0};
    std::vector<int16_t> audio;    // s16le interleaved stereo frames (if any)
    int frames{0};
    double realtime{0.0};
    std::string log;
};

// Run fm1-live --record (batch) for the given package, return last non-black frame + audio.
// Work dir: <paths.probesDir()>/<sha-prefix> ; overwritten per run.
EmuRunResult runEmuPreview(const AppPaths& paths,
                           const EmuPreviewConfig& cfg,
                           const std::function<bool()>& cancelled = nullptr);

// Parse a PPM P6 file (240x240) into raw RGB bytes.
bool loadPpm(const std::string& path, std::vector<uint8_t>& rgb, int& w, int& h);

} // namespace fm1
