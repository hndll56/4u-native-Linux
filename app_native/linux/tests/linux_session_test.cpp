// The Linux session on the real runtime, without game data: the guest's main thread is a C++ function that fills both
// framebuffers and reads the input. Also the screen layout. Argument: the GPU (default null-display).
#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "input/input_mapper.h"
#include "linux_events.h"
#include "linux_session.h"
#include "mh4n/gpu.h"
#include "mh4n/memory.h"
#include "mh4n/runtime.h"
#include "mh4n/scheduler.h"
#include "zero_copy.h"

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

// The guest of the zero-copy run draws as a game does: two rectangles into a colour target in VRAM (left half of
// the screen one colour, right half another), then a display transfer to the top screen. The command list is the one
// of mh4n/native/tests/gpu_native_scale_test.cpp.
namespace draw {
using mh4n::u32;
using mh4n::u8;
constexpr u32 kRegCull = 0x40, kRegViewportSizeX = 0x41, kRegViewportSizeY = 0x43, kRegDepthScale = 0x4D, kRegDepthOffset = 0x4E;
constexpr u32 kRegOutTotal = 0x4F, kRegOutMap = 0x50;
constexpr u32 kRegScissorMode = 0x65, kRegScissorXY1 = 0x66, kRegScissorXY2 = 0x67, kRegViewportCorner = 0x68, kRegDepthmap = 0x6D;
constexpr u32 kRegTextureMain = 0x80;
constexpr u32 kRegFragmentOperation = 0x100, kRegLogicOp = 0x102, kRegAlphaTest = 0x104, kRegDepthColorMask = 0x107;
constexpr u32 kRegAllowColor = 0x113, kRegAllowDepth = 0x115;
constexpr u32 kRegDepthFormat = 0x116, kRegColorFormat = 0x117, kRegDepthAddress = 0x11C, kRegColorAddress = 0x11D, kRegFbSize = 0x11E;
constexpr u32 kRegLightingDisable = 0x1C6;
constexpr u32 kRegUseGs = 0x229, kRegTopology = 0x25E;
constexpr u32 kVs = 0x2B0;

// TEV stage 0 replaces with the primary colour (source 0) in both combiners; the other stages pass the previous one (source 15).
constexpr u32 kPrimarySources = 0x0u | (0xFu << 4) | (0xFu << 8) | (0x0u << 16) | (0xFu << 20) | (0xFu << 24);
constexpr u32 kPassSources = 0xFu | (0xFu << 4) | (0xFu << 8) | (0xFu << 16) | (0xFu << 20) | (0xFu << 24);

u32 F24(float f) {
    if (f == 0.0f) return 0;
    u32 bits;
    std::memcpy(&bits, &f, 4);
    const u32 sign = bits >> 31;
    const int exponent = static_cast<int>((bits >> 23) & 0xFF) - 127 + 63;
    return (sign << 23) | (static_cast<u32>(exponent) << 16) | ((bits >> 7) & 0xFFFF);
}

namespace pi {
// nihstro's field positions: opcode 26-31, destination 21-25, source 1 12-18, source 2 7-11, operand descriptor 0-6.
constexpr u32 MOV = 0x13, END = 0x22;
constexpr u32 V(u32 n) { return n; }
constexpr u32 O(u32 n) { return n; }
constexpr u32 Ins(u32 op, u32 dest, u32 s1, u32 s2) { return (op << 26) | (dest << 21) | (s1 << 12) | (s2 << 7); }
constexpr u32 kEnd = END << 26;
constexpr u32 IdentityDescriptor() {
    u32 w = 0xF;
    for (u32 c = 0; c < 4; ++c) {
        w |= c << (11 - 2 * c);
        w |= c << (20 - 2 * c);
        w |= c << (29 - 2 * c);
    }
    return w;
}
}  // namespace pi

// A command list as the command processor reads it: [value, header] pairs (a header is the register id and the four-byte mask).
class CmdList {
public:
    CmdList& Write(u32 id, u32 value) {
        words_.push_back(value);
        words_.push_back(id | (0xFu << 16));
        return *this;
    }
    CmdList& Program(u32 base, const std::vector<u32>& code, const std::vector<u32>& descs) {
        Write(base + 0x1B, 0);
        for (u32 w : code) Write(base + 0x1C, w);
        Write(base + 0x25, 0);
        for (u32 w : descs) Write(base + 0x26, w);
        return *this;
    }
    std::vector<u8> Bytes() const {
        std::vector<u8> bytes(words_.size() * 4);
        std::memcpy(bytes.data(), words_.data(), bytes.size());
        return bytes;
    }

private:
    std::vector<u32> words_;
};

constexpr u32 kVramPhys = 0x18000000, kTargetPhys = kVramPhys + 0x100000, kShow = 0x300000;
constexpr u32 kListAt = 0x400000, kVerticesAt = 0x480000;  // offsets in VRAM

// The rectangle y0 <= y < y1 of the 240 x 400 target, in one colour.
void Rect(mh4n::Runtime& rt, int y0, int y1, mh4n::u32 rgb, int which) {
    struct Vp { int x0 = 0, y0 = 0, x1 = 240, y1 = 400; } vp;
        CmdList l;
        l.Write(kRegColorAddress, kTargetPhys >> 3);
        l.Write(kRegColorFormat, 0u);
        l.Write(kRegDepthFormat, 0);
        l.Write(kRegDepthAddress, 0);  // no depth buffer
        l.Write(kRegFbSize, 240u | ((400u - 1) << 12) | (1u << 24));  // width, height - 1, not flipped
        l.Write(kRegAllowColor, 0xF);
        l.Write(kRegAllowDepth, 0);
        l.Write(kRegFragmentOperation, 0);   // default fragment operation, no blending
        l.Write(kRegLogicOp, 3);             // Copy
        l.Write(kRegDepthColorMask, 0xF00);  // colour writes, no depth test
        l.Write(kRegAlphaTest, 0);
        l.Write(kRegLightingDisable, 1);
        l.Write(kRegViewportSizeX, F24(static_cast<float>(vp.x1 - vp.x0) / 2.0f));
        l.Write(kRegViewportSizeY, F24(static_cast<float>(vp.y1 - vp.y0) / 2.0f));
        l.Write(kRegViewportCorner, (static_cast<u32>(vp.x0) & 0x3FF) | ((static_cast<u32>(vp.y0) & 0x3FF) << 16));
        l.Write(kRegDepthScale, F24(-1.0f));
        l.Write(kRegDepthOffset, 0);
        l.Write(kRegDepthmap, 1);
        l.Write(kRegScissorMode, 0);
        l.Write(kRegCull, 0);
        l.Write(kRegTextureMain, 0);  // no texture unit
        for (u32 base : {0xC0u, 0xC8u, 0xD0u, 0xD8u, 0xF0u, 0xF8u}) {
            l.Write(base + 0, base == 0xC0 ? kPrimarySources : kPassSources);
            l.Write(base + 1, 0);  // the source's own colour and alpha
            l.Write(base + 2, 0);  // Replace
        }
        // o0 = v0 (position), o1 = v1 (colour)
        using namespace pi;
        l.Program(kVs, {Ins(MOV, O(0), V(0), 0), Ins(MOV, O(1), V(1), 0), kEnd}, {IdentityDescriptor()});
        l.Write(kVs + 0x09, 1);  // two input attributes
        l.Write(kVs + 0x0A, 0);
        l.Write(kVs + 0x0B, 0x76543210u);
        l.Write(kVs + 0x0C, 0xFEDCBA98u);
        l.Write(kVs + 0x0D, 0x3);  // outputs o0 and o1
        l.Write(kRegOutTotal, 2);
        l.Write(kRegOutMap + 0, 0u | (1u << 8) | (2u << 16) | (3u << 24));    // the position
        l.Write(kRegOutMap + 1, 8u | (9u << 8) | (10u << 16) | (11u << 24));  // the colour
        l.Write(0x24A, 1);
        l.Write(0x251, 1);
        l.Write(kRegUseGs, 0);
        l.Write(kRegTopology, 0);  // triangle list
        const std::array<float, 4> c = {((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, 1};
        const float a = y0 / 200.0f - 1, b = y1 / 200.0f - 1;
        const std::array<float, 4> v[12] = {{-1, a, -0.5f, 1}, c, {1, a, -0.5f, 1}, c, {1, b, -0.5f, 1}, c,
                                            {-1, a, -0.5f, 1}, c, {1, b, -0.5f, 1}, c, {-1, b, -0.5f, 1}, c};
        const u32 offset = kVerticesAt + 0x1000 * which, vertices = kVramPhys + offset;
        std::memcpy(rt.Memory().Base() + mh4n::kVramVaddr + offset, v, sizeof v);
        l.Write(0x200, (vertices >> 4) << 1);
        l.Write(0x201, 0xFFu);
        l.Write(0x202, 1u << 28);
        l.Write(0x203, 0);
        l.Write(0x204, 0x10u);
        l.Write(0x205, (32u << 16) | (2u << 28));
        l.Write(0x228, 6).Write(0x22A, 0).Write(0x22E, 0);  // DrawArrays
    const std::vector<u8> bytes = l.Bytes();
    const u32 list = mh4n::kVramVaddr + kListAt + 0x10000 * which;
    std::memcpy(rt.Memory().Base() + list, bytes.data(), bytes.size());
    mh4n::gpu::GxCommand command{};
    command.words[0] = 1;  // SubmitCmdList
    command.words[1] = list;
    command.words[2] = static_cast<u32>(bytes.size());
    rt.Interfaces().gpu->Execute(command);
}
}  // namespace draw

std::atomic<int> g_phase{0};  // which colour pair
void DrawingGuest(mh4n::Runtime& rt) {
    for (;;) {
        const bool second = g_phase.load() != 0;
        draw::Rect(rt, 0, 200, second ? 0x2040C0 : 0xC04020, 0);
        draw::Rect(rt, 200, 400, second ? 0x10E010 : 0xE0E0E0, 1);
        mh4n::gpu::GxCommand transfer{};
        const mh4n::u32 dims = 240 | (400 << 16);
        const mh4n::u32 moved[8] = {3,    mh4n::kVramVaddr + 0x100000, mh4n::kVramVaddr + draw::kShow,
                                    dims, dims,                        0,
                                    0,    0};  // RGBA8 to RGBA8, tiled to linear
        std::copy(moved, moved + 8, transfer.words);
        rt.Interfaces().gpu->Execute(transfer);
        mh4n::gpu::FrameBufferInfo info{};
        info.address_left = info.address_right = mh4n::kVramVaddr + draw::kShow;
        info.stride = 240 * 4;
        info.format = 0;
        rt.Interfaces().gpu->SetBufferSwap(0, info);
        rt.Scheduler().Sleep(16'000'000);
    }
}

// The real renderer's screens through the zero-copy path: native-display -> shared image -> ZeroCopy -> window.
// 77 when this machine cannot (no Vulkan window, export or import).
int ZeroCopyRun(const std::string& scale) {
    SDL_Window* window = SDL_CreateWindow("zero-copy session", 800, 480, SDL_WINDOW_VULKAN);
    linux_port::ZeroCopy zero_copy;
    std::string why;
    SDL_Renderer* renderer = window ? zero_copy.CreateRenderer(window, &why) : nullptr;
    if (!renderer) {
        std::printf("SKIP: %s\n", window ? why.c_str() : SDL_GetError());
        return 77;
    }
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "mh4u_linux_test_zero_copy";
    std::filesystem::create_directories(dir);
    const std::vector<std::string> args = {WriteElf(dir), "--user", dir.string(), "--gpu", "native-display",
                                           "--input-source", "live", "--input-latch", "none", "--audio", "null",
                                           "--frames", "4000000000", "--render-thread", "on",
                                           "--async-screens", "on",  // (as the launcher starts a game)
                                           "--scale", scale,
                                           "--pipeline-provider", "default"};  // (no draw left out while one builds)
    linux_port::GameSession session;
    session.SetSharedPictures(true);
    session.SetTouchScreenHidden(true);
    CHECK(session.Start(args, [](mh4n::Runtime& rt) {
        rt.SetMainThreadEntry([&rt](mh4n::GuestThread&) { DrawingGuest(rt); });
    }));
    CHECK(WaitFor([&] { return session.Done() || session.Latest().top.shared != nullptr; }));
    CHECK(session.Latest().top.shared != nullptr);

    linux_port::Settings plain;
    plain.scaling_filter = "nearest";
    linux_port::Settings all = plain;
    all.aa_mode = "smaa", all.scaling_filter = "fsr1", all.sharpness = 60;
    int good = 0;
    for (int frame = 0; frame < 120 && session.Latest().top.shared; ++frame) {
        const bool second = (frame / 20) & 1;
        if (frame % 20 == 0) {  // (new colours, then time for them to arrive)
            g_phase = second;
            const mh4n::u64 count = session.Latest().count;
            CHECK(WaitFor([&] { return session.Latest().count >= count + 6; }));
        }
        const auto screens = session.Latest();
        if (!screens.top.shared) continue;
        const bool filtered = frame % 2;
        const int w = filtered ? 800 : 400, h = filtered ? 480 : 240;
        SDL_Texture* texture = zero_copy.Show(screens.top.shared, screens.top.region, w, h, filtered ? all : plain);
        CHECK(texture != nullptr);
        if (!texture) break;
        const SDL_FRect dst{0, 0, static_cast<float>(w), static_cast<float>(h)};
        SDL_RenderClear(renderer);
        SDL_RenderTexture(renderer, texture, nullptr, &dst);
        SDL_Surface* raw = SDL_RenderReadPixels(renderer, nullptr);
        SDL_Surface* got = raw ? SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32) : nullptr;
        const auto is = [&](int x, int r, int g, int b) {
            const auto* at = static_cast<const Uint8*>(got->pixels) + (h / 2) * got->pitch + x * 4;
            return std::abs(at[0] - r) <= 2 && std::abs(at[1] - g) <= 2 && std::abs(at[2] - b) <= 2;
        };
        good += got && (second ? is(w / 8, 0x10, 0xE0, 0x10) && is(w * 7 / 8, 0x20, 0x40, 0xC0)
                               : is(w / 8, 0xE0, 0xE0, 0xE0) && is(w * 7 / 8, 0xC0, 0x40, 0x20));
        SDL_DestroySurface(got);
        SDL_DestroySurface(raw);
        SDL_RenderPresent(renderer);
    }
    const auto& stats = zero_copy.GetStats();
    std::printf("zero-copy session: %d of 120 frames right, %llu shared, %llu uploaded, %llu imports, %llu images\n", good,
                static_cast<unsigned long long>(stats.shared_frames),
                static_cast<unsigned long long>(stats.uploaded_frames),
                static_cast<unsigned long long>(stats.imports), static_cast<unsigned long long>(stats.targets_made));
    CHECK(good == 120);
    CHECK(stats.shared_frames > 0 && stats.uploaded_frames == 0);
    CHECK(!zero_copy.ImportFailed() && !zero_copy.DeviceLost());
    session.Stop();
    CHECK(session.Status() == 0);
    zero_copy.ReleaseTargets();
    // The reference for which side is which: the same guest with its screens read back as pixels (the usual path).
    g_phase = 0;
    session.SetSharedPictures(false);
    CHECK(session.Start(args, [](mh4n::Runtime& rt) {
        rt.SetMainThreadEntry([&rt](mh4n::GuestThread&) { DrawingGuest(rt); });
    }));
    const int n = std::stoi(scale);
    CHECK(WaitFor([&] {
        const auto top = session.Latest().top;
        if (!top.pixels || top.width != 400 * std::stoi(scale)) return session.Done();
        const unsigned char* left = top.pixels->data() + 4 * (120 * n * top.width + 50 * n);
        const unsigned char* right = top.pixels->data() + 4 * (120 * n * top.width + 350 * n);
        return left[0] == 0xE0 && left[2] == 0xE0 && right[0] == 0xC0 && right[2] == 0x20;
    }));
    CHECK(!session.Done());
    session.Stop();
    SDL_DestroyRenderer(renderer);
    zero_copy.Shutdown();
    SDL_DestroyWindow(window);
    return 0;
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
    // "zero-copy [scale]": the renderer's screens shown on the window (needs a display: xvfb-run).
    if (argc > 1 && std::string(argv[1]) == "zero-copy") {
        if (!SDL_Init(SDL_INIT_VIDEO)) return 77;
        const int skipped = ZeroCopyRun(argc > 2 ? argv[2] : "1");
        SDL_Quit();
        if (skipped) return skipped;
        std::printf("%s\n", g_failures == 0 ? "PASS" : "FAIL");
        return g_failures == 0 ? 0 : 1;
    }
    LayoutTests();
    CHECK(SDL_Init(SDL_INIT_AUDIO));  // (with SDL_AUDIO_DRIVER=dummy where there is no sound card)
    MapperTests();
    SessionTest(argc > 1 ? argv[1] : "null-display");
    SDL_Quit();
    std::printf("%s\n", g_failures == 0 ? "PASS" : "FAIL");
    return g_failures == 0 ? 0 : 1;
}
