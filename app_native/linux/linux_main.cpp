// The desktop Linux app (unofficial): the MH4U launcher and the native runtime on its own thread (linux_session).
#include <fstream>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "vignette.h"
#include "core/game_options.h"
#include "crash_handler.h"
#include "display_sync.h"
#include "sys_monitor.h"
#include "post_fx.h"
#include "core/saves.h"
#include "config.h"
#include "core/graphics_config.h"
#include "core/heavenfall.h"
#include "core/heavenfall_install.h"
#include "core/launch.h"
#include "gpu/native/native_gpu.h"
#include "graphics_pipeline.h"
#include "input.h"
#include "input/input_mapper.h"
#include "linux_events.h"
#include "linux_layout.h"
#include "linux_paths.h"
#include "linux_session.h"
#include "zero_copy.h"
#include "linux_ui.h"
#include "mh4n/log.h"
#include "mh4n/pacing_trace.h"
#include "mh4u_theme.h"

namespace {

using linux_port::Requests;
using linux_port::Ui;

constexpr const char* kTitle = "MH4U Linux (unofficial)";
constexpr const char* kUsage =
    "usage: mh4u-linux [options]                      the launcher\n"
    "       mh4u-linux GAME --code LIB [options]      run a game folder directly\n"
    "  --user DIR       saves (direct runs)\n"
    "  --gpu NAME       native-display or null-display\n"
    "  --page NAME      start on dashboard, setup, settings, mods, heavenfall, or about\n"
    "  --frames N       quit after N frames (a running game: screen updates)\n"
    "  --screenshot F   save the window as PNG when --frames is reached\n"
    "  F11 fullscreen. Esc: in-game menu.\n";

std::mutex g_log_mutex;
FILE* g_log = nullptr;
std::deque<std::string> g_errors;

void Log(const std::string& line, bool error = false) {
    std::lock_guard lock(g_log_mutex);
    std::fprintf(stderr, "%s\n", line.c_str());
    if (g_log != nullptr) {
        std::fprintf(g_log, "%s\n", line.c_str());
        std::fflush(g_log);
    }
    if (error) {
        g_errors.push_back(line);
        if (g_errors.size() > 8) g_errors.pop_front();
    }
}

void RuntimeLog(const mh4n::LogRecord& r) {
    static const char* const names[] = {"Trace", "Debug", "Info", "Warning", "Error", "Critical"};
    Log("[" + std::string(names[static_cast<int>(r.level)]) + "] " + std::string(r.category) + ": " +
            std::string(r.message),
        r.level >= mh4n::LogLevel::Error);
}

struct Args {
    std::string game, code, user, gpu, screenshot, page;
    long frames = 0;
};

bool Parse(int argc, char** argv, Args* args) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        std::string* into = a == "--code" ? &args->code : a == "--user" ? &args->user : a == "--gpu" ? &args->gpu
                            : a == "--screenshot" ? &args->screenshot : a == "--page" ? &args->page : nullptr;
        if (into != nullptr && i + 1 < argc) {
            *into = argv[++i];
        } else if (a == "--frames" && i + 1 < argc) {
            char* end = nullptr;
            args->frames = std::strtol(argv[++i], &end, 10);
            if (*end != '\0' || args->frames <= 0) return false;
        } else if (!a.empty() && a[0] != '-' && args->game.empty()) {
            args->game = a;
        } else {
            return false;
        }
    }
    return args->game.empty() == args->code.empty();
}

::App::Config InputConfig(const linux_port::Settings& s) {
    ::App::Config config = ::App::Defaults();
    config.mouse_sensitivity = s.mouse_sensitivity;
    config.mouse_vertical = s.mouse_vertical;
    config.mouse_deadzone = s.mouse_deadzone;
    config.mouse_invert_x = s.mouse_invert_x;
    config.mouse_invert_y = s.mouse_invert_y;
    config.input_mode = s.input_mode;
    for (size_t i = 0; i < linux_port::kBindings.size(); ++i) {
        if (s.keys[i].empty()) continue;
        if (::App::Input::KeyCodes(s.keys[i]).empty()) {
            Log("settings: no key called \"" + s.keys[i] + "\", using the default", true);
        } else {
            config.keys[linux_port::kBindings[i].button] = s.keys[i];
        }
    }
    return config;
}

void ApplyDisplayMode(SDL_Window* window, const linux_port::Settings& s) {
    if (s.display_mode == "fullscreen") {
        SDL_SetWindowBordered(window, true);
        SDL_DisplayMode wanted{};
        const bool custom = !s.auto_resolution &&
                            SDL_GetClosestFullscreenDisplayMode(SDL_GetDisplayForWindow(window), s.output_width,
                                                                s.output_height, 0.0f, true, &wanted);
        SDL_SetWindowFullscreenMode(window, custom ? &wanted : nullptr);
        SDL_SetWindowFullscreen(window, true);
    } else if (s.display_mode == "borderless") {
        SDL_SetWindowFullscreen(window, false);
        SDL_SetWindowBordered(window, false);
        if (const SDL_DisplayID did = SDL_GetDisplayForWindow(window)) {
            if (const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(did)) {
                SDL_SetWindowSize(window, mode->w, mode->h);
                SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED_DISPLAY(did), SDL_WINDOWPOS_CENTERED_DISPLAY(did));
            }
        }
    } else {
        SDL_SetWindowFullscreen(window, false);
        SDL_SetWindowBordered(window, true);
        if (!s.auto_resolution && linux_port::IsValidOutputResolution(s.output_width, s.output_height)) {
            SDL_SetWindowSize(window, s.output_width, s.output_height);
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    Args args;
    if (!Parse(argc, argv, &args)) {
        std::fputs(kUsage, stderr);
        return 2;
    }

    linux_port::AppPaths paths;
    {
        const auto config = linux_port::ConfigDir(), data = linux_port::DataDir(), state = linux_port::StateDir();
        if (config.empty() || data.empty() || state.empty()) {
            std::fputs("no home directory: set HOME or the XDG_*_HOME variables\n", stderr);
            return 1;
        }
        paths = {config / "settings.ini", config / linux_port::kHeavenfallConfigFile,
                 data / "profiles", data / "user", state / "mh4u-linux.log",
                 state / "preparation.log", linux_port::CacheDir(), data / "art"};
        std::error_code ec;
        std::filesystem::create_directories(state, ec);
        g_log = std::fopen(paths.log_file.c_str(), "w");
        linux_port::InstallCrashHandler((state / "crash.txt").string());
    }

    mh4n::SetLogSink(RuntimeLog);
    linux_port::Settings settings;
    std::vector<std::string> warnings;
    linux_port::LoadSettings(paths.config_file, &settings, &warnings);
    linux_port::HeavenfallConfig heavenfall;
    linux_port::LoadHeavenfallConfig(paths.heavenfall_file, &heavenfall, &warnings);
    for (const std::string& w : warnings) Log(w, true);
    if (const int n = linux_port::RemoveInterrupted(paths.profiles)) {
        Log("removed " + std::to_string(n) + " unfinished preparation(s)");
    }

    // Native Linux desktop integration hints (Wayland/X11 friendly, HiDPI aware).
    SDL_SetAppMetadata("MH4U Linux Port", MH4U_LINUX_VERSION, "org.mh4u.linux.unofficial");
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
    // In a Wayland session ask for Wayland itself: left alone, SDL takes XWayland where the compositor lacks some
    // protocols. SDL_VIDEO_DRIVER (or SDL_VIDEODRIVER) still decides when set.
    if (const char* wayland = std::getenv("WAYLAND_DISPLAY"); wayland && *wayland && !SDL_GetHint(SDL_HINT_VIDEO_DRIVER)) {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "wayland,x11");
    }

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        Log(std::string("SDL video: ") + SDL_GetError(), true);
        return 1;
    }
    const bool has_audio = SDL_InitSubSystem(SDL_INIT_AUDIO);
    if (!has_audio) Log(std::string("SDL audio: ") + SDL_GetError(), true);
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) Log(std::string("SDL gamepad: ") + SDL_GetError(), true);

    const int init_w = (!settings.auto_resolution && linux_port::IsValidOutputResolution(settings.output_width, settings.output_height))
                           ? settings.output_width
                           : 1180;
    const int init_h = (!settings.auto_resolution && linux_port::IsValidOutputResolution(settings.output_width, settings.output_height))
                           ? settings.output_height
                           : 780;

    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    // MH4U_ZERO_COPY=1 (off unless asked): a Vulkan renderer that shows the game renderer's own memory, passes and
    // all, with no readback or upload (zero_copy.h). Where it cannot work: the usual renderer.
    linux_port::ZeroCopy zero_copy;
    const char* zero_env = std::getenv("MH4U_ZERO_COPY");
    const bool want_zero_copy =
        zero_env != nullptr && std::strcmp(zero_env, "1") == 0 && !SDL_GetHint(SDL_HINT_RENDER_DRIVER);
    window = SDL_CreateWindow(kTitle, init_w, init_h,
                              SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                  (want_zero_copy ? SDL_WINDOW_VULKAN : 0));
    if (!window && want_zero_copy) {  // (no Vulkan windows here)
        window = SDL_CreateWindow(kTitle, init_w, init_h, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    }
    if (window && want_zero_copy) {
        std::string why;
        renderer = zero_copy.CreateRenderer(window, &why);
        if (renderer) {
            Log("zero-copy: on, Vulkan on " + zero_copy.DeviceName());
        } else {
            Log("zero-copy: unavailable, the usual path: " + why);
        }
    }
    // Otherwise SDL's GPU renderer runs the picture's passes (post_fx.h); SDL_RENDER_DRIVER set, or no GPU: SDL's own
    // choice.
    if (window && !renderer && !SDL_GetHint(SDL_HINT_RENDER_DRIVER)) renderer = SDL_CreateGPURenderer(nullptr, window);
    if (window && !renderer) renderer = SDL_CreateRenderer(window, nullptr);
    if (!renderer) {
        Log(std::string("window: ") + SDL_GetError(), true);
        SDL_Quit();
        return 1;
    }

    SDL_SetWindowMinimumSize(window, 920, 640);
    const linux_port::GpuCapabilities caps = linux_port::QueryCapabilities(window, renderer);
    Log("video driver: " + caps.video_driver + ", audio driver: " + caps.audio_driver +
        ", renderer: " + caps.renderer_name + ", max texture: " + std::to_string(caps.max_texture_size));

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    linux_port::theme::ApplyMh4uStyle();

    for (const char* font : {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf",
                             "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
                             "/usr/share/fonts/noto/NotoSans-Regular.ttf"}) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(font, ec) && ImGui::GetIO().Fonts->AddFontFromFileTTF(font, 16.0f)) break;
    }
    ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer3_Init(renderer);

    int exit_code = 0;
    {
        auto pads = mh4n::app::MakeSdlGamepads();
        mh4n::app::InputMapper mapper(pads.get());
        linux_port::Preparation preparation;
        Ui ui(window, renderer, &settings, &heavenfall, &paths, &preparation);
        ui.SetCapabilities(caps);
        linux_port::GameSession session;
        session.SetSharedPictures(zero_copy.Ready());
        // MH4U_DRAW_TOUCH=1: the touch screen drawn and read as before (to compare, or if a picture looks wrong).
        const char* draw_touch = std::getenv("MH4U_DRAW_TOUCH");
        session.SetTouchScreenHidden(draw_touch == nullptr || std::strcmp(draw_touch, "1") != 0);
        mapper.on_state = [&session](const mh4n::InputState& state) { session.SetInput(state); };

        if (args.page == "setup") ui.ShowSetup();
        else if (args.page == "settings") ui.Show(Ui::Page::Settings);
        else if (args.page == "about") ui.Show(Ui::Page::About);
        else if (args.page == "heavenfall") ui.Show(Ui::Page::Heavenfall);
        else if (args.page == "mods") ui.ShowSettingsTab(Ui::SettingsTab::Mods);

        bool playing = false, menu = false, touching = false, running = true;
        const bool direct = !args.game.empty();
        std::string active_profile_id;
        bool heavenfall_active = false;
        Uint64 session_started_at = 0;

        linux_port::ScreenTarget top;
        linux_port::PostFx fx;
        if (!zero_copy.Ready() && !fx.Init(renderer)) {
            Log(std::string("no GPU passes (SMAA, FSR 1, CAS are off): ") + SDL_GetError());
        }
        linux_port::RuntimeStats stats;
        // new_frames: pictures the game really finished. A window present of an old picture is not a frame.
        mh4n::u64 rate_new_frames = 0, seen_new_frames = 0, shown_new_frames = ~mh4n::u64{0};
        Uint64 last_new_ns = 0;
        mh4n::u32 rate_game_frame = 0;
        bool game_frame_started = false;
        Uint64 rate_at_ns = SDL_GetTicksNS();
        Uint64 last_present_ns = rate_at_ns;
        linux_port::DisplaySync display_sync;
        linux_port::SystemMonitor monitor;
        std::string system_text;
        Uint64 perf_logged_ns = rate_at_ns;
        const bool perf_log = std::getenv("MH4U_PERF_LOG") != nullptr;
        // MH4U_BENCH=FILE: the time between the game's pictures, one a line (scripts/bench_summary.py)
        const char* bench_path = std::getenv("MH4U_BENCH");
        std::ofstream bench;
        if (bench_path != nullptr) bench.open(bench_path);
        if (bench.is_open()) bench << "frame_ms\n";
        double longest_ms = 0, shown_longest_ms = 0, memory_mb = 0;

        const char* env_refresh = std::getenv("MH4U_REFRESH_RATE");
        const std::string outer_refresh = env_refresh ? env_refresh : "";
        auto refresh_rate = [&] {
            if (!outer_refresh.empty()) return outer_refresh;
            const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
            return linux_port::MatchedRefreshRate(mode ? mode->refresh_rate : 0.0f, settings.vsync);
        };
        std::string live_options;  // what the running game was last given
        auto send_pacing = [&] {
            const auto paced = linux_port::PacedGameOptions(settings.game, settings.frame_limit);
            const std::string rate = refresh_rate();
            const std::string now = paced.at("fps") + '|' + paced.at("steady") + '|' + rate;
            if (now == live_options) return;
            live_options = now;
            session.SetGameOption("refresh_rate", rate);
            // ("0", the game's own cap, cannot be put back while it runs)
            if (paced.at("fps") != "0") session.SetGameOption("fps", paced.at("fps"));
            session.SetGameOption("steady", paced.at("steady"));
        };
        auto apply = [&] {
            mapper.Configure(InputConfig(settings));
            SDL_SetRenderVSync(renderer, settings.vsync ? 1 : 0);
            ApplyDisplayMode(window, settings);
            mh4n::gpu::native::SetShadows(settings.shadows);
            mh4n::gpu::native::SetMipmaps(settings.mipmaps);
            mh4n::gpu::native::SetPs1Geometry(settings.ps1_geometry);
            mh4n::gpu::native::SetPs1Textures(std::clamp(settings.ps1_textures, 0, 6));
        };
        const char* env_device = std::getenv("MH4N_VULKAN_DEVICE");
        const std::string outer_device = env_device ? env_device : "";
        auto prepare_start = [&](const std::filesystem::path& user_dir) {
            std::string why;
            if (!linux_port::WriteGameOptions(user_dir, linux_port::PacedGameOptions(settings.game, settings.frame_limit), &why)) Log("game options: " + why, true);
            linux_port::RecoverSave(user_dir);
            linux_port::SetRuntimeDefaults();
            setenv("MH4U_REFRESH_RATE", refresh_rate().c_str(), 1);
            live_options.clear();
            const std::string device = settings.vulkan_device.empty() ? outer_device : settings.vulkan_device;
            if (device.empty()) unsetenv("MH4N_VULKAN_DEVICE");
            else setenv("MH4N_VULKAN_DEVICE", device.c_str(), 1);
        };
        auto release_touch = [&] {
            if (touching) session.SetTouch(std::nullopt);
            touching = false;
        };
        // Swaps `code_lib` for the verified Heavenfall build when the mod is to be loaded.
        auto select_library = [&](std::filesystem::path& code_lib, const std::filesystem::path& profile_dir,
                                  const std::filesystem::path& user) {
            const auto hf = linux_port::PrepareHeavenfallLaunch(heavenfall, profile_dir, user);
            heavenfall_active = hf.active;
            if (hf.active) code_lib = hf.code_lib;
            // A mod folder the player copied in themselves is the runtime's to load, as before.
            std::error_code mod_ec;
            if (!hf.active && heavenfall.enabled && !linux_port::HeavenfallIsManaged(user) &&
                std::filesystem::is_directory(user / "load" / "mods" / linux_port::kHeavenfallModName, mod_ec)) {
                heavenfall_active = linux_port::DetectHeavenfall(heavenfall, user).mod_enabled_in_order;
                linux_port::ApplyHeavenfallRuntimeEnv(heavenfall, heavenfall_active);
                Log("heavenfall: hand-installed folder, not verified by the launcher");
            } else {
                Log(hf.active ? "heavenfall: loading verified mod with code library " + code_lib.string()
                              : "heavenfall: not loaded: " + hf.reason);
            }
        };
        auto launch = [&](const linux_port::Profile& profile) {
            linux_port::Settings effective = settings;
            if (!args.gpu.empty()) effective.gpu = args.gpu;
            std::string error;
            linux_port::Profile run = profile;
            const auto user = profile.user_dir.empty() ? paths.user : profile.user_dir;
            select_library(run.code_lib, paths.profiles / profile.id, user);
            const auto runtime_args = linux_port::LaunchArgs(run, effective, paths.user, has_audio, &error);
            {
                std::lock_guard lock(g_log_mutex);
                g_errors.clear();
            }
            prepare_start(run.user_dir.empty() ? paths.user : run.user_dir);
            if (runtime_args.empty() || !session.Start(runtime_args)) {
                Log(error.empty() ? "a game is already running" : error, true);
                ui.Error(error);
                return false;
            }
            playing = true;
            menu = false;
            active_profile_id = profile.id;
            session_started_at = SDL_GetTicks();
            rate_new_frames = 0;
            seen_new_frames = 0;
            shown_new_frames = ~mh4n::u64{0};
            last_new_ns = 0;
            rate_game_frame = 0;
            game_frame_started = false;
            rate_at_ns = SDL_GetTicksNS();
            longest_ms = 0;
            shown_longest_ms = 0;
            stats.fps = 0;
            stats.game_fps = 0;
            stats.frame_time_ms = 0;
            return true;
        };
        auto end_game = [&] {
            release_touch();
            session.Stop();
            const int status = session.Status();
            if (!active_profile_id.empty()) {
                const int64_t secs = static_cast<int64_t>((SDL_GetTicks() - session_started_at) / 1000ULL);
                std::string perr;
                if (!linux_port::RecordProfileSession(paths.profiles, active_profile_id, secs, &perr)) {
                    Log("profile session save: " + perr);
                }
                active_profile_id.clear();
            }
            Log("runtime stopped, status " + std::to_string(status) + ", screen updates " +
                std::to_string(session.Latest().count));
            if (status != 0) {
                std::lock_guard lock(g_log_mutex);
                ui.Error("The game ended with status " + std::to_string(status) +
                         (g_errors.empty() ? "" : ": " + g_errors.back()));
                exit_code = direct ? 1 : exit_code;
            }
            playing = menu = false;
            display_sync.Reset();
            system_text.clear();
            top.Reset();
            zero_copy.ReleaseTargets();
            fx.ReleaseTargets();  // (not Reset: Init runs once, and the next game needs the passes)
            SDL_SetWindowRelativeMouseMode(window, false);
            ui.Refresh();
        };

        apply();
        if (direct) {
            linux_port::Profile p;
            std::error_code ec;
            p.game_dir = std::filesystem::absolute(args.game, ec);
            p.code_lib = std::filesystem::absolute(args.code, ec);
            p.user_dir = args.user;
            linux_port::Settings effective = settings;
            if (!args.gpu.empty()) effective.gpu = args.gpu;
            const std::string user = (p.user_dir.empty() ? paths.user : p.user_dir).string();
            std::filesystem::create_directories(user, ec);
            // A prepared profile's own library on the command line gets the same choice as the launcher makes.
            if (const auto profile_dir = linux_port::ProfileOfLibrary(p.code_lib); !profile_dir.empty()) {
                select_library(p.code_lib, profile_dir, user);
            }
            const std::string native_scale = linux_port::NativeScaleText(effective.render_scale);
            std::vector<std::string> a = {
                p.game_dir.string(), "--code", p.code_lib.string(), "--user", user, "--gpu",
                effective.gpu, "--input-source", "live", "--input-latch", "none",
                "--audio", has_audio && settings.audio ? "sdl" : "null",
                "--frames", "4000000000"
            };
            if (effective.gpu == "native-display") {
                a.insert(a.end(), {
                    "--scale", native_scale,
                    "--render-thread", effective.render_thread ? "on" : "off",
                    "--shadows", effective.shadows ? "on" : "off",
                    "--mipmaps", effective.mipmaps ? "on" : "off",
                });
            }
            prepare_start(user);
            playing = session.Start(a);
            session_started_at = SDL_GetTicks();
        }

        const Uint64 start = SDL_GetTicksNS();
        for (long loop = 1; running; ++loop) {
            int out_w = 0, out_h = 0;
            SDL_GetCurrentRenderOutputSize(renderer, &out_w, &out_h);
            stats.output_w = out_w;
            stats.output_h = out_h;
            stats.session_seconds = playing ? static_cast<int>((SDL_GetTicks() - session_started_at) / 1000ULL) : 0;

            const linux_port::Screens screens = playing ? session.Latest() : linux_port::Screens{};
            // The top screen's width in console pixels, from its shape (400x240, or wider with widescreen).
            const int top_w = screens.top.width > 0 && screens.top.height > 0
                                  ? std::max(1, screens.top.width * linux_port::kBaseTopHeight / screens.top.height)
                                  : linux_port::kBaseTopWidth;
            const linux_port::Layout layout =
                linux_port::Fit(out_w, out_h, top_w, linux_port::ScreenMode::Single, settings.aspect_ratio,
                                settings.custom_aspect_w, settings.custom_aspect_h);

            SDL_Event event;
            bool window_dirty = false;
            // In the launcher, sleep until something happens (a short limit keeps progress and pads alive).
            if (!playing && args.frames == 0) {
                SDL_WaitEventTimeout(nullptr, preparation.Status().state == linux_port::PrepareState::Running ? 33 : 100);
            }
            while (SDL_PollEvent(&event)) {
                if (event.type == SDL_EVENT_RENDER_DEVICE_LOST) {
                    Log("the window's GPU device was lost", true);
                    running = false;
                    exit_code = 1;
                    continue;
                }
                if (event.type >= SDL_EVENT_WINDOW_FIRST && event.type <= SDL_EVENT_WINDOW_LAST) window_dirty = true;
                if (event.type == SDL_EVENT_QUIT) {
                    running = false;
                    continue;
                }
                if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_F11 && !event.key.repeat) {
                    const bool is_fs = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
                    settings.display_mode = is_fs ? "windowed" : "fullscreen";
                    settings.fullscreen = !is_fs;
                    ApplyDisplayMode(window, settings);
                    continue;
                }
                if (!playing && event.type == SDL_EVENT_WINDOW_FOCUS_GAINED) ui.Refresh();
                if (!playing && ui.TakeKey(event)) continue;
                if (playing && event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE) {
                    if (!event.key.repeat) {
                        menu = !menu;
                        release_touch();
                        mapper.SetMuted(menu);
                    }
                    continue;
                }
                if (!playing || menu) ImGui_ImplSDL3_ProcessEvent(&event);
                ::App::InputEvent input = linux_port::ToInputEvent(event);
                linux_port::ApplyPadSettings(input, settings);
                const bool touch_candidate = !mapper.OnEvent(input) && playing && !menu;
                SDL_Event at = event;
                SDL_ConvertEventToRenderCoordinates(renderer, &at);
                if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT &&
                    touch_candidate) {
                    const auto touch = linux_port::TouchAt(layout, at.button.x, at.button.y, false);
                    touching = touch.has_value();
                    if (touching) session.SetTouch(touch);
                } else if (event.type == SDL_EVENT_MOUSE_MOTION && touching) {
                    session.SetTouch(linux_port::TouchAt(layout, at.motion.x, at.motion.y, true));
                } else if ((event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT) ||
                           event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
                    release_touch();
                }
            }

            mapper.Tick((SDL_GetTicksNS() - start) / 1e9);
            const bool relative = playing && !menu && mapper.WantsRelativeMouse();
            if (relative != SDL_GetWindowRelativeMouseMode(window)) {
                SDL_SetWindowRelativeMouseMode(window, relative);
                if (relative) release_touch();
            }

            const Uint64 now_ns = SDL_GetTicksNS();
            if (now_ns - rate_at_ns >= 500'000'000ULL) {
                const double elapsed_s = static_cast<double>(now_ns - rate_at_ns) / 1e9;
                if (playing) {
                    // Real FPS: distinct game pictures. The game's own frame counter caps it, for the
                    // renderer paths that hand over a fresh buffer at every VBlank.
                    stats.fps = static_cast<double>(screens.new_frames - rate_new_frames) / elapsed_s;
                    rate_new_frames = screens.new_frames;
                    stats.game_fps = 0.0;
                    if (screens.game_frame > 0) {
                        if (game_frame_started && screens.game_frame > rate_game_frame) {
                            stats.game_fps = static_cast<double>(screens.game_frame - rate_game_frame) / elapsed_s;
                            stats.fps = std::min(stats.fps, stats.game_fps);
                        }
                        game_frame_started = true;
                        rate_game_frame = screens.game_frame;
                    }
                } else {
                    stats.fps = ImGui::GetIO().Framerate;
                    stats.game_fps = 0.0;
                }
                stats.frame_time_ms = stats.fps > 0.01 ? (1000.0 / stats.fps) : 0.0;
                if (playing && (perf_log || (settings.show_fps_overlay && settings.stats_full))) {
                    system_text = linux_port::Describe(monitor.Sample(elapsed_s));
                    if (perf_log && now_ns - perf_logged_ns >= 10'000'000'000ULL) {
                        perf_logged_ns = now_ns;
                        Log("[perf] " + std::to_string(stats.fps) + " fps  " + system_text);
                        if (zero_copy.Ready()) {
                            const auto& z = zero_copy.GetStats();
                            Log("[perf] zero-copy: shared " + std::to_string(z.shared_frames) + ", uploaded " +
                                std::to_string(z.uploaded_frames) + ", cpu " + std::to_string(z.record_ms) + " ms, gpu " +
                                std::to_string(z.gpu_ms) + " ms, images made " + std::to_string(z.targets_made));
                        }
                    }
                }
                rate_at_ns = now_ns;
                shown_longest_ms = longest_ms;
                longest_ms = 0;
                std::ifstream status("/proc/self/status");
                for (std::string line; std::getline(status, line);) {
                    if (line.rfind("VmRSS:", 0) == 0) memory_mb = std::atof(line.c_str() + 6) / 1024.0;
                }
            }

            if (playing && screens.new_frames != seen_new_frames) {
                seen_new_frames = screens.new_frames;
                if (last_new_ns != 0) {
                    const double frame_ms = static_cast<double>(now_ns - last_new_ns) / 1e6;
                    longest_ms = std::max(longest_ms, frame_ms);
                    if (bench.is_open() && !menu) bench << frame_ms << '\n';
                }
                last_new_ns = now_ns;
            }
            // Nothing new to show: leave the iGPU and CPU to the game instead of drawing the same picture again
            // (the overlay still refreshes 10 times a second).
            if (playing && !menu && args.frames == 0 && screens.count > 0 && !window_dirty && !session.Done() &&
                screens.new_frames == shown_new_frames && now_ns - last_present_ns < 100'000'000ULL) {
                SDL_WaitEventTimeout(nullptr, settings.frame_pacing == "power-saver" ? 4 : 1);
                continue;
            }
            shown_new_frames = screens.new_frames;

            // Clear letterbox/pillarbox margins in deep wood tone
            SDL_SetRenderDrawColor(renderer, 14, 10, 8, 255);
            SDL_RenderClear(renderer);

            // Screens the renderer can't share still come as pixels: the same passes run on those.
            if (zero_copy.Ready()) mh4n::present::SetSharedPicturesRefused(zero_copy.ImportFailed());
            if (playing && screens.count > 0 && zero_copy.Ready()) {
                const SDL_FRect dst{layout.top.x, layout.top.y, layout.top.w, layout.top.h};
                const int dst_w = static_cast<int>(dst.w + 0.5f), dst_h = static_cast<int>(dst.h + 0.5f);
                SDL_Texture* picture =
                    screens.top.shared
                        ? zero_copy.Show(screens.top.shared, screens.top.region, dst_w, dst_h, settings)
                        : zero_copy.Show(screens.top.pixels, screens.top.width, screens.top.height, dst_w, dst_h, settings);
                if (picture != nullptr) {
                    float src_w = 0, src_h = 0;
                    SDL_GetTextureSize(picture, &src_w, &src_h);
                    const bool enlarging = dst.w >= src_w && dst.h >= src_h;
                    SDL_SetTextureScaleMode(picture, settings.scaling_filter == "nearest" ? SDL_SCALEMODE_NEAREST
                                                     : settings.scaling_filter == "sharp-bilinear" && enlarging
                                                         ? SDL_SCALEMODE_PIXELART
                                                         : SDL_SCALEMODE_LINEAR);
                    const SDL_Rect clip_rect{static_cast<int>(layout.viewport.x), static_cast<int>(layout.viewport.y),
                                             static_cast<int>(layout.viewport.w + 0.5f),
                                             static_cast<int>(layout.viewport.h + 0.5f)};
                    SDL_SetRenderClipRect(renderer, &clip_rect);
                    SDL_RenderTexture(renderer, picture, nullptr, &dst);
                    vignette_set(settings.vignette);
                    vignette_draw(renderer, dst);
                    SDL_SetRenderClipRect(renderer, nullptr);
                    stats.internal_top_w = zero_copy.InternalWidth();
                    stats.internal_top_h = zero_copy.InternalHeight();
                }
                if (zero_copy.DeviceLost()) {
                    Log("zero-copy: the window's GPU device was lost; restart (MH4U_ZERO_COPY=0 turns zero-copy off)", true);
                    running = false;
                    exit_code = 1;
                }
            } else if (playing && screens.count > 0) {
                // Only the top screen is uploaded and drawn.
                linux_port::Settings upload = settings;
                if (fx.Ready()) {  // (the GPU does these: the CPU only uploads)
                    upload.aa_mode = "none";
                    upload.post_processing = false;
                    upload.colour = ColourAdjust{};
                    if (upload.scaling_filter == "lanczos" || upload.scaling_filter == "fsr1") upload.scaling_filter = "linear";
                }
                if (!top.Update(renderer, screens.top.pixels, screens.top.width, screens.top.height, upload,
                                caps.max_texture_size, static_cast<int>(layout.top.w), static_cast<int>(layout.top.h), fx.Ready())) {
                    Log(std::string("texture: ") + SDL_GetError(), true);
                    running = false;
                    exit_code = 1;
                }
                stats.internal_top_w = top.InternalWidth();
                stats.internal_top_h = top.InternalHeight();

                SDL_Texture* picture = fx.Run(top.Texture(), static_cast<int>(layout.top.w + 0.5f),
                                              static_cast<int>(layout.top.h + 0.5f), settings,
                                              top.InternalWidth(), top.InternalHeight());

                const SDL_Rect clip_rect{static_cast<int>(layout.viewport.x), static_cast<int>(layout.viewport.y),
                                         static_cast<int>(layout.viewport.w + 0.5f), static_cast<int>(layout.viewport.h + 0.5f)};
                SDL_SetRenderClipRect(renderer, &clip_rect);
                if (top.Texture() != nullptr) {
                    const SDL_FRect dst{layout.top.x, layout.top.y, layout.top.w, layout.top.h};
                    SDL_RenderTexture(renderer, picture, nullptr, &dst);
                    vignette_set(settings.vignette);
                    vignette_draw(renderer, dst);  // over the game picture, under the menus
                }
                SDL_SetRenderClipRect(renderer, nullptr);
            } else {
                const auto res = linux_port::ComputeInternalResolution(
                    linux_port::kBaseTopWidth, linux_port::kBaseTopHeight,
                    settings.render_scale, caps.max_texture_size);
                stats.internal_top_w = res.width;
                stats.internal_top_h = res.height;
            }

            std::deque<std::string> errors_copy;
            {
                std::lock_guard lock(g_log_mutex);
                errors_copy = g_errors;
            }

            Requests requests;
            ImGui_ImplSDLRenderer3_NewFrame();
            ImGui_ImplSDL3_NewFrame();
            ImGui::NewFrame();
            if (!playing) {
                ui.Draw(&requests, stats, errors_copy);
            } else if (menu) {
                ui.DrawGameMenu(&requests, stats, errors_copy);
            } else if (screens.count == 0) {
                ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
                ImGui::Begin("##launching", nullptr,
                             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs);
                ImGui::TextUnformatted("Launching Monster Hunter 4 Ultimate...  (Esc: menu)");
                ImGui::End();
            } else if (settings.show_fps_overlay) {
                ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Always);
                ImGui::SetNextWindowBgAlpha(0.68f);
                ImGui::Begin("##fps_hud", nullptr,
                             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                 ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing);
                ImGui::TextColored(linux_port::theme::kGoldBright, "%.1f FPS  (%.1f ms, worst %.0f ms)  |  %dx%d  %s",
                                   stats.fps, stats.frame_time_ms, shown_longest_ms, stats.internal_top_w, stats.internal_top_h,
                                   linux_port::FormatScale(settings.render_scale).c_str());
                if (settings.stats_full) {
                    ImGui::Text("Game loop %.1f  |  Mem %.0f MB", stats.game_fps, memory_mb);
                    ImGui::TextUnformatted(system_text.c_str());
                }
                ImGui::End();
            }
            ImGui::Render();
            SDL_SetRenderScale(renderer, ImGui::GetIO().DisplayFramebufferScale.x,
                               ImGui::GetIO().DisplayFramebufferScale.y);
            ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
            SDL_SetRenderScale(renderer, 1.0f, 1.0f);

            const long count = direct ? static_cast<long>(screens.count) : loop;
            const bool last = args.frames != 0 && count >= args.frames;
            if (last && !args.screenshot.empty()) {
                SDL_Surface* shot = SDL_RenderReadPixels(renderer, nullptr);
                if (shot == nullptr || !SDL_SavePNG(shot, args.screenshot.c_str())) {
                    Log(std::string("screenshot: ") + SDL_GetError(), true);
                    exit_code = 1;
                }
                SDL_DestroySurface(shot);
            }
            const Uint64 present_from_ns = SDL_GetTicksNS();
            if (!SDL_RenderPresent(renderer)) {
                Log(std::string("present: ") + SDL_GetError(), true);
                running = false;
                exit_code = 1;
            }
            last_present_ns = SDL_GetTicksNS();
            if (display_sync.Enabled()) {
                if (playing && !menu && settings.vsync) {
                    const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
                    display_sync.Present(mh4n::pacing::NowNs(), last_present_ns - present_from_ns,
                                         mode && mode->refresh_rate > 1.0f ? 1e9 / mode->refresh_rate : 0.0);
                } else {
                    display_sync.Reset();
                }
            }
            if (last || requests.quit) running = false;
            if (requests.toggle_shadows) mh4n::gpu::native::SetShadows(requests.shadows_value);
            if (requests.toggle_mipmaps) mh4n::gpu::native::SetMipmaps(requests.mipmaps_value);
            if (requests.settings_changed) {
                apply();
                if (playing) send_pacing();
            }
            if (requests.resume) {
                menu = false;
                mapper.SetMuted(false);
            }
            if (!requests.launch.empty()) {
                if (!playing && ui.Current().profile.id == requests.launch) launch(ui.Current().profile);
            }
            if (playing && (requests.exit_game || session.Done())) {
                end_game();
                mapper.SetMuted(false);
                running = running && !direct;
            }

            // The window's idle pause. The frame limiter is the game's own cap (PacedGameOptions): sleeping here only
            // dropped pictures the game had already drawn.
            const Uint32 idle_ms = !playing ? 0
                                   : settings.frame_pacing == "low-latency" ? 0
                                   : settings.frame_pacing == "power-saver" ? 4 : 1;
            if (idle_ms > 0) SDL_Delay(idle_ms);
        }
        if (playing) end_game();
        top.Reset();
    }

    std::string error;
    if (!linux_port::SaveSettings(paths.config_file, settings, &error)) Log(error, true);
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    zero_copy.ReleaseTargets();  // (while the renderer is still there)
    SDL_DestroyRenderer(renderer);
    zero_copy.Shutdown();  // (the device, after the renderer that used it)
    SDL_DestroyWindow(window);
    SDL_Quit();
    Log("shut down cleanly");
    mh4n::SetLogSink({});
    if (g_log != nullptr) std::fclose(g_log);
    return exit_code;
}
