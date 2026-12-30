#include "linux_ui.h"

#include "core/game_options.h"
#include "core/saves.h"
#include "linux_events.h"
#include "vulkan_devices.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>

#include "config.h"
#include "core/graphics_config.h"
#include "input.h"
#include "mh4u_theme.h"

namespace linux_port {
namespace {
std::string ToolsDir() { return DefaultToolsDir(MH4U_LINUX_TOOLS_DIR).string(); }
}  // namespace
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
    if (p == "toaster") return "Toaster";
    if (p == "low-end") return "Low-end";
    return "Balanced";
}

bool Choice(const char* label, std::string* value, std::initializer_list<const char*> options) {
    bool changed = false;
    if (ImGui::BeginCombo(label, value->c_str())) {
        for (const char* option : options) {
            if (ImGui::Selectable(option, *value == option) && *value != option) {
                *value = option;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

// A parchment panel with dark text, as on a guild notice.
void BeginSheet(const char* id, ImVec2 size, const char* title) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::kSheet);
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kInk);
    ImGui::PushStyleColor(ImGuiCol_Border, theme::kGold);
    ImGui::BeginChild(id, size, ImGuiChildFlags_Borders);
    ImGui::PushFont(nullptr, 19.0f);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    ImGui::Separator();
}
void EndSheet() {
    ImGui::EndChild();
    ImGui::PopStyleColor(3);
}

void Status(const char* label, const char* value, bool good) {
    const ImVec4 colour = good ? ImVec4(0.20f, 0.36f, 0.14f, 1.0f) : theme::kCrimson;
    ImGui::Text("%s:", label);
    ImGui::SameLine();
    ImGui::TextColored(colour, "%s", value);
}

}  // namespace

Ui::Ui(SDL_Window* window, SDL_Renderer* renderer, Settings* settings, HeavenfallConfig* heavenfall,
       const AppPaths* paths, Preparation* preparation)
    : window_(window), settings_(settings), heavenfall_(heavenfall), paths_(paths), preparation_(preparation) {
    draft_ = *settings_;
    // Asset integration point: the player's (or a packager's) own pictures. None are shipped.
    auto load = [&](const char* name, Art* art) {
        const std::filesystem::path file = paths_->art / name;
        std::error_code ec;
        if (!std::filesystem::is_regular_file(file, ec)) return;
        SDL_Surface* surface = SDL_LoadPNG(file.string().c_str());
        if (surface == nullptr) return;
        art->texture = SDL_CreateTextureFromSurface(renderer, surface);
        art->size = ImVec2(static_cast<float>(surface->w), static_cast<float>(surface->h));
        SDL_DestroySurface(surface);
    };
    load("banner.png", &banner_);
    load("logo.png", &logo_);
    Refresh();
    setup_ = !install_.Ready();
}

Ui::~Ui() {
    if (banner_.texture) SDL_DestroyTexture(banner_.texture);
    if (logo_.texture) SDL_DestroyTexture(logo_.texture);
}

namespace {

// Window / full screen size. Independent of the internal resolution.
bool ScreenResolutionCombo(const char* label, Settings& s) {
    struct Size {
        int w, h;
    };
    static constexpr Size kSizes[] = {{1280, 720}, {1280, 800}, {1366, 768}, {1600, 900},
                                      {1920, 1080}, {2560, 1440}, {3840, 2160}};
    const auto name = [](int w, int h) { return std::to_string(w) + "x" + std::to_string(h); };
    bool changed = false;
    const std::string current = s.auto_resolution ? "Auto" : name(s.output_width, s.output_height);
    if (ImGui::BeginCombo(label, current.c_str())) {
        if (ImGui::Selectable("Auto", s.auto_resolution)) {
            s.auto_resolution = true;
            changed = true;
        }
        for (const Size& z : kSizes) {
            if (ImGui::Selectable(name(z.w, z.h).c_str(), current == name(z.w, z.h))) {
                s.auto_resolution = false;
                s.output_width = z.w;
                s.output_height = z.h;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

// 3D resolution as 0..100 % (1x..10x).
bool Resolution3dSlider(const char* label, Settings& s) {
    int percent = ScaleToPercent(s.render_scale);
    if (!ImGui::SliderInt(label, &percent, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp)) return false;
    const double scale = PercentToScale(percent);
    if (scale == s.render_scale) return false;
    s.render_scale = scale;
    s.scale = NativeSupersampleFactor(scale);
    s.resolution_mode = "scale";
    s.graphics_preset = "custom";
    return true;
}

}  // namespace

void Ui::Refresh() {
    install_ = CheckInstallation(paths_->profiles, settings_->last_profile);
    hf_scanned_ = false;
}

void Ui::Show(Page page) {
    page_ = page;
    setup_ = false;
    binding_ = -1;
    if (page == Page::Settings && !draft_active_) BeginSettingsDraft();
    if (page == Page::Dashboard) Refresh();
    if (page == Page::Heavenfall) hf_draft_ = *heavenfall_;
}

void Ui::ShowSetup() {
    page_ = Page::Dashboard;
    setup_ = true;
    Refresh();
    // offer the files of the current installation again
    std::ifstream in(install_.profile.game_dir / "source.txt");
    for (std::string line; std::getline(in, line);) {
        if (line.rfind("base=", 0) == 0 && base_path_.empty()) base_path_ = line.substr(5);
        if (line.rfind("update=", 0) == 0 && update_path_.empty()) update_path_ = line.substr(7);
    }
    checked_ = false;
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

void Ui::Browse(std::string* target) {
    static const SDL_DialogFileFilter filters[] = {{"3DS dumps", "cia;3ds;cci;cxi"}, {"All files", "*"}};
    g_dialog_target = target;
    SDL_ShowOpenFileDialog(DialogDone, nullptr, window_, filters, 2, nullptr, false);
}

void Ui::Save(Requests* out) {
    std::string error;
    if (!SaveSettings(paths_->config_file, *settings_, &error)) error_ = error;
    out->settings_changed = true;
}

bool Ui::TakeKey(const SDL_Event& event) {
    if (binding_ < 0) return false;
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE) {
        binding_ = -1;
        return true;
    }
    if (event.type != SDL_EVENT_KEY_DOWN && event.type != SDL_EVENT_MOUSE_BUTTON_DOWN &&
        event.type != SDL_EVENT_MOUSE_WHEEL) {
        return false;
    }
    const std::string name = BindingName(event);
    if (!name.empty()) {
        Settings& target = draft_active_ ? draft_ : *settings_;
        std::string& keys = target.keys[binding_];
        if (binding_add_) {
            if (keys.empty()) keys = ::App::Defaults().keys[kBindings[binding_].button];
            keys += keys.empty() ? name : " | " + name;
        } else {
            keys = name;
        }
        if (draft_active_) {
            draft_dirty_ = true;
        } else {
            std::string error;
            if (!SaveSettings(paths_->config_file, *settings_, &error)) error_ = error;
        }
    }
    binding_ = -1;
    return true;
}

void Ui::Draw(Requests* out, const RuntimeStats& stats, const std::deque<std::string>& errors) {
    {
        std::lock_guard lock(g_dialog_mutex);
        if (!g_dialog_path.empty() && g_dialog_target) {
            *g_dialog_target = g_dialog_path;
            checked_ = false;
        }
        if (!g_dialog_error.empty()) error_ = g_dialog_error;
        g_dialog_path.clear();
        g_dialog_error.clear();
    }
    const PrepareStatus status = preparation_->Status();
    if (status.state != last_state_) {
        last_state_ = status.state;
        if (status.state == PrepareState::Done) {
            // Only now does the launcher move to the new installation.
            settings_->last_profile = status.profile_id;
            Save(out);
            setup_ = false;
            page_ = Page::Dashboard;
            notice_ = "The game is ready.";
            hf_auto_tried_ = false;
        }
        Refresh();
    }
    // First launch: a prepared game without a verified Heavenfall gets one (one the player copied in is left).
    if (!hf_auto_tried_ && heavenfall_->enabled && install_.Ready() && status.state != PrepareState::Running) {
        hf_auto_tried_ = true;
        std::error_code ec;
        const bool by_hand = std::filesystem::is_directory(UserDir() / "load" / "mods" / kHeavenfallModName, ec) &&
                             !HeavenfallIsManaged(UserDir());
        RecoverHeavenfall(paths_->profiles / install_.profile.id, UserDir());
        if (!by_hand && !CheckHeavenfall(paths_->profiles / install_.profile.id, UserDir()).active) {
            hf_open_when_done_ = !HeavenfallIsManaged(UserDir());
            StartHeavenfall(false);
        }
    }
    const HfState hf_state = installer_.Status().state;
    if (hf_state != hf_last_) {
        hf_last_ = hf_state;
        hf_scanned_ = false;
        if (hf_state == HfState::Done) {
            // The options become the saved ones only once a build with them is installed.
            const bool enabled = heavenfall_->enabled;
            *heavenfall_ = hf_pending_;
            heavenfall_->enabled = enabled;
            std::string error;
            if (!SaveHeavenfallConfig(paths_->heavenfall_file, *heavenfall_, &error)) error_ = error;
            if (hf_open_when_done_) {
                hf_open_when_done_ = false;
                Show(Page::Heavenfall);
                notice_ = "Heavenfall is installed. Choose its features, then press Apply.";
            }
        }
    }

    BeginFullWindow();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::kBgPanel);
    ImGui::BeginChild("##sidebar", ImVec2(180.0f, 0.0f), ImGuiChildFlags_Borders);
    DrawSidebar(out);
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::SameLine(0.0f, 0.0f);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 14.0f));
    ImGui::BeginChild("##content", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding);
    auto banner = [](const char* id, const ImVec4& bg, std::string* text) {
        if (text->empty()) return;
        ImGui::PushStyleColor(ImGuiCol_ChildBg, bg);
        ImGui::PushID(id);
        ImGui::BeginChild("##bar", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
        Wrapped(theme::kParchment, *text);
        if (ImGui::SmallButton("Dismiss")) text->clear();
        ImGui::EndChild();
        ImGui::PopID();
        ImGui::PopStyleColor();
    };
    banner("error", theme::kCrimson, &error_);
    banner("notice", ImVec4(0.20f, 0.30f, 0.17f, 1.0f), &notice_);

    switch (page_) {
    case Page::Dashboard: setup_ ? DrawSetup(status) : DrawDashboard(out, status); break;
    case Page::Settings: DrawSettings(out, stats, errors); break;
    case Page::Heavenfall: DrawHeavenfall(); break;
    case Page::About: DrawAbout(); break;
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::End();
}

void Ui::DrawSidebar(Requests* out) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    theme::DrawGuildCrest(ImGui::GetWindowDrawList(), {at.x + ImGui::GetContentRegionAvail().x * 0.5f, at.y + 36.0f}, 30.0f);
    ImGui::Dummy(ImVec2(0.0f, 76.0f));
    theme::DrawOrnamentalDivider();
    auto nav = [&](const char* label, Page p) {
        const bool active = page_ == p;
        if (active) {
            ImGui::PushStyleColor(ImGuiCol_Button, theme::kGold);
            ImGui::PushStyleColor(ImGuiCol_Text, theme::kInk);
        }
        if (ImGui::Button(label, ImVec2(-1.0f, 40.0f))) Show(p);
        if (active) ImGui::PopStyleColor(2);
    };
    nav("Dashboard", Page::Dashboard);
    nav("Heavenfall", Page::Heavenfall);
    nav("Settings", Page::Settings);
    nav("About", Page::About);

    const float rest = ImGui::GetContentRegionAvail().y - 100.0f;
    if (rest > 0.0f) ImGui::Dummy(ImVec2(0.0f, rest));
    ImGui::TextDisabled("Unofficial port");
    ImGui::TextDisabled("of khorne-hub's work");
    if (ImGui::Button("Quit", ImVec2(-1.0f, 32.0f))) out->quit = true;
}

void Ui::DrawDashboard(Requests* out, const PrepareStatus& status) {
    const float width = ImGui::GetContentRegionAvail().x;
    const float hero_h = std::max(170.0f, ImGui::GetContentRegionAvail().y - 360.0f);
    theme::DrawHero(ImVec2(width, hero_h), reinterpret_cast<ImTextureID>(banner_.texture), banner_.size,
                    reinterpret_cast<ImTextureID>(logo_.texture), logo_.size);
    ImGui::Spacing();

    const bool busy = status.state == PrepareState::Running || installer_.Status().state == HfState::Running;
    const float launch_w = std::min(360.0f, width);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (width - launch_w) * 0.5f);
    ImGui::BeginDisabled(!install_.Ready() || busy);
    theme::PushGoldButton();
    ImGui::PushFont(nullptr, 30.0f);
    if (ImGui::Button("Launch", ImVec2(launch_w, 62.0f))) {
        Refresh();  // (files may have gone since the last look)
        if (install_.Ready()) out->launch = install_.profile.id;
        else error_ = install_.files_problem.empty() ? install_.runtime_problem : install_.files_problem;
    }
    ImGui::PopFont();
    theme::PopGoldButton();
    ImGui::EndDisabled();
    DrawHeavenfallProgress();
    if (!install_.profile.id.empty()) {
        ImGui::TextDisabled("Last played: %s   |   Playtime: %s",
                            install_.profile.last_played.empty() ? "never" : install_.profile.last_played.c_str(),
                            FormatPlaytime(install_.profile.playtime_seconds).c_str());
    }

    const float height = 190.0f, left = width * 0.55f;
    BeginSheet("##status", ImVec2(left, height), "Game Setup");
    Status("Game Files",
           install_.files == FilesState::Ready ? "Ready" : install_.files == FilesState::Missing ? "Missing" : "Invalid",
           install_.files == FilesState::Ready);
    Status("Runtime", install_.runtime_problem.empty() ? "Ready" : "Error", install_.runtime_problem.empty());
    Status("Setup", install_.Ready() ? "Complete" : "Required", install_.Ready());
    if (!install_.Ready() && !install_.profile.id.empty()) {
        ImGui::TextWrapped("%s", (install_.files_problem.empty() ? install_.runtime_problem : install_.files_problem).c_str());
    }
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kParchment);
    if (ImGui::Button(install_.profile.id.empty() ? "Set Up Game" : "Setup Again")) ShowSetup();
    ImGui::PopStyleColor();
    EndSheet();
    ImGui::SameLine();

    BeginSheet("##quick", ImVec2(0.0f, height), "Quick Graphics");
    bool changed = false;
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kParchment);
    ImGui::PushItemWidth(-110.0f);
    changed |= Choice("##mode", &settings_->display_mode, {"windowed", "fullscreen", "borderless"});
    ImGui::SameLine();
    ImGui::TextColored(theme::kInk, "Display");
    changed |= ScreenResolutionCombo("##screenres", *settings_);
    ImGui::SameLine();
    ImGui::TextColored(theme::kInk, "Screen");
    changed |= Resolution3dSlider("##internalres", *settings_);
    ImGui::SameLine();
    ImGui::TextColored(theme::kInk, "3D res");
    changed |= ImGui::Checkbox("##vsync", &settings_->vsync);
    ImGui::SameLine();
    ImGui::TextColored(theme::kInk, "VSync");
    ImGui::PopStyleColor();
    if (changed) {
        settings_->fullscreen = settings_->display_mode != "windowed";
        draft_active_ = false;
        Save(out);
    }
    const Resolution top = ComputeInternalResolution(kBaseTopWidth, kBaseTopHeight, settings_->render_scale,
                                                     caps_.max_texture_size);
    ImGui::Text("Game renders at %dx%d", top.width, top.height);
    EndSheet();
}

void Ui::CheckChosenFiles() {
    check_lines_.clear();
    check_ok_ = false;
    checked_ = true;
    if (base_path_.empty() || update_path_.empty()) return;
    const DumpFile base = Classify(base_path_), update = Classify(update_path_);
    check_lines_.push_back("Base game: " + base.message);
    check_lines_.push_back("Update: " + update.message +
                           (update.title_version ? " (title version " + std::to_string(update.title_version) + ")" : ""));
    const std::string problem = PairProblem(base, update);
    if (!problem.empty()) check_lines_.push_back(problem);
    const std::vector<std::string> missing = MissingDependencies(
        settings_->tools_dir.empty() ? ToolsDir() : settings_->tools_dir, "python3", settings_->compiler,
        settings_->fetch_compiler);
    check_lines_.insert(check_lines_.end(), missing.begin(), missing.end());
    check_ok_ = problem.empty() && missing.empty();
}

std::filesystem::path Ui::UserDir() const {
    return install_.profile.user_dir.empty() ? paths_->user : install_.profile.user_dir;
}

void Ui::StartHeavenfall(bool check_upstream, const HeavenfallConfig* config) {
    if (!install_.Ready() || preparation_->Status().state == PrepareState::Running) return;
    HfInstallRequest request;
    request.rom = heavenfall_->rom_path;
    request.update = heavenfall_->update_rom_path;
    // the dumps this installation was prepared from
    std::ifstream in(install_.profile.game_dir / "source.txt");
    for (std::string line; std::getline(in, line);) {
        if (line.rfind("base=", 0) == 0) request.rom = line.substr(5);
        if (line.rfind("update=", 0) == 0) request.update = line.substr(7);
    }
    request.source_root = paths_->profiles.parent_path() / "heavenfall-source";
    request.profile_dir = paths_->profiles / install_.profile.id;
    request.user_dir = UserDir();
    request.tools = settings_->tools_dir.empty() ? ToolsDir() : settings_->tools_dir;
    request.compiler = settings_->compiler;
    request.fetch_compiler = settings_->fetch_compiler;
    request.object_cache = paths_->cache / "objects";
    request.log_file = paths_->prepare_log.parent_path() / "heavenfall.log";
    request.check_upstream = check_upstream;
    request.venv_dir = paths_->profiles.parent_path() / "python-env";
    request.config = config ? *config : *heavenfall_;
    const HeavenfallConfig building = request.config;  // (may alias hf_pending_)
    if (installer_.Start(std::move(request))) hf_pending_ = building;
}

void Ui::DrawHeavenfallProgress() {
    const HfInstallStatus hf = installer_.Status();
    if (hf.state == HfState::Running) {
        ImGui::TextColored(theme::kGoldBright, "Heavenfall %d/%d: %s", hf.step, hf.steps, hf.stage.c_str());
        ImGui::ProgressBar(-1.0f * static_cast<float>(ImGui::GetTime()), ImVec2(-1.0f, 10.0f), "");
        if (ImGui::SmallButton("Cancel##heavenfall")) installer_.Cancel();
        if (!hf.log.empty()) ImGui::TextUnformatted(hf.log.back().c_str());
    } else if (hf.state == HfState::Done) {
        Wrapped(theme::kJade, hf.message);
    } else if (hf.state == HfState::Failed || hf.state == HfState::Cancelled) {
        Wrapped(theme::kCrimsonBright, "Heavenfall was not installed: " + hf.error +
                                           ". Any previous installation was kept.");
        if (ImGui::SmallButton("Retry##heavenfall")) StartHeavenfall(false, &hf_pending_);
    }
}

void Ui::DrawHeavenfall() {
    HeavenfallConfig& c = hf_draft_;
    ImGui::PushFont(nullptr, 26.0f);
    ImGui::TextColored(theme::kGoldBright, "Heavenfall");
    ImGui::PopFont();
    theme::DrawOrnamentalDivider();
    if (ImGui::Checkbox("Play with Heavenfall", &heavenfall_->enabled)) {
        std::string error;
        if (!SaveHeavenfallConfig(paths_->heavenfall_file, *heavenfall_, &error)) error_ = error;
    }
    DrawHeavenfallProgress();
    const bool busy = installer_.Status().state == HfState::Running ||
                      preparation_->Status().state == PrepareState::Running;

    ImGui::BeginChild("##hf_options", ImVec2(0.0f, -52.0f));
    ImGui::BeginDisabled(busy);
    // a box that means nothing without another option is greyed out
    auto box = [](const char* label, bool* value, bool usable = true) {
        ImGui::BeginDisabled(!usable);
        ImGui::Checkbox(label, value);
        ImGui::EndDisabled();
    };
    auto pick = [](const char* label, std::string* value, std::initializer_list<const char*> choices) {
        ImGui::SetNextItemWidth(220.0f);
        if (ImGui::BeginCombo(label, value->c_str())) {
            for (const char* choice : choices) {
                if (ImGui::Selectable(choice, *value == choice)) *value = choice;
            }
            ImGui::EndCombo();
        }
    };
    ImGui::SeparatorText("Content");
    box("Layered Gear", &c.layered_equipment);
    box("Unlock looks by rank", &c.layered_by_rank, c.layered_equipment);
    box("Rare Materials Exchange", &c.rare_exchange, c.layered_equipment);
    box("Quality of life", &c.quality_of_life);
    box("Quest stars", &c.quest_stars);
    box("Scene skip", &c.scene_skip);
    box("Skip intro (new character)", &c.skip_intro, c.quality_of_life);
    ImGui::SeparatorText("Music");
    box("Jukebox", &c.jukebox, c.quality_of_life);
    box("Battle music", &c.battle_music, c.quality_of_life && c.jukebox);
    TextField("MH XX dump (optional)", &c.xx_rom_path, 360.0f);
    ImGui::SameLine();
    if (ImGui::SmallButton("Browse##xx")) Browse(&c.xx_rom_path);
    box("MH XX themes", &c.jukebox_xx, c.quality_of_life && c.jukebox && !c.xx_rom_path.empty());
    ImGui::SeparatorText("Controls");
    box("Lock-on (L + D-pad up)", &c.lock_on);
    box("Hold A to gather", &c.hold_a);
    box("Fast text (hold B)", &c.fast_text);
    box("Manage equipment at any item box", &c.box_equipment);
    box("Damage numbers", &c.damage_numbers);
    int speed = c.camera_speed == 0 ? 10 : c.camera_speed;
    ImGui::SetNextItemWidth(220.0f);
    if (ImGui::SliderInt("Camera turn speed (10 = game)", &speed, 10, 50)) c.camera_speed = speed == 10 ? 0 : speed;
    pick("Camera distance %", &c.camera_distance,
         {"default", "50", "60", "70", "80", "90", "100", "110", "125", "150", "175", "200"});
    pick("Button icons", &c.button_icons, {"default", "3ds", "xbox", "xbox_white", "playstation", "playstation_white",
                                           "steam_deck", "steam_deck_white", "switch", "switch_white"});
    ImGui::SeparatorText("Screen");
    pick("HUD size %", &c.hud_scale, {"100", "90", "80", "70", "60", "50"});
    ImGui::SeparatorText("Cheats");
    box("Enable cheats", &c.cheats_enabled);
    Wrapped(theme::kAmber, "Cheats give an unfair advantage: tell other hunters before playing with them online.");
    ImGui::BeginDisabled(!c.cheats_enabled);
    box("No bloom or distant blur", &c.cheat_no_bloom_dof);
    pick("Frame rate", &c.cheat_fps, {"default", "30", "35", "40", "45", "50", "55", "60"});
    ImGui::SetNextItemWidth(220.0f);
    ImGui::SliderInt("Field of view (50 = game)", &c.cheat_fov, 30, 90);
    box("Longer online timeouts", &c.cheat_net_fix);
    pick("Aspect ratio", &c.cheat_aspect_ratio, {"default", "4:3", "16:10", "16:9", "20:9", "21:9", "32:9"});
    box("Show weapons' true attack", &c.cheat_raw_unbloat);
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    ImGui::EndChild();

    ImGui::BeginDisabled(busy || !install_.Ready());
    theme::PushGoldButton();
    if (ImGui::Button("Apply", ImVec2(160.0f, 38.0f))) StartHeavenfall(false, &hf_draft_);
    theme::PopGoldButton();
    ImGui::SameLine();
    if (ImGui::Button("Update Heavenfall", ImVec2(200.0f, 38.0f))) StartHeavenfall(true, &hf_draft_);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("%s", install_.Ready() ? "Changed options rebuild the game code." : "Set up the game first.");
}

void Ui::StartPreparation() {
    PrepareRequest request;
    request.game = base_path_;
    request.update = update_path_;
    request.profiles = paths_->profiles;
    request.tools = settings_->tools_dir.empty() ? ToolsDir() : settings_->tools_dir;
    request.compiler = settings_->compiler;
    request.fetch_compiler = settings_->fetch_compiler;
    // The game's own library is built without the launcher's Heavenfall, which gets a library of its own after.
    if (HeavenfallIsManaged(paths_->user)) SetHeavenfallInLoadOrder(paths_->user, false);
    if (heavenfall_->enabled) request.mods_user_dir = paths_->user;
    request.object_cache = paths_->cache / "objects";
    request.log_file = paths_->prepare_log;
    if (!preparation_->Start(request)) error_ = "A preparation is already running.";
}

void Ui::DrawSetup(const PrepareStatus& status) {
    const bool busy = status.state == PrepareState::Running;
    ImGui::PushFont(nullptr, 26.0f);
    ImGui::TextColored(theme::kGoldBright, "Game Setup");
    ImGui::PopFont();
    theme::DrawOrnamentalDivider();
    if (!install_.Ready() && !install_.profile.id.empty()) {
        Wrapped(theme::kCrimsonBright, "The installed game cannot be launched: " +
                (install_.files_problem.empty() ? install_.runtime_problem : install_.files_problem));
    } else if (install_.Ready()) {
        ImGui::TextWrapped("Your current installation is kept until the new one has been prepared successfully.");
    }
    ImGui::TextWrapped("Choose your own decrypted copies. They are only read, never changed. "
                       "Keep them where they are: the game reads its data from them.");
    ImGui::Spacing();

    ImGui::BeginDisabled(busy);
    auto picker = [&](const char* label, std::string* path, const char* id) {
        ImGui::PushID(id);
        ImGui::TextUnformatted(label);
        if (TextField("##path", path, ImGui::GetContentRegionAvail().x - 110.0f)) checked_ = false;
        ImGui::SameLine();
        if (ImGui::Button("Browse", ImVec2(-1.0f, 0.0f))) Browse(path);
        ImGui::PopID();
    };
    picker("1. Base Game CIA", &base_path_, "base");
    picker("2. Update CIA (USA v1.3.0 or EUR v1.1.0)", &update_path_, "update");
    if (!checked_) CheckChosenFiles();
    for (const std::string& line : check_lines_) Wrapped(check_ok_ ? theme::kJade : theme::kParchment, line);
    if (heavenfall_->enabled) Wrapped(theme::kAmber, "Heavenfall is enabled: its code changes will be compiled in.");
    ImGui::Spacing();
    ImGui::BeginDisabled(!check_ok_ || installer_.Status().state == HfState::Running);
    theme::PushGoldButton();
    if (ImGui::Button("Prepare Game", ImVec2(220.0f, 46.0f))) {
        if (install_.Ready()) ImGui::OpenPopup("Replace installation?");
        else StartPreparation();
    }
    theme::PopGoldButton();
    ImGui::EndDisabled();
    if (ImGui::BeginPopupModal("Replace installation?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Switch to a new installation once it has been prepared?");
        ImGui::TextUnformatted("The current files and your saves are not deleted.");
        if (ImGui::Button("Prepare", ImVec2(120.0f, 32.0f))) {
            StartPreparation();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Keep current", ImVec2(120.0f, 32.0f))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::EndDisabled();
    if (!busy) {
        ImGui::SameLine();
        if (ImGui::Button("Back to Dashboard", ImVec2(180.0f, 46.0f))) Show(Page::Dashboard);
    }
    DrawProgress(status);
}

void Ui::DrawProgress(const PrepareStatus& status) {
    if (status.state == PrepareState::Idle) return;
    ImGui::Spacing();
    if (status.state == PrepareState::Running) {
        ImGui::TextColored(theme::kGoldBright, "Step %d of %d: %s", status.step, status.steps, status.stage.c_str());
        // The compiler reports no percentage: a moving bar, not a made-up number.
        ImGui::ProgressBar(-1.0f * static_cast<float>(ImGui::GetTime()), ImVec2(-1.0f, 14.0f), "");
        if (ImGui::Button("Cancel preparation")) preparation_->Cancel();
    } else if (status.state == PrepareState::Done) {
        Wrapped(theme::kJade, "Finished successfully.");
    } else if (status.state == PrepareState::Cancelled) {
        Wrapped(theme::kParchment, "Cancelled. Your previous installation was not changed.");
    } else {
        Wrapped(theme::kCrimsonBright, "Failed: " + status.error);
        ImGui::TextWrapped("Full output: %s", paths_->prepare_log.string().c_str());
    }
    if (!status.log.empty() && ImGui::CollapsingHeader("Details", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::BeginChild("##log", ImVec2(0.0f, 130.0f), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
        for (const std::string& line : status.log) ImGui::TextUnformatted(line.c_str());
        if (status.state == PrepareState::Running) ImGui::SetScrollHereY(1.0f);
        ImGui::EndChild();
    }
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

    struct TabItem { const char* name; SettingsTab id; };
    const TabItem tabs[] = {{"Graphics", SettingsTab::Graphics}, {"Audio", SettingsTab::Audio},
                            {"Controls", SettingsTab::Controls}, {"Mods", SettingsTab::Mods},
                            {"System", SettingsTab::System}, {"Saves", SettingsTab::Saves}};
    for (const auto& t : tabs) {
        const bool selected = settings_tab_ == t.id;
        if (selected) {
            ImGui::PushStyleColor(ImGuiCol_Button, theme::kGold);
            ImGui::PushStyleColor(ImGuiCol_Text, theme::kInk);
        }
        if (ImGui::Button(t.name, ImVec2(110.0f, 32.0f))) {
            settings_tab_ = t.id;
            binding_ = -1;
        }
        if (selected) ImGui::PopStyleColor(2);
        ImGui::SameLine();
    }
    ImGui::NewLine();

    ImGui::BeginChild("##spanel", ImVec2(0.0f, -54.0f), ImGuiChildFlags_Borders);
    switch (settings_tab_) {
    case SettingsTab::Graphics: DrawTabGraphics(s, dirty); break;
    case SettingsTab::Audio: DrawTabAudio(s, dirty); break;
    case SettingsTab::Controls: DrawTabControls(s, dirty); break;
    case SettingsTab::Mods: DrawTabMods(); break;
    case SettingsTab::Saves: DrawTabSaves(); break;
    case SettingsTab::System: DrawTabSystem(s, dirty, stats, errors); break;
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
        const auto chosen = draft_.game;
        const auto presets = draft_.colour_presets;
        draft_ = Settings{};
        draft_.colour_presets = presets;  // the player's own slots are kept
        // a key already written to mh4u.ini is put back to the game's own, not left behind
        for (const auto& [key, value] : chosen) draft_.game[key] = FindGameOption(key)->values[0];
        draft_.last_profile = last;
        dirty = true;
    }
}

void Ui::DrawTabGraphics(Settings& s, bool& dirty) {
    ImGui::TextColored(theme::kGoldBright, "GRAPHICS");
    ImGui::Separator();
    ImGui::Text("Graphics Preset:");
    ImGui::SameLine();
    for (const char* preset : {"toaster", "low-end", "performance", "balanced", "quality", "ultra"}) {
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

    dirty |= Resolution3dSlider("3D Resolution", s);
    HelpTooltip("0% = 1x (400x240), 29% = 2x, 57% = 3x, 100% = 4.5x (1800x1080). Applies the next time the game starts.");
    ImGui::TextDisabled("= %s (%dx%d)", FormatScale(s.render_scale).c_str(),
                        static_cast<int>(kBaseTopWidth * s.render_scale), static_cast<int>(kBaseTopHeight * s.render_scale));
    dirty |= ScreenResolutionCombo("Screen Resolution", s);
    HelpTooltip("Size of the window or full screen mode. Auto follows the window. A tiling window manager "
                "(niri, sway, ...) decides the size of tiled windows itself: use fullscreen or a floating window.");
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
        for (const char* f : {"nearest", "linear", "sharp-bilinear", "lanczos", "fsr1"}) {
            if (ImGui::Selectable(f, s.scaling_filter == f)) {
                s.scaling_filter = f;
                s.graphics_preset = "custom";
                dirty = true;
            }
        }
        ImGui::EndCombo();
    }
    HelpTooltip("sharp-bilinear: sharp, on the GPU (recommended). lanczos: on the CPU, heavy on large windows.");
    dirty |= ImGui::Checkbox("VSync", &s.vsync);
    HelpTooltip("Synchronizes frame presentation with your monitor refresh rate to prevent tearing.");
    // 2. Anti-Aliasing
    ImGui::SeparatorText("Anti-Aliasing");
    if (ImGui::BeginCombo("AA Method", s.aa_mode.c_str())) {
        for (const char* a : {"none", "fxaa", "smaa"}) {
            if (ImGui::Selectable(a, s.aa_mode == a)) {
                s.aa_mode = a;
                s.graphics_preset = "custom";
                dirty = true;
            }
        }
        ImGui::EndCombo();
    }
    HelpTooltip("FXAA performs real luminance-based edge smoothing on the internal render target. MSAA/TAA are not exposed because the 3DS tiled rasterizer path does not support them.");
    dirty |= ImGui::SliderInt("Sharpness", &s.sharpness, 0, 100);
    if (s.render_scale > 4.5) ImGui::TextWrapped("Above 4.5x needs a strong GPU and several GB/s of memory bandwidth.");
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

    // Colour: the same controls, ranges and math as Windows (Graphics & Audio > Colour). Not part of the presets.
    ImGui::SeparatorText("Colour");
    for (const ColourControl& c : kColourControls) {
        ImGui::PushID(c.key);
        dirty |= ImGui::SliderInt(c.label, &(s.colour.*c.value), -c.max, c.max, "%d", ImGuiSliderFlags_AlwaysClamp);
        ImGui::PopID();
    }
    dirty |= ImGui::SliderInt("Vignette", &s.vignette, 0, 100, "%d", ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::Button("Reset colour")) {
        s.colour = ColourAdjust{};
        s.vignette = 0;
        dirty = true;
    }

    ImGui::Text("Colour presets:");
    for (int i = 0; i < 3; ++i) {
        ImGui::PushID(100 + i);
        std::string& slot = s.colour_presets[i];
        ImGui::Text("Slot %d", i + 1);
        ImGui::SameLine();
        if (ImGui::SmallButton("Keep")) {
            slot.clear();
            for (const ColourControl& c : kColourControls) slot += (slot.empty() ? "" : ",") + std::to_string(s.colour.*c.value);
            dirty = true;
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(slot.empty());
        if (ImGui::SmallButton("Use")) {
            const char* at = slot.c_str();
            for (const ColourControl& c : kColourControls) {
                char* end = nullptr;
                s.colour.*c.value = std::clamp(static_cast<int>(std::strtol(at, &end, 10)), -c.max, c.max);
                at = *end == ',' ? end + 1 : end;
            }
            dirty = true;
        }
        ImGui::EndDisabled();
        ImGui::PopID();
    }

    ImGui::SeparatorText("Game options (take effect at the next game start)");
    for (const GameOption& o : GameOptions()) {
        const std::string now = s.game.count(o.key) ? s.game[o.key] : o.values[0];
        if (ImGui::BeginCombo(o.label, now.c_str())) {
            for (const char* v : o.values) {
                if (ImGui::Selectable(v, now == v)) {
                    s.game[o.key] = v;
                    s.graphics_preset = "custom";
                    dirty = true;
                }
            }
            ImGui::EndCombo();
        }
    }
    ImGui::TextDisabled("With Heavenfall on, settings the mod also has do not act.");

    ImGui::SeparatorText("GPU");
    if (!vulkan_listed_) {
        vulkan_devices_ = VulkanDeviceNames();
        vulkan_listed_ = true;
    }
    if (ImGui::BeginCombo("Vulkan device", s.vulkan_device.empty() ? "Automatic" : s.vulkan_device.c_str())) {
        if (ImGui::Selectable("Automatic", s.vulkan_device.empty())) {
            s.vulkan_device.clear();
            dirty = true;
        }
        for (const std::string& name : vulkan_devices_) {
            if (ImGui::Selectable(name.c_str(), s.vulkan_device == name)) {
                s.vulkan_device = name;
                dirty = true;
            }
        }
        ImGui::EndCombo();
    }
    dirty |= ImGui::Checkbox("Full stats (longest frame, memory)", &s.stats_full);
    dirty |= ImGui::Checkbox("Renderer on its own thread (next game start)", &s.render_thread);

    // 6. Performance
    ImGui::SeparatorText("Performance & Frame Pacing");
    dirty |= ImGui::SliderInt("Frame limiter (caps game FPS, 0 = off)", &s.frame_limit, 0, 240);
    if (ImGui::BeginCombo("Frame Pacing", s.frame_pacing.c_str())) {
        for (const char* fp : {"balanced", "low-latency", "power-saver"}) {
            if (ImGui::Selectable(fp, s.frame_pacing == fp)) {
                s.frame_pacing = fp;
                dirty = true;
            }
        }
        ImGui::EndCombo();
    }

    dirty |= ImGui::Checkbox("Show FPS overlay during gameplay", &s.show_fps_overlay);
}

void Ui::DrawTabAudio(Settings& s, bool& dirty) {
    ImGui::TextColored(theme::kGoldBright, "AUDIO");
    ImGui::Separator();
    dirty |= ImGui::Checkbox("Enable Audio Output (restart required)", &s.audio);
    dirty |= ImGui::SliderInt("Master volume %", &s.volume, 0, 100);
    ImGui::Spacing();
    ImGui::Text("Active SDL3 Audio Driver: %s", caps_.audio_driver.c_str());
    ImGui::TextDisabled("Supports PipeWire, PulseAudio compatibility, and ALSA via SDL3.");
}

void Ui::DrawTabControls(Settings& s, bool& dirty) {
    ImGui::TextColored(theme::kGoldBright, "KEYBOARD");
    ImGui::Separator();
    const ::App::Config defaults = ::App::Defaults();
    std::array<std::string, kBindings.size()> effective;
    for (size_t i = 0; i < kBindings.size(); ++i) {
        effective[i] = s.keys[i].empty() ? defaults.keys[kBindings[i].button] : s.keys[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::TextUnformatted(kBindings[i].label);
        ImGui::SameLine(140.0f);
        ImGui::TextColored(binding_ == static_cast<int>(i) ? theme::kGoldBright : theme::kParchment,
                           "%s", binding_ == static_cast<int>(i) ? "Press a key or mouse button (Esc: cancel)" : effective[i].c_str());
        ImGui::SameLine(370.0f);
        if (ImGui::SmallButton("Rebind")) {
            binding_ = static_cast<int>(i);
            binding_add_ = false;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Add")) {
            binding_ = static_cast<int>(i);
            binding_add_ = true;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Default")) {
            s.keys[i].clear();
            dirty = true;
        }
        ImGui::PopID();
    }
    for (const std::string& d : DuplicateBindings(effective)) Wrapped(theme::kCrimsonBright, d);
    ImGui::SeparatorText("Controllers");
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
    dirty |= ImGui::Checkbox("Invert camera left/right", &s.invert_camera_x);
    dirty |= ImGui::Checkbox("Invert camera up/down", &s.invert_camera_y);
    dirty |= ImGui::Checkbox("Swap sticks", &s.swap_sticks);
    dirty |= ImGui::Checkbox("Swap triggers", &s.swap_triggers);

    ImGui::SeparatorText("Controller buttons: each acts as");
    for (const PadName& from : kPadButtons) {
        const std::string now = s.pad.count(from.id) ? s.pad[from.id] : "";
        const char* shown = now == "off" ? "Nothing" : from.label;
        for (const PadName& to : kPadButtons) {
            if (now == to.id) shown = to.label;
        }
        if (ImGui::BeginCombo(from.label, shown)) {
            for (const PadName& to : kPadButtons) {
                if (ImGui::Selectable(to.label, shown == to.label)) {
                    s.pad[from.id] = std::string(to.id) == from.id ? "" : to.id;
                    dirty = true;
                }
            }
            if (ImGui::Selectable("Nothing", now == "off")) {
                s.pad[from.id] = "off";
                dirty = true;
            }
            ImGui::EndCombo();
        }
    }
    if (ImGui::Button("Reset controller")) {
        for (auto& [id, value] : s.pad) value.clear();
        s.invert_camera_x = s.invert_camera_y = s.swap_sticks = s.swap_triggers = false;
        s.deadzone_left = s.deadzone_right = 0;
        dirty = true;
    }

    ImGui::SeparatorText("Controller test (raw input, then your deadzone)");
    int count = 0;
    SDL_JoystickID* test_ids = SDL_GetGamepads(&count);
    if (count > 0) {
        SDL_Gamepad* pad = SDL_GetGamepadFromID(test_ids[0]);
        if (pad == nullptr) pad = SDL_OpenGamepad(test_ids[0]);
        if (pad != nullptr) {
            std::string pressed;
            for (const PadName& b : kPadButtons) {
                if (SDL_GetGamepadButton(pad, static_cast<SDL_GamepadButton>(b.button))) pressed += std::string(b.label) + "  ";
            }
            ImGui::TextWrapped("Pressed: %s", pressed.empty() ? "-" : pressed.c_str());
            const char* axes[] = {"Left X", "Left Y", "Right X", "Right Y", "Left trigger", "Right trigger"};
            for (int axis = 0; axis < 6; ++axis) {
                const int raw = SDL_GetGamepadAxis(pad, static_cast<SDL_GamepadAxis>(axis));
                ::App::InputEvent e;
                e.type = ::App::InputEvent::Type::PadAxis;
                e.axis = axis;
                e.value = raw;
                ApplyDeadzone(e, s.deadzone_left, s.deadzone_right);
                ImGui::Text("%-13s raw %6d   game %6d", axes[axis], raw, e.value);
            }
        }
    }
    SDL_free(test_ids);

    ImGui::SeparatorText("Mouse");
    dirty |= ImGui::SliderInt("Sensitivity", &s.mouse_sensitivity, 1, 100);
    dirty |= ImGui::SliderInt("Up/down speed %", &s.mouse_vertical, 10, 200);
    dirty |= ImGui::SliderInt("Camera dead zone %", &s.mouse_deadzone, 0, 60);
    dirty |= ImGui::Checkbox("Invert mouse X", &s.mouse_invert_x);
    dirty |= ImGui::Checkbox("Invert mouse Y", &s.mouse_invert_y);
    if (ImGui::BeginCombo("Input mode", s.input_mode.c_str())) {
        for (const char* m : {"auto", "controller", "keyboard_mouse"}) {
            if (ImGui::Selectable(m, s.input_mode == m)) {
                s.input_mode = m;
                dirty = true;
            }
        }
        ImGui::EndCombo();
    }
}

void Ui::DrawTabSaves() {
    const std::filesystem::path root = paths_->user, backups = root.parent_path() / "save_backups";
    const SaveInfo info = DescribeSave(root);
    ImGui::TextColored(theme::kGoldBright, "SAVE DATA (shared folder)");
    ImGui::Separator();
    ImGui::TextWrapped("%s", root.string().c_str());
    if (info.valid) ImGui::Text("Save found: %d hunter(s)", info.hunters);
    else ImGui::TextUnformatted("No save yet.");

    auto pick = [&](std::string* target) {
        g_dialog_target = target;
        SDL_ShowOpenFolderDialog(DialogDone, nullptr, window_, nullptr, false);
    };
    ImGui::BeginDisabled(!info.valid);
    if (ImGui::Button("Back up now")) {
        std::string why;
        const auto made = BackupSave(root, backups, "manual", &why);
        if (made.empty()) error_ = why;
        else notice_ = "Backup made: " + made.string();
    }
    ImGui::SameLine();
    if (ImGui::Button("Export to folder...")) pick(&save_export_);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Import from folder...")) pick(&save_import_);

    if (!save_export_.empty()) {
        std::string why;
        const auto made = ExportSave(root, save_export_, &why);
        if (made.empty()) error_ = why;
        else notice_ = "Exported to " + made.string();
        save_export_.clear();
    }
    auto confirm = [&](std::string& source, const char* verb) {
        if (source.empty()) return;
        ImGui::PushID(verb);
        Wrapped(theme::kCrimsonBright, std::string(verb) + " " + source + "? This replaces the current save (it is backed up first).");
        if (ImGui::Button("Replace my save")) {
            std::string why;
            if (ImportSave(source, root, backups, &why)) notice_ = "Save replaced. The old one is in " + backups.string();
            else error_ = why;
            source.clear();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) source.clear();
        ImGui::PopID();
    };
    confirm(save_import_, "Import");
    confirm(save_restore_, "Restore");

    ImGui::SeparatorText("Backups");
    for (const auto& backup : ListBackups(backups)) {
        ImGui::PushID(backup.c_str());
        if (ImGui::SmallButton("Restore")) save_restore_ = backup.string();
        ImGui::SameLine();
        ImGui::TextUnformatted(backup.filename().c_str());
        ImGui::PopID();
    }
}

void Ui::DrawTabMods() {
    ImGui::TextColored(theme::kGoldBright, "HEAVENFALL (OPTIONAL)");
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
    if (hf_status_.mod_installed) ImGui::TextWrapped("%s", hf_status_.summary.c_str());
    else ImGui::TextUnformatted("Heavenfall is not installed. The game works without it.");
    if (!hf_status_.error.empty()) Wrapped(theme::kCrimsonBright, hf_status_.error);

    if (hf_status_.has_code_mod) {
        Wrapped(theme::kAmber,
                "Code mod detected (exefs/code.bin or exheader.bin). After enabling or disabling Heavenfall, "
                "you must prepare/rebuild the game code with Heavenfall active so mh4u_code_native.so matches the patched CRC32.");
    }
    ImGui::Spacing();
    ImGui::Checkbox("Enable Heavenfall Mod Integration", &hf.enabled);
    HelpTooltip("Activates Heavenfall runtime settings (single screen) and load_order.txt management.");
    ImGui::SameLine();
    if (ImGui::Button("Open Heavenfall menu")) Show(Page::Heavenfall);

    ImGui::TextWrapped("Installed automatically once the game is set up. A HeavenfallBeta folder you copy into "
                       "%s yourself is left as it is.",
                       (paths_->user / "load" / "mods").string().c_str());
    if (ImGui::Button("Check again")) hf_scanned_ = false;
    TextField("Update CIA for rebuilding", &hf.update_rom_path, 400.0f);
    ImGui::SameLine();
    if (ImGui::SmallButton("Browse##hfupd")) Browse(&hf.update_rom_path);

    ImGui::SeparatorText("Automatic installation");
    ImGui::BeginDisabled(!install_.Ready() || installer_.Status().state == HfState::Running ||
                         preparation_->Status().state == PrepareState::Running);
    if (ImGui::Button("Update Heavenfall", ImVec2(220.0f, 34.0f))) StartHeavenfall(true);
    ImGui::EndDisabled();
    DrawHeavenfallProgress();

    // One-click Rebuild Code Library for the selected profile
    const PrepareStatus pstat = preparation_->Status();
    const bool busy = (pstat.state == PrepareState::Running);
    ImGui::SeparatorText("Rebuild Game Code Library");
    const std::string active_id = install_.profile.id;
    if (active_id.empty()) ImGui::TextDisabled("Set up the game first.");
    // (the launcher's own Heavenfall is built by the button above, into its own library)
    ImGui::BeginDisabled(busy || active_id.empty() || hf.update_rom_path.empty() || HeavenfallIsManaged(UserDir()));
    theme::PushGoldButton();
    if (ImGui::Button("Rebuild Code Library (with active mods)", ImVec2(320.0f, 34.0f))) {
        std::string serr;
        SaveHeavenfallConfig(paths_->heavenfall_file, hf, &serr);
        PrepareRequest req;
        req.rebuild_only = true;
        req.object_cache = paths_->cache / "objects";
        req.target_profile_dir = paths_->profiles / active_id;
        req.update = hf.update_rom_path;
        req.profiles = paths_->profiles;
        req.tools = settings_->tools_dir.empty() ? ToolsDir() : settings_->tools_dir;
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
        ImGui::TextDisabled("Select your update CIA above to enable one-click rebuild.");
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

    ImGui::Spacing();
    theme::PushGoldButton();
    if (ImGui::Button("Save mod settings", ImVec2(190.0f, 34.0f))) {
        std::string err;
        if (SaveHeavenfallConfig(paths_->heavenfall_file, hf, &err)) notice_ = "Mod settings saved.";
        else error_ = err;
    }
    theme::PopGoldButton();
}

void Ui::DrawTabSystem(Settings& s, bool& dirty, const RuntimeStats& stats, const std::deque<std::string>& errors) {
    ImGui::SeparatorText("Installation");
    ImGui::TextWrapped("Game folder: %s", install_.profile.id.empty() ? "not installed" : install_.profile.game_dir.string().c_str());
    ImGui::TextWrapped("Game code:   %s", install_.profile.id.empty() ? "not built" : install_.profile.code_lib.string().c_str());
    ImGui::TextWrapped("Status:      %s", install_.Ready() ? "ready" : install_.files_problem.empty()
                       ? install_.runtime_problem.c_str() : install_.files_problem.c_str());
    ImGui::SeparatorText("Dependencies for setup");
    const auto missing = MissingDependencies(s.tools_dir.empty() ? ToolsDir() : s.tools_dir, "python3",
                                             s.compiler, s.fetch_compiler);
    if (missing.empty()) ImGui::TextColored(theme::kJade, "Python, build tools and compiler found.");
    for (const std::string& line : missing) Wrapped(theme::kCrimsonBright, line);
    ImGui::Text("Video Driver: %s  (supports native Wayland & X11 via SDL3)", caps_.video_driver.c_str());
    ImGui::Text("Audio Driver: %s", caps_.audio_driver.c_str());
    ImGui::Text("HiDPI Content Scale: %.2fx", caps_.content_scale);
    ImGui::Spacing();
    ImGui::SeparatorText("XDG Base Directories");
    ImGui::TextWrapped("Config:  %s", paths_->config_file.string().c_str());
    ImGui::TextWrapped("Installs: %s", paths_->profiles.string().c_str());
    ImGui::TextWrapped("Saves:   %s", paths_->user.string().c_str());
    ImGui::TextWrapped("Logs:    %s", paths_->log_file.parent_path().string().c_str());
    ImGui::TextWrapped("Cache:   %s", paths_->cache.string().c_str());
    ImGui::Spacing();
    ImGui::SeparatorText("Preparation Tools");
    if (TextField("Tools folder (empty: built-in)", &s.tools_dir)) dirty = true;
    if (TextField("C compiler (empty: automatic)", &s.compiler)) dirty = true;
    dirty |= ImGui::Checkbox("Download Zig compiler if needed", &s.fetch_compiler);
    ImGui::SeparatorText("Diagnostics");
    ImGui::Text("SDL3 Renderer:     %s", caps_.renderer_name.c_str());
    ImGui::Text("Max Texture Size:  %d x %d", caps_.max_texture_size, caps_.max_texture_size);
    ImGui::Text("Display Mode:      %dx%d @ %.1f Hz", caps_.display_w, caps_.display_h, caps_.display_refresh_hz);
    ImGui::Text("Content Scale:     %.2fx", caps_.content_scale);
    ImGui::Text("3D Resolution:     %d%% (%s)", ScaleToPercent(s.render_scale), FormatScale(s.render_scale).c_str());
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

void Ui::DrawAbout() {
    ImGui::PushFont(nullptr, 26.0f);
    ImGui::TextColored(theme::kGoldBright, "MH4U Linux (unofficial)");
    ImGui::PopFont();
    ImGui::Text("Linux port version %s", MH4U_LINUX_VERSION);
    theme::DrawOrnamentalDivider();
    ImGui::TextWrapped("A modified version of 4u-native (MH4U for Android) by khorne-hub. It is not the official "
                       "version and is not made or endorsed by khorne-hub.");
    ImGui::SeparatorText("Credits");
    ImGui::BulletText("4u-native: Copyright (C) 2026 khorne-hub");
    ImGui::BulletText("Official project: https://github.com/khorne-hub/4u-native");
    ImGui::BulletText("Third-party code: see THIRD_PARTY_NOTICES (SDL3, Dear ImGui and others)");
    ImGui::SeparatorText("License");
    ImGui::TextWrapped("GPL version 3 or later, with the additional terms in ADDITIONAL-TERMS. See LICENSE.");
    ImGui::TextWrapped("No game files or game artwork are included. Monster Hunter belongs to Capcom.");
    ImGui::Spacing();
    ImGui::TextDisabled("F11: fullscreen.  Esc: in-game menu.");
}

void Ui::DrawGameMenu(Requests* out, const RuntimeStats& stats, const std::deque<std::string>& errors) {
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(560.0f, 0.0f));
    ImGui::Begin("Session", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove);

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
    if (ImGui::BeginCombo("Anti-aliasing (live)", settings_->aa_mode.c_str())) {
        for (const char* a : {"none", "fxaa", "smaa"}) {
            if (ImGui::Selectable(a, settings_->aa_mode == a)) {
                settings_->aa_mode = a;
                out->settings_changed = true;
            }
        }
        ImGui::EndCombo();
    }
    if (ImGui::SliderInt("Sharpness (live)", &settings_->sharpness, 0, 100)) out->settings_changed = true;

    ImGui::TextDisabled("3D resolution can be changed in the launcher before starting.");

    if (ImGui::SliderInt("Frame limiter (live, 0 = off)", &settings_->frame_limit, 0, 240)) out->settings_changed = true;
    for (const auto& [key, label] : {std::pair{"fps", "Game FPS (live)"}, {"steady", "Steady: lock to half rate (live)"}}) {
        const GameOption* option = FindGameOption(key);
        const std::string fallback = key == std::string("fps") ? "60" : "off";
        const std::string now = settings_->game.count(key) ? settings_->game[key] : fallback;
        if (ImGui::BeginCombo(label, now.c_str())) {
            for (const char* v : option->values) {
                if (std::string(v) != "0" && ImGui::Selectable(v, now == v)) {
                    settings_->game[key] = v;
                    out->settings_changed = true;
                }
            }
            ImGui::EndCombo();
        }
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
        for (const char* f : {"nearest", "linear", "sharp-bilinear", "lanczos", "fsr1"}) {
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
    if (ImGui::Button("Return to Dashboard", ImVec2(190.0f, 36.0f))) out->exit_game = true;
    theme::PopCrimsonButton();
    ImGui::End();
}

}  // namespace linux_port
