// Host unit tests for fm1zero core (no LVGL).
#include "catalog.h"
#include "fwsc.h"
#include "json.h"
#include "paths.h"
#include "sha256.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <unistd.h>
#include <sstream>
#include <string>
#include <vector>

using namespace fm1;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static std::string slurp(const std::string& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

static std::vector<uint8_t> makePackage(const std::string& product) {
    std::vector<uint8_t> raw(20 * 0x30 + 0x1000, 0x00);
    for (int i = 0; i < 20; ++i) raw[i * 0x30 + 0x2F] = 0x7D;
    for (size_t i = 0; i < product.size() && i < 20; ++i) {
        raw[static_cast<size_t>(i * 0x30 + 0x2F)] = static_cast<uint8_t>((product[i] + i + 1) & 0xFF);
    }
    return raw;
}

int main() {
    // SHA-256 known vectors
    CHECK(Sha256::hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(Sha256::hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

    // fwsc identity decode
    std::string product, err;
    auto pkg = makePackage("FM-1_918");
    CHECK(parsePackageIdentity(pkg, product, err));
    CHECK(product == "FM-1_918");
    auto info = inspectPackage(pkg);
    CHECK(info.valid && info.model == "FM-1");

    // JSON + catalog
    JsonValue v;
    CHECK(parseJson("{\"a\":[1,true,\"x\\u00e9\",null,{\"b\":-2.5}]}", v, err));
    CHECK(v.isObject() && v.get("a")->isArray() && v.get("a")->arr.size() == 5);
    CHECK(v.get("a")->arr[2].str == "x\xc3\xa9");
    CHECK(v.get("a")->arr[4].get("b")->number == -2.5);

    Catalog cat;
    const std::string catJson = R"({
      "updated": "2026-12-19 06:03 UTC",
      "firmwares": [
        {"id":"felucca","name":"Felucca","version":"1.8.5","author":"hugelton","lic":"GPL-3.0","repo":"hugelton/Felucca","what":"w","kind":"synth","chip":"new","beta":false,"pkg":"fw/felucca-1.8.5.fwsc","sha256":"aa","size":612216,"product":"FM-1_918","ident":"FM-1_91\\d","devices":["m-vave-fm-1"]},
        {"id":"salt","name":"Salt","version":"0.9","author":"c","lic":"GPL-3.0","repo":"c/s","what":"w","kind":"synth","chip":"old","beta":true,"pkg":"fw/salt.fwsc","sha256":"bb","size":609662,"product":"FM-1_909","ident":"x","devices":["m-vave-fm-1"]},
        {"id":"bubba","name":"Bubba","version":"0.10","author":"b","lic":"MIT","repo":"b/bubba","what":"w","kind":"groove","chip":"any","beta":true,"pkg":"fw/bubba.fwsc","sha256":"cc","size":699956,"product":"FM-1_003","ident":"x","devices":["m-vave-fm-1"]},
        {"id":"smk","name":"SMK","version":"1","author":"m","lic":"MIT","repo":"m/s","what":"w","kind":"synth","chip":"new","beta":false,"pkg":"fw/smk.fwsc","sha256":"dd","size":1,"product":"SMK-37 Pro_1","ident":"x","devices":["m-vave-smk-37-pro"]}
      ]
    })";
    CHECK(loadCatalogFromJson(catJson, "https://thefirmwarehub.com/", cat, err));
    CHECK(cat.valid && cat.entries.size() == 4);
    CHECK(cat.entries[0].pkg == "https://thefirmwarehub.com/fw/felucca-1.8.5.fwsc");
    CHECK(cat.entries[0].repo == "https://github.com/hugelton/Felucca");
    CHECK(cat.entries[0].chip == ChipSupport::New && cat.entries[0].fm1Device);

    ChipFilter f;
    f.deviceJedec = kJedecNew;
    f.showBeta = false;
    auto rows = filterCatalog(cat, f);
    CHECK(rows.size() == 1 && rows[0]->id == "felucca");  // old hidden, beta hidden, smk excluded
    f.showBeta = true;
    rows = filterCatalog(cat, f);
    CHECK(rows.size() == 2);  // felucca + bubba(any)
    // never old on new chip regardless of beta
    for (const auto* e : rows) CHECK(e->id != "salt");

    f.deviceJedec = kJedecOld;
    f.showBeta = true;
    rows = filterCatalog(cat, f);
    CHECK(rows.size() == 2);  // salt + bubba; felucca(new) hidden

    f.deviceJedec = 0;  // unknown: only any
    rows = filterCatalog(cat, f);
    CHECK(rows.size() == 1 && rows[0]->id == "bubba");

    // paths/settings round trip in a temp dir
    fm1::AppPaths paths("/tmp/fm1zero-test-" + std::to_string(::getpid()));
    std::string perr;
    CHECK(paths.ensureDirs(perr));
    Settings st;
    st.showBeta = true;
    st.previewAudio = false;
    st.manualChip = kJedecNew;
    CHECK(paths.saveSettings(st));
    Settings st2;
    CHECK(paths.loadSettings(st2));
    CHECK(st2.showBeta && !st2.previewAudio && st2.manualChip == kJedecNew);
    DeviceState ds;
    ds.identity = "FM-1_918";
    ds.flashJedec = kJedecNew;
    ds.chipSource = "reported";
    ds.mode = "running";
    ds.connected = true;
    CHECK(paths.saveDevice(ds));
    DeviceState ds2;
    CHECK(paths.loadDevice(ds2));
    CHECK(ds2.identity == "FM-1_918" && ds2.flashJedec == kJedecNew && ds2.chipSource == "reported" && ds2.connected);

    // real catalog file test when present (env FM1ZERO_TEST_CATALOG)
    if (const char* realCat = std::getenv("FM1ZERO_TEST_CATALOG")) {
        Catalog rc;
        CHECK(loadCatalogFromJson(slurp(realCat), "https://thefirmwarehub.com/", rc, err));
        if (rc.valid) {
            std::printf("real catalog: %zu entries, updated %s\n", rc.entries.size(), rc.updated.c_str());
            ChipFilter nf;
            nf.deviceJedec = kJedecNew;
            nf.showBeta = true;
            auto nr = filterCatalog(rc, nf);
            bool anyOld = false;
            for (auto* e : nr) if (e->chip == ChipSupport::Old) anyOld = true;
            CHECK(!anyOld);
            std::printf("new-chip visible: %zu\n", nr.size());
        }
    }

    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("ALL CORE TESTS PASSED\n");
    return 0;
}
