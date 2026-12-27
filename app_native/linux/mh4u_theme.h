// Monster Hunter 4 Ultimate inspired visual theme for Dear ImGui.
// Uses original procedural vector ornaments (no copyrighted game assets).
#pragma once

#include <imgui.h>

namespace linux_port::theme {

// Core MH4U Guild Palette
inline constexpr ImVec4 kBgDeep        {0.129f, 0.102f, 0.086f, 1.00f};  // #211A16
inline constexpr ImVec4 kBgPanel       {0.188f, 0.145f, 0.114f, 1.00f};  // #30251D
inline constexpr ImVec4 kBgCard        {0.251f, 0.192f, 0.149f, 1.00f};  // #403126
inline constexpr ImVec4 kBgCardHover   {0.306f, 0.239f, 0.180f, 1.00f};  // #4E3D2E
inline constexpr ImVec4 kBgInput       {0.165f, 0.125f, 0.098f, 1.00f};  // #2A2019
inline constexpr ImVec4 kParchment     {0.910f, 0.847f, 0.710f, 1.00f};  // #E8D8B5
inline constexpr ImVec4 kParchmentDim  {0.761f, 0.682f, 0.522f, 1.00f};  // #C2AE85
inline constexpr ImVec4 kGold          {0.710f, 0.541f, 0.263f, 1.00f};  // #B58A43
inline constexpr ImVec4 kGoldBright    {0.831f, 0.686f, 0.384f, 1.00f};  // #D4AF62
inline constexpr ImVec4 kGoldDark      {0.52f, 0.390f, 0.165f, 1.00f}; // #85632A shadow bronze
inline constexpr ImVec4 kCrimson       {0.561f, 0.239f, 0.196f, 1.00f};  // #8F3D32
inline constexpr ImVec4 kCrimsonBright {0.851f, 0.475f, 0.416f, 1.00f};  // #D9796A
inline constexpr ImVec4 kJade          {0.553f, 0.722f, 0.467f, 1.00f};  // #8DB877
inline constexpr ImVec4 kAmber         {0.92f, 0.660f, 0.220f, 1.00f}; // #EBA838 warning amber
inline constexpr ImVec4 kBorder        {0.46f, 0.355f, 0.200f, 0.85f}; // #755B33 bronze frame

void ApplyMh4uStyle();

// Draws an original ornamental Guild crest emblem (shield, diamond & gold ribs).
void DrawGuildCrest(ImDrawList* dl, ImVec2 center, float radius);

// Draws a decorative antique-gold horizontal rule with a centered diamond finial.
void DrawOrnamentalDivider(float width = 0.0f);

inline constexpr ImVec4 kSheet    {0.847f, 0.769f, 0.604f, 1.00f};  // #D8C49A parchment panel
inline constexpr ImVec4 kInk      {0.188f, 0.145f, 0.114f, 1.00f};  // #30251D text on parchment

// The dashboard's title area: the player's own artwork when given, else drawn mountains and the crest.
void DrawHero(ImVec2 size, ImTextureID banner, ImVec2 banner_size, ImTextureID logo, ImVec2 logo_size);

// Draws a compact rounded status badge pill.
void DrawBadge(const char* text, const ImVec4& bg, const ImVec4& fg);

// Helper: pushes antique-gold primary button styling. Returns count for PopGoldButton().
void PushGoldButton();
void PopGoldButton();

// Helper: pushes crimson danger button styling.
void PushCrimsonButton();
void PopCrimsonButton();

}  // namespace linux_port::theme
