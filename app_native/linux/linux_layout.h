// Where the two screens go in the window with aspect ratio presets (original, 4:3, 16:9, 16:10, 21:9, stretch, custom),
// letterboxing/pillarboxing, single-screen Heavenfall mode, and window pixel -> touch screen pixel mapping.
#pragma once
#include <algorithm>
#include <optional>
#include <string>

#include "core/graphics_config.h"

namespace linux_port {

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
};
struct Layout {
    Rect viewport;  // outer viewport inside the window (for letterbox/pillarbox clearing & clipping)
    Rect top, bottom;
};
struct Touch {
    int x = 0, y = 0;  // in 320 x 240
};

enum class ScreenMode { Stacked, Side, LargeTop, Single, SingleBottom };

inline Layout Fit(int out_w, int out_h, int top_width = 400, ScreenMode mode = ScreenMode::Stacked,
                  const std::string& aspect_ratio = "original", int custom_w = 16, int custom_h = 9) {
    const float fw = static_cast<float>(std::max(out_w, 0));
    const float fh = static_cast<float>(std::max(out_h, 0));
    if (fw <= 0.0f || fh <= 0.0f) return {};

    const float top = static_cast<float>(std::max(top_width, 1));
    const float canvas_w = mode == ScreenMode::Single       ? top
                           : mode == ScreenMode::SingleBottom ? 320.0f
                           : mode == ScreenMode::Stacked      ? std::max(top, 320.0f)
                           : mode == ScreenMode::Side         ? top + 320.0f
                                                              : top + 160.0f;
    const float canvas_h = (mode == ScreenMode::Stacked) ? 480.0f : 240.0f;

    auto make_rects = [&](const Rect& vp, float ox, float oy, float sx, float sy) -> Layout {
        auto at = [&](float x, float y, float w, float h) {
            return Rect{ox + x * sx, oy + y * sy, w * sx, h * sy};
        };
        if (mode == ScreenMode::Single) {
            return {vp, at(0, 0, top, 240), Rect{0, 0, 0, 0}};
        }
        if (mode == ScreenMode::SingleBottom) {
            return {vp, Rect{0, 0, 0, 0}, at(0, 0, 320, 240)};
        }
        if (mode == ScreenMode::Stacked) {
            return {vp, at((canvas_w - top) / 2.0f, 0, top, 240), at((canvas_w - 320.0f) / 2.0f, 240, 320, 240)};
        }
        if (mode == ScreenMode::Side) {
            return {vp, at(0, 0, top, 240), at(top, 0, 320, 240)};
        }
        return {vp, at(0, 0, top, 240), at(top, 120, 160, 120)};
    };

    if (aspect_ratio == "stretch") {
        const Rect vp{0.0f, 0.0f, fw, fh};
        return make_rects(vp, 0.0f, 0.0f, fw / canvas_w, fh / canvas_h);
    }

    const double target_ar = ParseAspectRatio(aspect_ratio, custom_w, custom_h);
    if (target_ar > 0.0) {
        Rect vp{0.0f, 0.0f, fw, fh};
        const float ar = static_cast<float>(target_ar);
        if (fw / fh > ar) {
            vp.w = fh * ar;
            vp.x = (fw - vp.w) * 0.5f;
        } else {
            vp.h = fw / ar;
            vp.y = (fh - vp.h) * 0.5f;
        }
        return make_rects(vp, vp.x, vp.y, vp.w / canvas_w, vp.h / canvas_h);
    }

    // "original": exact native aspect ratio with letterbox/pillarbox.
    const float scale = std::max(0.0f, std::min(fw / canvas_w, fh / canvas_h));
    const float x0 = (fw - canvas_w * scale) * 0.5f;
    const float y0 = (fh - canvas_h * scale) * 0.5f;
    const Rect vp{x0, y0, canvas_w * scale, canvas_h * scale};
    return make_rects(vp, x0, y0, scale, scale);
}

// The touch point under (x, y). Outside the bottom screen: nothing, or with `clamp` (a drag that left it) its edge.
inline std::optional<Touch> TouchAt(const Layout& layout, float x, float y, bool clamp) {
    const Rect& b = layout.bottom;
    if (b.w <= 0 || b.h <= 0) {
        return std::nullopt;
    }
    const float u = (x - b.x) / b.w, v = (y - b.y) / b.h;
    if (!clamp && (u < 0 || u >= 1 || v < 0 || v >= 1)) {
        return std::nullopt;
    }
    return Touch{std::clamp(static_cast<int>(u * 320), 0, 319), std::clamp(static_cast<int>(v * 240), 0, 239)};
}

}  // namespace linux_port
