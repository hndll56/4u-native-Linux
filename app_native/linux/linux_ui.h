// The launcher's screens (Dear ImGui): Dashboard (or the setup wizard), Settings, About, and the in-game menu.
#pragma once
#include <SDL3/SDL.h>
#include <imgui.h>

#include <array>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include "core/game_source.h"
#include "core/heavenfall.h"
#include "core/heavenfall_install.h"
#include "core/installation.h"
#include "core/preparation.h"
#include "core/profiles.h"
#include "core/settings.h"
#include "graphics_pipeline.h"

namespace linux_port {

struct AppPaths {
    std::filesystem::path config_file, heavenfall_file, profiles, user, log_file, prepare_log, cache, art;
};

struct RuntimeStats {
    double fps = 0.0;            // actual frames drawn & presented on screen per second
    double game_fps = 0.0;       // emulated game loop rate (DisplayFrame::game_frame)
    double frame_time_ms = 0.0;  // 1000 / fps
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
    enum class Page { Dashboard, Heavenfall, Settings, About };
    enum class SettingsTab { Graphics, Audio, Controls, Mods, System, Saves };

    Ui(SDL_Window* window, SDL_Renderer* renderer, Settings* settings, HeavenfallConfig* heavenfall,
       const AppPaths* paths, Preparation* preparation);
    ~Ui();
    Ui(const Ui&) = delete;
    Ui& operator=(const Ui&) = delete;

    void Refresh();  // checks the installation again
    const Installation& Current() const { return install_; }
    void Show(Page page);
    void ShowSetup();
    void ShowSettingsTab(SettingsTab tab);
    void SetCapabilities(const GpuCapabilities& cap) { caps_ = cap; }
    void Error(const std::string& text) { error_ = text; }
    // While a key is being bound, the next key press is the binding (Escape leaves it). True: the event was used.
    bool TakeKey(const SDL_Event& event);

    void Draw(Requests* out, const RuntimeStats& stats, const std::deque<std::string>& errors);
    void DrawGameMenu(Requests* out, const RuntimeStats& stats, const std::deque<std::string>& errors);

private:
    struct Art {
        SDL_Texture* texture = nullptr;
        ImVec2 size{};
    };

    void DrawSidebar(Requests* out);
    void DrawDashboard(Requests* out, const PrepareStatus& status);
    void DrawSetup(const PrepareStatus& status);
    void DrawProgress(const PrepareStatus& status);
    void DrawSettings(Requests* out, const RuntimeStats& stats, const std::deque<std::string>& errors);
    void DrawAbout();
    void DrawTabGraphics(Settings& s, bool& dirty);
    void DrawTabAudio(Settings& s, bool& dirty);
    void DrawTabControls(Settings& s, bool& dirty);
    void DrawTabMods();
    void DrawTabSaves();
    void DrawTabSystem(Settings& s, bool& dirty, const RuntimeStats& stats, const std::deque<std::string>& errors);

    void CheckChosenFiles();
    void StartPreparation();
    std::filesystem::path UserDir() const;
    void StartHeavenfall(bool check_upstream, const HeavenfallConfig* config = nullptr);
    void DrawHeavenfall();
    void DrawHeavenfallProgress();
    void Browse(std::string* target);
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
    HeavenfallInstaller installer_;
    HfState hf_last_ = HfState::Idle;
    HeavenfallConfig hf_draft_, hf_pending_;  // edited on the Heavenfall page; being built
    bool hf_open_when_done_ = false;          // a first installation opens its menu
    bool hf_auto_tried_ = false;  // one automatic attempt per run; after that the player asks
    GpuCapabilities caps_;
    Art banner_, logo_;

    Page page_ = Page::Dashboard;
    SettingsTab settings_tab_ = SettingsTab::Graphics;
    Installation install_;
    bool setup_ = false;  // the wizard stands in for the dashboard
    std::string error_, notice_, base_path_, update_path_;
    std::vector<std::string> check_lines_;
    bool checked_ = false, check_ok_ = false;
    int binding_ = -1;  // the binding waiting for a key
    bool binding_add_ = false;  // add an alternative instead of replacing
    std::vector<std::string> vulkan_devices_;
    bool vulkan_listed_ = false;
    std::string save_import_, save_export_, save_restore_;  // chosen folders, waiting for confirmation
    PrepareState last_state_ = PrepareState::Idle;
};

}  // namespace linux_port
