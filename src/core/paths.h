#pragma once
// FM-1 state directory, persisted device state, downloads cache, backups.

#include <cstdint>
#include <string>

namespace fm1 {

struct DeviceState {
    std::string identity;      // e.g. FM-1_918
    std::string mode;          // running | loader | download | unknown
    std::string portName;
    uint32_t flashJedec{0};    // 0 = unknown
    std::string chipSource;    // reported | assumed | user_set | unknown
    long long checkedAt{0};    // epoch seconds
    bool connected{false};
};

struct Settings {
    bool showBeta{false};
    bool previewAudio{true};
    int previewPanel{0};       // 0 = fit scaled, 1 = 1:1 centre
    bool autoCheckChip{true};
    uint32_t manualChip{0};    // user-set chip when device not connected
};

class AppPaths {
public:
    AppPaths();
    explicit AppPaths(std::string root);
    const std::string& root() const { return root_; }
    std::string dir(const std::string& name) const;
    std::string file(const std::string& name) const;
    bool ensureDirs(std::string& error) const;

    std::string catalogCacheFile() const { return file("catalog.json"); }
    std::string catalogMetaFile() const { return file("catalog.meta"); }
    std::string deviceStateFile() const { return file("device.json"); }
    std::string settingsFile() const { return file("settings.txt"); }
    std::string packagesDir() const { return dir("packages"); }
    std::string backupsDir() const { return dir("backups"); }
    std::string probesDir() const { return dir("probes"); }
    std::string logsDir() const { return dir("logs"); }

    bool loadDevice(DeviceState& out) const;
    bool saveDevice(const DeviceState& st) const;
    bool loadSettings(Settings& out) const;
    bool saveSettings(const Settings& st) const;

    static std::string defaultRoot();

private:
    std::string root_;
};

bool readFileBytes(const std::string& path, std::string& out);
bool writeFileBytes(const std::string& path, const std::string& data);
bool fileExists(const std::string& path);
long long fileMtime(const std::string& path);
std::string trim(const std::string& s);

} // namespace fm1
