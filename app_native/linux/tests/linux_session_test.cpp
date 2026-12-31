// The Linux session on the real runtime, without game data: the guest's main thread is a C++ function that fills both
// framebuffers and reads the input. Also the screen layout. Argument: the GPU (default null-display).
#include <SDL3/SDL.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "input/input_mapper.h"
#include "linux_events.h"
#include "linux_session.h"
#include "mh4n/memory.h"
#include "mh4n/runtime.h"
#include "mh4n/scheduler.h"

namespace {

int g_failures = 0;
#define CHECK(c) \
    do { \
        if (!(c)) { \
            std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #c); \
            ++g_failures; \
        } \
    } while (0)

void LayoutTests() {
    using namespace linux_port;
    Layout l = Fit(400, 480);
    CHECK(l.top.x == 0 && l.top.w == 400 && l.bottom.x == 40 && l.bottom.y == 240 && l.bottom.w == 320);
    l = Fit(1600, 960);  // wider than needed: 2x, centred
    CHECK(l.top.x == 400 && l.top.w == 800 && l.top.h == 480 && l.bottom.x == 480 && l.bottom.y == 480);
    auto t = TouchAt(l, 480, 480, false);
    CHECK(t && t->x == 0 && t->y == 0);
    t = TouchAt(l, 1119.9f, 959.9f, false);
    CHECK(t && t->x == 319 && t->y == 239);
    CHECK(!TouchAt(l, 100, 700, false));
    CHECK(!TouchAt(l, 800, 100, false));  // the top screen is no touch screen
    t = TouchAt(l, 100, 700, true);
    CHECK(t && t->x == 0 && t->y == 110);
    CHECK(!TouchAt(Fit(0, 0), 0, 0, true));
}

// The smallest ELF the loader takes (as runtime_test makes it).
std::string WriteElf(const std::filesystem::path& dir) {
    constexpr unsigned kText = 0x00100000;
    std::vector<unsigned char> b(52 + 32 + 0x40, 0);
    auto put = [&](int at, unsigned v, int bytes) {
        for (int i = 0; i < bytes; ++i) b[at + i] = static_cast<unsigned char>(v >> (8 * i));
    };
    b[0] = 0x7F, b[1] = 'E', b[2] = 'L', b[3] = 'F', b[4] = 1, b[5] = 1, b[6] = 1;
    put(16, 2, 2), put(18, 40, 2), put(20, 1, 4), put(24, kText, 4), put(28, 52, 4), put(40, 52, 2), put(42, 32, 2);
    put(44, 1, 2), put(52, 1, 4), put(56, 84, 4), put(60, kText, 4), put(64, kText, 4), put(68, 0x40, 4);
    put(72, 0x40, 4), put(76, 5, 4), put(80, 0x1000, 4);
    const std::string path = (dir / "program.elf").string();
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), b.size());
    return path;
}

template <class Condition>
bool WaitFor(Condition condition) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (!condition()) {
        if (std::chrono::steady_clock::now() > end) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return true;
}

bool PixelIs(const linux_port::Picture& p, int r, int g, int b) {
    if (!p.pixels) return false;
    const unsigned char* at = p.pixels->data() + 4 * (120 * p.width + p.width / 2);
    return at[0] == r && at[1] == g && at[2] == b;
}

std::atomic<unsigned> g_buttons{0};
std::atomic<int> g_touch_x{-1};

// The guest: red on top, green below, then reads the input every 5 ms until the run is stopped.
void Guest(mh4n::Runtime& rt) {
    constexpr mh4n::u32 kTop = 0x300000, kBottom = 0x380000;  // offsets in VRAM
    auto fill = [&](mh4n::u32 screen, mh4n::u32 offset, int width, unsigned char r, unsigned char g) {
        unsigned char* at = rt.Memory().Base() + mh4n::kVramVaddr + offset;
        for (int i = 0; i < width * 240; ++i) {  // RGB8 is stored B, G, R
            at[3 * i] = 0, at[3 * i + 1] = g, at[3 * i + 2] = r;
        }
        mh4n::gpu::FrameBufferInfo info{};
        info.address_left = info.address_right = mh4n::kVramVaddr + offset;
        info.stride = 3 * 240;
        info.format = 1;
        rt.Interfaces().gpu->SetBufferSwap(screen, info);
    };
    fill(0, kTop, 400, 255, 0);
    fill(1, kBottom, 320, 0, 255);
    for (mh4n::u64 i = 0;; ++i) {
        if (auto* input = rt.Interfaces().input) {
            const mh4n::InputState s = input->Sample(i);
            g_buttons = s.buttons;
            g_touch_x = s.touch_down ? s.touch_x : -1;
        }
        rt.Scheduler().Sleep(5'000'000);
    }
}

// SDL events -> upstream's mapper -> the 3DS state: keys as made events, a controller as an SDL virtual gamepad.
void MapperTests() {
    CHECK(SDL_InitSubSystem(SDL_INIT_GAMEPAD));
    {
        auto pads = mh4n::app::MakeSdlGamepads();
        mh4n::app::InputMapper mapper(pads.get());
        mapper.Configure(::App::Defaults());
        auto idle = [&] { return mapper.State() == mh4n::InputState{}; };
        int keys = 0;
        for (int code = SDL_SCANCODE_A; code <= SDL_SCANCODE_UP; ++code) {
            SDL_Event e{};
            e.type = SDL_EVENT_KEY_DOWN;
            e.key.scancode = static_cast<SDL_Scancode>(code);
            mapper.OnEvent(linux_port::ToInputEvent(e));
            mapper.Tick(code);
            const bool did = !idle();
            e.type = SDL_EVENT_KEY_UP;
            mapper.OnEvent(linux_port::ToInputEvent(e));
            mapper.Tick(code + 0.5);
            keys += did && idle();  // pressed something, and the release let it go
        }
        std::printf("keys that press and release: %d\n", keys);
        CHECK(keys >= 8);

        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
        desc.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
        desc.name = "test pad";
        const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
        CHECK(id != 0);
        SDL_Joystick* stick = SDL_OpenJoystick(id);
        CHECK(stick != nullptr);
        double now = 1000;
        auto pump = [&] {
            SDL_UpdateJoysticks();
            SDL_Event e;
            while (SDL_PollEvent(&e)) mapper.OnEvent(linux_port::ToInputEvent(e));
            mapper.Tick(now += 0.1);
        };
        pump();
        CHECK(idle());
        SDL_SetJoystickVirtualButton(stick, SDL_GAMEPAD_BUTTON_SOUTH, true);
        pump();
        CHECK(mapper.State().buttons != 0);
        SDL_SetJoystickVirtualButton(stick, SDL_GAMEPAD_BUTTON_SOUTH, false);
        pump();
        CHECK(idle());
        SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_LEFTX, 32767);
        pump();
        CHECK(mapper.State().circle_x > 100);
        SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_LEFTX, 800);  // a little drift: upstream applies no deadzone by default, so it passes, scaled
        pump();
        CHECK(mapper.State().circle_x > 0 && mapper.State().circle_x < 10);
        SDL_CloseJoystick(stick);
        CHECK(SDL_DetachVirtualJoystick(id));  // unplugged
        pump();
        CHECK(idle());
    }
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
}

void SessionTest(const std::string& gpu) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("mh4u_linux_test_" + gpu);
    std::filesystem::create_directories(dir);
    const std::vector<std::string> args = {WriteElf(dir), "--user", dir.string(), "--gpu", gpu, "--input-source", "live",
                                           "--input-latch", "none", "--audio", "sdl", "--frames", "4000000000"};
    linux_port::GameSession session;
    for (int run = 0; run < 2; ++run) {  // (a second run: stop and start again in one process)
        g_buttons = 0;
        g_touch_x = -1;
        CHECK(session.Start(args, [](mh4n::Runtime& rt) {
            rt.SetMainThreadEntry([&rt](mh4n::GuestThread&) { Guest(rt); });
        }));
        CHECK(!session.Start(args));
        CHECK(WaitFor([&] {
            const auto s = session.Latest();
            return session.Done() || (PixelIs(s.top, 255, 0, 0) && PixelIs(s.bottom, 0, 255, 0));
        }));
        const auto screens = session.Latest();
        CHECK(!session.ScreenHidden(1));  // (both screens unless the app says otherwise)
        session.SetTouchScreenHidden(true);
        CHECK(session.ScreenHidden(1) && !session.ScreenHidden(0));
        session.SetTouchScreenHidden(false);
        CHECK(screens.top.width == 400 && screens.bottom.width == 320);
        CHECK(PixelIs(screens.top, 255, 0, 0));
        CHECK(PixelIs(screens.bottom, 0, 255, 0));
        mh4n::InputState state;
        state.buttons = 0x1;
        session.SetInput(state);
        session.SetTouch(linux_port::Touch{77, 88});
        CHECK(WaitFor([] { return g_buttons == 0x1 && g_touch_x == 77; }));
        session.SetInput({});
        session.SetTouch(std::nullopt);
        CHECK(WaitFor([] { return g_buttons == 0 && g_touch_x == -1; }));
        const auto before = std::chrono::steady_clock::now();
        const mh4n::u64 count = session.Latest().count;
        CHECK(WaitFor([&] { return session.Latest().count >= count + 60; }));
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - before).count();
        std::printf("%s run %d: %.1f screen updates/s\n", gpu.c_str(), run, 60 / seconds);
        session.Stop();
        CHECK(session.Done());
        CHECK(session.Status() == 0);
    }
    std::error_code ignored;
    std::filesystem::remove_all(dir, ignored);
}

}  // namespace

int main(int argc, char** argv) {
    LayoutTests();
    CHECK(SDL_Init(SDL_INIT_AUDIO));  // (with SDL_AUDIO_DRIVER=dummy where there is no sound card)
    MapperTests();
    SessionTest(argc > 1 ? argv[1] : "null-display");
    SDL_Quit();
    std::printf("%s\n", g_failures == 0 ? "PASS" : "FAIL");
    return g_failures == 0 ? 0 : 1;
}
