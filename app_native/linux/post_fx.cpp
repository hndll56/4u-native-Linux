#include "post_fx.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

#include "colour_filter.h"
#include "post_fx_shaders.inc"
#include "third_party/smaa/AreaTex.h"
#include "third_party/smaa/SearchTex.h"

namespace linux_port {
namespace {

SDL_GPUTexture* GpuOf(SDL_Texture* t) {
    return static_cast<SDL_GPUTexture*>(
        SDL_GetPointerProperty(SDL_GetTextureProperties(t), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
}

}  // namespace

FxShader FxFragment(FxPass pass) {
#define CODE(name, s, u) {k_##name, sizeof(k_##name), s, u}
    static const FxShader code[kFxPasses] = {CODE(fxaa, 1, 1),       CODE(smaa_edges, 1, 1), CODE(smaa_weights, 3, 1),
                                             CODE(smaa_blend, 2, 1), CODE(downsample, 1, 1), CODE(easu, 1, 1),
                                             CODE(rcas, 1, 1),       CODE(lanczos, 1, 1),    CODE(cas, 1, 1),
                                             CODE(colour, 1, 2)};
    return code[static_cast<int>(pass)];
}

FxShader FxFullscreenVertex() { return {k_fullscreen, sizeof(k_fullscreen), 0, 0}; }
#undef CODE

std::vector<FxStep> PlanFx(int w, int h, int dst_w, int dst_h, const Settings& s) {
    std::vector<FxStep> plan;
    if (w <= 0 || h <= 0 || dst_w <= 0 || dst_h <= 0) return plan;
    const auto add = [&](FxPass pass, int slot, int out_w, int out_h) -> FxStep& {
        FxStep step;
        step.pass = pass, step.slot = slot, step.w = out_w, step.h = out_h;
        plan.push_back(step);
        return plan.back();
    };
    const float sharpness = std::clamp(s.sharpness, 0, 100) / 100.0f;

    if (s.aa_mode == "fxaa") {
        add(FxPass::kFxaa, 0, w, h);
    } else if (s.aa_mode == "smaa") {
        add(FxPass::kEdges, 0, w, h);
        add(FxPass::kWeights, 1, w, h);
        add(FxPass::kBlend, 2, w, h);
    }
    if (w * 2 >= dst_w * 3 && h * 2 >= dst_h * 3) {  // 1.5x the window or more: supersampling's way down
        add(FxPass::kDownsample, 3, dst_w, dst_h);
        w = dst_w, h = dst_h;
    }
    const bool enlarge = dst_w > w && dst_h > h;
    if (s.scaling_filter == "fsr1" && enlarge) {
        FxStep& easu = add(FxPass::kEasu, 3, dst_w, dst_h);
        const float rx = static_cast<float>(w) / dst_w, ry = static_cast<float>(h) / dst_h;
        const float con[4] = {rx, ry, 0.5f * rx - 0.5f, 0.5f * ry - 0.5f};
        std::memcpy(easu.c, con, sizeof con);
        w = dst_w, h = dst_h;
        add(FxPass::kRcas, 4, w, h).c[0] = SDL_powf(2.0f, -(2.0f - 2.0f * sharpness));
    } else {
        if (s.scaling_filter == "lanczos" && enlarge) {
            add(FxPass::kLanczos, 3, dst_w, dst_h);
            w = dst_w, h = dst_h;
        }
        if (sharpness > 0 && s.scaling_filter != "fsr1") add(FxPass::kCas, 4, w, h).c[0] = sharpness;
    }
    if (s.post_processing || !colour_neutral(&s.colour)) {
        ColourMatrix m;
        colour_matrix(&s.colour, &m);
        FxStep& c = add(FxPass::kColour, 5, w, h);
        c.c[0] = std::clamp(s.brightness, -0.5f, 0.5f);
        c.c[1] = std::clamp(s.contrast, 0.5f, 2.0f);
        c.c[2] = std::clamp(s.gamma, 0.5f, 2.2f);
        c.c[3] = s.post_processing ? 1.0f : 0.0f;
        c.d[0] = m.gamma;
        static_assert(sizeof(m.row) == sizeof(c.matrix));
        std::memcpy(c.matrix, m.row, sizeof c.matrix);
    }
    return plan;
}

SDL_GPUTexture* PostFx::Lookup(const unsigned char* pixels, int w, int h, SDL_GPUTextureFormat format, int bytes) {
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = format;
    info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.width = static_cast<Uint32>(w);
    info.height = static_cast<Uint32>(h);
    info.layer_count_or_depth = info.num_levels = 1;
    SDL_GPUTexture* texture = SDL_CreateGPUTexture(device_, &info);
    SDL_GPUTransferBufferCreateInfo up{};
    up.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    up.size = static_cast<Uint32>(w * h * bytes);
    SDL_GPUTransferBuffer* buffer = SDL_CreateGPUTransferBuffer(device_, &up);
    void* at = buffer ? SDL_MapGPUTransferBuffer(device_, buffer, false) : nullptr;
    SDL_GPUCommandBuffer* commands = texture && at ? SDL_AcquireGPUCommandBuffer(device_) : nullptr;
    if (commands) {
        std::memcpy(at, pixels, up.size);
        SDL_UnmapGPUTransferBuffer(device_, buffer);
        SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands);
        SDL_GPUTextureTransferInfo from{};
        from.transfer_buffer = buffer;
        SDL_GPUTextureRegion to{};
        to.texture = texture;
        to.w = info.width, to.h = info.height, to.d = 1;
        SDL_UploadToGPUTexture(copy, &from, &to, false);
        SDL_EndGPUCopyPass(copy);
        SDL_SubmitGPUCommandBuffer(commands);
    }
    if (buffer) SDL_ReleaseGPUTransferBuffer(device_, buffer);
    if (!commands && texture) {
        SDL_ReleaseGPUTexture(device_, texture);
        return nullptr;
    }
    return texture;
}

bool PostFx::Init(SDL_Renderer* renderer) {
    Reset();
    renderer_ = renderer;
    device_ = static_cast<SDL_GPUDevice*>(SDL_GetPointerProperty(SDL_GetRendererProperties(renderer),
                                                                 SDL_PROP_RENDERER_GPU_DEVICE_POINTER, nullptr));
    if (!device_ || !(SDL_GetGPUShaderFormats(device_) & SDL_GPU_SHADERFORMAT_SPIRV)) return false;

    SDL_GPUSamplerCreateInfo sampler{};
    sampler.min_filter = sampler.mag_filter = SDL_GPU_FILTER_LINEAR;
    sampler.address_mode_u = sampler.address_mode_v = sampler.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sampler_ = SDL_CreateGPUSampler(device_, &sampler);
    area_ = Lookup(areaTexBytes, AREATEX_WIDTH, AREATEX_HEIGHT, SDL_GPU_TEXTUREFORMAT_R8G8_UNORM, 2);
    search_ = Lookup(searchTexBytes, SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, SDL_GPU_TEXTUREFORMAT_R8_UNORM, 1);
    if (!sampler_ || !area_ || !search_) return false;

    for (int i = 0; i < kFxPasses; ++i) {
        SDL_GPUShaderCreateInfo info{};
        const FxShader code = FxFragment(static_cast<FxPass>(i));
        info.code = reinterpret_cast<const Uint8*>(code.words);
        info.code_size = code.bytes;
        info.entrypoint = "main";
        info.format = SDL_GPU_SHADERFORMAT_SPIRV;
        info.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
        info.num_samplers = static_cast<Uint32>(code.samplers);
        info.num_uniform_buffers = static_cast<Uint32>(code.uniforms);
        shaders_[i] = SDL_CreateGPUShader(device_, &info);
        if (!shaders_[i]) return false;
        if (i == static_cast<int>(FxPass::kBlend)) continue;  // (made when its weights texture is known)
        SDL_GPUTextureSamplerBinding extra[2] = {{area_, sampler_}, {search_, sampler_}};
        SDL_GPURenderStateCreateInfo state{};
        state.fragment_shader = shaders_[i];
        if (i == static_cast<int>(FxPass::kWeights)) state.num_sampler_bindings = 2, state.sampler_bindings = extra;
        states_[i] = SDL_CreateGPURenderState(renderer_, &state);
        if (!states_[i]) return false;
    }
    return ready_ = true;
}

void PostFx::ReleaseTargets() {
    for (Target& t : targets_) {
        if (t.texture) SDL_DestroyTexture(t.texture);
        t = {};
    }
    weights_of_ = nullptr;  // (a new texture may get the old one's address)
}

void PostFx::Reset() {
    ReleaseTargets();
    for (int i = 0; i < kFxPasses; ++i) {
        if (states_[i]) SDL_DestroyGPURenderState(states_[i]);
        if (shaders_[i]) SDL_ReleaseGPUShader(device_, shaders_[i]);
        states_[i] = nullptr, shaders_[i] = nullptr;
    }
    if (sampler_) SDL_ReleaseGPUSampler(device_, sampler_);
    if (area_) SDL_ReleaseGPUTexture(device_, area_);
    if (search_) SDL_ReleaseGPUTexture(device_, search_);
    sampler_ = nullptr, area_ = search_ = weights_of_ = nullptr;
    ready_ = false;
}

SDL_Texture* PostFx::Draw(FxPass pass, SDL_Texture* src, int slot, int w, int h, const Uniforms& u) {
    Target& t = targets_[slot];
    if (t.w != w || t.h != h || !t.texture) {
        if (t.texture) SDL_DestroyTexture(t.texture);
        t = {SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, w, h), w, h};
        if (!t.texture) return nullptr;
        SDL_SetTextureBlendMode(t.texture, SDL_BLENDMODE_NONE);
        SDL_SetTextureScaleMode(t.texture, SDL_SCALEMODE_LINEAR);
    }
    Uniforms data = u;
    float sw = 0, sh = 0;
    SDL_GetTextureSize(src, &sw, &sh);
    const float a[4] = {1 / sw, 1 / sh, sw, sh}, b[4] = {1.0f / w, 1.0f / h, static_cast<float>(w), static_cast<float>(h)};
    std::memcpy(data.a, a, sizeof a);
    std::memcpy(data.b, b, sizeof b);
    SDL_SetRenderTarget(renderer_, t.texture);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 0);
    SDL_RenderClear(renderer_);  // (SMAA's edge pass discards where there is no edge)
    SDL_SetGPURenderStateFragmentUniforms(states_[static_cast<int>(pass)], 0, &data, sizeof data);
    SDL_SetGPURenderState(renderer_, states_[static_cast<int>(pass)]);
    const bool drawn = SDL_RenderTexture(renderer_, src, nullptr, nullptr);
    SDL_SetGPURenderState(renderer_, nullptr);
    SDL_SetRenderTarget(renderer_, nullptr);
    return drawn ? t.texture : nullptr;
}

// The source at another size, sampled as the source's own scale mode says (which the result keeps).
SDL_Texture* PostFx::Resize(SDL_Texture* src, int w, int h) {
    Target& t = targets_[kFxSlots];
    if (t.w != w || t.h != h || !t.texture) {
        if (t.texture) SDL_DestroyTexture(t.texture);
        t = {SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, w, h), w, h};
        if (!t.texture) return nullptr;
        SDL_SetTextureBlendMode(t.texture, SDL_BLENDMODE_NONE);
    }
    SDL_ScaleMode mode = SDL_SCALEMODE_LINEAR;
    SDL_GetTextureScaleMode(src, &mode);
    SDL_SetTextureScaleMode(t.texture, mode);
    SDL_SetRenderTarget(renderer_, t.texture);
    const bool drawn = SDL_RenderTexture(renderer_, src, nullptr, nullptr);
    SDL_SetRenderTarget(renderer_, nullptr);
    return drawn ? t.texture : nullptr;
}

SDL_Texture* PostFx::Run(SDL_Texture* src, int dst_w, int dst_h, const Settings& s, int in_w, int in_h) {
    if (!ready_ || !src || dst_w <= 0 || dst_h <= 0) return src;
    float fw = 0, fh = 0;
    SDL_GetTextureSize(src, &fw, &fh);
    int w = static_cast<int>(fw), h = static_cast<int>(fh);
    SDL_SetTextureBlendMode(src, SDL_BLENDMODE_NONE);
    SDL_Texture* at = src;
    if (in_w > 0 && in_h > 0 && (in_w != w || in_h != h)) {
        if (SDL_Texture* resized = Resize(src, in_w, in_h)) at = resized, w = in_w, h = in_h;
    }
    constexpr int kBlendAt = static_cast<int>(FxPass::kBlend);
    for (const FxStep& step : PlanFx(w, h, dst_w, dst_h, s)) {
        Uniforms u{};
        std::memcpy(u.c, step.c, sizeof u.c);
        std::memcpy(u.d, step.d, sizeof u.d);
        SDL_Texture* from = at;
        if (step.pass == FxPass::kEdges) SDL_SetTextureScaleMode(at, SDL_SCALEMODE_LINEAR);
        if (step.pass == FxPass::kWeights) from = targets_[0].texture;
        if (step.pass == FxPass::kBlend) {
            SDL_Texture* weights = targets_[1].texture;
            if (GpuOf(weights) != weights_of_) {
                if (states_[kBlendAt]) SDL_DestroyGPURenderState(states_[kBlendAt]);
                const SDL_GPUTextureSamplerBinding extra = {GpuOf(weights), sampler_};
                SDL_GPURenderStateCreateInfo state{};
                state.fragment_shader = shaders_[kBlendAt];
                state.num_sampler_bindings = 1;
                state.sampler_bindings = &extra;
                states_[kBlendAt] = SDL_CreateGPURenderState(renderer_, &state);
                weights_of_ = states_[kBlendAt] ? GpuOf(weights) : nullptr;
            }
            if (!states_[kBlendAt]) continue;
        }
        if (step.pass == FxPass::kColour) {
            SDL_SetGPURenderStateFragmentUniforms(states_[static_cast<int>(step.pass)], 1, step.matrix,
                                                  sizeof step.matrix);
        }
        SDL_Texture* made = Draw(step.pass, from, step.slot, step.w, step.h, u);
        if (!made) break;  // (the picture as far as it got)
        if (FxAdvances(step.pass)) at = made;
    }
    SDL_SetRenderTarget(renderer_, nullptr);
    return at;
}

}  // namespace linux_port
