#pragma once
// Firmware Hub catalog model and compatibility rules.

#include <cstdint>
#include <string>
#include <vector>

namespace fm1 {

enum class ChipSupport { Old, New, Any, Unknown };

struct CatalogEntry {
    std::string id;
    std::string name;
    std::string version;
    std::string author;
    std::string license;
    std::string repo;
    std::string what;
    std::string kind;
    std::string pkg;       // absolute URL
    std::string sha256;
    std::string product;   // exact identity e.g. FM-1_918
    std::string ident;     // regex
    std::string loader;
    std::string notice;
    std::string hubId;
    uint32_t size{0};
    ChipSupport chip{ChipSupport::Unknown};
    bool beta{false};
    bool externalInstall{false};
    bool linkOnly{false};
    bool fm1Device{false};
};

struct Catalog {
    std::string updated;
    std::vector<CatalogEntry> entries;
    std::string source;  // where it came from (path or URL)
    bool valid{false};
};

struct ChipFilter {
    // Device chip: 0 = unknown, kJedecOld, kJedecNew
    uint32_t deviceJedec{0};
    bool showBeta{false};
    bool allowUntestedAny{true};
};

// Parse catalog.json (hub schema) into a Catalog. `hubBase` is used to resolve relative pkg paths.
bool loadCatalogFromJson(const std::string& jsonText, const std::string& hubBase, Catalog& out, std::string& error);

// Compatibility rules. Never offer chip:old to a new-chip unit.
bool isCompatible(const CatalogEntry& e, uint32_t deviceJedec);

// Entries to show for a device chip (plus optional search over name/id/author).
std::vector<const CatalogEntry*> filterCatalog(const Catalog& catalog, const ChipFilter& filter, const std::string& search = "");

const char* chipLabel(ChipSupport chip);

} // namespace fm1
