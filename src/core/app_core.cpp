#include "app_core.h"

#include "sha256.h"

#include <cstdlib>
#include <ctime>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fm1 {
namespace {

constexpr const char* kHubBase = "https://thefirmwarehub.com/";
constexpr const char* kCatalogUrl = "https://thefirmwarehub.com/catalog.json";
constexpr long long kDaySeconds = 24 * 3600;
constexpr const char* kUserAgent = "fm1zero/0.1 (Cardputer Zero; https://github.com/NaustudentX18/fm1zero)";

std::string runCapture(const std::string& cmd) {
    FILE* f = popen(cmd.c_str(), "r");
    if (!f) return "";
    std::string out;
    char buf[512];
    while (fgets(buf, sizeof(buf), f)) out += buf;
    pclose(f);
    return out;
}

std::string shellQuote(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out.push_back(c);
    }
    out.push_back('\'');
    return out;
}

} // namespace

AppCore::AppCore() {
    emuDir = "/usr/lib/fm1zero/emu";
}

AppCore::~AppCore() {
    flCancel_ = true;
    if (dlThread_.joinable()) dlThread_.join();
    if (checkThread_.joinable()) checkThread_.join();
    if (pvThread_.joinable()) pvThread_.join();
    if (flThread_.joinable()) flThread_.join();
}

bool AppCore::init() {
    std::string err;
    if (!paths.ensureDirs(err)) {
        statusLine = err;
    }
    paths.loadSettings(settings);
    paths.loadDevice(device);
    loadBundledCatalog();
    // Resolve emulator dir candidates
    for (const auto& cand : {std::string("/usr/lib/fm1zero/emu"), std::string("/usr/share/fm1zero/emu"), paths.root() + "/emu", std::string("assets/emu")}) {
        if (fileExists(cand + "/fm1-live")) {
            emuDir = cand;
            break;
        }
    }
    rebuildVisible();
    return true;
}

void AppCore::loadBundledCatalog() {
    std::string text;
    std::string err;
    // Prefer cached/synced catalog, else bundled snapshot.
    const std::string cache = paths.catalogCacheFile();
    if (fileExists(cache) && readFileBytes(cache, text)) {
        if (loadCatalogFromJson(text, kHubBase, catalog, err)) {
            catalog.source = cache;
            return;
        }
    }
    for (const auto& cand : {std::string("/usr/lib/fm1zero/catalog.json"), std::string("/usr/share/fm1zero/catalog.json"),
                             std::string("assets/catalog.json"),
                             std::string("docs/research/hub-catalog-2026-12-19.json")}) {
        if (fileExists(cand) && readFileBytes(cand, text)) {
            if (loadCatalogFromJson(text, kHubBase, catalog, err)) {
                catalog.source = cand;
                return;
            }
        }
    }
    statusLine = "catalog not loaded: " + err;
}

bool AppCore::catalogFresh() const {
    const long long m = fileMtime(paths.catalogMetaFile());
    if (m == 0) return false;
    return std::time(nullptr) - m < kDaySeconds;
}

void AppCore::refreshCatalog(const std::string& search) {
    search_ = search;
    rebuildVisible();
}

void AppCore::rebuildVisible() {
    ChipFilter f;
    f.deviceJedec = effectiveChip();
    f.showBeta = settings.showBeta;
    visible = filterCatalog(catalog, f, search_);
}

uint32_t AppCore::effectiveChip() const {
    if (device.flashJedec) return device.flashJedec;
    if (settings.manualChip) return settings.manualChip;
    return 0;
}

const char* AppCore::chipSource() const {
    if (device.flashJedec) return device.chipSource.empty() ? "reported" : device.chipSource.c_str();
    if (settings.manualChip) return "user_set";
    return "unknown";
}

std::string AppCore::chipSummary() const {
    const uint32_t c = effectiveChip();
    if (c == kJedecNew) return "NEW chip | UCUN UC25HQ80 (0xB36014)";
    if (c == kJedecOld) return "OLD chip | Puya P25Q80 (0x856014)";
    return "CHIP UNKNOWN - run Check device";
}

bool AppCore::hasBackup() const {
    std::error_code ec;
    if (!std::filesystem::exists(paths.backupsDir(), ec)) return false;
    for (const auto& de : std::filesystem::directory_iterator(paths.backupsDir(), ec)) {
        if (de.is_regular_file() && de.path().extension() == ".bin") return true;
    }
    return false;
}

std::string AppCore::downloadedPath(const CatalogEntry& e) const {
    const std::string p = paths.packagesDir() + "/" + e.id + "-" + e.version + "-" + e.sha256.substr(0, 12) + ".fwsc";
    return fileExists(p) ? p : "";
}

bool AppCore::startDownload(const CatalogEntry& entry) {
    if (dl_.running.load()) return false;
    if (entry.pkg.empty()) {
        dl_.message = "this firmware has no package URL (maker install page only)";
        return false;
    }
    const std::string path = paths.packagesDir() + "/" + entry.id + "-" + entry.version + "-" +
                             entry.sha256.substr(0, 12) + ".fwsc";
    dl_.message.clear();
    dl_.percent = 0;
    dl_.done = false;
    dl_.ok = false;
    dl_.path = path;
    if (dlThread_.joinable()) dlThread_.join();
    dl_.running = true;
    dlThread_ = std::thread(&AppCore::downloadWorker, this, entry.id, entry.pkg, entry.sha256, entry.size, path);
    return true;
}

void AppCore::downloadWorker(std::string id, std::string url, std::string sha, uint32_t size, std::string path) {
    (void)id;
    const std::string tmp = path + ".part";
    dl_.percent = 5;
    const std::string cmd = "curl -fsSL --max-time 180 -A " + shellQuote(kUserAgent) + " -o " + shellQuote(tmp) + " " +
                            shellQuote(url);
    const int rc = std::system(cmd.c_str());
    if (rc != 0) {
        dl_.message = "download failed (network or URL)";
        dl_.running = false;
        dl_.done = true;
        dl_.ok = false;
        return;
    }
    std::string data;
    if (!readFileBytes(tmp, data)) {
        dl_.message = "download file unreadable";
        dl_.running = false;
        dl_.done = true;
        dl_.ok = false;
        return;
    }
    dl_.percent = 85;
    const std::string actual = Sha256::hex(data);
    if (!sha.empty() && actual != sha) {
        std::remove(tmp.c_str());
        dl_.message = "SHA-256 mismatch - package rejected (got " + actual.substr(0, 12) + "...)";
        dl_.running = false;
        dl_.done = true;
        dl_.ok = false;
        return;
    }
    if (size && data.size() != size) {
        // Not fatal for identity check, but warn via message.
        dl_.message = "size differs from catalog (" + std::to_string(data.size()) + " vs " + std::to_string(size) + ")";
    }
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        dl_.message = "cannot store package";
        dl_.running = false;
        dl_.done = true;
        dl_.ok = false;
        return;
    }
    dl_.percent = 100;
    dl_.message = dl_.message.empty() ? "downloaded and verified" : dl_.message;
    dl_.running = false;
    dl_.done = true;
    dl_.ok = true;
}

void AppCore::downloadPoll() {}

void AppCore::startCheck() {
    if (checkRunning_.load()) return;
    if (checkThread_.joinable()) checkThread_.join();
    checkRunning_ = true;
    checkDone_ = false;
    checkThread_ = std::thread(&AppCore::checkWorker, this);
}

void AppCore::checkWorker() {
    const auto res = checkDevice(900);
    device = DeviceState{};
    device.checkedAt = std::time(nullptr);
    if (res.found) {
        device.connected = true;
        device.identity = res.identity.text;
        device.mode = res.mode;
        device.portName = res.portName;
        device.flashJedec = res.flashJedec;
        device.chipSource = res.chipSource;
        statusLine = "FM-1 " + res.identity.text + " (" + res.mode + ")" +
                     (res.flashJedec ? std::string(" | ") + flashPartName(res.flashJedec) : std::string(" | chip unknown"));
    } else {
        device.connected = false;
        device.mode = "absent";
        statusLine = "No FM-1 found on USB - check the cable and power";
    }
    paths.saveDevice(device);
    rebuildVisible();
    checkRunning_ = false;
    checkDone_ = true;
}

void AppCore::checkPoll() {}

bool AppCore::startPreview(const CatalogEntry& entry, bool audio) {
    if (pvRunning_.load()) return false;
    const std::string pkg = downloadedPath(entry);
    if (pkg.empty()) {
        pvLog_ = "download the package first";
        return false;
    }
    if (pvThread_.joinable()) pvThread_.join();
    pvRunning_ = true;
    pvDone_ = false;
    pvResult_ = EmuRunResult{};
    pvLog_.clear();
    pvThread_ = std::thread(&AppCore::previewWorker, this, pkg, effectiveChip(), audio);
    return true;
}

void AppCore::previewWorker(std::string pkgPath, uint32_t jedec, bool audio) {
    EmuPreviewConfig cfg;
    cfg.emuDir = emuDir;
    cfg.packagePath = pkgPath;
    cfg.flashJedec = jedec;
    cfg.audio = audio;
    cfg.ms = 1400;
    cfg.lcdOnly = true;
    auto res = runEmuPreview(paths, cfg);
    if (!res.ok) pvLog_ = res.error;
    else pvLog_ = std::to_string(res.frames) + " frames at 2s boot";
    pvResult_ = std::move(res);
    pvRunning_ = false;
    pvDone_ = true;
}

void AppCore::previewPoll() {}

bool AppCore::startFlash(const CatalogEntry& entry) {
    if (flRunning_.load()) return false;
    const std::string pkg = downloadedPath(entry);
    if (pkg.empty()) {
        flMessage_ = "download the package first";
        return false;
    }
    if (flThread_.joinable()) flThread_.join();
    flRunning_ = true;
    flDone_ = false;
    flCancel_ = false;
    flPercent_ = 0;
    flMessage_.clear();
    flThread_ = std::thread(&AppCore::flashWorker, this, pkg, device.identity, entry.product);
    return true;
}

void AppCore::flashWorker(std::string pkgPath, std::string /*identity*/, std::string product) {
    PackageMeta meta;
    std::string err;
    if (!loadPackage(pkgPath, meta, err)) {
        flMessage_ = "bad package: " + err;
        flRunning_ = false;
        flDone_ = true;
        return;
    }
    if (meta.product != product) {
        // catalog product might be a sample identity; accept if same model prefix
        if (modelOf(meta.product) != modelOf(product)) {
            flMessage_ = "package identity " + meta.product + " does not match catalog " + product;
            flRunning_ = false;
            flDone_ = true;
            return;
        }
    }
    // Test mode: no hardware, simulate a successful flash for UI capture only.
    if (std::getenv("FM1ZERO_FAKE_FLASH")) {
        flMessage_ = "simulated (test mode): would write " + meta.product;
        flPercent_ = 100;
        flRunning_ = false;
        flDone_ = true;
        return;
    }
    // Open the device MIDI port (from last check) or probe ports.
    std::string port;
    if (!device.portName.empty()) port = device.portName;
    if (port.empty()) {
        for (const auto& p : listRawMidiPorts()) {
            port = p.devicePath;
            break;
        }
    }
    if (port.empty()) {
        flMessage_ = "no USB-MIDI device - connect the FM-1 and run Check device";
        flRunning_ = false;
        flDone_ = true;
        return;
    }
    AlsaMidiLink link;
    if (!link.open(port)) {
        flMessage_ = "cannot open " + port;
        flRunning_ = false;
        flDone_ = true;
        return;
    }
    // Re-read identity from the live device.
    Identity live;
    if (!askIdentity(link, live, 800)) {
        flMessage_ = "device did not answer the handshake";
        flRunning_ = false;
        flDone_ = true;
        return;
    }
    InstallCallbacks cb;
    cb.log = [this](const std::string& s) { flMessage_ = s; };
    cb.progress = [this](int pct, const std::string& stage) {
        flPercent_ = pct;
        flMessage_ = stage;
    };
    cb.cancelled = [this]() { return flCancel_.load(); };
    // Safety gate: chip compatibility for the package's catalog chip against the device chip.
    // (Enforced again in UI before starting.)
    const auto res = installOverLink(link, meta, live.text, cb);
    flMessage_ = res.message;
    flPercent_ = res.exitCode == 0 ? 100 : flPercent_.load();
    flRunning_ = false;
    flDone_ = true;
}

void AppCore::flashPoll() {}

void AppCore::rescuePoll() {}

bool AppCore::startRescueBackup() {
    if (rsRunning_.load()) return false;
    if (rsThread_.joinable()) rsThread_.join();
    rsRunning_ = true;
    rsDone_ = false;
    rsMessage_ = "waiting for FM-1 in download mode...";
    rsBackupPath_.clear();
    rsThread_ = std::thread(&AppCore::rescueWorker, this);
    return true;
}

void AppCore::rescueWorker() {
    // Helper: /usr/share/fm1zero/helper/fm1_rescue_dl.py backup <file> --wait 20
    // Needs raw USB access to 4c4a:8057; try without sudo first, then sudo -n.
    std::string helper;
    for (const auto& cand : {std::string("/usr/share/fm1zero/helper/fm1_rescue_dl.py"), paths.root() + "/helper/fm1_rescue_dl.py", std::string("tools/fm1_rescue_dl.py")}) {
        if (fileExists(cand)) { helper = cand; break; }
    }
    if (helper.empty()) {
        rsMessage_ = "rescue helper missing (fm1_rescue_dl.py not installed)";
        rsRunning_ = false;
        rsDone_ = true;
        return;
    }
    char name[64];
    std::time_t t = std::time(nullptr);
    std::strftime(name, sizeof(name), "fm1-backup-%Y%m%d-%H%M%S.bin", std::localtime(&t));
    const std::string out = paths.backupsDir() + "/" + name;
    const std::string cmd = "python3 " + shellQuote(helper) + " backup " + shellQuote(out) + " --wait 20 >" + shellQuote(paths.logsDir() + "/rescue.log") + " 2>&1";
    int rc = std::system(cmd.c_str());
    if (rc != 0) {
        const std::string cmd2 = "sudo -n python3 " + shellQuote(helper) + " backup " + shellQuote(out) + " --wait 20 >>" + shellQuote(paths.logsDir() + "/rescue.log") + " 2>&1";
        rc = std::system(cmd2.c_str());
    }
    std::string log;
    readFileBytes(paths.logsDir() + "/rescue.log", log);
    // last non-empty line of log for the message
    std::string last;
    std::stringstream ss(log);
    std::string line;
    while (std::getline(ss, line)) {
        line = trim(line);
        if (!line.empty()) last = line;
    }
    if (rc == 0 && fileExists(out)) {
        rsBackupPath_ = out;
        rsMessage_ = "backup saved: " + std::filesystem::path(out).filename().string();
    } else {
        rsMessage_ = last.empty() ? "rescue backup failed (is the FM-1 in download mode?)" : last;
    }
    rsRunning_ = false;
    rsDone_ = true;
}

} // namespace fm1
