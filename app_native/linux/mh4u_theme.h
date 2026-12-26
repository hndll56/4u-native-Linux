// Monster Hunter 4 Ultimate inspired visual theme for Dear ImGui.
// Uses original procedural vector ornaments (no copyrighted game assets).
#pragma once

#include <imgui.h>

namespace linux_port::theme {

// Core MH4U Guild Palette
inline constexpr ImVec4 kBgDeep        {0.10f, 0.075f, 0.055f, 1.00f}; // #1A130E dark roasted wood
inline constexpr ImVec4 kBgPanel       {0.15f, 0.110f, 0.078f, 1.00f}; // #261C14 espresso leather
inline constexpr ImVec4 kBgCard        {0.19f, 0.140f, 0.098f, 1.00f}; // #302419 warm leather card
inline constexpr ImVec4 kBgCardHover   {0.24f, 0.175f, 0.120f, 1.00f}; // #3D2D1F lifted leather
inline constexpr ImVec4 kBgInput       {0.12f, 0.088f, 0.062f, 1.00f}; // #1F1610 recessed input
inline constexpr ImVec4 kParchment     {0.92f, 0.865f, 0.750f, 1.00f}; // #EBDCBF warm parchment text
inline constexpr ImVec4 kParchmentDim  {0.72f, 0.655f, 0.540f, 1.00f}; // #B8A78A muted parchment
inline constexpr ImVec4 kGold          {0.81f, 0.640f, 0.290f, 1.00f}; // #CFA34A antique brass gold
inline constexpr ImVec4 kGoldBright    {0.93f, 0.785f, 0.435f, 1.00f}; // #EDC86F highlight gold
inline constexpr ImVec4 kGoldDark      {0.52f, 0.390f, 0.165f, 1.00f}; // #85632A shadow bronze
inline constexpr ImVec4 kCrimson       {0.62f, 0.180f, 0.150f, 1.00f}; // #9E2E26 guild wax seal red
inline constexpr ImVec4 kCrimsonBright {0.82f, 0.285f, 0.235f, 1.00f}; // #D1493C alert/error red
inline constexpr ImVec4 kJade          {0.36f, 0.720f, 0.470f, 1.00f}; // #5CB878 ready/healthy green
inline constexpr ImVec4 kAmber         {0.92f, 0.660f, 0.220f, 1.00f}; // #EBA838 warning amber
inline constexpr ImVec4 kBorder        {0.46f, 0.355f, 0.200f, 0.85f}; // #755B33 bronze frame

void ApplyMh4uStyle();

// Draws an original ornamental Guild crest emblem (shield, diamond & gold ribs).
void DrawGuildCrest(ImDrawList* dl, ImVec2 center, float radius);

// Draws a decorative antique-gold horizontal rule with a centered diamond finial.
void DrawOrnamentalDivider(float width = 0.0f);

// Draws a stylized original parchment/leather banner artwork panel for a game profile.
void DrawGameBanner(ImVec2 size, const char* title, const char* subtitle, bool ready, bool favorite);

// Draws a compact rounded status badge pill.
void DrawBadge(const char* text, const ImVec4& bg, const ImVec4& fg);

// Helper: pushes antique-gold primary button styling. Returns count for PopGoldButton().
void PushGoldButton();
void PopGoldButton();

// Helper: pushes crimson danger button styling.
void PushCrimsonButton();
void PopCrimsonButton();

}  // namespace linux_port::theme
