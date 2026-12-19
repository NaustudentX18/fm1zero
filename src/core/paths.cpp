#include "paths.h"

#include "fwsc.h"

#include <sys/stat.h>
#include <sys/types.h>
#include <ctime>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fm1 {
std::string trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\n' || s[a] == '\r' || s[a] == '\t')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\n' || s[b - 1] == '\r' || s[b - 1] == '\t')) --b;
    return s.substr(a, b - a);
}

std::string AppPaths::defaultRoot() {
    if (const char* env = std::getenv("FM1ZERO_HOME"); env && env[0]) return env;
    const char* xdg = std::getenv("XDG_DATA_HOME");
    if (xdg && xdg[0]) return std::string(xdg) + "/fm1zero";
    const char* home = std::getenv("HOME");
    if (home && home[0]) return std::string(home) + "/.local/share/fm1zero";
    return "/tmp/fm1zero";
}

AppPaths::AppPaths() : AppPaths(defaultRoot()) {}
AppPaths::AppPaths(std::string root) : root_(std::move(root)) {}

std::string AppPaths::dir(const std::string& name) const { return root_ + "/" + name; }
std::string AppPaths::file(const std::string& name) const { return root_ + "/" + name; }

bool AppPaths::ensureDirs(std::string& error) const {
    std::error_code ec;
    for (const auto& d : {root_, packagesDir(), backupsDir(), probesDir(), logsDir()}) {
        std::filesystem::create_directories(d, ec);
        if (ec) {
            error = "cannot create " + d + ": " + ec.message();
            return false;
        }
    }
    return true;
}

bool readFileBytes(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

bool writeFileBytes(const std::string& path, const std::string& data) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
        if (!out) return false;
    }
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        std::remove(tmp.c_str());
        return false;
    }
    return true;
}

bool fileExists(const std::string& path) {
    struct stat st {};
    return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

long long fileMtime(const std::string& path) {
    struct stat st {};
    if (stat(path.c_str(), &st) != 0) return 0;
    return static_cast<long long>(st.st_mtime);
}

bool AppPaths::loadDevice(DeviceState& out) const {
    std::string text;
    if (!readFileBytes(deviceStateFile(), text)) return false;
    std::istringstream in(text);
    std::string line;
    out = DeviceState{};
    while (std::getline(in, line)) {
        const auto p = line.find('=');
        if (p == std::string::npos) continue;
        const auto k = line.substr(0, p);
        const auto v = line.substr(p + 1);
        if (k == "identity") out.identity = v;
        else if (k == "mode") out.mode = v;
        else if (k == "port") out.portName = v;
        else if (k == "flash") out.flashJedec = static_cast<uint32_t>(std::strtoul(v.c_str(), nullptr, 0));
        else if (k == "chipSource") out.chipSource = v;
        else if (k == "checkedAt") out.checkedAt = std::atoll(v.c_str());
        else if (k == "connected") out.connected = v == "1";
    }
    return true;
}

bool AppPaths::saveDevice(const DeviceState& st) const {
    std::ostringstream o;
    o << "identity=" << st.identity << "\n"
      << "mode=" << st.mode << "\n"
      << "port=" << st.portName << "\n"
      << "flash=" << st.flashJedec << "\n"
      << "chipSource=" << st.chipSource << "\n"
      << "checkedAt=" << st.checkedAt << "\n"
      << "connected=" << (st.connected ? 1 : 0) << "\n";
    return writeFileBytes(deviceStateFile(), o.str());
}

bool AppPaths::loadSettings(Settings& out) const {
    std::string text;
    if (!readFileBytes(settingsFile(), text)) return false;
    std::istringstream in(text);
    std::string line;
    out = Settings{};
    while (std::getline(in, line)) {
        const auto p = line.find('=');
        if (p == std::string::npos) continue;
        const auto k = line.substr(0, p);
        const auto v = line.substr(p + 1);
        if (k == "showBeta") out.showBeta = v == "1";
        else if (k == "previewAudio") out.previewAudio = v == "1";
        else if (k == "previewPanel") out.previewPanel = std::atoi(v.c_str());
        else if (k == "autoCheckChip") out.autoCheckChip = v == "1";
        else if (k == "manualChip") out.manualChip = static_cast<uint32_t>(std::strtoul(v.c_str(), nullptr, 0));
    }
    return true;
}

bool AppPaths::saveSettings(const Settings& st) const {
    std::ostringstream o;
    o << "showBeta=" << (st.showBeta ? 1 : 0) << "\n"
      << "previewAudio=" << (st.previewAudio ? 1 : 0) << "\n"
      << "previewPanel=" << st.previewPanel << "\n"
      << "autoCheckChip=" << (st.autoCheckChip ? 1 : 0) << "\n"
      << "manualChip=" << st.manualChip << "\n";
    return writeFileBytes(settingsFile(), o.str());
}

} // namespace fm1
