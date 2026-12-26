#include "linux_ui.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "config.h"
#include "core/graphics_config.h"
#include "input.h"
#include "mh4u_theme.h"

namespace linux_port {
namespace {

// The dialog answers on any thread; the frame takes the answer.
std::mutex g_dialog_mutex;
std::string g_dialog_path, g_dialog_error;
std::string* g_dialog_target = nullptr;

void SDLCALL DialogDone(void*, const char* const* files, int) {
    std::lock_guard lock(g_dialog_mutex);
    if (files == nullptr) {
        g_dialog_error = std::string("no file dialog here (") + SDL_GetError() + "): type the path instead";
    } else if (files[0] != nullptr) {
        g_dialog_path = files[0];
    }
}

bool TextField(const char* label, std::string* value, float width = 0.0f) {
    char buffer[4096];
    std::snprintf(buffer, sizeof buffer, "%s", value->c_str());
    if (width > 0.0f) ImGui::SetNextItemWidth(width);
    if (!ImGui::InputText(label, buffer, sizeof buffer)) return false;
    *value = buffer;
    return true;
}

void Wrapped(const ImVec4& colour, const std::string& text) {
    ImGui::PushStyleColor(ImGuiCol_Text, colour);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

void HelpTooltip(const char* desc) {
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(340.0f);
        ImGui::TextUnformatted(desc);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

bool ContainsCI(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) return true;
    auto lower = [](unsigned char c) { return static_cast<unsigned char>(std::tolower(c)); };
    auto it = std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(),
                          [&](char a, char b) { return lower(a) == lower(b); });
    return it != haystack.end();
}

void BeginFullWindow() {
    const ImGuiViewport* view = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(view->WorkPos);
    ImGui::SetNextWindowSize(view->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("##mh4u_root", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar();
}

const char* PresetLabel(const std::string& p) {
    if (p == "performance") return "Performance";
    if (p == "quality") return "Quality";
    if (p == "ultra") return "Ultra";
    if (p == "custom") return "Custom";
    return "Balanced";
}

}  // namespace

Ui::Ui(SDL_Window* window, Settings* settings, HeavenfallConfig* heavenfall,
       const AppPaths* paths, Preparation* preparation)
    : window_(window), settings_(settings), heavenfall_(heavenfall), paths_(paths), preparation_(preparation) {
    draft_ = *settings_;
    Refresh();
}

void Ui::Refresh() {
    profiles_ = ListProfiles(paths_->profiles);
    if (settings_->last_profile.empty() && !profiles_.empty()) {
        settings_->last_profile = profiles_.front().id;
    }
}

void Ui::Show(Page page) {
    page_ = page;
    if (page == Page::Settings && !draft_active_) BeginSettingsDraft();
    if (page == Page::Library || page == Page::Dashboard) Refresh();
}

void Ui::ShowSettingsTab(SettingsTab tab) {
    settings_tab_ = tab;
    Show(Page::Settings);
}

void Ui::BeginSettingsDraft() {
    draft_ = *settings_;
    draft_active_ = true;
    draft_dirty_ = false;
}

void Ui::Browse(std::string* target, bool folder) {
    g_dialog_target = target;
    if (folder) {
        SDL_ShowOpenFolderDialog(DialogDone, nullptr, window_, nullptr, false);
    } else {
        SDL_ShowOpenFileDialog(DialogDone, nullptr, window_, nullptr, 0, nullptr, false);
    }
}

void Ui::Save(Requests* out) {
    std::string error;
    if (!SaveSettings(paths_->config_file, *settings_, &error)) error_ = error;
    out->settings_changed = true;
}

bool Ui::TakeKey(const SDL_Event& event) {
    if (binding_ < 0 || event.type != SDL_EVENT_KEY_DOWN) return false;
    if (event.key.key != SDLK_ESCAPE) {
        const char* name = SDL_GetScancodeName(event.key.scancode);
        if (name != nullptr && *name != '\0') {
            Settings& target = draft_active_ ? draft_ : *settings_;
            target.keys[binding_] = name;
            if (draft_active_) {
                draft_dirty_ = true;
            } else {
                std::string error;
                if (!SaveSettings(paths_->config_file, *settings_, &error)) error_ = error;
            }
        }
    }
    binding_ = -1;
    return true;
}

void Ui::BeginEditProfile(const Profile& p) {
    edit_profile_ = p;
    show_edit_modal_ = true;
}

void Ui::Draw(Requests* out, const RuntimeStats& stats, const std::deque<std::string>& errors) {
    {
        std::lock_guard lock(g_dialog_mutex);
        if (!g_dialog_path.empty() && g_dialog_target) {
            *g_dialog_target = g_dialog_path;
            scanned_ = false;
        }
        if (!g_dialog_error.empty()) error_ = g_dialog_error;
        g_dialog_path.clear();
        g_dialog_error.clear();
    }
    const PrepareStatus status = preparation_->Status();
    if (status.state != last_state_) {
        last_state_ = status.state;
        Refresh();
        if (status.state == PrepareState::Done) notice_ = "Game prepared and added to your Library.";
    }

    BeginFullWindow();

    // Left Guild Sidebar
    const float sidebar_w = 215.0f;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.115f, 0.085f, 0.060f, 1.0f));
    ImGui::BeginChild("##sidebar", ImVec2(sidebar_w, 0.0f), ImGuiChildFlags_Borders);
    DrawSidebar(out, status);
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::SameLine(0.0f, 0.0f);

    // Main Content Area
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::kBgDeep);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 16.0f));
    ImGui::BeginChild("##content", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_None);

    if (!error_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.32f, 0.10f, 0.09f, 0.95f));
        ImGui::BeginChild("##err_bar", ImVec2(0.0f, 42.0f), ImGuiChildFlags_Borders);
        ImGui::TextColored(theme::kParchment, "ALERT: %s", error_.c_str());
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 70.0f);
        if (ImGui::SmallButton("Dismiss")) error_.clear();
        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::Spacing();
    }
    if (!notice_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.14f, 0.27f, 0.18f, 0.92f));
        ImGui::BeginChild("##notice_bar", ImVec2(0.0f, 40.0f), ImGuiChildFlags_Borders);
        ImGui::TextColored(theme::kParchment, "%s", notice_.c_str());
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 70.0f);
        if (ImGui::SmallButton("OK##notice")) notice_.clear();
        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::Spacing();
    }
    if (status.state == PrepareState::Running) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::kBgCard);
        ImGui::BeginChild("##prep_bar", ImVec2(0.0f, 52.0f), ImGuiChildFlags_Borders);
        const float frac = status.steps > 0 ? static_cast<float>(status.step) / status.steps : 0.0f;
        ImGui::TextColored(theme::kGoldBright, "Preparing %d/%d: %s", status.step, status.steps, status.stage.c_str());
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 80.0f);
        if (ImGui::SmallButton("Cancel##prep")) preparation_->Cancel();
        ImGui::ProgressBar(frac, ImVec2(-1.0f, 8.0f), "");
        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::Spacing();
    }

    switch (page_) {
    case Page::Dashboard: DrawDashboard(out, stats); break;
    case Page::Library: DrawLibrary(out); break;
    case Page::Add: DrawAdd(); break;
    case Page::Settings: DrawSettings(out, stats, errors); break;
    }

    if (show_edit_modal_) DrawEditModal(out);
    if (show_remove_modal_) DrawRemoveModal(out);

    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    ImGui::End();
}

void Ui::DrawSidebar(Requests* out, const PrepareStatus& status) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 win_pos = ImGui::GetCursorScreenPos();
    theme::DrawGuildCrest(dl, {win_pos.x + 34.0f, win_pos.y + 32.0f}, 22.0f);
    ImGui::SetCursorPos(ImVec2(64.0f, 16.0f));
    ImGui::TextColored(theme::kGoldBright, "MH4U");
    ImGui::SetCursorPos(ImVec2(64.0f, 34.0f));
    ImGui::TextColored(theme::kParchmentDim, "Linux Guild Edition");
    ImGui::SetCursorPosY(72.0f);
    theme::DrawOrnamentalDivider();
    ImGui::Spacing();

    auto nav_btn = [&](const char* label, Page p) {
        const bool active = (page_ == p);
        if (active) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.38f, 0.275f, 0.145f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Border, theme::kGoldBright);
            ImGui::PushStyleColor(ImGuiCol_Text, theme::kGoldBright);
        }
        if (ImGui::Button(label, ImVec2(-1.0f, 36.0f))) Show(p);
        if (active) ImGui::PopStyleColor(3);
    };

    nav_btn("Dashboard", Page::Dashboard);
    nav_btn("Game Library", Page::Library);
    nav_btn("Add / Prepare Game", Page::Add);
    nav_btn("Settings", Page::Settings);

    ImGui::Spacing();
    theme::DrawOrnamentalDivider();
    ImGui::TextColored(theme::kParchmentDim, "Quick Graphics");
    const Resolution top_res = ComputeInternalResolution(kBaseTopWidth, kBaseTopHeight, settings_->render_scale,
                                                         caps_.max_texture_size);
    ImGui::Text("Preset: %s", PresetLabel(settings_->graphics_preset));
    ImGui::Text("Scale: %s", FormatScale(settings_->render_scale).c_str());
    ImGui::Text("Top: %dx%d", top_res.width, top_res.height);
    ImGui::Text("Shadows: %s", settings_->shadows ? "On" : "Off");
    ImGui::Text("AA: %s", settings_->aa_mode == "fxaa" ? "FXAA" : "Off");
    if (ImGui::Button("Advanced Graphics", ImVec2(-1.0f, 30.0f))) {
        ShowSettingsTab(SettingsTab::AdvancedGraphics);
    }

    ImGui::Spacing();
    if (status.state == PrepareState::Running) {
        theme::DrawBadge("PREPARING...", ImVec4(0.45f, 0.32f, 0.10f, 1.0f), theme::kGoldBright);
    }

    // Bottom anchor: system badge + Quit
    const float rem = ImGui::GetContentRegionAvail().y;
    if (rem > 90.0f) ImGui::Dummy(ImVec2(0.0f, rem - 86.0f));
    theme::DrawOrnamentalDivider();
    ImGui::TextColored(theme::kParchmentDim, "Video: %s", caps_.video_driver.c_str());
    ImGui::TextColored(theme::kParchmentDim, "Audio: %s", caps_.audio_driver.c_str());
    ImGui::Spacing();
    theme::PushCrimsonButton();
    if (ImGui::Button("Quit", ImVec2(-1.0f, 32.0f))) out->quit = true;
    theme::PopCrimsonButton();
}

void Ui::DrawDashboard(Requests* out, const RuntimeStats& stats) {
    const Profile* active = nullptr;
    for (const Profile& p : profiles_) {
        if (p.id == settings_->last_profile) active = &p;
    }
    if (!active && !profiles_.empty()) active = &profiles_.front();

    const float avail_w = ImGui::GetContentRegionAvail().x;
    const Resolution top_res = ComputeInternalResolution(kBaseTopWidth, kBaseTopHeight, settings_->render_scale,
                                                         caps_.max_texture_size);
    const Resolution bot_res = ComputeInternalResolution(kBaseBottomWidth, kBaseBottomHeight, settings_->render_scale,
                                                         caps_.max_texture_size);

    if (active) {
        std::string sub = "Native Linux Port  |  ";
        sub += active->region.empty() ? "Profile Ready" : active->region;
        if (!active->version.empty()) sub += " v" + active->version;
        theme::DrawGameBanner(ImVec2(avail_w, 128.0f), active->name.c_str(), sub.c_str(),
                              active->problem.empty(), active->favorite);
    } else {
        theme::DrawGameBanner(ImVec2(avail_w, 128.0f), "Monster Hunter 4 Ultimate",
                              "Guild Hall  |  Native Linux Port (Unofficial)", false, false);
    }

    ImGui::Spacing();

    // Primary action row
    if (active) {
        ImGui::BeginDisabled(!active->problem.empty());
        theme::PushGoldButton();
        if (ImGui::Button("LAUNCH HUNT", ImVec2(220.0f, 46.0f))) {
            settings_->last_profile = active->id;
            Save(out);
            out->launch = active->id;
        }
        theme::PopGoldButton();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Edit Profile", ImVec2(120.0f, 46.0f))) BeginEditProfile(*active);
        ImGui::SameLine();
        if (ImGui::Button("Graphics Settings", ImVec2(150.0f, 46.0f))) ShowSettingsTab(SettingsTab::AdvancedGraphics);
        ImGui::SameLine();
        if (ImGui::Button("Library", ImVec2(100.0f, 46.0f))) Show(Page::Library);
    } else {
        theme::PushGoldButton();
        if (ImGui::Button("ADD YOUR GAME", ImVec2(220.0f, 46.0f))) Show(Page::Add);
        theme::PopGoldButton();
        ImGui::SameLine();
        if (ImGui::Button("Graphics Settings", ImVec2(150.0f, 46.0f))) ShowSettingsTab(SettingsTab::AdvancedGraphics);
    }

    ImGui::Spacing();
    theme::DrawOrnamentalDivider();
    ImGui::Spacing();

    // Two-column dashboard cards
    const float col_w = (avail_w - 14.0f) * 0.5f;

    ImGui::BeginChild("##dash_left", ImVec2(col_w, 220.0f), ImGuiChildFlags_Borders);
    ImGui::TextColored(theme::kGoldBright, "SELECTED QUEST / PROFILE");
    ImGui::Separator();
    if (active) {
        ImGui::Text("Name: %s", active->name.c_str());
        ImGui::Text("Last Played: %s", active->last_played.empty() ? "Never" : active->last_played.c_str());
        ImGui::Text("Total Playtime: %s", FormatPlaytime(active->playtime_seconds).c_str());
        ImGui::Text("Session Status: Idle");
        if (!active->description.empty()) {
            ImGui::Spacing();
            ImGui::TextWrapped("%s", active->description.c_str());
        }
        ImGui::Spacing();
        if (active->problem.empty()) {
            theme::DrawBadge("GAME SOURCE VALID", ImVec4(0.14f, 0.34f, 0.20f, 1.0f), theme::kJade);
        } else {
            Wrapped(theme::kCrimsonBright, "Source Issue: " + active->problem);
        }
        ImGui::Spacing();
        ImGui::TextDisabled("Game: %s", active->game_dir.string().c_str());
        ImGui::TextDisabled("Lib:  %s", active->code_lib.string().c_str());
    } else {
        ImGui::TextWrapped("No game profile has been added yet. Use \"Add / Prepare Game\" to prepare your decrypted dump or link an existing prepared folder.");
    }
    ImGui::EndChild();

    ImGui::SameLine(0.0f, 14.0f);

    ImGui::BeginChild("##dash_right", ImVec2(col_w, 220.0f), ImGuiChildFlags_Borders);
    ImGui::TextColored(theme::kGoldBright, "GRAPHICS & SYSTEM STATUS");
    ImGui::Separator();
    ImGui::Text("Preset: %s", PresetLabel(settings_->graphics_preset));
    ImGui::Text("Render Scale: %s", FormatScale(settings_->render_scale).c_str());
    ImGui::Text("Internal Top: %dx%d  |  Bottom: %dx%d", top_res.width, top_res.height, bot_res.width, bot_res.height);
    ImGui::Text("Output Window: %dx%d (%s)", stats.output_w, stats.output_h, settings_->display_mode.c_str());
    ImGui::Text("Aspect Ratio: %s  |  Filter: %s", settings_->aspect_ratio.c_str(), settings_->scaling_filter.c_str());
    ImGui::Text("Shadows: %s  |  AA: %s  |  VSync: %s",
                settings_->shadows ? "On" : "Off",
                settings_->aa_mode == "fxaa" ? "FXAA" : "Off",
                settings_->vsync ? "On" : "Off");
    ImGui::Text("Renderer: %s (%s)", settings_->gpu.c_str(), caps_.renderer_name.c_str());
    ImGui::Text("Backend Drivers: %s / %s", caps_.video_driver.c_str(), caps_.audio_driver.c_str());
    if (caps_.display_w > 0) {
        ImGui::Text("Display: %dx%d @ %.0f Hz (scale %.2fx)",
                    caps_.display_w, caps_.display_h, caps_.display_refresh_hz, caps_.content_scale);
    }
    ImGui::EndChild();

    ImGui::Spacing();

    // Recent / Quick-Switch Profiles strip
    if (profiles_.size() > 1) {
        ImGui::TextColored(theme::kGoldBright, "QUICK SWITCH");
        for (const Profile& p : profiles_) {
            ImGui::PushID(p.id.c_str());
            const bool selected = (active && active->id == p.id);
            if (ImGui::Selectable(p.name.c_str(), selected, 0, ImVec2(avail_w * 0.45f, 0.0f))) {
                settings_->last_profile = p.id;
                Save(out);
            }
            ImGui::SameLine();
            ImGui::TextColored(p.problem.empty() ? theme::kJade : theme::kCrimsonBright,
                               p.problem.empty() ? "[Ready]" : "[Issue]");
            ImGui::PopID();
        }
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Notice: Unofficial native Linux port of MH4U by Khorne. Original procedural Guild theme — no copyrighted assets bundled.");
}

void Ui::DrawLibrary(Requests* out) {
    ImGui::TextColored(theme::kGoldBright, "GAME LIBRARY");
    ImGui::SameLine(ImGui::GetContentRegionAvail().x - 240.0f);
    if (ImGui::Button("Refresh")) Refresh();
    ImGui::SameLine();
    theme::PushGoldButton();
    if (ImGui::Button("+ Add Game")) Show(Page::Add);
    theme::PopGoldButton();
    theme::DrawOrnamentalDivider();

    // Search & filter bar
    TextField("##search", &search_query_, 320.0f);
    ImGui::SameLine();
    const char* filters[] = {"All", "Ready", "Favorites", "Issues"};
    ImGui::SetNextItemWidth(130.0f);
    ImGui::Combo("Filter", &library_filter_, filters, 4);
    ImGui::Spacing();

    int shown = 0;
    for (Profile& p : profiles_) {
        if (library_filter_ == 1 && !p.problem.empty()) continue;
        if (library_filter_ == 2 && !p.favorite) continue;
        if (library_filter_ == 3 && p.problem.empty()) continue;
        if (!ContainsCI(p.name, search_query_) && !ContainsCI(p.region, search_query_) &&
            !ContainsCI(p.description, search_query_)) continue;

        ++shown;
        ImGui::PushID(p.id.c_str());
        const bool selected = (settings_->last_profile == p.id);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, selected ? theme::kBgCardHover : theme::kBgCard);
        ImGui::BeginChild("##card", ImVec2(0.0f, 108.0f), ImGuiChildFlags_Borders);

        // Mini emblem
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 cp = ImGui::GetCursorScreenPos();
        theme::DrawGuildCrest(dl, {cp.x + 28.0f, cp.y + 40.0f}, 24.0f);

        ImGui::SetCursorPos(ImVec2(72.0f, 12.0f));
        ImGui::TextColored(theme::kParchment, "%s%s", p.favorite ? "* " : "", p.name.c_str());
        ImGui::SameLine();
        if (!p.region.empty()) {
            theme::DrawBadge(p.region.c_str(), ImVec4(0.28f, 0.21f, 0.12f, 1.0f), theme::kGoldBright);
            ImGui::SameLine();
        }
        theme::DrawBadge(p.problem.empty() ? "READY" : "MISSING / INVALID",
                         p.problem.empty() ? ImVec4(0.14f, 0.34f, 0.20f, 1.0f) : ImVec4(0.50f, 0.15f, 0.13f, 1.0f),
                         p.problem.empty() ? theme::kJade : theme::kCrimsonBright);

        ImGui::SetCursorPos(ImVec2(72.0f, 40.0f));
        ImGui::TextDisabled("Playtime: %s  |  Last: %s  |  %s",
                            FormatPlaytime(p.playtime_seconds).c_str(),
                            p.last_played.empty() ? "Never" : p.last_played.c_str(),
                            p.prepared ? "Prepared" : "Linked");

        ImGui::SetCursorPos(ImVec2(72.0f, 64.0f));
        ImGui::BeginDisabled(!p.problem.empty());
        theme::PushGoldButton();
        if (ImGui::SmallButton("Launch")) {
            settings_->last_profile = p.id;
            Save(out);
            out->launch = p.id;
        }
        theme::PopGoldButton();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::SmallButton("Select")) {
            settings_->last_profile = p.id;
            Save(out);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(p.favorite ? "Unfavorite" : "Favorite")) {
            p.favorite = !p.favorite;
            std::string err;
            if (!WriteProfile(paths_->profiles / p.id, p, &err)) error_ = err;
            Refresh();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Edit")) BeginEditProfile(p);
        ImGui::SameLine();
        if (ImGui::SmallButton("Validate")) {
            std::string prob = CheckGameDir(p.game_dir);
            if (prob.empty()) prob = CheckCodeLibrary(p.code_lib);
            if (prob.empty()) notice_ = p.name + ": source files verified OK.";
            else error_ = p.name + ": " + prob;
            Refresh();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Rebuild Code")) {
            settings_->last_profile = p.id;
            Save(out);
            ShowSettingsTab(SettingsTab::Mods);
        }
        ImGui::SameLine();
        theme::PushCrimsonButton();
        if (ImGui::SmallButton("Remove")) {
            remove_id_ = p.id;
            remove_name_ = p.name;
            show_remove_modal_ = true;
        }
        theme::PopCrimsonButton();

        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::PopID();
        ImGui::Spacing();
    }

    if (shown == 0) {
        ImGui::Spacing();
        ImGui::TextDisabled(profiles_.empty()
                                ? "Your library is empty. Click \"+ Add Game\" to prepare or link a game."
                                : "No profiles match your search or filter.");
    }
}

void Ui::DrawEditModal(Requests* out) {
    ImGui::OpenPopup("Edit Game Profile");
    ImGui::SetNextWindowSize(ImVec2(560.0f, 0.0f), ImGuiCond_Always);
    if (ImGui::BeginPopupModal("Edit Game Profile", &show_edit_modal_, ImGuiWindowFlags_AlwaysAutoResize)) {
        TextField("Name", &edit_profile_.name);
        TextField("Region (e.g. USA/EUR/JPN)", &edit_profile_.region);
        TextField("Version (e.g. 1.1)", &edit_profile_.version);
        TextField("Description", &edit_profile_.description);
        TextField("Notes", &edit_profile_.notes);
        ImGui::Separator();
        std::string gd = edit_profile_.game_dir.string();
        std::string cl = edit_profile_.code_lib.string();
        std::string ud = edit_profile_.user_dir.string();
        if (TextField("Game dir", &gd)) edit_profile_.game_dir = gd;
        ImGui::SameLine();
        if (ImGui::SmallButton("Browse##egd")) Browse(&gd, true);
        if (TextField("Code library (.so)", &cl)) edit_profile_.code_lib = cl;
        if (TextField("Custom save dir", &ud)) edit_profile_.user_dir = ud;
        ImGui::Checkbox("Favorite", &edit_profile_.favorite);
        ImGui::Spacing();
        theme::PushGoldButton();
        if (ImGui::Button("Save Profile", ImVec2(140.0f, 34.0f))) {
            std::string err;
            if (WriteProfile(paths_->profiles / edit_profile_.id, edit_profile_, &err)) {
                Refresh();
                notice_ = "Profile updated.";
                show_edit_modal_ = false;
                out->settings_changed = true;
            } else {
                error_ = err;
            }
        }
        theme::PopGoldButton();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100.0f, 34.0f))) show_edit_modal_ = false;
        ImGui::EndPopup();
    }
}

void Ui::DrawRemoveModal(Requests* out) {
    ImGui::OpenPopup("Remove Game Profile");
    ImGui::SetNextWindowSize(ImVec2(440.0f, 0.0f), ImGuiCond_Always);
    if (ImGui::BeginPopupModal("Remove Game Profile", &show_remove_modal_, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextWrapped("Remove profile \"%s\" from the library? This removes the profile folder under XDG_DATA_HOME.",
                           remove_name_.c_str());
        ImGui::Spacing();
        theme::PushCrimsonButton();
        if (ImGui::Button("Remove", ImVec2(120.0f, 34.0f))) {
            std::string err;
            if (RemoveProfile(paths_->profiles, remove_id_, &err)) {
                if (settings_->last_profile == remove_id_) {
                    settings_->last_profile.clear();
                    Save(out);
                }
                Refresh();
                notice_ = "Removed profile \"" + remove_name_ + "\".";
            } else {
                error_ = err;
            }
            show_remove_modal_ = false;
        }
        theme::PopCrimsonButton();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100.0f, 34.0f))) show_remove_modal_ = false;
        ImGui::EndPopup();
    }
}

void Ui::DrawAdd() {
    const PrepareStatus status = preparation_->Status();
    const bool busy = status.state == PrepareState::Running;
    ImGui::TextColored(theme::kGoldBright, "ADD OR PREPARE GAME");
    theme::DrawOrnamentalDivider();

    ImGui::BeginChild("##prep_box", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
    ImGui::TextWrapped("Select the folder holding your own decrypted game (.3ds, .cci, .cxi) and its update (.cia).");
    if (TextField("##source", &source_path_, 460.0f)) scanned_ = false;
    ImGui::SameLine();
    if (ImGui::Button("Browse folder")) Browse(&source_path_, true);
    ImGui::SameLine();
    if (ImGui::Button("Check")) {
        source_ = ScanSource(source_path_);
        scanned_ = true;
    }
    if (scanned_) {
        for (const DumpFile& f : source_.files) {
            const bool used = f.path == source_.game || f.path == source_.update;
            Wrapped(used ? theme::kJade : theme::kParchmentDim,
                    f.path.filename().string() + ": " + f.message +
                        (f.title_version ? " (title version " + std::to_string(f.title_version) + ")" : ""));
        }
        if (source_.prepared_folder) ImGui::TextWrapped("This is a prepared game folder: use \"Add existing\" below.");
        if (!source_.problem.empty()) {
            Wrapped(theme::kCrimsonBright, source_.problem);
        } else {
            ImGui::TextWrapped("The recompiler checks that the update's version is one the port supports.");
            if (heavenfall_ && heavenfall_->enabled) {
                Wrapped(theme::kAmber,
                        "Active code mods detected: game code will be recompiled with enabled mods from " +
                            (paths_->user / "load" / "mods").string());
            }
            TextField("Profile name (optional)", &name_, 360.0f);
            ImGui::BeginDisabled(busy);
            theme::PushGoldButton();
            if (ImGui::Button("Prepare Game", ImVec2(160.0f, 36.0f))) {
                PrepareRequest request;
                request.game = source_.game;
                request.update = source_.update;
                request.name = name_;
                request.profiles = paths_->profiles;
                request.tools = settings_->tools_dir.empty() ? MH4U_LINUX_TOOLS_DIR : settings_->tools_dir;
                request.compiler = settings_->compiler;
                request.fetch_compiler = settings_->fetch_compiler;
                if (heavenfall_ && heavenfall_->enabled) {
                    request.mods_user_dir = paths_->user;
                }
                request.log_file = paths_->prepare_log;
                preparation_->Start(request);
            }
            theme::PopGoldButton();
            ImGui::EndDisabled();
        }
    }
    if (status.state == PrepareState::Done) Wrapped(theme::kJade, "Prepared. It is now in the Game Library.");
    if (status.state == PrepareState::Cancelled) ImGui::TextUnformatted("Cancelled. Nothing was changed.");
    if (status.state == PrepareState::Failed) Wrapped(theme::kCrimsonBright, "Preparation failed: " + status.error);
    if (!status.log.empty() && ImGui::CollapsingHeader("Recompiler output", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::BeginChild("log", ImVec2(0, 140), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
        for (const std::string& line : status.log) ImGui::TextUnformatted(line.c_str());
        if (busy) ImGui::SetScrollHereY(1.0f);
        ImGui::EndChild();
    }

    ImGui::Spacing();
    theme::DrawOrnamentalDivider();
    if (ImGui::CollapsingHeader("Add existing (already prepared folder)", ImGuiTreeNodeFlags_DefaultOpen)) {
        TextField("Display name##ex", &name_, 360.0f);
        TextField("Game folder", &existing_game_, 460.0f);
        ImGui::SameLine();
        if (ImGui::Button("Browse##game")) Browse(&existing_game_, true);
        TextField("Code library (.so)", &existing_lib_, 460.0f);
        ImGui::SameLine();
        if (ImGui::Button("Browse##lib")) Browse(&existing_lib_, false);
        ImGui::Spacing();
        theme::PushGoldButton();
        if (ImGui::Button("Add Existing Profile", ImVec2(190.0f, 36.0f))) {
            std::string id, error;
            if (AddExistingProfile(paths_->profiles, name_, existing_game_, existing_lib_, &id, &error)) {
                settings_->last_profile = id;
                Refresh();
                notice_ = "Added profile to your Library.";
                page_ = Page::Library;
            } else {
                error_ = error;
            }
        }
        theme::PopGoldButton();
    }
    ImGui::EndChild();
}

void Ui::DrawSettings(Requests* out, const RuntimeStats& stats, const std::deque<std::string>& errors) {
    if (!draft_active_) BeginSettingsDraft();
    Settings& s = draft_;
    bool& dirty = draft_dirty_;

    ImGui::TextColored(theme::kGoldBright, "SETTINGS");
    if (dirty) {
        ImGui::SameLine();
        theme::DrawBadge("UNSAVED CHANGES", ImVec4(0.45f, 0.30f, 0.08f, 1.0f), theme::kAmber);
    }
    theme::DrawOrnamentalDivider();

    // Left settings category list (10 required sections)
    const float tabs_w = 190.0f;
    ImGui::BeginChild("##stabs", ImVec2(tabs_w, -54.0f), ImGuiChildFlags_Borders);
    struct TabItem { const char* name; SettingsTab id; };
    const TabItem tabs[] = {
        {"1. General", SettingsTab::General},
        {"2. Graphics", SettingsTab::Graphics},
        {"3. Advanced Graphics", SettingsTab::AdvancedGraphics},
        {"4. Audio", SettingsTab::Audio},
        {"5. Input", SettingsTab::Input},
        {"6. Controller", SettingsTab::Controller},
        {"7. Performance", SettingsTab::Performance},
        {"8. Linux Integration", SettingsTab::LinuxIntegration},
        {"9. Mods (Heavenfall)", SettingsTab::Mods},
        {"10. Diagnostics", SettingsTab::Diagnostics},
        {"11. About", SettingsTab::About},
    };
    for (const auto& t : tabs) {
        const bool sel = (settings_tab_ == t.id);
        if (sel) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.38f, 0.275f, 0.145f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, theme::kGoldBright);
        }
        if (ImGui::Button(t.name, ImVec2(-1.0f, 32.0f))) settings_tab_ = t.id;
        if (sel) ImGui::PopStyleColor(2);
    }
    ImGui::EndChild();

    ImGui::SameLine(0.0f, 12.0f);

    // Active settings panel
    ImGui::BeginChild("##spanel", ImVec2(0.0f, -54.0f), ImGuiChildFlags_Borders);
    switch (settings_tab_) {
    case SettingsTab::General: DrawTabGeneral(s, dirty); break;
    case SettingsTab::Graphics: DrawTabGraphics(s, dirty); break;
    case SettingsTab::AdvancedGraphics: DrawTabAdvancedGraphics(s, dirty, stats); break;
    case SettingsTab::Audio: DrawTabAudio(s, dirty); break;
    case SettingsTab::Input: DrawTabInput(s, dirty); break;
    case SettingsTab::Controller: DrawTabController(s, dirty); break;
    case SettingsTab::Performance: DrawTabPerformance(s, dirty); break;
    case SettingsTab::LinuxIntegration: DrawTabLinux(s, dirty); break;
    case SettingsTab::Mods: DrawTabMods(); break;
    case SettingsTab::Diagnostics: DrawTabDiagnostics(s, stats, errors); break;
    case SettingsTab::About: DrawTabAbout(); break;
    }
    ImGui::EndChild();

    // Bottom action bar: Apply / Cancel / Reset to Default / Restore Recommended
    ImGui::Spacing();
    theme::PushGoldButton();
    if (ImGui::Button("Apply", ImVec2(120.0f, 36.0f))) {
        draft_.render_scale = NormalizeRenderScale(draft_.render_scale);
        draft_.scale = NativeSupersampleFactor(draft_.render_scale);
        draft_.fullscreen = (draft_.display_mode != "windowed");
        *settings_ = draft_;
        dirty = false;
        Save(out);
        notice_ = "Settings applied and saved.";
    }
    theme::PopGoldButton();
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(100.0f, 36.0f))) {
        draft_ = *settings_;
        dirty = false;
        notice_ = "Reverted unsaved changes.";
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset to Default", ImVec2(145.0f, 36.0f))) {
        const std::string last = draft_.last_profile;
        draft_ = Settings{};
        draft_.last_profile = last;
        dirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Restore Recommended", ImVec2(175.0f, 36.0f))) {
        ApplyGraphicsPreset(&draft_, "recommended");
        dirty = true;
    }
}

void Ui::DrawTabGeneral(Settings& s, bool& dirty) {
    ImGui::TextColored(theme::kGoldBright, "GENERAL");
    ImGui::Separator();
    auto combo = [&](const char* label, std::string* value, std::initializer_list<const char*> opts) {
        if (ImGui::BeginCombo(label, value->c_str())) {
            for (const char* o : opts) {
                if (ImGui::Selectable(o, *value == o)) {
                    *value = o;
                    dirty = true;
                }
            }
            ImGui::EndCombo();
        }
    };
    combo("Screen layout", &s.layout, {"stacked", "side", "large-top"});
    HelpTooltip("How the top (400x240) and bottom touch (320x240) screens are arranged in the window.");
    dirty |= ImGui::Checkbox("Show FPS overlay during gameplay", &s.show_fps_overlay);
    dirty |= ImGui::Checkbox("Enable application notifications", &s.notifications);
    ImGui::Spacing();
    ImGui::SeparatorText("Active Profile");
    ImGui::TextDisabled("Last selected profile ID: %s", s.last_profile.empty() ? "(none)" : s.last_profile.c_str());
}

void Ui::DrawTabGraphics(Settings& s, bool& dirty) {
    ImGui::TextColored(theme::kGoldBright, "GRAPHICS");
    ImGui::Separator();
    ImGui::Text("Graphics Preset:");
    ImGui::SameLine();
    for (const char* preset : {"performance", "balanced", "quality", "ultra"}) {
        const bool active = (s.graphics_preset == preset);
        if (active) theme::PushGoldButton();
        if (ImGui::SmallButton(PresetLabel(preset))) {
            ApplyGraphicsPreset(&s, preset);
            dirty = true;
        }
        if (active) theme::PopGoldButton();
        ImGui::SameLine();
    }
    ImGui::NewLine();
    ImGui::Spacing();

    // Render Scale Slider (0.2x .. 4.0x, step 0.1x)
    float rs = static_cast<float>(NormalizeRenderScale(s.render_scale));
    if (ImGui::SliderFloat("Render Scale", &rs, 0.2f, 4.0f, "%.1fx")) {
        s.render_scale = NormalizeRenderScale(rs);
        s.scale = NativeSupersampleFactor(s.render_scale);
        s.graphics_preset = "custom";
        s.resolution_mode = "scale";
        dirty = true;
    }
    HelpTooltip("Changes the actual internal render target resolution from 0.2x (80x48) up to 4.0x (1600x960) in 0.1x steps.");
    const Resolution top = ComputeInternalResolution(kBaseTopWidth, kBaseTopHeight, s.render_scale, caps_.max_texture_size);
    const Resolution bot = ComputeInternalResolution(kBaseBottomWidth, kBaseBottomHeight, s.render_scale, caps_.max_texture_size);
    ImGui::Text("Internal Top: %dx%d  |  Internal Bottom: %dx%d  |  Native SS: %dx",
                top.width, top.height, bot.width, bot.height, NativeSupersampleFactor(s.render_scale));

    ImGui::Spacing();
    if (ImGui::BeginCombo("Display Mode", s.display_mode.c_str())) {
        for (const char* m : {"windowed", "fullscreen", "borderless"}) {
            if (ImGui::Selectable(m, s.display_mode == m)) {
                s.display_mode = m;
                s.fullscreen = (s.display_mode != "windowed");
                dirty = true;
            }
        }
        ImGui::EndCombo();
    }
    dirty |= ImGui::Checkbox("Auto Window Resolution", &s.auto_resolution);
    if (!s.auto_resolution) {
        dirty |= ImGui::InputInt("Output Width", &s.output_width, 64, 160);
        dirty |= ImGui::InputInt("Output Height", &s.output_height, 64, 160);
        s.output_width = std::clamp(s.output_width, 320, 16384);
        s.output_height = std::clamp(s.output_height, 240, 16384);
    }

    if (ImGui::BeginCombo("Aspect Ratio", s.aspect_ratio.c_str())) {
        for (const char* ar : {"original", "4:3", "16:9", "16:10", "21:9", "stretch", "custom"}) {
            if (ImGui::Selectable(ar, s.aspect_ratio == ar)) {
                s.aspect_ratio = ar;
                dirty = true;
            }
        }
        ImGui::EndCombo();
    }
    if (s.aspect_ratio == "custom") {
        dirty |= ImGui::InputInt("Custom Aspect W", &s.custom_aspect_w, 1, 1);
        dirty |= ImGui::InputInt("Custom Aspect H", &s.custom_aspect_h, 1, 1);
        s.custom_aspect_w = std::clamp(s.custom_aspect_w, 1, 100);
        s.custom_aspect_h = std::clamp(s.custom_aspect_h, 1, 100);
    }

    if (ImGui::BeginCombo("Scaling Filter", s.scaling_filter.c_str())) {
        for (const char* f : {"nearest", "linear", "sharp-bilinear", "lanczos"}) {
            if (ImGui::Selectable(f, s.scaling_filter == f)) {
                s.scaling_filter = f;
                s.graphics_preset = "custom";
                dirty = true;
            }
        }
        ImGui::EndCombo();
    }
    dirty |= ImGui::Checkbox("VSync", &s.vsync);
    HelpTooltip("Synchronizes frame presentation with your monitor refresh rate to prevent tearing.");
    dirty |= ImGui::Checkbox("Shadows [live toggleable]", &s.shadows);
    HelpTooltip("Disables shadow map rendering and clears shadow lookups when Off (real native renderer toggle).");
    ImGui::Spacing();
    if (ImGui::Button("Open Advanced Graphics...")) settings_tab_ = SettingsTab::AdvancedGraphics;
}

void Ui::DrawTabAdvancedGraphics(Settings& s, bool& dirty, const RuntimeStats& stats) {
    ImGui::TextColored(theme::kGoldBright, "ADVANCED GRAPHICS");
    ImGui::Separator();

    // 1. Rendering
    ImGui::SeparatorText("Rendering");
    if (ImGui::BeginCombo("Rendering Backend", s.gpu.c_str())) {
        for (const char* g : {"native-display", "null-display"}) {
            if (ImGui::Selectable(g, s.gpu == g)) {
                s.gpu = g;
                dirty = true;
            }
        }
        ImGui::EndCombo();
    }
    HelpTooltip("Restart required: selects the native Vulkan renderer (native-display) or headless dummy (null-display).");
    ImGui::SameLine();
    theme::DrawBadge("RESTART", ImVec4(0.36f, 0.24f, 0.10f, 1.0f), theme::kAmber);

    if (ImGui::BeginCombo("Resolution Mode", s.resolution_mode.c_str())) {
        for (const char* m : {"scale", "native", "custom"}) {
            if (ImGui::Selectable(m, s.resolution_mode == m)) {
                s.resolution_mode = m;
                dirty = true;
            }
        }
        ImGui::EndCombo();
    }
    HelpTooltip("scale: uses Render Scale 0.2x-4.0x. native: 1:1 PICA resolution. custom: explicit internal dimensions.");

    float rs = static_cast<float>(NormalizeRenderScale(s.render_scale));
    if (ImGui::SliderFloat("Render Scale (0.2x - 4.0x)", &rs, 0.2f, 4.0f, "%.1fx")) {
        s.render_scale = NormalizeRenderScale(rs);
        s.scale = NativeSupersampleFactor(s.render_scale);
        s.resolution_mode = "scale";
        s.graphics_preset = "custom";
        dirty = true;
    }
    if (s.resolution_mode == "custom") {
        dirty |= ImGui::InputInt("Internal Width", &s.custom_internal_w, 16, 64);
        dirty |= ImGui::InputInt("Internal Height", &s.custom_internal_h, 16, 64);
        s.custom_internal_w = std::clamp(s.custom_internal_w, 64, caps_.max_texture_size);
        s.custom_internal_h = std::clamp(s.custom_internal_h, 48, caps_.max_texture_size);
    }

    const Resolution top = s.resolution_mode == "custom"
                               ? Resolution{s.custom_internal_w, s.custom_internal_h, false}
                               : s.resolution_mode == "native"
                                     ? Resolution{kBaseTopWidth, kBaseTopHeight, false}
                                     : ComputeInternalResolution(kBaseTopWidth, kBaseTopHeight, s.render_scale,
                                                                 caps_.max_texture_size);
    const ResolutionWarning warn = EvaluateScaleImpact(s.render_scale, kBaseTopWidth, kBaseTopHeight,
                                                       caps_.max_texture_size);
    ImGui::Text("Calculated Internal: %dx%d (top)  |  Native SS: %dx  |  Est. Target Memory: %.1f MB",
                top.width, top.height, NativeSupersampleFactor(s.render_scale), warn.estimated_mb);
    if (!warn.message.empty()) {
        Wrapped(warn.high_memory || warn.exceeded_max_dim ? theme::kCrimsonBright : theme::kAmber,
                "Warning: " + warn.message);
    }

    // 2. Anti-Aliasing
    ImGui::SeparatorText("Anti-Aliasing");
    if (ImGui::BeginCombo("AA Method", s.aa_mode.c_str())) {
        for (const char* a : {"none", "fxaa"}) {
            if (ImGui::Selectable(a, s.aa_mode == a)) {
                s.aa_mode = a;
                s.graphics_preset = "custom";
                dirty = true;
            }
        }
        ImGui::EndCombo();
    }
    HelpTooltip("FXAA performs real luminance-based edge smoothing on the internal render target. MSAA/TAA are not exposed because the 3DS tiled rasterizer path does not support them.");
    if (s.aa_mode == "fxaa") {
        const char* qualities[] = {"Fast", "Balanced", "High"};
        dirty |= ImGui::Combo("FXAA Quality", &s.aa_quality, qualities, 3);
    }

    // 3. Shadows
    ImGui::SeparatorText("Shadows");
    dirty |= ImGui::Checkbox("Enable Shadow Maps", &s.shadows);
    HelpTooltip("Real native renderer toggle (--shadows / SetShadows). When Off, shadow-write draws and shadow clears are skipped.");
    ImGui::TextDisabled("Note: Shadow resolution/filtering are fixed 1x by PICA hardware rules to preserve guest map addressing.");

    // 4. Texture & Filtering
    ImGui::SeparatorText("Texture & Filtering");
    dirty |= ImGui::Checkbox("Mipmaps", &s.mipmaps);
    HelpTooltip("Native renderer mipmap levels (--mipmaps / SetMipmaps) prevent distant textures from shimmering.");
    if (ImGui::BeginCombo("Scaling Filter", s.scaling_filter.c_str())) {
        for (const char* f : {"nearest", "linear", "sharp-bilinear", "lanczos"}) {
            if (ImGui::Selectable(f, s.scaling_filter == f)) {
                s.scaling_filter = f;
                s.graphics_preset = "custom";
                dirty = true;
            }
        }
        ImGui::EndCombo();
    }
    HelpTooltip("nearest: crisp pixels. linear: smooth bilinear. sharp-bilinear: crisp pixel centers. lanczos: 2-lobe windowed sinc resampling.");
    dirty |= ImGui::SliderInt("PS1 Pixelated Textures (0 = Off)", &s.ps1_textures, 0, 6);
    dirty |= ImGui::Checkbox("PS1 Affine Geometry / Vertex Wobble", &s.ps1_geometry);

    // 5. Post-Processing & Color Correction
    ImGui::SeparatorText("Post-Processing / Color Grading");
    dirty |= ImGui::Checkbox("Enable Color Grading LUT", &s.post_processing);
    if (s.post_processing) {
        dirty |= ImGui::SliderFloat("Brightness", &s.brightness, -0.5f, 0.5f, "%+.2f");
        dirty |= ImGui::SliderFloat("Contrast", &s.contrast, 0.5f, 2.0f, "%.2f");
        dirty |= ImGui::SliderFloat("Gamma", &s.gamma, 0.5f, 2.2f, "%.2f");
    }

    // 6. Performance
    ImGui::SeparatorText("Performance & Frame Pacing");
    dirty |= ImGui::Checkbox("VSync", &s.vsync);
    dirty |= ImGui::SliderInt("Frame Limiter (0 = Unlimited)", &s.frame_limit, 0, 240);
    if (ImGui::BeginCombo("Frame Pacing", s.frame_pacing.c_str())) {
        for (const char* fp : {"balanced", "low-latency", "power-saver"}) {
            if (ImGui::Selectable(fp, s.frame_pacing == fp)) {
                s.frame_pacing = fp;
                dirty = true;
            }
        }
        ImGui::EndCombo();
    }

    // 7. Inline Diagnostics
    ImGui::SeparatorText("Live Graphics Diagnostics");
    ImGui::Text("Renderer: %s  |  Backend: %s  |  Max Texture: %d",
                caps_.renderer_name.c_str(), s.gpu.c_str(), caps_.max_texture_size);
    ImGui::Text("Internal: %dx%d  |  Output: %dx%d  |  Scale: %s",
                stats.internal_top_w, stats.internal_top_h, stats.output_w, stats.output_h,
                FormatScale(s.render_scale).c_str());
    ImGui::Text("FPS: %.1f  |  Frame Time: %.2f ms  |  VSync Supported: %s",
                stats.fps, stats.frame_time_ms, caps_.supports_vsync ? "Yes" : "No");
}

void Ui::DrawTabAudio(Settings& s, bool& dirty) {
    ImGui::TextColored(theme::kGoldBright, "AUDIO");
    ImGui::Separator();
    dirty |= ImGui::Checkbox("Enable Audio Output (restart required)", &s.audio);
    dirty |= ImGui::SliderInt("Volume %", &s.volume, 0, 100);
    ImGui::Spacing();
    ImGui::Text("Active SDL3 Audio Driver: %s", caps_.audio_driver.c_str());
    ImGui::TextDisabled("Supports PipeWire, PulseAudio compatibility, and ALSA via SDL3.");
}

void Ui::DrawTabInput(Settings& s, bool& dirty) {
    ImGui::TextColored(theme::kGoldBright, "INPUT (KEYBOARD)");
    ImGui::Separator();
    const ::App::Config defaults = ::App::Defaults();
    std::array<std::string, kBindings.size()> effective;
    for (size_t i = 0; i < kBindings.size(); ++i) {
        effective[i] = s.keys[i].empty() ? defaults.keys[kBindings[i].button] : s.keys[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::TextUnformatted(kBindings[i].label);
        ImGui::SameLine(140.0f);
        ImGui::TextColored(binding_ == static_cast<int>(i) ? theme::kGoldBright : theme::kParchment,
                           "%s", binding_ == static_cast<int>(i) ? "Press a key (Esc: cancel)" : effective[i].c_str());
        ImGui::SameLine(370.0f);
        if (ImGui::SmallButton("Rebind")) binding_ = static_cast<int>(i);
        ImGui::SameLine();
        if (ImGui::SmallButton("Default")) {
            s.keys[i].clear();
            dirty = true;
        }
        ImGui::PopID();
    }
    for (const std::string& d : DuplicateBindings(effective)) Wrapped(theme::kCrimsonBright, d);
}

void Ui::DrawTabController(Settings& s, bool& dirty) {
    ImGui::TextColored(theme::kGoldBright, "CONTROLLER (SDL3 GAMEPAD)");
    ImGui::Separator();
    int pads = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&pads);
    if (pads > 0) {
        for (int i = 0; i < pads; ++i) {
            ImGui::BulletText("%s (ID %u)", SDL_GetGamepadNameForID(ids[i]), static_cast<unsigned>(ids[i]));
        }
    } else {
        ImGui::TextDisabled("No controller connected. Hotplug a gamepad to detect it automatically.");
    }
    SDL_free(ids);
    ImGui::Spacing();
    dirty |= ImGui::SliderInt("Left Stick Deadzone %", &s.deadzone_left, 0, 90);
    dirty |= ImGui::SliderInt("Right Stick Deadzone %", &s.deadzone_right, 0, 90);
    dirty |= ImGui::SliderFloat("Stick Sensitivity", &s.stick_sensitivity, 0.25f, 2.0f, "%.2fx");
}

void Ui::DrawTabPerformance(Settings& s, bool& dirty) {
    ImGui::TextColored(theme::kGoldBright, "PERFORMANCE");
    ImGui::Separator();
    dirty |= ImGui::Checkbox("Dedicated Render Thread (restart)", &s.render_thread);
    dirty |= ImGui::Checkbox("Async Screen Transfers (restart)", &s.async_screens);
    dirty |= ImGui::Checkbox("Direct Render-Target Textures (restart)", &s.target_textures);
    if (ImGui::BeginCombo("Lighting Fix-up", s.lighting_fixup.c_str())) {
        for (const char* lf : {"auto", "vs", "gs", "off"}) {
            if (ImGui::Selectable(lf, s.lighting_fixup == lf)) {
                s.lighting_fixup = lf;
                dirty = true;
            }
        }
        ImGui::EndCombo();
    }
    dirty |= ImGui::SliderInt("Frame Limiter (0 = Unlimited)", &s.frame_limit, 0, 240);
    if (ImGui::BeginCombo("Frame Pacing Mode", s.frame_pacing.c_str())) {
        for (const char* fp : {"balanced", "low-latency", "power-saver"}) {
            if (ImGui::Selectable(fp, s.frame_pacing == fp)) {
                s.frame_pacing = fp;
                dirty = true;
            }
        }
        ImGui::EndCombo();
    }
}

void Ui::DrawTabLinux(Settings& s, bool& dirty) {
    ImGui::TextColored(theme::kGoldBright, "LINUX INTEGRATION");
    ImGui::Separator();
    ImGui::Text("Video Driver: %s  (supports native Wayland & X11 via SDL3)", caps_.video_driver.c_str());
    ImGui::Text("Audio Driver: %s", caps_.audio_driver.c_str());
    ImGui::Text("HiDPI Content Scale: %.2fx", caps_.content_scale);
    ImGui::Spacing();
    ImGui::SeparatorText("XDG Base Directories");
    ImGui::TextWrapped("Config:  %s", paths_->config_file.string().c_str());
    ImGui::TextWrapped("Library: %s", paths_->profiles.string().c_str());
    ImGui::TextWrapped("Saves:   %s", paths_->user.string().c_str());
    ImGui::TextWrapped("Logs:    %s", paths_->log_file.parent_path().string().c_str());
    ImGui::TextWrapped("Cache:   %s", paths_->cache.string().c_str());
    ImGui::Spacing();
    ImGui::SeparatorText("Preparation Tools");
    if (TextField("Tools folder (empty: built-in)", &s.tools_dir)) dirty = true;
    if (TextField("C compiler (empty: automatic)", &s.compiler)) dirty = true;
    dirty |= ImGui::Checkbox("Download Zig compiler if needed", &s.fetch_compiler);
}

void Ui::DrawTabMods() {
    ImGui::TextColored(theme::kGoldBright, "MODS  —  HEAVENFALL BETA (NATIVE LINUX)");
    ImGui::Separator();

    if (!hf_scanned_ && heavenfall_) {
        hf_status_ = DetectHeavenfall(*heavenfall_, paths_->user);
        hf_scanned_ = true;
    }
    if (!heavenfall_) return;
    HeavenfallConfig& hf = *heavenfall_;

    // Status bar
    const char* badge = hf_status_.mod_installed
                            ? (hf_status_.mod_enabled_in_order ? "INSTALLED & ACTIVE" : "INSTALLED (OFF)")
                            : (hf_status_.source_found ? "SOURCE READY" : "NOT FOUND");
    const ImVec4 bg = hf_status_.mod_installed && hf_status_.mod_enabled_in_order
                          ? ImVec4(0.14f, 0.34f, 0.20f, 1.0f)
                          : (hf_status_.source_found ? ImVec4(0.36f, 0.26f, 0.10f, 1.0f)
                                                     : ImVec4(0.36f, 0.16f, 0.14f, 1.0f));
    const ImVec4 fg = hf_status_.mod_installed && hf_status_.mod_enabled_in_order
                          ? theme::kJade
                          : (hf_status_.source_found ? theme::kAmber : theme::kCrimsonBright);
    theme::DrawBadge(badge, bg, fg);
    if (!hf_status_.version.empty()) {
        ImGui::SameLine();
        ImGui::Text("Version: %s", hf_status_.version.c_str());
    }
    ImGui::TextWrapped("%s", hf_status_.summary.c_str());
    if (!hf_status_.error.empty()) Wrapped(theme::kCrimsonBright, hf_status_.error);

    if (hf_status_.has_code_mod) {
        Wrapped(theme::kAmber,
                "Code mod detected (exefs/code.bin or exheader.bin). After enabling or disabling Heavenfall, "
                "you must prepare/rebuild the game profile with Heavenfall active so mh4u_code_native.so matches the patched CRC32.");
    }
    ImGui::Spacing();
    ImGui::Checkbox("Enable Heavenfall Mod Integration", &hf.enabled);
    HelpTooltip("Activates Heavenfall runtime settings (including Single-Screen mode) and load_order.txt management.");
    ImGui::SameLine();
    ImGui::Checkbox("Single-Screen Mode", &hf.single_screen);
    HelpTooltip("Frames only the top gameplay screen and enables MH4U_SINGLE_SCREEN=1 so touch-screen menus render on top.");

    if (ImGui::BeginCombo("HUD Scale", (hf.hud_scale + "%").c_str())) {
        for (const char* hs : {"50", "60", "70", "80", "90", "100"}) {
            const std::string lbl = std::string(hs) + "%";
            if (ImGui::Selectable(lbl.c_str(), hf.hud_scale == hs)) hf.hud_scale = hs;
        }
        ImGui::EndCombo();
    }

    ImGui::SeparatorText("Mod Source & Files");
    if (TextField("Heavenfall folder / ZIP", &hf.source_path, 400.0f)) hf_scanned_ = false;
    ImGui::SameLine();
    if (ImGui::SmallButton("Browse ZIP")) Browse(&hf.source_path, false);
    ImGui::SameLine();
    if (ImGui::SmallButton("Browse Dir")) Browse(&hf.source_path, true);
    ImGui::SameLine();
    if (ImGui::SmallButton("Rescan")) hf_scanned_ = false;

    TextField("Game ROM (.3ds/.cci/.cxi)", &hf.rom_path, 400.0f);
    ImGui::SameLine();
    if (ImGui::SmallButton("Browse##hfrom")) Browse(&hf.rom_path, false);
    TextField("Update v1.1 (.cia)", &hf.update_rom_path, 400.0f);
    ImGui::SameLine();
    if (ImGui::SmallButton("Browse##hfupd")) Browse(&hf.update_rom_path, false);
    TextField("MH XX ROM (optional)", &hf.xx_rom_path, 400.0f);

    // One-click Rebuild Code Library for the selected profile
    const PrepareStatus pstat = preparation_->Status();
    const bool busy = (pstat.state == PrepareState::Running);
    ImGui::SeparatorText("Rebuild Game Code Library");
    std::string active_id = settings_->last_profile;
    if (active_id.empty() && !profiles_.empty()) active_id = profiles_.front().id;
    ImGui::Text("Target profile: %s", active_id.empty() ? "(none — add a game first)" : active_id.c_str());
    ImGui::BeginDisabled(busy || active_id.empty() || hf.update_rom_path.empty());
    theme::PushGoldButton();
    if (ImGui::Button("Rebuild Code Library (with active mods)", ImVec2(320.0f, 34.0f))) {
        std::string serr;
        SaveHeavenfallConfig(paths_->heavenfall_file, hf, &serr);
        PrepareRequest req;
        req.rebuild_only = true;
        req.target_profile_dir = paths_->profiles / active_id;
        req.update = hf.update_rom_path;
        req.profiles = paths_->profiles;
        req.tools = settings_->tools_dir.empty() ? MH4U_LINUX_TOOLS_DIR : settings_->tools_dir;
        req.compiler = settings_->compiler;
        req.fetch_compiler = settings_->fetch_compiler;
        req.mods_user_dir = hf_status_.mod_enabled_in_order ? paths_->user : std::filesystem::path{};
        req.log_file = paths_->prepare_log;
        if (!preparation_->Start(req)) {
            error_ = "Another preparation or rebuild is already running.";
        } else {
            notice_ = "Rebuilding mh4u_code_native.so in the background...";
        }
    }
    theme::PopGoldButton();
    ImGui::EndDisabled();
    if (hf.update_rom_path.empty()) {
        ImGui::TextDisabled("Select your MH4U Update v1.1 (.cia) file above to enable one-click rebuild.");
    }
    if (busy) {
        const float frac = pstat.steps > 0 ? static_cast<float>(pstat.step) / pstat.steps : 0.0f;
        ImGui::TextColored(theme::kGoldBright, "Step %d/%d: %s", pstat.step, pstat.steps, pstat.stage.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Cancel##rebuild")) preparation_->Cancel();
        ImGui::ProgressBar(frac, ImVec2(-1.0f, 8.0f), "");
    }
    if (pstat.state == PrepareState::Done) {
        Wrapped(theme::kJade, "Code library rebuilt successfully. Backup saved as .so.bak / .id.bak.");
    }
    if (pstat.state == PrepareState::Failed) {
        Wrapped(theme::kCrimsonBright, "Rebuild failed: " + pstat.error);
    }
    if (!pstat.log.empty() && ImGui::CollapsingHeader("Recompiler log", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::BeginChild("##hf_log", ImVec2(0.0f, 130.0f), ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_HorizontalScrollbar);
        for (const std::string& line : pstat.log) ImGui::TextUnformatted(line.c_str());
        if (busy) ImGui::SetScrollHereY(1.0f);
        ImGui::EndChild();
    }

    if (ImGui::Button("Enable in load_order.txt")) {
        std::string err;
        if (SetHeavenfallInLoadOrder(paths_->user, true, &err)) {
            hf.enabled = true;
            hf_scanned_ = false;
            notice_ = "Enabled HeavenfallBeta in load_order.txt (backup saved).";
        } else {
            error_ = err;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Disable")) {
        std::string err;
        if (SetHeavenfallInLoadOrder(paths_->user, false, &err)) {
            hf.enabled = false;
            hf_scanned_ = false;
            notice_ = "Disabled HeavenfallBeta in load_order.txt.";
        } else {
            error_ = err;
        }
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!hf_status_.has_backup);
    if (ImGui::Button("Restore Backup")) {
        std::string err;
        if (RestoreLoadOrderBackup(paths_->user, &err)) {
            hf_scanned_ = false;
            notice_ = "Restored load_order.txt from backup.";
        } else {
            error_ = err;
        }
    }
    ImGui::EndDisabled();

    ImGui::SeparatorText("Core Modules");
    ImGui::Checkbox("Layered Gear", &hf.layered_equipment);
    ImGui::SameLine();
    ImGui::Checkbox("Unlock by Rank", &hf.layered_by_rank);
    ImGui::SameLine();
    ImGui::Checkbox("Rare Exchange", &hf.rare_exchange);
    ImGui::Checkbox("Quality of Life", &hf.quality_of_life);
    ImGui::SameLine();
    ImGui::Checkbox("Quest Stars", &hf.quest_stars);
    ImGui::SameLine();
    ImGui::Checkbox("Scene Skip", &hf.scene_skip);
    ImGui::Checkbox("Jukebox", &hf.jukebox);
    ImGui::SameLine();
    ImGui::Checkbox("Jukebox XX", &hf.jukebox_xx);
    ImGui::SameLine();
    ImGui::Checkbox("Battle Music", &hf.battle_music);
    ImGui::SameLine();
    ImGui::Checkbox("Skip Intro", &hf.skip_intro);

    ImGui::SeparatorText("Controls & Gameplay QoL");
    ImGui::Checkbox("Lock-on with L", &hf.lock_on);
    ImGui::SameLine();
    ImGui::Checkbox("Hold A to Gather", &hf.hold_a);
    ImGui::SameLine();
    ImGui::Checkbox("Fast Text", &hf.fast_text);
    ImGui::Checkbox("Box Equipment", &hf.box_equipment);
    ImGui::SameLine();
    ImGui::Checkbox("Damage Numbers", &hf.damage_numbers);
    ImGui::SliderInt("Camera Speed (0 = default)", &hf.camera_speed, 0, 20);

    ImGui::SeparatorText("Built-in Cheats");
    ImGui::Checkbox("Enable Heavenfall Cheats", &hf.cheats_enabled);
    if (hf.cheats_enabled) {
        ImGui::Checkbox("No Bloom / DoF", &hf.cheat_no_bloom_dof);
        ImGui::SameLine();
        ImGui::Checkbox("Net Fix", &hf.cheat_net_fix);
        ImGui::SameLine();
        ImGui::Checkbox("Raw Unbloat", &hf.cheat_raw_unbloat);
        ImGui::SliderInt("Camera FOV", &hf.cheat_fov, 30, 120);
    }

    if (!hf_status_.patches.empty() && ImGui::CollapsingHeader("Detected .hfpatch Files")) {
        for (const HfPatchInfo& pi : hf_status_.patches) {
            ImGui::BulletText("%s  [%s / %s, HFPS v%u, v%s]",
                              pi.path.filename().string().c_str(),
                              pi.region.c_str(), pi.variant.c_str(),
                              pi.format_version, pi.mod_version.c_str());
        }
    }

    ImGui::Spacing();
    theme::PushGoldButton();
    if (ImGui::Button("Save Heavenfall Config", ImVec2(190.0f, 34.0f))) {
        std::string err;
        if (SaveHeavenfallConfig(paths_->heavenfall_file, hf, &err)) {
            ApplyHeavenfallRuntimeEnv(hf, hf_status_.mod_installed);
            notice_ = "Heavenfall configuration saved to XDG_CONFIG_HOME.";
        } else {
            error_ = err;
        }
    }
    theme::PopGoldButton();
    ImGui::SameLine();
    if (ImGui::Button("Reset Heavenfall Config", ImVec2(180.0f, 34.0f))) {
        hf = HeavenfallConfig{};
        hf_scanned_ = false;
    }
}

void Ui::DrawTabDiagnostics(const Settings& s, const RuntimeStats& stats, const std::deque<std::string>& errors) {
    ImGui::TextColored(theme::kGoldBright, "DIAGNOSTICS");
    ImGui::Separator();
    ImGui::Text("SDL3 Renderer:     %s", caps_.renderer_name.c_str());
    ImGui::Text("Video Driver:      %s", caps_.video_driver.c_str());
    ImGui::Text("Audio Driver:      %s", caps_.audio_driver.c_str());
    ImGui::Text("Max Texture Size:  %d x %d", caps_.max_texture_size, caps_.max_texture_size);
    ImGui::Text("Display Mode:      %dx%d @ %.1f Hz", caps_.display_w, caps_.display_h, caps_.display_refresh_hz);
    ImGui::Text("Content Scale:     %.2fx", caps_.content_scale);
    ImGui::Text("Render Scale:      %s (native SS %dx)",
                FormatScale(s.render_scale).c_str(), NativeSupersampleFactor(s.render_scale));
    ImGui::Text("Internal Top:      %dx%d", stats.internal_top_w, stats.internal_top_h);
    ImGui::Text("Output Window:     %dx%d", stats.output_w, stats.output_h);
    ImGui::Text("FPS / Frame Time:  %.1f FPS / %.2f ms", stats.fps, stats.frame_time_ms);
    ImGui::Spacing();
    ImGui::SeparatorText("Recent Errors");
    if (errors.empty()) {
        ImGui::TextColored(theme::kJade, "No runtime errors recorded.");
    } else {
        for (const std::string& e : errors) Wrapped(theme::kCrimsonBright, e);
    }
}

void Ui::DrawTabAbout() {
    ImGui::TextColored(theme::kGoldBright, "ABOUT MH4U LINUX PORT");
    ImGui::Separator();
    ImGui::Text("Monster Hunter 4 Ultimate by Khorne — Native Linux Port");
    ImGui::TextDisabled("Unofficial modified version with Guild-themed UI & real graphics controls.");
    ImGui::Spacing();
    ImGui::TextWrapped("Shortcuts: F11 toggles fullscreen. Esc opens the in-game Guild Menu during gameplay.");
    ImGui::TextWrapped("Original artwork notice: All crest, banner, and ornamental graphics in this launcher are procedurally drawn vector shapes created for this port. No copyrighted game assets are distributed.");
}

void Ui::DrawGameMenu(Requests* out, const RuntimeStats& stats, const std::deque<std::string>& errors) {
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(560.0f, 0.0f));
    ImGui::Begin("Guild Menu — Session Controls", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove);

    ImGui::TextColored(theme::kGoldBright, "HUNT IN PROGRESS");
    ImGui::Text("FPS: %.1f  |  Frame: %.2f ms  |  Session: %s",
                stats.fps, stats.frame_time_ms, FormatPlaytime(stats.session_seconds).c_str());
    ImGui::Text("Internal: %dx%d  |  Scale: %s",
                stats.internal_top_w, stats.internal_top_h, FormatScale(settings_->render_scale).c_str());
    theme::DrawOrnamentalDivider();

    // Live toggles during gameplay
    bool sh = settings_->shadows;
    if (ImGui::Checkbox("Shadows (live)", &sh)) {
        settings_->shadows = sh;
        out->toggle_shadows = true;
        out->shadows_value = sh;
        out->settings_changed = true;
    }
    ImGui::SameLine();
    bool mm = settings_->mipmaps;
    if (ImGui::Checkbox("Mipmaps (live)", &mm)) {
        settings_->mipmaps = mm;
        out->toggle_mipmaps = true;
        out->mipmaps_value = mm;
        out->settings_changed = true;
    }
    bool fxaa = (settings_->aa_mode == "fxaa");
    if (ImGui::Checkbox("FXAA (live)", &fxaa)) {
        settings_->aa_mode = fxaa ? "fxaa" : "none";
        out->settings_changed = true;
    }

    float rs = static_cast<float>(NormalizeRenderScale(settings_->render_scale));
    if (ImGui::SliderFloat("Render Scale (live)", &rs, 0.2f, 4.0f, "%.1fx")) {
        settings_->render_scale = NormalizeRenderScale(rs);
        out->settings_changed = true;
    }

    if (ImGui::BeginCombo("Aspect Ratio (live)", settings_->aspect_ratio.c_str())) {
        for (const char* ar : {"original", "4:3", "16:9", "16:10", "21:9", "stretch"}) {
            if (ImGui::Selectable(ar, settings_->aspect_ratio == ar)) {
                settings_->aspect_ratio = ar;
                out->settings_changed = true;
            }
        }
        ImGui::EndCombo();
    }
    if (ImGui::BeginCombo("Scaling Filter (live)", settings_->scaling_filter.c_str())) {
        for (const char* f : {"nearest", "linear", "sharp-bilinear", "lanczos"}) {
            if (ImGui::Selectable(f, settings_->scaling_filter == f)) {
                settings_->scaling_filter = f;
                out->settings_changed = true;
            }
        }
        ImGui::EndCombo();
    }

    if (!errors.empty()) {
        ImGui::Spacing();
        ImGui::SeparatorText("Runtime Messages");
        for (const std::string& e : errors) Wrapped(theme::kCrimsonBright, e);
    }

    ImGui::Spacing();
    theme::PushGoldButton();
    if (ImGui::Button("Resume Hunt (Esc)", ImVec2(190.0f, 36.0f))) out->resume = true;
    theme::PopGoldButton();
    ImGui::SameLine();
    theme::PushCrimsonButton();
    if (ImGui::Button("Return to Guild Hall", ImVec2(190.0f, 36.0f))) out->exit_game = true;
    theme::PopCrimsonButton();
    ImGui::End();
}

}  // namespace linux_port
