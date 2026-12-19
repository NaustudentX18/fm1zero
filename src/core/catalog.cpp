#include "catalog.h"

#include "fwsc.h"
#include "json.h"

#include <algorithm>
#include <cctype>

namespace fm1 {
namespace {

ChipSupport chipFromString(const std::string& s) {
    if (s == "new") return ChipSupport::New;
    if (s == "old") return ChipSupport::Old;
    if (s == "any") return ChipSupport::Any;
    return ChipSupport::Unknown;
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string joinUrl(const std::string& base, const std::string& rel) {
    if (rel.rfind("http://", 0) == 0 || rel.rfind("https://", 0) == 0) return rel;
    if (base.empty()) return rel;
    std::string b = base;
    if (!b.empty() && b.back() != '/') b.push_back('/');
    std::string r = rel;
    while (!r.empty() && r.front() == '/') r.erase(r.begin());
    return b + r;
}

} // namespace

const char* chipLabel(ChipSupport chip) {
    switch (chip) {
        case ChipSupport::New: return "new chip";
        case ChipSupport::Old: return "old chip";
        case ChipSupport::Any: return "any chip";
        default: return "unknown";
    }
}

bool loadCatalogFromJson(const std::string& jsonText, const std::string& hubBase, Catalog& out, std::string& error) {
    out = Catalog{};
    JsonValue root;
    if (!parseJson(jsonText, root, error)) return false;
    if (!root.isObject()) {
        error = "catalog root is not an object";
        return false;
    }
    out.updated = root.getString("updated");
    const auto* fws = root.get("firmwares");
    if (!fws || !fws->isArray()) {
        error = "catalog has no firmwares array";
        return false;
    }
    const std::string base = hubBase.empty() ? "https://thefirmwarehub.com/" : hubBase;
    for (const auto& v : fws->arr) {
        if (!v.isObject()) continue;
        CatalogEntry e;
        e.id = v.getString("id");
        if (e.id.empty()) continue;
        e.name = v.getString("name", e.id);
        e.version = v.getString("version");
        e.author = v.getString("author");
        e.license = v.getString("lic");
        e.repo = v.getString("repo");
        if (!e.repo.empty() && e.repo.find("://") == std::string::npos) {
            e.repo = "https://github.com/" + e.repo;
        }
        e.what = v.getString("what");
        e.kind = v.getString("kind");
        e.sha256 = v.getString("sha256");
        e.product = v.getString("product");
        e.ident = v.getString("ident");
        e.loader = v.getString("loader");
        e.notice = v.getString("notice");
        e.hubId = e.id;
        e.size = static_cast<uint32_t>(v.getNumber("size", 0));
        e.chip = chipFromString(v.getString("chip"));
        e.beta = v.getBool("beta");
        e.externalInstall = v.has("externalInstall");
        e.linkOnly = v.getBool("linkOnly") || v.getBool("noConvert");
        const auto* pkg = v.get("pkg");
        if (pkg && pkg->isString()) {
            e.pkg = joinUrl(base, pkg->str);
        }
        const auto* devs = v.get("devices");
        if (devs && devs->isArray()) {
            for (const auto& d : devs->arr) {
                if (d.isString() && d.str == "m-vave-fm-1") e.fm1Device = true;
            }
        } else {
            e.fm1Device = false;
        }
        out.entries.push_back(std::move(e));
    }
    out.valid = true;
    return true;
}

bool isCompatible(const CatalogEntry& e, uint32_t deviceJedec) {
    if (!e.fm1Device) return false;
    if (deviceJedec == kJedecNew) {
        // Hard rule: never show chip:old to a new-chip unit.
        return e.chip == ChipSupport::New || e.chip == ChipSupport::Any;
    }
    if (deviceJedec == kJedecOld) {
        return e.chip == ChipSupport::Old || e.chip == ChipSupport::Any;
    }
    // Unknown device chip: only entries verified for any chip are safe to show.
    return e.chip == ChipSupport::Any;
}

std::vector<const CatalogEntry*> filterCatalog(const Catalog& catalog, const ChipFilter& filter, const std::string& search) {
    std::vector<const CatalogEntry*> out;
    const std::string q = lower(search);
    for (const auto& e : catalog.entries) {
        if (!isCompatible(e, filter.deviceJedec)) continue;
        if (e.beta && !filter.showBeta) continue;
        if (e.chip == ChipSupport::Any && !filter.allowUntestedAny) continue;
        if (!q.empty()) {
            const std::string hay = lower(e.name + " " + e.id + " " + e.author + " " + e.kind);
            if (hay.find(q) == std::string::npos) continue;
        }
        out.push_back(&e);
    }
    std::sort(out.begin(), out.end(), [](const CatalogEntry* a, const CatalogEntry* b) {
        return lower(a->name) < lower(b->name);
    });
    return out;
}

} // namespace fm1
