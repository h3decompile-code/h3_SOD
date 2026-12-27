#include "app/gpu_output.h"

#include "app/gpu_scale.h"
#include "app/win.h"

#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_5.h>
#include <wrl/client.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <utility>
#include <iterator>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace app {

namespace {

// One full-window triangle; the pixel shader samples the surface, with the "sharp" remap of the texel coordinate
// (nearest inside a texel, a blend one output pixel wide at its border) when `sharp` is set.
const char kShader[] = R"(
cbuffer Params : register(b0) { float2 texSize; float2 outSize; float sharp; float3 pad; };
Texture2D surface : register(t0);
SamplerState samp : register(s0);
struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
V vs(uint id : SV_VertexID) {
    V o;
    float2 p = float2((id << 1) & 2, id & 2);
    o.uv = p;
    o.pos = float4(p * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
float4 ps(V i) : SV_Target {
    float2 uv = i.uv;
    if (sharp > 0.5) {
        float2 scale = max(outSize / texSize, 1.0);
        float2 texel = uv * texSize;
        float2 base = floor(texel);
        float2 d = frac(texel) - 0.5;
        float2 region = 0.5 - 0.5 / scale;
        float2 f = (d - clamp(d, -region, region)) * scale + 0.5;
        uv = (base + f) / texSize;
    }
    return float4(surface.Sample(samp, uv).rgb, 1);
}
)";

struct Params {
    float texW, texH, outW, outH, sharp, pad[3];
};

}  // namespace

struct GpuOutput::Impl {
    HWND hwnd = nullptr;
    OutputSettings settings;
    HMODULE d3d11 = nullptr, compiler = nullptr;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDXGISwapChain1> swap;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11SamplerState> point, linear;
    ComPtr<ID3D11Buffer> params;
    GpuScale hdScale;
    bool hdFailed = false;  // a part of HD's filters could not be made: the sharp filter in their place
    std::string filterError;
    ComPtr<ID3D11Texture2D> tex;
    ComPtr<ID3D11ShaderResourceView> srv;
    int texW = 0, texH = 0;
    int clientW = 0, clientH = 0;
    bool resizeTold = false;
    UINT swapFlags = 0;
    bool flip = false, tearing = false, warp = false;
    HANDLE waitable = nullptr;
    bool pending = false;  // a frame uploaded but not presented yet
    bool room = false;     // the latency object has said so, and no picture was given since

    ~Impl() {
        if (waitable) CloseHandle(waitable);
        if (ctx) ctx->ClearState();
        hdScale.Reset();
        rtv.Reset(), srv.Reset(), tex.Reset(), params.Reset(), point.Reset(), linear.Reset(), ps.Reset(), vs.Reset();
        swap.Reset(), ctx.Reset(), device.Reset();
        if (compiler) FreeLibrary(compiler);
        if (d3d11) FreeLibrary(d3d11);
    }

    bool MakeTargets() {
        ComPtr<ID3D11Texture2D> back;
        if (FAILED(swap->GetBuffer(0, IID_PPV_ARGS(&back)))) return false;
        return SUCCEEDED(device->CreateRenderTargetView(back.Get(), nullptr, &rtv));
    }

    bool CanPresent() {
        if (!waitable || !settings.vsync) return true;
        room = room || WaitForSingleObject(waitable, 0) == WAIT_OBJECT_0;
        return room;
    }

    void Draw() {
        Render();
        if (!rtv) return;
        UINT interval = settings.vsync ? 1 : 0;
        // Borderless fullscreen is still a window: with vsync off the flip model may tear there too.
        const UINT flags = (!settings.vsync && tearing) ? DXGI_PRESENT_ALLOW_TEARING : 0;
        swap->Present(interval, flags);
        pending = room = false;
    }

    // The buffer of the window's size: a change that did not work out is tried again with every picture.
    void Follow() {
        RECT rc{};
        if (IsIconic(hwnd) || !GetClientRect(hwnd, &rc) || rc.right <= 0 || rc.bottom <= 0) return;
        if (rtv && rc.right == clientW && rc.bottom == clientH) return;
        ctx->OMSetRenderTargets(0, nullptr, nullptr);
        rtv.Reset();
        ctx->ClearState();
        ctx->Flush();
        const HRESULT hr = swap->ResizeBuffers(0, UINT(rc.right), UINT(rc.bottom), DXGI_FORMAT_UNKNOWN, swapFlags);
        if (SUCCEEDED(hr)) clientW = rc.right, clientH = rc.bottom;
        if (FAILED(hr) && !std::exchange(resizeTold, true)) {
            constexpr size_t kCodeText = 16;  // "0x" and eight digits
            char code[kCodeText];
            std::snprintf(code, sizeof code, "0x%08lx", static_cast<unsigned long>(hr));
            filterError = "output: the swap chain does not take the window's size " + SizeText({int(rc.right), int(rc.bottom)}) + " (" + code + ")";
        }
        MakeTargets();
    }

    void Render() {
        Follow();
        if (!rtv) return;
        const float black[4] = {0, 0, 0, 1};
        ctx->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
        ctx->ClearRenderTargetView(rtv.Get(), black);
        if (srv) {
            const Viewport v = FitViewport(clientW, clientH, texW, texH);
            // HD copies a picture of the window's own size.
            const bool hd = IsHdFilter(settings.filter) && (v.w != texW || v.h != texH);
            if (hd && !hdFailed) {
                hdFailed = !hdScale.Draw(HdFilterNumber(settings.filter), srv.Get(), {texW, texH}, rtv.Get(), v);
                if (hdFailed) filterError = "HD's filter: " + hdScale.Error();
            }
            if (!hd || hdFailed) DrawOwn(v);
        }
    }

    // Our own filters.
    void DrawOwn(const Viewport& v) {
        ctx->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
        D3D11_VIEWPORT vp{float(v.x), float(v.y), float(v.w), float(v.h), 0, 1};
        ctx->RSSetViewports(1, &vp);
        Params p{float(texW), float(texH), float(v.w), float(v.h),
                 settings.filter >= OutputFilter::kSharp ? 1.0f : 0.0f, {0, 0, 0}};
        ctx->UpdateSubresource(params.Get(), 0, nullptr, &p, 0, 0);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->IASetInputLayout(nullptr);
        ctx->VSSetShader(vs.Get(), nullptr, 0);
        ctx->PSSetShader(ps.Get(), nullptr, 0);
        ctx->PSSetConstantBuffers(0, 1, params.GetAddressOf());
        ctx->PSSetShaderResources(0, 1, srv.GetAddressOf());
        ID3D11SamplerState* s = settings.filter == OutputFilter::kNearest ? point.Get() : linear.Get();
        ctx->PSSetSamplers(0, 1, &s);
        ctx->Draw(3, 0);
    }

    bool Upload(const void* pixels, int width, int height, int pitch, SurfaceFormat format) {
        if (!tex || width != texW || height != texH) {
            srv.Reset(), tex.Reset();
            D3D11_TEXTURE2D_DESC td{};
            td.Width = UINT(width);
            td.Height = UINT(height);
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DYNAMIC;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED(device->CreateTexture2D(&td, nullptr, &tex))) return false;
            if (FAILED(device->CreateShaderResourceView(tex.Get(), nullptr, &srv))) return false;
            texW = width, texH = height;
        }
        D3D11_MAPPED_SUBRESOURCE m;
        if (FAILED(ctx->Map(tex.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return false;
        const uint8_t* src = static_cast<const uint8_t*>(pixels);
        uint8_t* dst = static_cast<uint8_t*>(m.pData);
        for (int y = 0; y < height; ++y)
            ConvertRow(src + size_t(y) * size_t(pitch), format, width,
                       reinterpret_cast<uint32_t*>(dst + size_t(y) * m.RowPitch));
        ctx->Unmap(tex.Get(), 0);
        return true;
    }
};

OutputArgs ReadOutputIni(const std::string& path) {
    OutputArgs a;
    std::error_code ec;
    const std::string full = std::filesystem::absolute(path, ec).string();  // a bare name would mean the Windows folder
    if (ec || !std::filesystem::exists(full, ec)) return a;
    auto get = [&](const char* key) {
        char buf[64] = {};
        GetPrivateProfileStringA("Output", key, "", buf, sizeof buf, full.c_str());
        return std::string(buf);
    };
    a.mode = get("Mode");
    a.filter = get("Filter");
    a.fullscreen = get("Fullscreen");
    a.display = get("Display");
    a.lastFullscreen = get("LastFullscreen");
    a.resolution = get("Resolution");
    a.windowSize = get("WindowSize");
    a.windowScale = get("WindowScale");
    a.fullScale = get("FullScale");
    a.colorDepth = get("ColorDepth");
    a.vsync = get("VSync");
    a.systemCursor = get("SystemCursor");
    a.darkTransitions = get("DarkTransitions");
    a.fps = get("Fps");
    return a;
}

GpuOutput::GpuOutput() : d_(std::make_unique<Impl>()) {}
GpuOutput::~GpuOutput() = default;

bool GpuOutput::Create(void* hwnd, const OutputSettings& settings, std::string& error) {
    Impl& d = *d_;
    d.hwnd = static_cast<HWND>(hwnd);
    d.settings = settings;
    d.d3d11 = LoadLibraryA("d3d11.dll");
    if (!d.d3d11) return error = "d3d11.dll not found", false;
    auto create = reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(d.d3d11, "D3D11CreateDevice"));
    if (!create) return error = "D3D11CreateDevice not found", false;
    d.compiler = LoadLibraryA("d3dcompiler_47.dll");
    if (!d.compiler) return error = "d3dcompiler_47.dll not found", false;
    auto compile = reinterpret_cast<pD3DCompile>(GetProcAddress(d.compiler, "D3DCompile"));
    if (!compile) return error = "D3DCompile not found", false;

    // The device: the hardware adapter, else WARP (Windows' software rasteriser).
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    HRESULT hr = E_FAIL;
    for (D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
        hr = create(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, UINT(std::size(levels)),
                    D3D11_SDK_VERSION, &d.device, nullptr, &d.ctx);
        if (SUCCEEDED(hr)) {
            d.warp = type == D3D_DRIVER_TYPE_WARP;
            break;
        }
    }
    if (FAILED(hr)) return error = "no Direct3D 11 device (feature level 10.0 or later)", false;

    ComPtr<IDXGIDevice> dxgiDevice;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    if (FAILED(d.device.As(&dxgiDevice)) || FAILED(dxgiDevice->GetAdapter(&adapter)) ||
        FAILED(adapter->GetParent(IID_PPV_ARGS(&factory))))
        return error = "no DXGI 1.2 factory", false;
    ComPtr<IDXGIFactory5> factory5;
    if (SUCCEEDED(factory.As(&factory5))) {
        BOOL allow = FALSE;
        if (SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow, sizeof allow)))
            d.tearing = allow != FALSE;
    }

    RECT rc;
    GetClientRect(d.hwnd, &rc);
    d.clientW = rc.right - rc.left, d.clientH = rc.bottom - rc.top;
    // The swap chain: flip model with the frame-latency object (Windows 8.1+), else the legacy blt model.
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = UINT(d.clientW > 0 ? d.clientW : 1);
    sd.Height = UINT(d.clientH > 0 ? d.clientH : 1);
    sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT |
               (d.tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0);
    hr = factory->CreateSwapChainForHwnd(d.device.Get(), d.hwnd, &sd, nullptr, nullptr, &d.swap);
    if (FAILED(hr)) {
        d.tearing = false;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        sd.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        hr = factory->CreateSwapChainForHwnd(d.device.Get(), d.hwnd, &sd, nullptr, nullptr, &d.swap);
    }
    if (FAILED(hr)) {
        sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        sd.BufferCount = 1;
        sd.Flags = 0;
        hr = factory->CreateSwapChainForHwnd(d.device.Get(), d.hwnd, &sd, nullptr, nullptr, &d.swap);
    }
    if (FAILED(hr)) return error = "no swap chain for the window", false;
    d.swapFlags = sd.Flags;
    d.flip = sd.SwapEffect != DXGI_SWAP_EFFECT_DISCARD;
    // The platform handles Alt+Enter itself (borderless fullscreen, not DXGI's exclusive mode).
    factory->MakeWindowAssociation(d.hwnd, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
    ComPtr<IDXGISwapChain2> swap2;
    if ((d.swapFlags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT) && SUCCEEDED(d.swap.As(&swap2))) {
        swap2->SetMaximumFrameLatency(1);
        d.waitable = swap2->GetFrameLatencyWaitableObject();
    }
    if (!d.MakeTargets()) return error = "no render target", false;

    // The shaders and the fixed state.
    ComPtr<ID3DBlob> vsCode, psCode, errors;
    if (FAILED(compile(kShader, sizeof kShader - 1, "gpu_output", nullptr, nullptr, "vs", "vs_4_0", 0, 0, &vsCode,
                       &errors)) ||
        FAILED(compile(kShader, sizeof kShader - 1, "gpu_output", nullptr, nullptr, "ps", "ps_4_0", 0, 0, &psCode,
                       &errors))) {
        error = "shader: ";
        if (errors) error.append(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
        return false;
    }
    if (FAILED(d.device->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(), nullptr, &d.vs)) ||
        FAILED(d.device->CreatePixelShader(psCode->GetBufferPointer(), psCode->GetBufferSize(), nullptr, &d.ps)))
        return error = "shader objects", false;
    D3D11_SAMPLER_DESC smp{};
    smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    smp.MaxLOD = D3D11_FLOAT32_MAX;
    smp.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    if (FAILED(d.device->CreateSamplerState(&smp, &d.point))) return error = "sampler", false;
    smp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    if (FAILED(d.device->CreateSamplerState(&smp, &d.linear))) return error = "sampler", false;
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = sizeof(Params);
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(d.device->CreateBuffer(&bd, nullptr, &d.params))) return error = "constant buffer", false;
    d.hdScale.Use(d.device.Get(), d.ctx.Get(), d.vs.Get(), compile);
    return true;
}

std::string GpuOutput::TakeFilterError() { return std::exchange(d_->filterError, {}); }

std::string GpuOutput::Info() const {
    const Impl& d = *d_;
    std::string s = d.warp ? "WARP" : "hardware";
    s += d.flip ? ", flip model" : ", blt model";
    if (d.waitable) s += ", latency object";
    if (d.tearing) s += ", tearing allowed";
    return s;
}

void GpuOutput::Present(const void* pixels, int width, int height, int pitch, SurfaceFormat format) {
    Impl& d = *d_;
    if (!d.device || width <= 0 || height <= 0) return;
    if (!d.Upload(pixels, width, height, pitch, format)) return;
    d.pending = true;
    if (d.CanPresent()) d.Draw();
}

void GpuOutput::Flush() {
    Impl& d = *d_;
    if (d.pending && d.CanPresent()) d.Draw();
}

bool GpuOutput::Waits() const { return d_->pending; }
bool GpuOutput::HasRoom() { return d_->CanPresent(); }

void GpuOutput::Redraw() {
    Impl& d = *d_;
    if (!d.device) return;
    // Out of the pacing: a short wait for room keeps the latency object's count in step.
    if (!d.CanPresent()) WaitForSingleObject(d.waitable, 100);
    d.Draw();
}

void GpuOutput::Resize(int clientW, int clientH) {
    Impl& d = *d_;
    if (!d.swap || clientW <= 0 || clientH <= 0) return;
    if (clientW == d.clientW && clientH == d.clientH) return;
    Redraw();
}

bool GpuOutput::ReadBack(std::vector<uint32_t>& pixels, Size& size) {
    Impl& d = *d_;
    if (!d.device || !d.srv) return false;
    d.Render();
    ComPtr<ID3D11Texture2D> back, copy;
    if (!d.rtv || FAILED(d.swap->GetBuffer(0, IID_PPV_ARGS(&back)))) return false;
    D3D11_TEXTURE2D_DESC td{};
    back->GetDesc(&td);
    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = td.MiscFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(d.device->CreateTexture2D(&td, nullptr, &copy))) return false;
    d.ctx->CopyResource(copy.Get(), back.Get());
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(d.ctx->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &m))) return false;
    size = {int(td.Width), int(td.Height)};
    pixels.resize(size_t(td.Width) * td.Height);
    constexpr uint32_t kColour = 0xffffff;
    for (UINT y = 0; y < td.Height; ++y) {
        const auto* row = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(m.pData) + size_t(y) * m.RowPitch);
        for (UINT x = 0; x < td.Width; ++x) pixels[size_t(y) * td.Width + x] = row[x] & kColour;
    }
    d.ctx->Unmap(copy.Get(), 0);
    return true;
}

void GpuOutput::SetFilter(OutputFilter f) {
    d_->settings.filter = f;
    Redraw();
}
void GpuOutput::SetVsync(bool on) { d_->settings.vsync = on; }

Viewport GpuOutput::View() const {
    const Impl& d = *d_;
    return FitViewport(d.clientW, d.clientH, d.texW, d.texH);
}
int GpuOutput::SurfaceWidth() const { return d_->texW; }
int GpuOutput::SurfaceHeight() const { return d_->texH; }

}  // namespace app
