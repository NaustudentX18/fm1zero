#include "ui.h"
#include "linux_input.h"
#include "logger.h"
#include "asset_manager.h"
#include "screenshot_service.h"
#if USE_DESKTOP
#include "desktop_simulator_frame.h"
#else
#if APP_USE_DRM
#include "src/drivers/display/drm/lv_linux_drm.h"
#else
#include "src/drivers/display/fb/lv_linux_fbdev.h"
#endif
#endif

#include "fwsc.h"
#include "sha256.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

#include <thread>
#include <chrono>
#include <cstdlib>
#include <csignal>

namespace ui {
namespace {

lv_font_t* gFontSmall = nullptr;   // 10
lv_font_t* gFontBody = nullptr;    // 12
lv_font_t* gFontTitle = nullptr;   // 14
lv_font_t* gFontBig = nullptr;     // 20

lv_font_t* fontSmall() { return gFontSmall ? gFontSmall : const_cast<lv_font_t*>(&lv_font_montserrat_10); }
lv_font_t* fontBody() { return gFontBody ? gFontBody : const_cast<lv_font_t*>(&lv_font_montserrat_12); }
lv_font_t* fontTitle() { return gFontTitle ? gFontTitle : const_cast<lv_font_t*>(&lv_font_montserrat_14); }
lv_font_t* fontBig() { return gFontBig ? gFontBig : const_cast<lv_font_t*>(&lv_font_montserrat_20); }

struct App {
    std::unique_ptr<app::AssetManager> assets;
    fm1::AppCore core;
    UiState st;
    lv_obj_t* root{nullptr};
    lv_obj_t* content{nullptr};
    lv_obj_t* header{nullptr};
    lv_obj_t* footer{nullptr};
    lv_timer_t* pollTimer{nullptr};
    lv_timer_t* msgTimer{nullptr};
    bool dirty{true};
    bool running{true};
    bool quitRequested{false};
#if USE_DESKTOP
    int autopilotScreen{-1};
#endif
};

App* gApp = nullptr;

lv_obj_t* box(lv_obj_t* parent, int w, int h, uint32_t bg, int radius = 4) {
    auto* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

lv_obj_t* label(lv_obj_t* parent, const char* text, uint32_t color, lv_font_t* font, int w = LV_SIZE_CONTENT) {
    auto* l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_font(l, font, 0);
    if (w != LV_SIZE_CONTENT) lv_obj_set_width(l, w);
    return l;
}

void setMsg(App& a, const std::string& m) {
    a.st.message = m;
    a.st.messageTick = lv_tick_get();
    a.dirty = true;
}

std::string humanSize(uint32_t n) {
    char buf[32];
    if (n >= 1024 * 1024) std::snprintf(buf, sizeof(buf), "%.1f MB", n / 1048576.0);
    else std::snprintf(buf, sizeof(buf), "%u KB", (n + 1023) / 1024);
    return buf;
}

uint32_t chipColor(fm1::ChipSupport c) {
    switch (c) {
        case fm1::ChipSupport::New: return kChipNew;
        case fm1::ChipSupport::Old: return kChipOld;
        case fm1::ChipSupport::Any: return kChipAny;
        default: return kTextDim;
    }
}

const char* chipShort(fm1::ChipSupport c) {
    switch (c) {
        case fm1::ChipSupport::New: return "NEW";
        case fm1::ChipSupport::Old: return "OLD";
        case fm1::ChipSupport::Any: return "ANY";
        default: return "?";
    }
}

void buildChrome(App& a);
void buildHome(App& a);
void buildCheck(App& a);
void buildStore(App& a);
void buildDetail(App& a);
void buildPreview(App& a);
void buildFlash(App& a);
void buildSettings(App& a);
void buildRescue(App& a);

void rebuild(App& a) {
    if (!a.root) return;
    if (a.header) { lv_obj_delete(a.header); a.header = nullptr; }
    if (a.footer) { lv_obj_delete(a.footer); a.footer = nullptr; }
    if (a.content) { lv_obj_delete(a.content); a.content = nullptr; }
    a.st.previewCanvas = nullptr;
    buildChrome(a);
    switch (a.st.screen) {
        case ScreenId::Home: buildHome(a); break;
        case ScreenId::Store: buildStore(a); break;
        case ScreenId::Detail: buildDetail(a); break;
        case ScreenId::Check: buildCheck(a); break;
        case ScreenId::Preview: buildPreview(a); break;
        case ScreenId::Flash: buildFlash(a); break;
        case ScreenId::Settings: buildSettings(a); break;
        case ScreenId::Rescue: buildRescue(a); break;
    }
    a.dirty = false;
}

// ---- header / footer ----
void buildChrome(App& a) {
    lv_obj_t* r = a.root;
    a.header = box(r, 320, 22, kPanel, 0);
    lv_obj_align(a.header, LV_ALIGN_TOP_LEFT, 0, 0);
    // brand dot + title
    auto* dot = box(a.header, 8, 8, kAccent, 4);
    lv_obj_align(dot, LV_ALIGN_LEFT_MID, 8, 0);
    std::string title = "FM-1ZERO";
    const char* sub = "home";
    switch (a.st.screen) {
        case ScreenId::Home: sub = "home"; break;
        case ScreenId::Store: sub = "store"; break;
        case ScreenId::Detail: sub = "firmware"; break;
        case ScreenId::Check: sub = "check device"; break;
        case ScreenId::Preview: sub = "preview"; break;
        case ScreenId::Flash: sub = "flash"; break;
        case ScreenId::Settings: sub = "settings"; break;
        case ScreenId::Rescue: sub = "rescue"; break;
    }
    auto* t = label(a.header, title.c_str(), kText, fontTitle());
    lv_obj_align(t, LV_ALIGN_LEFT_MID, 22, 0);
    auto* s = label(a.header, sub, kMagenta, fontSmall());
    lv_obj_align(s, LV_ALIGN_RIGHT_MID, -8, 0);

    a.content = box(r, 320, 122, kBg, 0);
    lv_obj_align(a.content, LV_ALIGN_TOP_LEFT, 0, 22);

    a.footer = box(r, 320, 26, kPanel, 0);
    lv_obj_align(a.footer, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    const char* hint = "";
    switch (a.st.screen) {
        case ScreenId::Home: hint = "Z/C move   Enter select   Esc (hold)=exit"; break;
        case ScreenId::Store: hint = "F/X scroll  Z/C page  Enter open  B beta  Esc"; break;
        case ScreenId::Detail: hint = "Enter download  P preview  F flash  Esc"; break;
        case ScreenId::Check: hint = "Enter = check now   U = set chip   Esc back"; break;
        case ScreenId::Preview: hint = "Enter = emulate   Esc back"; break;
        case ScreenId::Flash: hint = "Enter = flash   Esc cancel   DO NOT UNPLUG"; break;
        case ScreenId::Settings: hint = "Enter beta  A audio  Esc back"; break;
        case ScreenId::Rescue: hint = "B = backup   R = restore stock   Esc back"; break;
    }
    auto* hl = label(a.footer, hint, kTextDim, fontSmall());
    lv_obj_align(hl, LV_ALIGN_LEFT_MID, 8, 0);
}

// ---- screens ----
void buildHome(App& a) {
    lv_obj_t* c = a.content;
    // Device card
    auto* card = box(c, 304, 44, kPanel, 6);
    lv_obj_align(card, LV_ALIGN_TOP_LEFT, 8, 4);
    auto* dot = box(card, 6, 6, a.core.device.connected ? kGreen : kRed, 3);
    lv_obj_align(dot, LV_ALIGN_TOP_LEFT, 8, 8);
    auto* tl = label(card, a.core.device.connected ? "FM-1 connected" : "No FM-1 connected", kText, fontBody());
    lv_obj_align(tl, LV_ALIGN_TOP_LEFT, 20, 4);
    std::string devline = a.core.chipSummary();
    auto* cl = label(card, devline.c_str(), a.core.effectiveChip() ? kAccent : kAmber, fontSmall());
    lv_obj_align(cl, LV_ALIGN_TOP_LEFT, 20, 22);
    if (!a.core.device.identity.empty()) {
        auto* il = label(card, a.core.device.identity.c_str(), kMagenta, fontSmall());
        lv_obj_align(il, LV_ALIGN_RIGHT_MID, -8, -6);
        auto* ml = label(card, a.core.device.mode.c_str(), kTextDim, fontSmall());
        lv_obj_align(ml, LV_ALIGN_RIGHT_MID, -8, 8);
    }

    // Menu tiles (2 columns)
    struct Tile { const char* name; const char* desc; ScreenId to; uint32_t col; };
    const Tile tiles[] = {
        {"Store", "firmwares, chip-filtered", ScreenId::Store, kAccent},
        {"Check device", "identity + flash chip", ScreenId::Check, kMagenta},
        {"Preview", "boot in FM-1 emulator", ScreenId::Preview, kViolet},
        {"Flash", "write via USB-MIDI", ScreenId::Flash, kGreen},
        {"Settings", "catalog, audio, beta", ScreenId::Settings, kAmber},
        {"Rescue", "download mode, backups", ScreenId::Rescue, kRed},
    };
    int idx = 0;
    for (const auto& t : tiles) {
        const int col = idx % 2, row = idx / 2;
        auto* tile = box(c, 148, 22, kPanel2, 5);
        lv_obj_align(tile, LV_ALIGN_TOP_LEFT, 8 + col * 156, 50 + row * 24);
        auto* bar = box(tile, 3, 22, t.col, 2);
        lv_obj_align(bar, LV_ALIGN_LEFT_MID, 0, 0);
        auto* name = label(tile, t.name, kText, fontBody());
        lv_obj_align(name, LV_ALIGN_LEFT_MID, 10, -4);
        auto* desc = label(tile, t.desc, kTextDim, fontSmall());
        lv_obj_align(desc, LV_ALIGN_LEFT_MID, 10, 6);
        // store target in user_data
        lv_obj_set_user_data(tile, reinterpret_cast<void*>(static_cast<uintptr_t>(t.to)));
        lv_obj_add_flag(tile, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(tile, [](lv_event_t* e) {
            if (!gApp) return;
            auto* obj = static_cast<lv_obj_t*>(lv_event_get_target(e));
            const auto to = static_cast<ScreenId>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(obj)));
            // handled by key navigation in poll; click support for desktop only
            (void)to;
        }, LV_EVENT_CLICKED, nullptr);
        ++idx;
    }
}

void buildCheck(App& a) {
    lv_obj_t* c = a.content;
    auto* title = label(c, "Device check (USB-MIDI)", kText, fontTitle());
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, 8, 4);
    int y = 24;
    auto row = [&](const char* k, std::string v, uint32_t col) {
        auto* bar = box(c, 3, 14, col, 1);
        lv_obj_align(bar, LV_ALIGN_TOP_LEFT, 8, y + 2);
        auto* kl = label(c, k, kTextDim, fontSmall());
        lv_obj_align(kl, LV_ALIGN_TOP_LEFT, 16, y + 3);
        auto* vl = label(c, v.c_str(), kText, fontBody(), 180);
        lv_obj_align(vl, LV_ALIGN_TOP_LEFT, 106, y);
        y += 16;
    };
    row("Status", a.core.checkBusy() ? "checking..." : (a.core.device.connected ? "connected" : "not found"), a.core.device.connected ? kGreen : kAmber);
    row("Identity", a.core.device.identity.empty() ? "-" : a.core.device.identity, kText);
    row("Mode", a.core.device.mode.empty() ? "-" : a.core.device.mode, kText);
    row("Flash chip", a.core.effectiveChip() ? fm1::flashPartName(a.core.effectiveChip()) : "unknown", kAccent);
    row("Chip source", a.core.chipSource(), kTextDim);
    if (a.core.device.checkedAt) {
        char buf[48];
        std::time_t t = a.core.device.checkedAt;
        std::strftime(buf, sizeof(buf), "last check %H:%M:%S", std::localtime(&t));
        auto* cl2 = label(c, buf, kTextDim, fontSmall());
        lv_obj_align(cl2, LV_ALIGN_BOTTOM_LEFT, 10, -2);
    }
}

void buildStore(App& a) {
    lv_obj_t* c = a.content;
    // filter row
    auto* f = box(c, 304, 16, kPanel, 4);
    lv_obj_align(f, LV_ALIGN_TOP_LEFT, 8, 2);
    std::string ftext = std::string("Chip ") + (a.core.effectiveChip() == fm1::kJedecNew ? "NEW" : a.core.effectiveChip() == fm1::kJedecOld ? "OLD" : "?") +
                        "  " + std::to_string(a.core.visible.size()) + " fw  beta " + (a.core.settings.showBeta ? "on" : "off");
    auto* fl = label(f, ftext.c_str(), kAccent, fontSmall());
    lv_obj_align(fl, LV_ALIGN_LEFT_MID, 6, 0);

    if (a.core.visible.empty()) {
        auto* el = label(c, a.core.effectiveChip() ? "No firmware matches this chip filter." : "Run Check device first (chip unknown).", kAmber, fontBody(), 280);
        lv_obj_align(el, LV_ALIGN_TOP_LEFT, 12, 40);
        return;
    }
    const int n = static_cast<int>(a.core.visible.size());
    const int rows = 4;
    const int rowH = 23;
    int first = a.core.settings.showBeta ? 0 : 0;
    (void)first;
    if (a.st.storeIndex < a.st.storeScroll) a.st.storeScroll = a.st.storeIndex;
    if (a.st.storeIndex >= a.st.storeScroll + rows) a.st.storeScroll = a.st.storeIndex - rows + 1;
    if (a.st.storeScroll > n - rows) a.st.storeScroll = std::max(0, n - rows);
    for (int i = 0; i < rows && a.st.storeScroll + i < n; ++i) {
        const int idx = a.st.storeScroll + i;
        const auto* e = a.core.visible[static_cast<size_t>(idx)];
        const bool sel = idx == a.st.storeIndex;
        auto* row = box(c, 304, rowH - 1, sel ? kPanel2 : kPanel, 4);
        lv_obj_align(row, LV_ALIGN_TOP_LEFT, 8, 19 + i * rowH);
        if (sel) {
            auto* edge = box(row, 2, rowH - 1, kAccent, 1);
            lv_obj_align(edge, LV_ALIGN_LEFT_MID, 0, 0);
        }
        auto* nm = label(row, e->name.c_str(), sel ? kText : kTextDim, fontSmall(), 128);
        lv_obj_align(nm, LV_ALIGN_LEFT_MID, 8, -5);
        std::string sub = e->author + " | " + e->kind;
        auto* sb = label(row, sub.c_str(), kTextDim, fontSmall(), 128);
        lv_obj_align(sb, LV_ALIGN_LEFT_MID, 8, 6);
        auto* badge = box(row, 28, 12, chipColor(e->chip), 3);
        lv_obj_align(badge, LV_ALIGN_RIGHT_MID, -62, -5);
        auto* bl = label(badge, chipShort(e->chip), kBg, fontSmall());
        lv_obj_center(bl);
        if (e->beta) {
            auto* bb = label(row, "b", kAmber, fontSmall());
            lv_obj_align(bb, LV_ALIGN_RIGHT_MID, -48, -5);
        }
        auto* ver = label(row, e->version.c_str(), kMagenta, fontSmall(), 44);
        lv_obj_set_style_text_align(ver, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(ver, LV_ALIGN_RIGHT_MID, -6, 5);
    }
    // scroll indicator
    char ind[24];
    std::snprintf(ind, sizeof(ind), "%d/%d", a.st.storeIndex + 1, n);
    auto* il = label(c, ind, kTextDim, fontSmall());
    lv_obj_align(il, LV_ALIGN_TOP_RIGHT, -10, 4);
}

void buildDetail(App& a) {
    lv_obj_t* c = a.content;
    if (a.core.visible.empty() || a.st.selected < 0 || a.st.selected >= static_cast<int>(a.core.visible.size())) {
        auto* el = label(c, "Nothing selected", kTextDim, fontBody());
        lv_obj_center(el);
        return;
    }
    const auto* e = a.core.visible[static_cast<size_t>(a.st.selected)];
    auto* nm = label(c, e->name.c_str(), kText, fontTitle(), 200);
    lv_obj_align(nm, LV_ALIGN_TOP_LEFT, 8, 2);
    auto* badge = box(c, 34, 13, chipColor(e->chip), 3);
    lv_obj_align(badge, LV_ALIGN_TOP_RIGHT, -8, 4);
    auto* bl = label(badge, chipShort(e->chip), kBg, fontSmall());
    lv_obj_center(bl);
    std::string meta = "v" + e->version + " | " + e->author + " | " + e->kind + " | " + e->license;
    auto* ml = label(c, meta.c_str(), kMagenta, fontSmall(), 300);
    lv_obj_align(ml, LV_ALIGN_TOP_LEFT, 8, 18);
    // wrap description to ~300px; limit lines
    auto* desc = label(c, e->what.c_str(), kText, fontSmall(), 300);
    lv_obj_set_style_text_line_space(desc, 1, 0);
    lv_obj_set_height(desc, 46);
    lv_label_set_long_mode(desc, LV_LABEL_LONG_DOT);
    lv_obj_align(desc, LV_ALIGN_TOP_LEFT, 8, 32);
    std::string line2 = "id " + e->product + "  " + humanSize(e->size) + "  sha " + e->sha256.substr(0, 8);
    auto* l2 = label(c, line2.c_str(), kTextDim, fontSmall(), 300);
    lv_obj_align(l2, LV_ALIGN_TOP_LEFT, 8, 80);
    const std::string dl = a.core.downloadedPath(*e);
    std::string stt = dl.empty() ? "not downloaded" : "downloaded (sha256 ok)";
    uint32_t col = dl.empty() ? kAmber : kGreen;
    auto* sl = label(c, stt.c_str(), col, fontSmall(), 300);
    lv_label_set_long_mode(sl, LV_LABEL_LONG_DOT);
    lv_obj_set_height(sl, 12);
    lv_obj_align(sl, LV_ALIGN_TOP_LEFT, 8, 92);
    if (!a.st.message.empty() && lv_tick_elaps(a.st.messageTick) < 7000) {
        auto* msg = label(c, a.st.message.c_str(), kAmber, fontSmall(), 300);
        lv_obj_set_height(msg, 12);
        lv_label_set_long_mode(msg, LV_LABEL_LONG_DOT);
        lv_obj_align(msg, LV_ALIGN_TOP_LEFT, 8, 105);
    }
}

void buildPreview(App& a) {
    lv_obj_t* c = a.content;
    auto* bg = box(c, 174, 118, kPanel, 5);
    lv_obj_align(bg, LV_ALIGN_TOP_LEFT, 3, 1);
    if (a.st.previewRgb.empty() || a.st.previewW != 240) {
        auto* ph = label(c, "FM-1 240x240 panel\n(Enter to boot in emulator)", kTextDim, fontSmall(), 160);
        lv_obj_set_style_text_align(ph, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(ph, LV_ALIGN_TOP_LEFT, 12, 46);
    }
    // left: emulator panel canvas 240x170 fit (scale 240x240 -> 170x170)
    if (!a.st.canvasBuf.empty()) {
        if (!a.st.previewCanvas || !lv_obj_is_valid(a.st.previewCanvas)) {
            a.st.canvasBuf.assign(170 * 170 * 4, 0);
            a.st.previewCanvas = lv_canvas_create(c);
            lv_canvas_set_buffer(a.st.previewCanvas, a.st.canvasBuf.data(), 170, 170, LV_COLOR_FORMAT_XRGB8888);
            lv_obj_align(a.st.previewCanvas, LV_ALIGN_TOP_LEFT, 5, 4);
        }
        // scale 240x240 rgb into 170x170 xrgb
        if (a.st.previewW == 240 && a.st.previewH == 240) {
            auto* buf = reinterpret_cast<uint32_t*>(a.st.canvasBuf.data());
            for (int y = 0; y < 170; ++y) {
                const int sy = y * 240 / 170;
                for (int x = 0; x < 170; ++x) {
                    const int sx = x * 240 / 170;
                    const uint8_t* p = &a.st.previewRgb[(static_cast<size_t>(sy) * 240 + sx) * 3];
                    // XRGB8888 little-endian: B G R X
                    buf[y * 170 + x] = (static_cast<uint32_t>(p[0]) << 16) | (static_cast<uint32_t>(p[1]) << 8) | p[2] | 0xFF000000u;
                }
            }
            lv_obj_invalidate(a.st.previewCanvas);
        }
    }
    // right column info
    auto* info = box(c, 136, 116, kPanel, 5);
    lv_obj_align(info, LV_ALIGN_TOP_RIGHT, -4, 3);
    const auto* e = (a.st.selected >= 0 && a.st.selected < static_cast<int>(a.core.visible.size())) ? a.core.visible[static_cast<size_t>(a.st.selected)] : nullptr;
    auto* nm = label(info, e ? e->name.c_str() : "Preview", kText, fontBody(), 126);
    lv_obj_align(nm, LV_ALIGN_TOP_LEFT, 5, 4);
    std::string speed = a.core.previewBusy() ? "booting in emulator..." : (a.st.previewShown ? "showing frame" : "no frame yet");
    auto* sp = label(info, speed.c_str(), kAccent, fontSmall(), 126);
    lv_obj_align(sp, LV_ALIGN_TOP_LEFT, 5, 22);
    std::string dbg = a.core.previewLog();
    if (!dbg.empty()) {
        auto* dl = label(info, dbg.c_str(), kTextDim, fontSmall(), 126);
        lv_obj_set_height(dl, 30);
        lv_label_set_long_mode(dl, LV_LABEL_LONG_DOT);
        lv_obj_align(dl, LV_ALIGN_TOP_LEFT, 5, 36);
    }
    auto* hint = label(info, "Slow-mo ~0.2-0.6x\nAudio: speaker", kMagenta, fontSmall(), 126);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_LEFT, 5, -4);
}

void buildFlash(App& a) {
    lv_obj_t* c = a.content;
    auto* t = label(c, "Flash over USB-MIDI", kText, fontTitle());
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 8, 2);
    const auto* e = (a.st.selected >= 0 && a.st.selected < static_cast<int>(a.core.visible.size())) ? a.core.visible[static_cast<size_t>(a.st.selected)] : nullptr;
    std::string pkg = e ? ("Package: " + e->name + " " + e->version + "  (" + e->product + ")") : "No package selected";
    auto* pl = label(c, pkg.c_str(), kAccent, fontSmall(), 300);
    lv_obj_align(pl, LV_ALIGN_TOP_LEFT, 8, 18);

    int y = 34;
    auto chk = [&](const char* k, bool ok, const char* v) {
        auto* ic = label(c, ok ? "+" : "x", ok ? kGreen : kRed, fontBody());
        lv_obj_align(ic, LV_ALIGN_TOP_LEFT, 8, y);
        auto* kl = label(c, k, kTextDim, fontSmall());
        lv_obj_align(kl, LV_ALIGN_TOP_LEFT, 20, y + 2);
        auto* vl = label(c, v, kText, fontSmall(), 150);
        lv_obj_align(vl, LV_ALIGN_TOP_LEFT, 150, y + 2);
        y += 14;
    };
    const std::string dl = e ? a.core.downloadedPath(*e) : "";
    const bool chipOk = e && a.core.effectiveChip() && ((a.core.effectiveChip() == fm1::kJedecNew && (e->chip == fm1::ChipSupport::New || e->chip == fm1::ChipSupport::Any)) || (a.core.effectiveChip() == fm1::kJedecOld && (e->chip == fm1::ChipSupport::Old || e->chip == fm1::ChipSupport::Any)));
    chk("device", a.core.device.connected, a.core.device.identity.empty() ? "no FM-1" : a.core.device.identity.c_str());
    chk("chip", a.core.effectiveChip() != 0, a.core.effectiveChip() == fm1::kJedecNew ? "NEW (UC25HQ80)" : a.core.effectiveChip() == fm1::kJedecOld ? "OLD (P25Q80)" : "unknown");
    chk("match", chipOk, e ? fm1::chipLabel(e->chip) : "-");
    chk("package+sha", !dl.empty(), dl.empty() ? "download in store" : "verified");
    chk("backup", a.core.hasBackup(), a.core.hasBackup() ? "on file" : "rescue screen first");

    // progress bar
    auto* bar = box(c, 300, 10, kPanel2, 3);
    lv_obj_align(bar, LV_ALIGN_TOP_LEFT, 8, 104);
    const int pct = a.core.flashPercent();
    if (pct > 0) {
        auto* fill = box(bar, std::max(2, 300 * pct / 100), 10, kGreen, 3);
        lv_obj_align(fill, LV_ALIGN_LEFT_MID, 0, 0);
    }
    std::string msg = a.core.flashBusy() ? (a.core.flashMessage().empty() ? "starting..." : a.core.flashMessage()) : (a.core.flashMessage().empty() ? "Enter = flash (after checks)" : a.core.flashMessage());
    auto* ml = label(c, msg.c_str(), a.core.flashBusy() ? kAccent : kAmber, fontSmall(), 300);
    lv_obj_set_height(ml, 12);
    lv_label_set_long_mode(ml, LV_LABEL_LONG_DOT);
    lv_obj_align(ml, LV_ALIGN_TOP_LEFT, 8, 94);
}

void buildSettings(App& a) {
    lv_obj_t* c = a.content;
    auto* t = label(c, "Settings", kText, fontTitle());
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 8, 2);
    int y = 22;
    auto item = [&](const char* k, std::string v, uint32_t col) {
        auto* kl = label(c, k, kText, fontSmall());
        lv_obj_align(kl, LV_ALIGN_TOP_LEFT, 10, y);
        auto* vl = label(c, v.c_str(), col, fontSmall(), 170);
        lv_obj_set_style_text_align(vl, LV_TEXT_ALIGN_RIGHT, 0);
        lv_label_set_long_mode(vl, LV_LABEL_LONG_DOT);
        lv_obj_align(vl, LV_ALIGN_TOP_RIGHT, -10, y);
        y += 15;
    };
    item("Beta firmwares", a.core.settings.showBeta ? "ON" : "OFF", a.core.settings.showBeta ? kGreen : kTextDim);
    item("Preview audio", a.core.settings.previewAudio ? "ON" : "OFF", a.core.settings.previewAudio ? kGreen : kTextDim);
    item("Catalog", std::to_string(a.core.catalog.entries.size()) + " entries", kAccent);
    item("Updated", a.core.catalog.updated, kTextDim);
    item("Source", a.core.catalog.source.empty() ? "-" : std::filesystem::path(a.core.catalog.source).filename().string(), kTextDim);
    item("Data dir", a.core.paths.root(), kTextDim);
    auto* attr = label(c, "Unofficial. FM-1 is a trademark of M-VAVE.", kTextDim, fontSmall(), 300);
    lv_obj_align(attr, LV_ALIGN_BOTTOM_LEFT, 10, -1);
}

void buildRescue(App& a) {
    lv_obj_t* c = a.content;
    auto* t = label(c, "Rescue & full backup", kRed, fontTitle());
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 8, 2);
    const char* lines[] = {
        "1. Put FM-1 in download mode: hold OCT- at power-on",
        "   (OCT- and OCT+ for 5 s if Felucca/SLOOP is running).",
        "2. Plug into the USB-A port. It appears as WL80UBOOT1.00.",
        "3. Backup reads all 1 MiB flash twice and saves a .bin.",
        "4. Only then write a compatible package to [0x4000, end).",
        "5. Restore stock V15/V16 or a compatible package.",
    };
    int y = 21;
    for (const char* l : lines) {
        auto* ll = label(c, l, kText, fontSmall(), 304);
        lv_obj_align(ll, LV_ALIGN_TOP_LEFT, 8, y);
        y += 13;
    }
    std::string bmsg = a.core.rescueBusy() ? a.core.rescueMessage() : (a.core.rescueMessage().empty() ? (a.core.hasBackup() ? "Backup: present on disk" : "Backup: NONE YET - back up before any flash") : a.core.rescueMessage());
    auto* note = label(c, bmsg.c_str(), (a.core.hasBackup() || a.core.rescueMessage().find("saved") != std::string::npos) ? kGreen : kAmber, fontSmall(), 304);
    lv_label_set_long_mode(note, LV_LABEL_LONG_DOT);
    lv_obj_set_height(note, 12);
    lv_obj_align(note, LV_ALIGN_BOTTOM_LEFT, 8, -1);
}

void switchScreen(App& a, ScreenId s) {
    a.st.screen = s;
    a.dirty = true;
}

// ---- key handling (global; LVGL keypad sends keys) ----
bool handleKey(App& a, uint32_t key, bool longPressed) {
    (void)longPressed;
    if (key == LV_KEY_ESC) {
        switch (a.st.screen) {
            case ScreenId::Home: return false;  // let app exit handle long esc
            case ScreenId::Detail: switchScreen(a, ScreenId::Store); return true;
            case ScreenId::Check:
            case ScreenId::Settings:
            case ScreenId::Rescue:
            case ScreenId::Preview:
            case ScreenId::Flash:
                switchScreen(a, ScreenId::Home); return true;
            case ScreenId::Store: switchScreen(a, ScreenId::Home); return true;
        }
        return true;
    }
    // normalise letters
    const uint32_t lo = (key >= 'A' && key <= 'Z') ? key - 'A' + 'a' : key;
    switch (a.st.screen) {
        case ScreenId::Home: {
            if (lo == 'z' || key == LV_KEY_LEFT || key == LV_KEY_UP) {
                // tile nav: 3 rows x 2 cols, keep simple: cycle focus via z/c row pairs
                a.st.storeIndex = (a.st.storeIndex + 6 - 1) % 6;
                return true;
            }
            if (lo == 'c' || key == LV_KEY_RIGHT || key == LV_KEY_DOWN) {
                a.st.storeIndex = (a.st.storeIndex + 1) % 6;
                return true;
            }
            if (key == LV_KEY_ENTER || lo == ' ' || lo == '\r' || lo == '\n') {
                const ScreenId map[6] = {ScreenId::Store, ScreenId::Check, ScreenId::Preview, ScreenId::Flash, ScreenId::Settings, ScreenId::Rescue};
                switchScreen(a, map[a.st.storeIndex % 6]);
                return true;
            }
            return true;
        }
        case ScreenId::Store: {
            const int n = static_cast<int>(a.core.visible.size());
            if (n == 0) return true;
            if (lo == 'f' || key == LV_KEY_UP) {
                a.st.storeIndex = (a.st.storeIndex + n - 1) % n;
                if (a.st.storeIndex < a.st.storeScroll) { /* handled in build */ }
                return true;
            }
            if (lo == 'x' || key == LV_KEY_DOWN) {
                a.st.storeIndex = (a.st.storeIndex + 1) % n;
                return true;
            }
            if (lo == 'z' || key == LV_KEY_LEFT) {
                a.st.storeIndex = (a.st.storeIndex + n - 10) % n;
                return true;
            }
            if (lo == 'c' || key == LV_KEY_RIGHT) {
                a.st.storeIndex = (a.st.storeIndex + 10) % n;
                return true;
            }
            if (lo == 'b' || key == LV_KEY_NEXT) {
                a.core.settings.showBeta = !a.core.settings.showBeta;
                a.core.paths.saveSettings(a.core.settings);
                a.core.rebuildVisible();
                a.st.storeIndex = 0;
                a.st.storeScroll = 0;
                return true;
            }
            if (key == LV_KEY_ENTER) {
                a.st.selected = a.st.storeIndex;
                switchScreen(a, ScreenId::Detail);
                return true;
            }
            return true;
        }
        case ScreenId::Detail: {
            const auto* e = (a.st.selected >= 0 && a.st.selected < static_cast<int>(a.core.visible.size())) ? a.core.visible[static_cast<size_t>(a.st.selected)] : nullptr;
            if (!e) return true;
            if (lo == 'p') {
                if (a.core.startPreview(*e, a.core.settings.previewAudio)) setMsg(a, "Preview started");
                else setMsg(a, "Download the package first");
                return true;
            }
            if (lo == 'f') {
                switchScreen(a, ScreenId::Flash);
                return true;
            }
            if (key == LV_KEY_ENTER) {
                if (!a.core.downloadedPath(*e).empty()) {
                    setMsg(a, "Already downloaded and verified");
                } else if (a.core.startDownload(*e)) {
                    setMsg(a, "Downloading...");
                } else {
                    setMsg(a, a.core.downloadMessage().empty() ? "Cannot download" : a.core.downloadMessage());
                }
                return true;
            }
            return true;
        }
        case ScreenId::Check: {
            if (lo == 'u') {
                // Toggle manual chip when no device reported one: new -> old -> none.
                auto& s = a.core.settings.manualChip;
                s = s == 0 ? fm1::kJedecNew : (s == fm1::kJedecNew ? fm1::kJedecOld : 0);
                a.core.paths.saveSettings(a.core.settings);
                if (a.core.device.chipSource == "user_set" || a.core.device.flashJedec == 0) {
                    a.core.device.flashJedec = s;
                    a.core.device.chipSource = s ? "user_set" : "unknown";
                }
                a.core.paths.saveDevice(a.core.device);
                a.core.rebuildVisible();
                setMsg(a, "Manual chip: " + a.core.chipSummary());
                return true;
            }
            if (key == LV_KEY_ENTER) {
                if (!a.core.checkBusy()) {
                    a.core.startCheck();
                    setMsg(a, "Checking USB...");
                }
                return true;
            }
            return true;
        }
        case ScreenId::Preview: {
            if (key == LV_KEY_ENTER) {
                const auto* e = (a.st.selected >= 0 && a.st.selected < static_cast<int>(a.core.visible.size())) ? a.core.visible[static_cast<size_t>(a.st.selected)] : nullptr;
                if (e && !a.core.previewBusy()) {
                    if (a.core.startPreview(*e, a.core.settings.previewAudio)) setMsg(a, "Emulating (slow-mo)...");
                    else setMsg(a, "Download the package first");
                }
                return true;
            }
            return true;
        }
        case ScreenId::Flash: {
            if (key == LV_KEY_ENTER && !a.core.flashBusy()) {
                const auto* e = (a.st.selected >= 0 && a.st.selected < static_cast<int>(a.core.visible.size())) ? a.core.visible[static_cast<size_t>(a.st.selected)] : nullptr;
                if (!e) return true;
                // safety gates before flash
                if (!a.core.device.connected) { setMsg(a, "Connect the FM-1 and run Check device"); return true; }
                if (!a.core.effectiveChip() || !fm1::isCompatible(*e, a.core.effectiveChip())) { setMsg(a, "Chip incompatible or unknown - blocked"); return true; }
                if (a.core.downloadedPath(*e).empty()) { setMsg(a, "Download the package first"); return true; }
                if (!a.core.hasBackup()) { setMsg(a, "Do a full backup on the Rescue screen first"); return true; }
                if (a.core.startFlash(*e)) setMsg(a, "Flashing... do not unplug");
                return true;
            }
            return true;
        }
        case ScreenId::Settings: {
            if (lo == 'b' || key == LV_KEY_ENTER) {
                a.core.settings.showBeta = !a.core.settings.showBeta;
                a.core.paths.saveSettings(a.core.settings);
                a.core.rebuildVisible();
                return true;
            }
            if (lo == 'a') {
                a.core.settings.previewAudio = !a.core.settings.previewAudio;
                a.core.paths.saveSettings(a.core.settings);
                return true;
            }
            return true;
        }
        case ScreenId::Rescue: {
            if (lo == 'b' && !a.core.rescueBusy()) {
                if (a.core.startRescueBackup()) setMsg(a, "Rescue backup: waiting for download mode...");
                return true;
            }
            return true;
        }
    }
    return false;
}

// ---- poll timers ----
#if USE_DESKTOP
int gAutoScreen = -1;
#endif

void pollCb(lv_timer_t* t) {
    auto* a = static_cast<App*>(lv_timer_get_user_data(t));
    if (!a) return;
    bool need = a->dirty;
    if (a->core.downloadFinished()) {
        need = true;
        if (!a->core.downloadOk()) a->st.message = a->core.downloadMessage();
    }
    if (a->core.downloadBusy()) need = need || true;
    // Autopilot: FM1ZERO_AUTOSCREEN=store|detail|check|preview|flash|settings|rescue|home
    if (const char* ap = std::getenv("FM1ZERO_AUTOSCREEN")) {
        const std::string want = ap;
        static int lastWant = -1;
        const int idx = want == "store" ? 1 : want == "detail" ? 2 : want == "check" ? 3 : want == "preview" ? 4 : want == "flash" ? 5 : want == "settings" ? 6 : want == "rescue" ? 7 : 0;
        if (idx != lastWant) {
            lastWant = idx;
            const ScreenId map[] = {ScreenId::Home, ScreenId::Store, ScreenId::Detail, ScreenId::Check, ScreenId::Preview, ScreenId::Flash, ScreenId::Settings, ScreenId::Rescue};
            a->st.screen = map[idx];
            need = true;
        }
    }
    if (a->core.checkFinished()) { need = true; a->st.message = "Check done: " + a->core.statusLine; }
    if (a->core.checkBusy()) need = true;
    if (a->core.previewFinished()) {
        const auto& r = a->core.previewResult();
        if (r.ok && !r.ppm.empty()) {
            a->st.previewRgb = r.ppm;
            a->st.previewW = r.width;
            a->st.previewH = r.height;
            a->st.previewShown = true;
            a->st.canvasBuf.assign(170 * 170 * 4, 0);
            a->st.previewCanvas = nullptr;
        }
        need = true;
    }
    if (a->core.previewBusy()) need = true;
    if (a->core.flashFinished()) { need = true; a->st.message = a->core.flashMessage(); }
    if (a->core.flashBusy()) need = true;
    if (a->core.rescueFinished()) { need = true; a->st.message = a->core.rescueMessage(); }
    if (a->core.rescueBusy()) need = true;

    if (const char* act = std::getenv("FM1ZERO_AUTOACT")) {
        static bool done = false;
        if (!done) {
            const std::string w = act;
            if (w == "check") {
                if (!a->core.checkBusy()) { a->core.startCheck(); done = true; }
            } else if (a->st.selected >= 0 && a->st.selected < static_cast<int>(a->core.visible.size())) {
                const auto* e = a->core.visible[static_cast<size_t>(a->st.selected)];
                const bool have = !a->core.downloadedPath(*e).empty();
                if (w == "download" || w == "flash") {
                    if (have) done = true;
                    else if (!a->core.downloadBusy()) a->core.startDownload(*e);
                } else if (w == "preview") {
                    if (have) {
                        if (!a->core.previewBusy() && !a->st.previewShown) a->core.startPreview(*e, a->core.settings.previewAudio);
                        if (a->st.previewShown) done = true;
                    } else if (!a->core.downloadBusy()) {
                        a->core.startDownload(*e);
                    }
                }
            }
        }
    }

    if (a->st.screen == ScreenId::Detail && a->core.downloadBusy()) {
        need = true;
        a->st.message = "Downloading... " + std::to_string(a->core.downloadPercent()) + "%";
    }
    if (need) rebuild(*a);
    // Screenshot helper for docs/store captures: FM1ZERO_SAVE_SHOT=<path> writes one PNG after ~1.4 s.
    if (const char* shot = std::getenv("FM1ZERO_SAVE_SHOT")) {
        static bool saved = false;
        static uint32_t t0 = lv_tick_get();
        uint32_t delayMs = 1400;
        if (const char* d = std::getenv("FM1ZERO_SHOT_DELAY_MS")) delayMs = static_cast<uint32_t>(std::atoi(d));
        bool ready = true;
        if (const char* r = std::getenv("FM1ZERO_SHOT_READY")) {
            if (std::string(r) == "preview") ready = a->st.previewShown && !a->core.previewBusy();
            else if (std::string(r) == "download") ready = !a->core.downloadBusy();
        }
        if (!ready) t0 = lv_tick_get();  // count the delay from the moment it becomes ready
        if (!saved && shot[0] && ready && lv_tick_elaps(t0) > delayMs) {
            saved = true;
            const auto r = platform::screenshot::capture_active_screen();
            if (r.success && shot[0] != '1') {
                std::error_code ec2;
                std::filesystem::copy_file(r.path, shot, std::filesystem::copy_options::overwrite_existing, ec2);
                std::filesystem::remove(r.path, ec2);
            }
        }
    }
}

void msgExpireCb(lv_timer_t* t) {
    auto* a = static_cast<App*>(lv_timer_get_user_data(t));
    if (a && !a->st.message.empty() && lv_tick_elaps(a->st.messageTick) > 7000) {
        a->st.message.clear();
    }
}

void applyStyles(lv_obj_t* root) {
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(root, lv_color_hex(kBg), 0);
    lv_obj_set_style_text_color(root, lv_color_hex(kText), 0);
}

#if !USE_DESKTOP
lv_display_t* create_device_display() {
    auto* display = lv_linux_fbdev_create();
    if (!display) return nullptr;
    if (lv_linux_fbdev_set_file(display, APP_FRAMEBUFFER_DEVICE) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }
    platform::init_key_input(display);
    return display;
}
#endif

} // namespace

int run(int argc, char** argv) {
    (void)argc; (void)argv;
    logger::Logger::init();
    logger::Logger::set_tag("fm1zero");
    lv_init();
    lv_delay_set_cb([](uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); });

    static App app;
    gApp = &app;
    app.core.init();
    if (const char* chip = std::getenv("FM1ZERO_CHIP")) {
        if (!app.core.device.flashJedec) {
            const std::string c = chip;
            app.core.device.flashJedec = c == "new" ? fm1::kJedecNew : c == "old" ? fm1::kJedecOld : 0;
            app.core.device.chipSource = app.core.device.flashJedec ? "user_set" : "unknown";
            app.core.settings.manualChip = app.core.device.flashJedec;
            app.core.rebuildVisible();
        }
    }
    if (const char* sel = std::getenv("FM1ZERO_AUTOSELECT")) app.st.selected = std::atoi(sel);
    if (const char* pkg = std::getenv("FM1ZERO_AUTOPKG")) {
        for (size_t i = 0; i < app.core.visible.size(); ++i) {
            if (app.core.visible[i]->id == pkg) { app.st.selected = static_cast<int>(i); break; }
        }
    }
    if (app.st.selected > 0) app.st.storeIndex = app.st.selected;

    app.assets = std::make_unique<app::AssetManager>("fm1zero");
    // Fonts: Noto CJK if present, else Montserrat defaults.
    gFontBody = app.assets->load_font("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", 12);
    gFontSmall = gFontBody;
    gFontTitle = app.assets->load_font("/usr/share/fonts/opentype/noto/NotoSansCJK-Medium.ttc", 14);
    gFontBig = app.assets->load_font("/usr/share/fonts/opentype/noto/NotoSansCJK-Medium.ttc", 20);

#if USE_DESKTOP
    app::DesktopSimulatorFrame frame(*app.assets);
    auto* display = frame.display();
#else
    auto* display = create_device_display();
#endif
    if (!display) {
        std::fprintf(stderr, "fm1zero: failed to initialize display\n");
        return 1;
    }
    lv_display_set_theme(display, lv_theme_default_init(display, lv_color_hex(kAccent), lv_color_hex(kMagenta), true,
                                                        &lv_font_montserrat_14));

    app.root = lv_obj_create(nullptr);
    applyStyles(app.root);
    lv_screen_load(app.root);

    struct KeyCtx { App* a; };
    static KeyCtx keyCtx{&app};
    platform::set_global_key_listener([](uint32_t key, const char*, bool longPressed, void* ud) -> bool {
        auto* ctx = static_cast<KeyCtx*>(ud);
        if (!ctx || !ctx->a) return false;
        App& a = *ctx->a;
        if (key == platform::kKeyPrintScreen && !longPressed) {
            const auto r = platform::screenshot::capture_active_screen();
            if (r.success) setMsg(a, "Screenshot: " + r.path);
            a.dirty = true;
            return true;
        }
        if (key == LV_KEY_ESC && longPressed) {
            a.quitRequested = true;
            return true;
        }
        if (handleKey(a, key, longPressed)) { a.dirty = true; return true; }
        return false;
    }, &keyCtx);

    app.pollTimer = lv_timer_create(pollCb, 120, &app);
    app.msgTimer = lv_timer_create(msgExpireCb, 500, &app);
    rebuild(app);

    while (app.running && !app.quitRequested
#if USE_DESKTOP
           && frame.process_events()
#endif
    ) {
        if (const char* quit = std::getenv("FM1ZERO_QUIT_AFTER_MS")) {
            static uint32_t t0 = lv_tick_get();
            if (lv_tick_elaps(t0) > static_cast<uint32_t>(std::atoi(quit))) break;
        }
        uint32_t t = lv_timer_handler();
        if (t == LV_NO_TIMER_READY) t = 5;
        lv_delay_ms(std::clamp<uint32_t>(t, 1, 10));
    }
    return 0;
}

} // namespace ui
