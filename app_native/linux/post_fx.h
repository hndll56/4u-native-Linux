// The launcher's picture passes on the GPU (SDL's GPU renderer): anti-aliasing (FXAA, SMAA 1x), upscaling (FSR 1,
// Lanczos), supersampling's downsample, sharpening and the colour settings. None of them costs the CPU a pixel.
#pragma once
#include <SDL3/SDL.h>

#include <vector>

#include "core/settings.h"

namespace linux_port {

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
    enum Pass { kFxaa, kEdges, kWeights, kBlend, kDownsample, kEasu, kRcas, kLanczos, kCas, kColour, kPasses };
    struct Uniforms { float a[4], b[4], c[4], d[4]; };
    struct Target { SDL_Texture* texture = nullptr; int w = 0, h = 0; };

    SDL_Texture* Draw(Pass pass, SDL_Texture* src, int slot, int w, int h, const Uniforms& u);
    SDL_Texture* Resize(SDL_Texture* src, int w, int h);
    SDL_GPUTexture* Lookup(const unsigned char* pixels, int w, int h, SDL_GPUTextureFormat format, int bytes);

    SDL_Renderer* renderer_ = nullptr;
    SDL_GPUDevice* device_ = nullptr;
    SDL_GPUShader* shaders_[kPasses] = {};
    SDL_GPURenderState* states_[kPasses] = {};
    SDL_GPUSampler* sampler_ = nullptr;
    SDL_GPUTexture* area_ = nullptr;
    SDL_GPUTexture* search_ = nullptr;
    SDL_GPUTexture* weights_of_ = nullptr;  // the texture the blend pass is bound to
    Target targets_[7];  // the last: the internal-size picture
    bool ready_ = false;
};

}  // namespace linux_port
