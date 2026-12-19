#pragma once
// FM-1Zero application core: services behind the LVGL UI.

#include "catalog.h"
#include "device.h"
#include "emulator.h"
#include "fm1_sysex.h"
#include "fwsc.h"
#include "paths.h"

#include <atomic>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace fm1 {

struct DownloadState {
    std::atomic<bool> running{false};
    std::atomic<int> percent{0};
    std::atomic<bool> done{false};
    std::atomic<bool> ok{false};
    std::string message;
    std::string path;
};

class AppCore {
public:
    AppCore();
    ~AppCore();

    AppPaths paths;
    Settings settings;
    DeviceState device;
    Catalog catalog;
    std::vector<const CatalogEntry*> visible;  // filtered view
    std::string emuDir;                        // resolved emulator directory
    std::string statusLine;                    // last status for UI
    std::string logLine;

    bool init();
    void loadBundledCatalog();
    bool catalogFresh() const;
    void refreshCatalog(const std::string& search = "");
    void setSearch(const std::string& s) { search_ = s; refreshCatalog(s); }
    void rebuildVisible();
    const std::string& search() const { return search_; }

    // Download a package (async thread; poll with downloadPoll)
    bool startDownload(const CatalogEntry& entry);
    void downloadPoll();
    bool downloadBusy() const { return dl_.running.load(); }
    int downloadPercent() const { return dl_.percent.load(); }
    bool downloadFinished() { bool d = dl_.done.exchange(false); return d; }
    bool downloadOk() const { return dl_.ok.load(); }
    std::string downloadMessage() const { return dl_.message; }
    std::string downloadedPath(const CatalogEntry& e) const;

    // Checker
    void startCheck();
    void checkPoll();
    bool checkBusy() const { return checkRunning_.load(); }
    bool checkFinished() { bool d = checkDone_.exchange(false); return d; }

    // Emulator preview (async)
    bool startPreview(const CatalogEntry& entry, bool audio);
    void previewPoll();
    bool previewBusy() const { return pvRunning_.load(); }
    bool previewFinished() { bool d = pvDone_.exchange(false); return d; }
    const EmuRunResult& previewResult() const { return pvResult_; }
    std::string previewLog() const { return pvLog_; }

    // Flash (async; returns finished via flashFinished)
    bool startFlash(const CatalogEntry& entry);
    void flashPoll();
    bool flashBusy() const { return flRunning_.load(); }
    bool flashFinished() { bool d = flDone_.exchange(false); return d; }
    std::string flashMessage() const { return flMessage_; }
    int flashPercent() const { return flPercent_.load(); }
    void cancelFlash() { flCancel_ = true; }

    // Rescue (download mode helper, async; requires helper script + python3-usb)
    bool startRescueBackup();
    void rescuePoll();
    bool rescueBusy() const { return rsRunning_.load(); }
    bool rescueFinished() { bool d = rsDone_.exchange(false); return d; }
    std::string rescueMessage() const { return rsMessage_; }
    std::string lastBackupPath() const { return rsBackupPath_; }

    uint32_t effectiveChip() const;
    const char* chipSource() const;
    std::string chipSummary() const;
    bool hasBackup() const;

private:
    void downloadWorker(std::string id, std::string url, std::string sha, uint32_t size, std::string path);
    void checkWorker();
    void previewWorker(std::string pkgPath, uint32_t jedec, bool audio);
    void flashWorker(std::string pkgPath, std::string identity, std::string product);

    std::string search_;
    DownloadState dl_;
    std::thread dlThread_;
    std::atomic<bool> checkRunning_{false};
    std::atomic<bool> checkDone_{false};
    std::thread checkThread_;
    std::atomic<bool> pvRunning_{false};
    std::atomic<bool> pvDone_{false};
    std::thread pvThread_;
    EmuRunResult pvResult_;
    std::string pvLog_;
    std::atomic<bool> flRunning_{false};
    std::atomic<bool> flDone_{false};
    std::atomic<int> flPercent_{0};
    std::atomic<bool> flCancel_{false};
    std::string flMessage_;
    std::thread flThread_;
    std::atomic<bool> rsRunning_{false};
    std::atomic<bool> rsDone_{false};
    std::thread rsThread_;
    std::string rsMessage_;
    std::string rsBackupPath_;
    void rescueWorker();
};

} // namespace fm1
