#include "app/gpu_scale.h"

#include <iterator>

using Microsoft::WRL::ComPtr;

namespace app {

namespace {

// The steps of hd_scale_stages.inc, each a pixel shader. A step writes the pixel its position (less
// the picture's corner in the target) names, so its numbers are those of the step on the processor.
#define H3_SHARED(...) #__VA_ARGS__ "\n"
const char kShader[] = R"(
cbuffer Step : register(b0) { int inW, inH, outW, outH, gain, shift, centre, side, left, top, keepLastRow, keepLastColumn; };
Texture2D surface : register(t0);
int3 In(int x, int y) {
    if (x < 0 || y < 0 || x >= inW || y >= inH) return int3(0, 0, 0);
    return int3(surface.Load(int3(x, y, 0)).rgb * 255.0 + 0.5);
}
int Brightness(int3 c) {
    precise float y = dot(float3(c), float3(0.2627, 0.678, 0.0593));
    precise float cb = (c.b - y) * 0.5315190815350271;
    precise float cr = (c.r - y) * 0.6781500067815001;
    precise float size = sqrt(y * y + cb * cb + cr * cr);
    return int(size * 394758.0);
}
bool Same(int3 a, int3 b) { return all(a == b); }
)"
#include "app/hd_scale_stages.inc"
R"(
float4 drawStep(float4 pos : SV_Position) : SV_Target {
    int x = int(pos.x) - left;
    int y = int(pos.y) - top;
    int3 c = (keepLastRow != 0 && y == outH - 1) || (keepLastColumn != 0 && x == outW - 1) ? In(x, y) : STEP(x, y);
    return float4(c / 255.0, 1);
}
)";
#undef H3_SHARED

// STEP's value for each HdStep, in its order.
constexpr const char* kStepNames[] = {"Nearest", "Bilinear", "Sharpen", "SharpenTwice", "Unsharp", "Scale2x", "SmoothSai", "Xbrz"};

struct Params {
    int inW, inH, outW, outH, gain, shift, centre, side, left, top, keepLastRow, keepLastColumn;
};

const char kTriangle[] = "float4 vs(uint id : SV_VertexID) : SV_Position { return float4((id << 1 & 2) * 2.0 - 1, 1 - (id & 2) * 2.0, 0, 1); }";

D3D11_TEXTURE2D_DESC Colours(Size size, UINT bind) {
    D3D11_TEXTURE2D_DESC td{};
    td.Width = UINT(size.w);
    td.Height = UINT(size.h);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.BindFlags = bind;
    return td;
}

}  // namespace

void GpuScale::Use(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11VertexShader* triangle, pD3DCompile compile) {
    Reset();
    device_ = device, context_ = context, triangle_ = triangle, compile_ = compile;
}

void GpuScale::Reset() {
    for (auto& s : steps_) s.Reset();
    targets_.clear();
    params_.Reset(), triangle_.Reset(), context_.Reset(), device_.Reset();
}

bool GpuScale::MakeStep(HdStep step) {
    ComPtr<ID3D11PixelShader>& shader = steps_[int(step)];
    if (shader) return true;
    const D3D_SHADER_MACRO macros[] = {{"STEP", kStepNames[int(step)]}, {nullptr, nullptr}};
    ComPtr<ID3DBlob> code, errors;
    if (FAILED(compile_(kShader, sizeof kShader - 1, "hd_scale", macros, nullptr, "drawStep", "ps_4_0", 0, 0, &code, &errors))) {
        error_ = std::string("the shader ") + kStepNames[int(step)] + ": ";
        if (errors) error_.append(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
        return false;
    }
    if (SUCCEEDED(device_->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader))) return true;
    return error_ = std::string("the shader ") + kStepNames[int(step)], false;
}

bool GpuScale::MakeTarget(Target& t, Size size) {
    if (t.tex && t.size == size) return true;
    t = {};
    const D3D11_TEXTURE2D_DESC td = Colours(size, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
    if (FAILED(device_->CreateTexture2D(&td, nullptr, &t.tex)) || FAILED(device_->CreateRenderTargetView(t.tex.Get(), nullptr, &t.rtv)) ||
        FAILED(device_->CreateShaderResourceView(t.tex.Get(), nullptr, &t.srv)))
        return error_ = "a picture of " + SizeText(size), false;
    t.size = size;
    return true;
}

bool GpuScale::Draw(int filter, ID3D11ShaderResourceView* picture, Size in, ID3D11RenderTargetView* target, const Viewport& v) {
    if (!params_) {
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = sizeof(Params);
        bd.Usage = D3D11_USAGE_DEFAULT;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        if (FAILED(device_->CreateBuffer(&bd, nullptr, &params_))) return error_ = "constant buffer", false;
    }
    const std::vector<HdStage>& stages = HdStages(filter);
    if (targets_.size() < stages.size()) targets_.resize(stages.size());
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->IASetInputLayout(nullptr);
    context_->VSSetShader(triangle_.Get(), nullptr, 0);
    context_->PSSetConstantBuffers(0, 1, params_.GetAddressOf());
    ID3D11ShaderResourceView* const none = nullptr;
    for (size_t i = 0; i < stages.size(); ++i) {
        const HdStage& s = stages[i];
        const bool last = i + 1 == stages.size();
        const Size to = HdStageSize(s, in, {v.w, v.h});
        if (!MakeStep(s.step) || (!last && !MakeTarget(targets_[i], to))) return false;
        const Params p{in.w, in.h, to.w, to.h, s.gain, s.shift, s.centre, s.side, last ? v.x : 0, last ? v.y : 0, s.keepLastRow, s.keepLastColumn};
        context_->UpdateSubresource(params_.Get(), 0, nullptr, &p, 0, 0);
        context_->PSSetShaderResources(0, 1, &none);
        ID3D11RenderTargetView* const into = last ? target : targets_[i].rtv.Get();
        context_->OMSetRenderTargets(1, &into, nullptr);
        const D3D11_VIEWPORT vp{float(p.left), float(p.top), float(to.w), float(to.h), 0, 1};
        context_->RSSetViewports(1, &vp);
        context_->PSSetShader(steps_[int(s.step)].Get(), nullptr, 0);
        context_->PSSetShaderResources(0, 1, &picture);
        context_->Draw(3, 0);
        picture = targets_[i].srv.Get();
        in = to;
    }
    context_->PSSetShaderResources(0, 1, &none);
    return true;
}

std::vector<uint32_t> GpuScalePicture(bool warp, int filter, const std::vector<uint32_t>& picture, Size in, Size out, std::string& error) {
    const auto failed = [&](const char* why) { return error = why, std::vector<uint32_t>(); };
    const HMODULE d3d11 = LoadLibraryA("d3d11.dll"), compiler = LoadLibraryA("d3dcompiler_47.dll");  // kept: a check's process
    if (!d3d11 || !compiler) return failed("no Direct3D 11");
    const auto create = reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(d3d11, "D3D11CreateDevice"));
    const auto compile = reinterpret_cast<pD3DCompile>(GetProcAddress(compiler, "D3DCompile"));
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_10_0;
    if (FAILED(create(nullptr, warp ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device,
                      nullptr, &context)))
        return failed("no device");
    ComPtr<ID3DBlob> code;
    ComPtr<ID3D11VertexShader> triangle;
    if (FAILED(compile(kTriangle, sizeof kTriangle - 1, "triangle", nullptr, nullptr, "vs", "vs_4_0", 0, 0, &code, nullptr)) ||
        FAILED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &triangle)))
        return failed("the vertex shader");
    ComPtr<ID3D11Texture2D> from, to, copy;
    ComPtr<ID3D11ShaderResourceView> srv;
    ComPtr<ID3D11RenderTargetView> rtv;
    const D3D11_TEXTURE2D_DESC fromDesc = Colours(in, D3D11_BIND_SHADER_RESOURCE), toDesc = Colours(out, D3D11_BIND_RENDER_TARGET);
    D3D11_TEXTURE2D_DESC copyDesc = Colours(out, 0);
    copyDesc.Usage = D3D11_USAGE_STAGING;
    copyDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    const D3D11_SUBRESOURCE_DATA pixels{picture.data(), UINT(in.w * 4), 0};
    if (FAILED(device->CreateTexture2D(&fromDesc, &pixels, &from)) || FAILED(device->CreateTexture2D(&toDesc, nullptr, &to)) ||
        FAILED(device->CreateTexture2D(&copyDesc, nullptr, &copy)) || FAILED(device->CreateShaderResourceView(from.Get(), nullptr, &srv)) ||
        FAILED(device->CreateRenderTargetView(to.Get(), nullptr, &rtv)))
        return failed("the pictures");
    GpuScale scale;
    scale.Use(device.Get(), context.Get(), triangle.Get(), compile);
    if (!scale.Draw(filter, srv.Get(), in, rtv.Get(), {0, 0, out.w, out.h})) return failed(scale.Error().c_str());
    context->CopyResource(copy.Get(), to.Get());
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &m))) return failed("reading the picture back");
    std::vector<uint32_t> result;
    for (int y = 0; y < out.h; ++y) {
        const uint32_t* const row = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(m.pData) + size_t(y) * m.RowPitch);
        for (int x = 0; x < out.w; ++x) result.push_back(row[x] & 0xffffff);
    }
    context->Unmap(copy.Get(), 0);
    return result;
}

}  // namespace app
