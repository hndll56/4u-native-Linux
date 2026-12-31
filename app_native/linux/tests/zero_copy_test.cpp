// Zero-copy, end to end, on the Vulkan path the app uses: pictures written by the renderer's backend into shared images
// are imported by ZeroCopy on the window's own device, run through the passes, drawn by SDL's Vulkan renderer and read
// back from the window. Checked: the pixels arrive exactly (a sub-region too); SMAA + FSR 1 (EASU and RCAS) together
// give what the same passes give on SDL's GPU renderer; nothing is uploaded; nothing is made again every frame.
// Exit 77: this machine cannot do it (no Vulkan window, no export, no import) - the case the app falls back from.
// Needs a display (xvfb-run). VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation checks the synchronisation.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "gpu/backend/rhi.h"
#include "gpu/backend/shared/shared_images.h"
#include "post_fx.h"
#include "zero_copy.h"

namespace rhi = mh4n::gpu::rhi;
using mh4n::present::ImageRegion;

namespace {

// The shared image (the region is its part at kX, kY): a slanted edge, with a colour ramp that tells frames apart.
constexpr int kImageW = 96, kImageH = 64, kX = 8, kY = 4, kW = 64, kH = 48, kFrames = 60;

int failures = 0;
void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}

class Picture final : public mh4n::present::SharedPicture {
public:
    Picture(std::shared_ptr<rhi::Backend> backend, std::shared_ptr<rhi::SharedImage> image, rhi::TimelineValue ready)
        : backend_(std::move(backend)), image_(std::move(image)), memory_(image_->BufferRef()), ready_(ready) {}
    void* HardwareBuffer() const override { return memory_.get(); }
    mh4n::u64 BufferId() const override { return image_->Id(); }
    mh4n::u32 BufferWidth() const override { return image_->Width(); }
    mh4n::u32 BufferHeight() const override { return image_->Height(); }
    bool Ready() const override { return backend_->CompletedValue() >= ready_; }
    int TakeSyncFd() const override { return -1; }
    bool WaitReady(mh4n::u64 ns) const override { return rhi::SharedImages::WaitFor(*backend_, ready_, ns); }

private:
    std::shared_ptr<rhi::Backend> backend_;
    std::shared_ptr<rhi::SharedImage> image_;
    std::shared_ptr<void> memory_;
    rhi::TimelineValue ready_;
};

// A picture that says it was made on another GPU: what a laptop with two of them would hand over.
class Foreign final : public mh4n::present::SharedPicture {
public:
    explicit Foreign(const Picture& of)
        : memory_(*static_cast<const mh4n::present::ExternalSharedMemory*>(of.HardwareBuffer())) {
        memory_.device_uuid[0] ^= 0xff;
    }
    void* HardwareBuffer() const override { return const_cast<mh4n::present::ExternalSharedMemory*>(&memory_); }
    mh4n::u64 BufferId() const override { return ~mh4n::u64{0}; }
    mh4n::u32 BufferWidth() const override { return memory_.width; }
    mh4n::u32 BufferHeight() const override { return memory_.height; }
    bool Ready() const override { return true; }
    int TakeSyncFd() const override { return -1; }
    bool WaitReady(mh4n::u64) const override { return true; }

private:
    mh4n::present::ExternalSharedMemory memory_;
};

// A picture the renderer has not finished: notes how long it was waited for.
class Slow final : public mh4n::present::SharedPicture {
public:
    void* HardwareBuffer() const override { return nullptr; }
    mh4n::u64 BufferId() const override { return ~mh4n::u64{1}; }
    mh4n::u32 BufferWidth() const override { return 1; }
    mh4n::u32 BufferHeight() const override { return 1; }
    bool Ready() const override { return false; }
    int TakeSyncFd() const override { return -1; }
    bool WaitReady(mh4n::u64 ns) const override { return waits.push_back(ns), false; }
    mutable std::vector<mh4n::u64> waits;
};

// Outside the region: magenta, which must never show.
void Pattern(int x, int y, int frame, unsigned char out[4]) {
    const int rx = x - kX, ry = y - kY;
    if (rx < 0 || ry < 0 || rx >= kW || ry >= kH) {
        out[0] = 255, out[1] = 0, out[2] = 255;
    } else if (rx > 20 + ry / 3) {
        out[0] = static_cast<unsigned char>(200 + (frame & 31)), out[1] = static_cast<unsigned char>(ry * 4), out[2] = 220;
    } else {
        out[0] = static_cast<unsigned char>(rx * 2 + (frame & 31)), out[1] = 16, out[2] = 24;
    }
    out[3] = 255;
}

std::vector<unsigned char> Pixels(SDL_Surface* raw) {
    SDL_Surface* rgba = raw ? SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32) : nullptr;
    std::vector<unsigned char> out;
    for (int y = 0; rgba && y < rgba->h; ++y) {
        const auto* row = static_cast<const unsigned char*>(rgba->pixels) + y * rgba->pitch;
        out.insert(out.end(), row, row + rgba->w * 4);
    }
    SDL_DestroySurface(rgba);
    SDL_DestroySurface(raw);
    return out;
}

// Draws `texture` over a w x h corner of the window and reads that back.
std::vector<unsigned char> Shown(SDL_Renderer* r, SDL_Texture* texture, int w, int h) {
    const SDL_FRect dst{0, 0, static_cast<float>(w), static_cast<float>(h)};
    const SDL_Rect area{0, 0, w, h};
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
    SDL_RenderClear(r);
    SDL_RenderTexture(r, texture, nullptr, &dst);
    auto out = Pixels(SDL_RenderReadPixels(r, &area));
    SDL_RenderPresent(r);
    return out;
}

// The largest and the mean difference of the colour channels.
void Difference(const std::vector<unsigned char>& a, const std::vector<unsigned char>& b, int* worst, double* mean) {
    *worst = a.size() == b.size() && !a.empty() ? 0 : 255;
    double sum = 0;
    for (std::size_t i = 0; *worst < 255 && i < a.size(); ++i) {
        if (i % 4 == 3) continue;
        const int d = std::abs(a[i] - b[i]);
        *worst = std::max(*worst, d);
        sum += d;
    }
    *mean = a.empty() ? 255 : sum / (static_cast<double>(a.size()) * 3 / 4);
}

int Skip(const std::string& why) {
    std::printf("SKIP: %s\n", why.c_str());
    return 77;
}

}  // namespace

int main(int, char**) {
    if (!SDL_Init(SDL_INIT_VIDEO)) return Skip(SDL_GetError());
    SDL_Window* window = SDL_CreateWindow("zero-copy test", 640, 480, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
    if (!window) return Skip(SDL_GetError());

    auto instance = rhi::CreateInstance();
    if (!instance.ok()) return Skip(instance.error());
    auto backend = rhi::CreateBackend(*instance);
    if (!backend.ok()) return Skip(backend.error());
    std::string why;
    auto shared = rhi::SharedImages::Create(*backend, &why);
    if (!shared) return Skip(why);

    linux_port::ZeroCopy zero_copy;
    SDL_Renderer* renderer = zero_copy.CreateRenderer(window, &why);
    if (!renderer) return Skip(why);
    std::printf("window device: %s\n", zero_copy.DeviceName().c_str());

    rhi::BufferDesc desc;
    desc.size = kImageW * kImageH * 4;
    desc.heap = rhi::Heap::Upload;
    desc.usage = rhi::BufferUsage::Transfer;
    desc.name = "pattern";
    auto staging = (*backend)->CreateBuffer(desc);
    if (!staging.ok()) return Skip(staging.error());

    std::vector<std::shared_ptr<rhi::SharedImage>> images(3);
    for (auto& image : images) {
        auto made = shared->Make(kImageW, kImageH);
        if (!made.ok()) return Skip(made.error());
        image = *made;
    }
    std::vector<char> released(3);
    std::vector<std::weak_ptr<const Picture>> alive(3);
    bool reused_while_read = false;
    // The renderer's side: draw frame `frame` into the next buffer and hand it over. No wait for the GPU here: ZeroCopy
    // does its own (WaitReady).
    const auto draw = [&](int frame) {
        const int i = frame % static_cast<int>(images.size());
        reused_while_read = reused_while_read || !alive[i].expired();
        unsigned char* at = (*staging)->Mapped().data();
        for (int y = 0; y < kImageH; ++y) {
            for (int x = 0; x < kImageW; ++x) Pattern(x, y, frame, at + (y * kImageW + x) * 4);
        }
        (*staging)->Flush(0, desc.size);
        rhi::Recorder rec = (*backend)->BeginRecording();
        if (released[i]) shared->AcquireAll(rec, *images[i]);
        rhi::BufferImageRegion region;
        region.image_rect = rhi::Rect{0, 0, kImageW, kImageH};
        region.aspect = rhi::ImageAspect::Color;
        rec.CopyBufferToImage(**staging, images[i]->GetImage(), {&region, 1});
        shared->ReleaseAll(rec, *images[i]);
        released[i] = true;
        const rhi::TimelineValue value = (*backend)->Submit(std::move(rec));
        auto picture = std::make_shared<const Picture>(*backend, images[i], value);
        alive[i] = picture;
        (*backend)->WaitIdle(value);  // (the one staging buffer of this test is written again next frame)
        return picture;
    };
    const ImageRegion region{kX, kY, kW, kH};
    const auto region_pixels = [&](int frame) {
        auto p = std::make_shared<std::vector<std::uint8_t>>(kW * kH * 4);
        for (int y = 0; y < kH; ++y) {
            for (int x = 0; x < kW; ++x) Pattern(x + kX, y + kY, frame, p->data() + (y * kW + x) * 4);
        }
        return std::shared_ptr<const std::vector<std::uint8_t>>(std::move(p));
    };

    // 1. Nothing on: the region arrives exactly, frame after frame, with the buffers taken in turn.
    linux_port::Settings plain;
    plain.scaling_filter = "nearest";
    int bad = 0;
    std::uint64_t made_after_first = 0;
    for (int frame = 0; frame < kFrames; ++frame) {
        SDL_Texture* texture = zero_copy.Show(draw(frame), region, kW, kH, plain);
        if (!texture) return frame == 0 && zero_copy.ImportFailed() ? Skip("the import was refused") : 1;
        bad += Shown(renderer, texture, kW, kH) != *region_pixels(frame);
        if (frame == 0) made_after_first = zero_copy.GetStats().targets_made;
    }
    Check(bad == 0, "no filters: the region arrives exactly, 60 frames over 3 buffers");
    Check(!reused_while_read, "a buffer is let go before the renderer's next draw into it");
    Check(zero_copy.GetStats().targets_made == made_after_first, "no image made again from frame to frame");
    Check(zero_copy.GetStats().imports == 3, "each shared buffer imported once");

    // 2. SMAA 1x + FSR 1 EASU + RCAS (and the colour pass) together, against SDL's GPU renderer running PostFx on the
    //    same pixels: the launcher's usual path.
    SDL_GPUDevice* gpu = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr);
    SDL_Renderer* reference = gpu ? SDL_CreateGPURenderer(gpu, nullptr) : nullptr;
    linux_port::PostFx fx;
    const bool have_reference = reference && fx.Init(reference);
    Check(have_reference, "reference GPU renderer");
    struct Case {
        const char* name;
        const char* aa;
        const char* filter;
        int sharpness, w, h;
        bool colour;
    };
    const Case cases[] = {
        {"SMAA", "smaa", "linear", 0, kW, kH, false},
        {"FSR 1 EASU + RCAS", "none", "fsr1", 70, 160, 120, false},
        {"SMAA + FSR 1", "smaa", "fsr1", 70, 160, 120, false},
        {"SMAA + FSR 1 at another size", "smaa", "fsr1", 100, 320, 240, false},
        {"FXAA + Lanczos + CAS + colour", "fxaa", "lanczos", 50, 160, 120, true},
        {"supersampling + SMAA", "smaa", "linear", 0, 32, 24, false},
    };
    int frame = kFrames;
    std::vector<unsigned char> previous;
    for (const Case& c : cases) {
        linux_port::Settings s;
        s.aa_mode = c.aa;
        s.scaling_filter = c.filter;
        s.sharpness = c.sharpness;
        if (c.colour) s.post_processing = true, s.brightness = 0.1f;
        const std::uint64_t uploaded = zero_copy.GetStats().uploaded_frames;
        auto picture = draw(frame);
        SDL_Texture* texture = zero_copy.Show(picture, region, c.w, c.h, s);
        if (!texture) return 1;
        const auto got = Shown(renderer, texture, c.w, c.h);
        const std::uint64_t made = zero_copy.GetStats().targets_made;
        Check(zero_copy.Show(picture, region, c.w, c.h, s) == texture && zero_copy.GetStats().targets_made == made,
              "  the same picture again: no work");
        Check(zero_copy.GetStats().uploaded_frames == uploaded, "  nothing uploaded");
        if (have_reference) {
            SDL_Texture* src = SDL_CreateTexture(reference, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, kW, kH);
            SDL_UpdateTexture(src, nullptr, region_pixels(frame)->data(), kW * 4);
            SDL_Texture* out = fx.Run(src, c.w, c.h, s);
            // (read at its own size: with no upscaler the passes leave the picture at the internal size)
            float ow = 0, oh = 0;
            SDL_GetTextureSize(out, &ow, &oh);
            SDL_SetRenderTarget(reference, out);
            const auto want = Pixels(SDL_RenderReadPixels(reference, nullptr));
            SDL_SetRenderTarget(reference, nullptr);
            int worst = 0;
            double mean = 0;
            Difference(Shown(renderer, texture, static_cast<int>(ow), static_cast<int>(oh)), want, &worst, &mean);
            std::printf("     %s %dx%d: worst difference %d, mean %.4f\n", c.name, static_cast<int>(ow),
                        static_cast<int>(oh), worst, mean);
            Check(worst <= 2, (std::string(c.name) + ": same picture as PostFx").c_str());
            SDL_DestroyTexture(src);
        }
        // The pixel path (screens with no shared picture) runs the same passes.
        SDL_Texture* from_pixels = zero_copy.Show(region_pixels(frame), kW, kH, c.w, c.h, s);
        Check(from_pixels && Shown(renderer, from_pixels, c.w, c.h) == got, "  pixel path: identical");
        ++frame;
    }

    // 3. The window changes size between frames (the swapchain is SDL's), then a new game.
    bool resized = true;
    linux_port::Settings both;
    both.aa_mode = "smaa", both.scaling_filter = "fsr1", both.sharpness = 50;
    for (int i = 0; i < 12; ++i) {
        const int w = 200 + 37 * i, h = 150 + 23 * i;
        SDL_SetWindowSize(window, w, h);
        SDL_SyncWindow(window);
        SDL_PumpEvents();
        SDL_Texture* texture = zero_copy.Show(draw(frame++), region, w, h, both);
        resized = resized && texture && Shown(renderer, texture, 100, 100).size() == 100 * 100 * 4;
    }
    Check(resized, "12 window sizes with SMAA + FSR 1");
    std::printf("     last frame: record %.3f ms, GPU %.3f ms\n", zero_copy.GetStats().record_ms,
                zero_copy.GetStats().gpu_ms);
    zero_copy.ReleaseTargets();
    for (auto& a : alive) Check(a.expired(), "released: no picture held");
    SDL_Texture* again = zero_copy.Show(draw(frame), region, kW, kH, plain);
    Check(again && Shown(renderer, again, kW, kH) == *region_pixels(frame), "after a release: imported again, exact");

    // An unfinished picture: the last one stays; two short waits, then the long one.
    const auto slow = std::make_shared<const Slow>();
    bool kept = true;
    for (int i = 0; i < 3; ++i) kept = zero_copy.Show(slow, region, kW, kH, plain) == again && kept;
    Check(kept, "unfinished picture: the last one stays");
    Check(slow->waits.size() == 3 && slow->waits[0] < slow->waits[2] && slow->waits[1] == slow->waits[0],
          "  two short waits, then the long one");

    // More buffers than the import cache holds, the targets changing size too: evicted and replaced images are
    // retired while submissions that read them may still be in flight.
    images.resize(30), released.resize(30), alive.resize(30);
    for (std::size_t i = 3; i < images.size(); ++i) {
        auto made = shared->Make(kImageW, kImageH);
        if (!made.ok()) return Skip(made.error());
        images[i] = *made;
    }
    const std::uint64_t imported = zero_copy.GetStats().imports;
    bool churned = true;
    for (int i = 0; i < 90; ++i) {
        const auto picture = draw(++frame);
        SDL_Texture* texture = zero_copy.Show(picture, region, i % 2 ? 160 : 200, i % 2 ? 120 : 150, both);
        churned = churned && texture && Shown(renderer, texture, 100, 100).size() == 100 * 100 * 4;
        SDL_Texture* exact = zero_copy.Show(picture, region, kW, kH, plain);
        churned = churned && exact && Shown(renderer, exact, kW, kH) == *region_pixels(frame);
        // (the pixel path too, its upload image changing size)
        const int side = 16 + i % 3;
        const auto pixels = std::make_shared<const std::vector<std::uint8_t>>(side * side * 4, 128);
        churned = churned && zero_copy.Show(pixels, side, side, side, side, plain) != nullptr;
    }
    Check(churned, "30 buffers, 90 frames, sizes changing: every picture exact");
    Check(zero_copy.GetStats().imports - imported >= 60, "  imports were evicted and made again");

    // The same with no readback in between (a readback drains the queue): only here are replaced images and evicted
    // imports still in use by the GPU. The validation layer is what catches one destroyed too soon.
    SDL_Texture* last = nullptr;
    std::shared_ptr<const Picture> final_picture;
    for (int i = 0; i < 90; ++i) {
        final_picture = draw(++frame);
        last = zero_copy.Show(final_picture, region, i % 2 ? 640 : 800, i % 2 ? 480 : 600, both);
        if (!last) break;
    }
    Check(last != nullptr, "90 frames back to back, sizes changing");
    last = zero_copy.Show(final_picture, region, kW, kH, plain);
    Check(last && Shown(renderer, last, kW, kH) == *region_pixels(frame), "  the last one exact");

    // 4. Another GPU's memory is refused, and the passes carry on with pixels.
    zero_copy.ReleaseTargets();
    const auto foreign = std::make_shared<const Foreign>(*draw(++frame));
    Check(zero_copy.Show(foreign, region, kW, kH, plain) == nullptr && zero_copy.ImportFailed() && !zero_copy.DeviceLost(),
          "another GPU's picture: refused");
    SDL_Texture* fallback = zero_copy.Show(region_pixels(frame), kW, kH, kW, kH, plain);
    Check(fallback && Shown(renderer, fallback, kW, kH) == *region_pixels(frame), "  then pixels: exact");

    fx.Reset();
    if (reference) SDL_DestroyRenderer(reference);
    if (gpu) SDL_DestroyGPUDevice(gpu);
    zero_copy.ReleaseTargets();
    SDL_DestroyRenderer(renderer);
    zero_copy.Shutdown();

    // A second start on the same window: everything is made again, and let go with submissions unfinished.
    renderer = zero_copy.CreateRenderer(window, &why);
    Check(renderer != nullptr, "restart: a new renderer");
    if (renderer) {
        SDL_Texture* restarted = zero_copy.Show(draw(++frame), region, kW, kH, plain);
        Check(restarted && Shown(renderer, restarted, kW, kH) == *region_pixels(frame), "  exact");
        zero_copy.Show(draw(++frame), region, 640, 480, both);
        zero_copy.ReleaseTargets();
        SDL_DestroyRenderer(renderer);
        zero_copy.Shutdown();
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
    std::printf("%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
