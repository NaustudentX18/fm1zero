/*
 * FM-1Zero UI: vibrant dark theme, six screens, direct LVGL (no reactive layer).
 */
#pragma once

#include "lvgl.h"
#include "app_core.h"

#include <array>
#include <memory>
#include <string>

namespace ui {

// Vibrant dark palette
constexpr uint32_t kBg        = 0x0d0b14;  // deep violet-black
constexpr uint32_t kPanel     = 0x171326;
constexpr uint32_t kPanel2    = 0x1f1933;
constexpr uint32_t kBorder    = 0x352a55;
constexpr uint32_t kText      = 0xf2eefc;
constexpr uint32_t kTextDim   = 0x9b93b8;
constexpr uint32_t kAccent    = 0x38e8d0;  // electric cyan-teal
constexpr uint32_t kMagenta   = 0xff4fa3;
constexpr uint32_t kViolet    = 0x9d6bff;
constexpr uint32_t kAmber     = 0xffb347;
constexpr uint32_t kGreen     = 0x4dff9e;
constexpr uint32_t kRed       = 0xff5d6e;
constexpr uint32_t kChipNew   = 0x38e8d0;
constexpr uint32_t kChipOld   = 0xffb347;
constexpr uint32_t kChipAny   = 0x9d6bff;

enum class ScreenId { Home = 0, Store, Detail, Check, Preview, Flash, Settings, Rescue };

struct UiState {
    ScreenId screen{ScreenId::Home};
    int storeIndex{0};
    int storeScroll{0};
    int selected{0};          // index into core.visible
    std::string message;
    uint32_t messageTick{0};
    bool previewShown{false};
    std::vector<uint8_t> previewRgb;  // 240x240 RGB
    int previewW{0}, previewH{0};
    std::vector<uint8_t> canvasBuf;   // 240x240*4 ARGB for lv_canvas
    lv_obj_t* previewCanvas{nullptr};
};

// Runs the whole app (device + desktop). Returns exit code.
int run(int argc, char** argv);

} // namespace ui
