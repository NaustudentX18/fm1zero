// Host test: catalog + download + emulator preview integration using real FM-1 package (optional).
#include "catalog.h"
#include "emulator.h"
#include "fm1_sysex.h"
#include "fwsc.h"
#include "sha256.h"
#include "paths.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

using namespace fm1;

int main() {
    const char* pkg = std::getenv("FM1ZERO_TEST_PKG");
    const char* emu = std::getenv("FM1ZERO_TEST_EMU");
    if (!pkg || !emu) { std::printf("SKIP (set FM1ZERO_TEST_PKG + FM1ZERO_TEST_EMU)\n"); return 0; }
    std::string err;
    PackageMeta meta;
    if (!loadPackage(pkg, meta, err)) { std::printf("FAIL loadPackage: %s\n", err.c_str()); return 1; }
    std::printf("package product=%s image=%zu\n", meta.product.c_str(), meta.image.size());
    AppPaths paths("/tmp/fm1zero-emu-test");
    paths.ensureDirs(err);
    EmuPreviewConfig cfg;
    cfg.emuDir = emu;
    cfg.packagePath = pkg;
    cfg.flashJedec = kJedecNew;
    cfg.ms = 2500;
    cfg.audio = true;
    auto res = runEmuPreview(paths, cfg);
    std::printf("ok=%d frames=%d %dx%d rgb=%zu audio=%zu speed=%.2fx err=%s\n", (int)res.ok, res.frames, res.width, res.height, res.ppm.size(), res.audio.size(), res.realtime, res.error.c_str());
    if (!res.ok || res.width != 240 || res.height != 240) { std::printf("FAIL preview\n"); return 1; }
    size_t lit = 0;
    for (size_t i = 0; i + 2 < res.ppm.size(); i += 3) if (res.ppm[i] > 8 || res.ppm[i+1] > 8 || res.ppm[i+2] > 8) ++lit;
    std::printf("lit samples=%zu\n", lit);
    if (lit < 50) { std::printf("FAIL blank frame\n"); return 1; }
    // Save frame for inspection
    std::ofstream out("/tmp/fm1zero_preview.ppm", std::ios::binary);
    out << "P6\n240 240\n255\n";
    out.write(reinterpret_cast<const char*>(res.ppm.data()), static_cast<std::streamsize>(res.ppm.size()));
    std::printf("ALL EMULATOR TESTS PASSED\n");
    return 0;
}
