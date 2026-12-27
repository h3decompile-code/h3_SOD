#pragma once
// HD Mod's scaling filters (hd_scale.h) as shaders of the Direct3D 11 output: every step a pixel shader made of the
// same text as the step on the processor.
#include "app/gpu_layout.h"
#include "app/hd_scale.h"
#include "app/win.h"

#include <d3d11.h>
#include <d3dcompiler.h>
#include <string>
#include <vector>
#include <wrl/client.h>

namespace app {

class GpuScale {
public:
    // `triangle`: a vertex shader covering the viewport with vertices 0 to 2.
    void Use(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11VertexShader* triangle, pD3DCompile compile);
    // `picture` of size `in` through HD's filter `filter` into `v` of `target`; false when a shader or a picture between
    // two steps cannot be made (Error says why).
    bool Draw(int filter, ID3D11ShaderResourceView* picture, Size in, ID3D11RenderTargetView* target, const Viewport& v);
    void Reset();
    const std::string& Error() const { return error_; }

private:
    static constexpr int kSteps = int(HdStep::kXbrz) + 1;
    struct Target {  // the picture between two steps
        Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
        Size size;
    };
    bool MakeStep(HdStep step);
    bool MakeTarget(Target& t, Size size);

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> triangle_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> params_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> steps_[kSteps];  // made when a filter first needs them
    std::vector<Target> targets_;
    pD3DCompile compile_ = nullptr;
    std::string error_;
};

// For the checks: a picture (0x00RRGGBB) through a filter on a device of its own, WARP (Windows' software one) or the
// hardware's; empty with `error` set when there is none.
std::vector<uint32_t> GpuScalePicture(bool warp, int filter, const std::vector<uint32_t>& picture, Size in, Size out, std::string& error);

}  // namespace app
