// The launcher's picture passes on the GPU (SDL's GPU renderer): anti-aliasing (FXAA, SMAA 1x), upscaling (FSR 1,
// Lanczos), supersampling's downsample, sharpening and the colour settings. None of them costs the CPU a pixel.
#pragma once
#include <SDL3/SDL.h>

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/settings.h"

namespace linux_port {

// The passes, their order and their constants, shared by PostFx (SDL's GPU renderer) and ZeroCopy (Vulkan), so
// that both draw the same picture.
enum class FxPass { kFxaa, kEdges, kWeights, kBlend, kDownsample, kEasu, kRcas, kLanczos, kCas, kColour, kCount };
inline constexpr int kFxPasses = static_cast<int>(FxPass::kCount);
inline constexpr int kFxSlots = 6;  // intermediate pictures
struct FxStep {
    FxPass pass{};
    int slot = 0;                 // the picture it writes
    int w = 0, h = 0;             // ... of this size
    float c[4] = {}, d[4] = {};   // uniform block 0 after a (input size) and b (output size)
    float matrix[12] = {};        // uniform block 1 (colour pass)
};
// Edges and weights are SMAA's side pictures (slots 0 and 1); every other step's output is the next step's picture.
inline bool FxAdvances(FxPass p) { return p != FxPass::kEdges && p != FxPass::kWeights; }
// Order: anti-aliasing, supersampling's way down, FSR 1 EASU then RCAS (or Lanczos, CAS), colour.
std::vector<FxStep> PlanFx(int w, int h, int dst_w, int dst_h, const Settings& settings);

struct FxShader {
    const std::uint32_t* words;
    std::size_t bytes;
    int samplers, uniforms;
};
FxShader FxFragment(FxPass pass);
FxShader FxFullscreenVertex();

class PostFx {
public:
    ~PostFx() { Reset(); }
    // False: not a GPU renderer (or a shader was refused): the caller keeps its CPU path.
    bool Init(SDL_Renderer* renderer);
    bool Ready() const { return ready_; }
    // The picture to draw into a `dst_w` x `dst_h` rectangle: `src` itself when nothing is on. Render thread only.
    // `in_w` x `in_h` (0: the source's own): the internal size the passes work at, resized to on the GPU first.
    SDL_Texture* Run(SDL_Texture* src, int dst_w, int dst_h, const Settings& settings, int in_w = 0, int in_h = 0);
    void Reset();
    // Frees the intermediate pictures only (between games); the shaders stay and Ready() stays true.
    void ReleaseTargets();

private:
    struct Uniforms { float a[4], b[4], c[4], d[4]; };
    struct Target { SDL_Texture* texture = nullptr; int w = 0, h = 0; };

    SDL_Texture* Draw(FxPass pass, SDL_Texture* src, int slot, int w, int h, const Uniforms& u);
    SDL_Texture* Resize(SDL_Texture* src, int w, int h);
    SDL_GPUTexture* Lookup(const unsigned char* pixels, int w, int h, SDL_GPUTextureFormat format, int bytes);

    SDL_Renderer* renderer_ = nullptr;
    SDL_GPUDevice* device_ = nullptr;
    SDL_GPUShader* shaders_[kFxPasses] = {};
    SDL_GPURenderState* states_[kFxPasses] = {};
    SDL_GPUSampler* sampler_ = nullptr;
    SDL_GPUTexture* area_ = nullptr;
    SDL_GPUTexture* search_ = nullptr;
    SDL_GPUTexture* weights_of_ = nullptr;  // the texture the blend pass is bound to
    Target targets_[kFxSlots + 1];  // the last: the internal-size picture
    bool ready_ = false;
};

}  // namespace linux_port
