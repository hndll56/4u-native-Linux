#include "mh4u_theme.h"

#include <cmath>
#include <cstring>

namespace linux_port::theme {

void ApplyMh4uStyle() {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(14.0f, 12.0f);
    style.FramePadding = ImVec2(10.0f, 6.0f);
    style.CellPadding = ImVec2(8.0f, 5.0f);
    style.ItemSpacing = ImVec2(9.0f, 7.0f);
    style.ItemInnerSpacing = ImVec2(6.0f, 5.0f);
    style.IndentSpacing = 18.0f;
    style.ScrollbarSize = 13.0f;
    style.GrabMinSize = 12.0f;

    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 1.0f;
    style.PopupBorderSize = 1.5f;
    style.FrameBorderSize = 1.0f;
    style.TabBorderSize = 1.0f;

    style.WindowRounding = 0.0f;
    style.ChildRounding = 6.0f;
    style.FrameRounding = 4.0f;
    style.PopupRounding = 5.0f;
    style.ScrollbarRounding = 6.0f;
    style.GrabRounding = 4.0f;
    style.TabRounding = 4.0f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = kParchment;
    c[ImGuiCol_TextDisabled] = kParchmentDim;
    c[ImGuiCol_WindowBg] = kBgDeep;
    c[ImGuiCol_ChildBg] = kBgPanel;
    c[ImGuiCol_PopupBg] = ImVec4(0.14f, 0.105f, 0.075f, 0.98f);
    c[ImGuiCol_Border] = kBorder;
    c[ImGuiCol_BorderShadow] = ImVec4(0.0f, 0.0f, 0.0f, 0.45f);

    c[ImGuiCol_FrameBg] = kBgInput;
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.20f, 0.148f, 0.102f, 1.00f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.26f, 0.190f, 0.125f, 1.00f);

    c[ImGuiCol_TitleBg] = ImVec4(0.12f, 0.088f, 0.062f, 1.00f);
    c[ImGuiCol_TitleBgActive] = ImVec4(0.20f, 0.142f, 0.090f, 1.00f);
    c[ImGuiCol_TitleBgCollapsed] = kBgDeep;

    c[ImGuiCol_MenuBarBg] = kBgPanel;
    c[ImGuiCol_ScrollbarBg] = kBgInput;
    c[ImGuiCol_ScrollbarGrab] = kGoldDark;
    c[ImGuiCol_ScrollbarGrabHovered] = kGold;
    c[ImGuiCol_ScrollbarGrabActive] = kGoldBright;

    c[ImGuiCol_CheckMark] = kGoldBright;
    c[ImGuiCol_SliderGrab] = kGold;
    c[ImGuiCol_SliderGrabActive] = kGoldBright;

    c[ImGuiCol_Button] = ImVec4(0.25f, 0.182f, 0.122f, 1.00f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.35f, 0.255f, 0.155f, 1.00f);
    c[ImGuiCol_ButtonActive] = ImVec4(0.45f, 0.325f, 0.175f, 1.00f);

    c[ImGuiCol_Header] = ImVec4(0.32f, 0.235f, 0.140f, 0.90f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.42f, 0.310f, 0.175f, 0.95f);
    c[ImGuiCol_HeaderActive] = ImVec4(0.50f, 0.370f, 0.195f, 1.00f);

    c[ImGuiCol_Separator] = kGoldDark;
    c[ImGuiCol_SeparatorHovered] = kGold;
    c[ImGuiCol_SeparatorActive] = kGoldBright;

    c[ImGuiCol_ResizeGrip] = ImVec4(0.52f, 0.39f, 0.16f, 0.30f);
    c[ImGuiCol_ResizeGripHovered] = ImVec4(0.81f, 0.64f, 0.29f, 0.70f);
    c[ImGuiCol_ResizeGripActive] = kGoldBright;

    c[ImGuiCol_Tab] = ImVec4(0.18f, 0.130f, 0.088f, 1.00f);
    c[ImGuiCol_TabHovered] = ImVec4(0.35f, 0.255f, 0.150f, 1.00f);
    c[ImGuiCol_TabSelected] = ImVec4(0.30f, 0.215f, 0.125f, 1.00f);
    c[ImGuiCol_TabDimmed] = kBgPanel;
    c[ImGuiCol_TabDimmedSelected] = kBgCard;

    c[ImGuiCol_PlotHistogram] = kGold;
    c[ImGuiCol_PlotHistogramHovered] = kGoldBright;
    c[ImGuiCol_PlotLines] = kGold;
    c[ImGuiCol_PlotLinesHovered] = kGoldBright;

    c[ImGuiCol_TableHeaderBg] = ImVec4(0.22f, 0.160f, 0.105f, 1.00f);
    c[ImGuiCol_TableBorderStrong] = kGoldDark;
    c[ImGuiCol_TableBorderLight] = ImVec4(0.35f, 0.265f, 0.160f, 0.50f);
    c[ImGuiCol_TableRowBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_TableRowBgAlt] = ImVec4(0.92f, 0.86f, 0.75f, 0.04f);

    c[ImGuiCol_NavCursor] = kGoldBright;
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.05f, 0.035f, 0.025f, 0.72f);
}

void DrawGuildCrest(ImDrawList* dl, ImVec2 c, float r) {
    const ImU32 col_gold = ImGui::ColorConvertFloat4ToU32(kGold);
    const ImU32 col_bright = ImGui::ColorConvertFloat4ToU32(kGoldBright);
    const ImU32 col_dark = ImGui::ColorConvertFloat4ToU32(kGoldDark);
    const ImU32 col_crimson = ImGui::ColorConvertFloat4ToU32(kCrimson);
    const ImU32 col_bg = ImGui::ColorConvertFloat4ToU32(kBgDeep);

    // Outer hexagonal shield
    ImVec2 shield[6] = {
        {c.x, c.y - r},
        {c.x + r * 0.86f, c.y - r * 0.45f},
        {c.x + r * 0.76f, c.y + r * 0.42f},
        {c.x, c.y + r},
        {c.x - r * 0.76f, c.y + r * 0.42f},
        {c.x - r * 0.86f, c.y - r * 0.45f},
    };
    dl->AddConvexPolyFilled(shield, 6, col_bg);
    dl->AddPolyline(shield, 6, col_gold, 2.0f, ImDrawFlags_Closed);

    // Inner crimson seal diamond
    ImVec2 inner[4] = {
        {c.x, c.y - r * 0.68f},
        {c.x + r * 0.56f, c.y},
        {c.x, c.y + r * 0.68f},
        {c.x - r * 0.56f, c.y},
    };
    dl->AddConvexPolyFilled(inner, 4, col_crimson);
    dl->AddPolyline(inner, 4, col_bright, 1.4f, ImDrawFlags_Closed);

    // Crossed wing/blade accents (original geometric motif)
    dl->AddLine({c.x - r * 0.44f, c.y - r * 0.28f}, {c.x + r * 0.44f, c.y + r * 0.28f}, col_bright, 1.8f);
    dl->AddLine({c.x + r * 0.44f, c.y - r * 0.28f}, {c.x - r * 0.44f, c.y + r * 0.28f}, col_bright, 1.8f);
    dl->AddCircleFilled(c, r * 0.19f, col_bright, 16);
    dl->AddCircle(c, r * 0.19f, col_dark, 16, 1.2f);
}

void DrawOrnamentalDivider(float width) {
    const float w = width > 0.0f ? width : ImGui::GetContentRegionAvail().x;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float cy = p.y + 6.0f;
    const float cx = p.x + w * 0.5f;
    const ImU32 col_gold = ImGui::ColorConvertFloat4ToU32(kGold);
    const ImU32 col_dark = ImGui::ColorConvertFloat4ToU32(kGoldDark);

    dl->AddLine({p.x, cy}, {cx - 12.0f, cy}, col_dark, 1.0f);
    dl->AddLine({cx + 12.0f, cy}, {p.x + w, cy}, col_dark, 1.0f);
    ImVec2 diamond[4] = {{cx, cy - 4.5f}, {cx + 6.0f, cy}, {cx, cy + 4.5f}, {cx - 6.0f, cy}};
    dl->AddConvexPolyFilled(diamond, 4, col_gold);
    ImGui::Dummy(ImVec2(w, 12.0f));
}

void DrawGameBanner(ImVec2 size, const char* title, const char* subtitle, bool ready, bool favorite) {
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1{p0.x + size.x, p0.y + size.y};
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Rich dark leather-to-crimson gradient backdrop
    const ImU32 c_tl = ImGui::ColorConvertFloat4ToU32(ImVec4(0.24f, 0.12f, 0.08f, 1.0f));
    const ImU32 c_tr = ImGui::ColorConvertFloat4ToU32(ImVec4(0.16f, 0.10f, 0.07f, 1.0f));
    const ImU32 c_br = ImGui::ColorConvertFloat4ToU32(ImVec4(0.11f, 0.08f, 0.055f, 1.0f));
    const ImU32 c_bl = ImGui::ColorConvertFloat4ToU32(ImVec4(0.20f, 0.105f, 0.065f, 1.0f));
    dl->AddRectFilledMultiColor(p0, p1, c_tl, c_tr, c_br, c_bl);

    // Subtle diagonal decorative lines (guild banner weave)
    const ImU32 weave = IM_COL32(206, 163, 74, 18);
    for (float x = -size.y; x < size.x; x += 22.0f) {
        dl->AddLine({p0.x + x, p1.y}, {p0.x + x + size.y, p0.y}, weave, 1.0f);
    }

    // Double ornamental border
    dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(kGold), 6.0f, 2.0f, 0);
    dl->AddRect({p0.x + 5.0f, p0.y + 5.0f}, {p1.x - 5.0f, p1.y - 5.0f},
                ImGui::ColorConvertFloat4ToU32(kGoldDark), 4.0f, 1.0f, 0);

    // Guild crest on left
    const float crest_r = std::min(size.y * 0.34f, 44.0f);
    DrawGuildCrest(dl, {p0.x + 28.0f + crest_r, p0.y + size.y * 0.5f}, crest_r);

    // Title & subtitle
    const float tx = p0.x + 48.0f + crest_r * 2.0f;
    const ImU32 col_title = ImGui::ColorConvertFloat4ToU32(kParchment);
    const ImU32 col_sub = ImGui::ColorConvertFloat4ToU32(kGoldBright);
    ImFont* font = ImGui::GetFont();
    const float title_sz = ImGui::GetFontSize() * 1.45f;
    dl->AddText(font, title_sz, {tx, p0.y + size.y * 0.25f}, col_title, title);
    if (subtitle && subtitle[0] != '\0') {
        dl->AddText(font, ImGui::GetFontSize() * 0.98f, {tx, p0.y + size.y * 0.58f}, col_sub, subtitle);
    }

    // Status pill in top-right corner
    const char* badge = favorite ? (ready ? "FAVORITE  |  READY" : "FAVORITE  |  ISSUE")
                                 : (ready ? "SOURCE READY" : "SOURCE ISSUE");
    const ImVec2 tsz = ImGui::CalcTextSize(badge);
    const ImVec2 bp1{p1.x - 14.0f, p0.y + 14.0f + tsz.y + 8.0f};
    const ImVec2 bp0{bp1.x - tsz.x - 18.0f, p0.y + 14.0f};
    const ImU32 bcol = ImGui::ColorConvertFloat4ToU32(ready ? ImVec4(0.16f, 0.38f, 0.22f, 0.95f)
                                                            : ImVec4(0.55f, 0.16f, 0.14f, 0.95f));
    dl->AddRectFilled(bp0, bp1, bcol, 10.0f);
    dl->AddRect(bp0, bp1, ImGui::ColorConvertFloat4ToU32(ready ? kJade : kCrimsonBright), 10.0f, 1.0f, 0);
    dl->AddText({bp0.x + 9.0f, bp0.y + 4.0f}, ImGui::ColorConvertFloat4ToU32(kParchment), badge);

    ImGui::Dummy(size);
}

void DrawBadge(const char* text, const ImVec4& bg, const ImVec4& fg) {
    const ImVec2 tsz = ImGui::CalcTextSize(text);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1{p0.x + tsz.x + 14.0f, p0.y + tsz.y + 6.0f};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(bg), 8.0f);
    dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(fg), 8.0f, 1.0f, 0);
    dl->AddText({p0.x + 7.0f, p0.y + 3.0f}, ImGui::ColorConvertFloat4ToU32(fg), text);
    ImGui::Dummy(ImVec2(p1.x - p0.x, p1.y - p0.y));
}

void PushGoldButton() {
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.62f, 0.455f, 0.165f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.76f, 0.575f, 0.220f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.88f, 0.695f, 0.300f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_Border, kGoldBright);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.08f, 0.055f, 0.03f, 1.00f));
}

void PopGoldButton() {
    ImGui::PopStyleColor(5);
}

void PushCrimsonButton() {
    ImGui::PushStyleColor(ImGuiCol_Button, kCrimson);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.74f, 0.23f, 0.19f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.85f, 0.28f, 0.23f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_Border, kCrimsonBright);
    ImGui::PushStyleColor(ImGuiCol_Text, kParchment);
}

void PopCrimsonButton() {
    ImGui::PopStyleColor(5);
}

}  // namespace linux_port::theme
