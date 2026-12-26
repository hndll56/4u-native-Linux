// The application's screens (Dear ImGui, MH4U Guild Theme):
//   - Main Dashboard
//   - Game Library (search, filter, add, edit metadata, favorite, remove, validate)
//   - Add / Prepare Game
//   - Complete 10-Section Settings (General, Graphics, Advanced Graphics, Audio, Input,
//     Controller, Performance, Linux Integration, Diagnostics, About) with Apply/Cancel staging
//   - In-game Pause / Live Graphics Overlay
#pragma once
#include <SDL3/SDL.h>

#include <array>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include "core/game_source.h"
#include "core/heavenfall.h"
#include "core/preparation.h"
#include "core/profiles.h"
#include "core/settings.h"
#include "graphics_pipeline.h"

namespace linux_port {

struct AppPaths {
    std::filesystem::path config_file, heavenfall_file, profiles, user, log_file, prepare_log, cache;
};

struct RuntimeStats {
    double fps = 0.0;
    double frame_time_ms = 0.0;
    int internal_top_w = 400, internal_top_h = 240;
    int output_w = 0, output_h = 0;
    int session_seconds = 0;
    bool live_shadows = true;
    bool live_mipmaps = true;
};

// What the screens ask the application to do.
struct Requests {
    std::string launch;  // a profile id
    bool exit_game = false, resume = false, quit = false, settings_changed = false;
    bool toggle_shadows = false;
    bool shadows_value = true;
    bool toggle_mipmaps = false;
    bool mipmaps_value = true;
};

class Ui {
public:
    enum class Page { Dashboard, Library, Add, Settings };
    enum class SettingsTab {
        General,
        Graphics,
        AdvancedGraphics,
        Audio,
        Input,
        Controller,
        Performance,
        LinuxIntegration,
        Mods,
        Diagnostics,
        About
    };

    Ui(SDL_Window* window, Settings* settings, HeavenfallConfig* heavenfall,
       const AppPaths* paths, Preparation* preparation);

    void Refresh();  // reads the profiles again
    const std::vector<Profile>& Profiles() const { return profiles_; }
    void Show(Page page);
    void ShowSettingsTab(SettingsTab tab);
    void SetCapabilities(const GpuCapabilities& cap) { caps_ = cap; }
    void Error(const std::string& text) { error_ = text; }
    void Notify(const std::string& text) { notice_ = text; }
    // While a key is being bound, the next key press is the binding (Escape leaves it). True: the event was used.
    bool TakeKey(const SDL_Event& event);

    void Draw(Requests* out, const RuntimeStats& stats, const std::deque<std::string>& errors);
    void DrawGameMenu(Requests* out, const RuntimeStats& stats, const std::deque<std::string>& errors);

private:
    void DrawSidebar(Requests* out, const PrepareStatus& status);
    void DrawDashboard(Requests* out, const RuntimeStats& stats);
    void DrawLibrary(Requests* out);
    void DrawAdd();
    void DrawSettings(Requests* out, const RuntimeStats& stats, const std::deque<std::string>& errors);
    void DrawEditModal(Requests* out);
    void DrawRemoveModal(Requests* out);

    // Settings sub-pages
    void DrawTabGeneral(Settings& s, bool& dirty);
    void DrawTabGraphics(Settings& s, bool& dirty);
    void DrawTabAdvancedGraphics(Settings& s, bool& dirty, const RuntimeStats& stats);
    void DrawTabAudio(Settings& s, bool& dirty);
    void DrawTabInput(Settings& s, bool& dirty);
    void DrawTabController(Settings& s, bool& dirty);
    void DrawTabPerformance(Settings& s, bool& dirty);
    void DrawTabLinux(Settings& s, bool& dirty);
    void DrawTabMods();
    void DrawTabDiagnostics(const Settings& s, const RuntimeStats& stats, const std::deque<std::string>& errors);
    void DrawTabAbout();

    void BeginEditProfile(const Profile& p);
    void Browse(std::string* target, bool folder);
    void Save(Requests* out);
    void BeginSettingsDraft();

    SDL_Window* window_;
    Settings* settings_;
    HeavenfallConfig* heavenfall_;
    HeavenfallStatus hf_status_;
    bool hf_scanned_ = false;
    Settings draft_;
    bool draft_active_ = false;
    bool draft_dirty_ = false;
    const AppPaths* paths_;
    Preparation* preparation_;
    GpuCapabilities caps_;

    Page page_ = Page::Dashboard;
    SettingsTab settings_tab_ = SettingsTab::Graphics;
    std::vector<Profile> profiles_;
    std::string error_, notice_, source_path_, name_, existing_game_, existing_lib_;
    std::string search_query_;
    int library_filter_ = 0;  // 0 All, 1 Ready, 2 Favorites, 3 Issues

    // Edit/Remove profile state
    bool show_edit_modal_ = false;
    bool show_remove_modal_ = false;
    Profile edit_profile_;
    std::string remove_id_, remove_name_;

    GameSource source_;
    bool scanned_ = false;
    int binding_ = -1;  // the binding waiting for a key
    PrepareState last_state_ = PrepareState::Idle;
};

}  // namespace linux_port
