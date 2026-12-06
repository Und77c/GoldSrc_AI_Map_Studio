#include "brush_d3d11.h"
#include "walk_lighting.h"
#include <d3d11.h>
#include <wrl/client.h>
#include "brush_d3d11_ps.h"
#include "brush_d3d11_vs.h"
#include <array>
#include <cstring>
#include <limits>
#include <map>
#include <vector>

namespace gams {
using Microsoft::WRL::ComPtr;
namespace {
struct Constants {
    float view[16]{};
    float lensX{}, lensY{}, farClip{}, worldSpace{};
    float focalPixels{}, gridStep{}, uvGrid{}, masked{};
    float pickingColor[4]{}, modelTint{}, padding[3]{};
};
static_assert(sizeof(Constants) == 128);

struct Targets {
    QSize size;
    ComPtr<ID3D11Texture2D> color, depth, colorRead, depthRead, ids, idsRead;
    ComPtr<ID3D11RenderTargetView> rtv, idView;
    ComPtr<ID3D11DepthStencilView> dsv;
};
}

struct BrushD3d11::State {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11Buffer> constants, vertices, modelVertices;
    ComPtr<ID3D11DepthStencilState> depthTest;
    ComPtr<ID3D11RasterizerState> twoSided, frontOnly;
    ComPtr<ID3D11SamplerState> nearest, linear, lightSampler;
    std::map<unsigned, ComPtr<ID3D11ShaderResourceView>> textures;
    Constants params;
    Targets targets;
    QString adapter;
    unsigned nextId{1}, white{}, vertexCapacity{}, modelCapacity{};
    bool useLinear{};

    unsigned texture(int w, int h, DXGI_FORMAT format, const void* data, UINT pitch) {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w;
        desc.Height = h;
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = format;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA pixels{data, pitch, 0};
        ComPtr<ID3D11Texture2D> tex;
        ComPtr<ID3D11ShaderResourceView> srv;
        if (FAILED(device->CreateTexture2D(&desc, &pixels, &tex)) ||
            FAILED(device->CreateShaderResourceView(tex.Get(), nullptr, &srv))) return 0;
        auto id = nextId++;
        textures.emplace(id, std::move(srv));
        return id;
    }
    bool init() {
        const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &level, 1,
                                     D3D11_SDK_VERSION, &device, nullptr, &ctx))) return false;
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> gpu;
        DXGI_ADAPTER_DESC desc{};
        if (FAILED(device.As(&dxgi)) || FAILED(dxgi->GetAdapter(&gpu)) || FAILED(gpu->GetDesc(&desc))) return false;
        adapter = QString::fromWCharArray(desc.Description);
        if (FAILED(device->CreateVertexShader(brush_vs, sizeof(brush_vs), nullptr, &vs)) ||
            FAILED(device->CreatePixelShader(brush_ps, sizeof(brush_ps), nullptr, &ps))) return false;
        const D3D11_INPUT_ELEMENT_DESC inputs[]{
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(BrushGpuVertex, x), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(BrushGpuVertex, u), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(BrushGpuVertex, s), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(BrushGpuVertex, r), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(BrushGpuVertex, planeX), D3D11_INPUT_PER_VERTEX_DATA, 0}
        };
        if (FAILED(device->CreateInputLayout(inputs, UINT(std::size(inputs)), brush_vs, sizeof(brush_vs), &layout))) return false;
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth = sizeof(Constants);
        cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        if (FAILED(device->CreateBuffer(&cb, nullptr, &constants))) return false;
        D3D11_DEPTH_STENCIL_DESC z{};
        z.DepthEnable = TRUE;
        z.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        z.DepthFunc = D3D11_COMPARISON_GREATER;
        if (FAILED(device->CreateDepthStencilState(&z, &depthTest))) return false;
        D3D11_RASTERIZER_DESC rs{};
        rs.FillMode = D3D11_FILL_SOLID;
        rs.DepthClipEnable = TRUE;
        rs.CullMode = D3D11_CULL_NONE;
        if (FAILED(device->CreateRasterizerState(&rs, &twoSided))) return false;
        rs.CullMode = D3D11_CULL_BACK;
        if (FAILED(device->CreateRasterizerState(&rs, &frontOnly))) return false;
        D3D11_SAMPLER_DESC sampler{};
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
        sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
        sampler.MaxAnisotropy = 1;
        if (FAILED(device->CreateSamplerState(&sampler, &nearest))) return false;
        sampler.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        if (FAILED(device->CreateSamplerState(&sampler, &linear))) return false;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        if (FAILED(device->CreateSamplerState(&sampler, &lightSampler))) return false;
        const unsigned pixel = 0xffffffff;
        white = texture(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, &pixel, 4);
        return white != 0;
    }
    bool resize(QSize size) {
        if (size == targets.size) return true;
        Targets next;
        next.size = size;
        D3D11_TEXTURE2D_DESC t{};
        t.Width = size.width();
        t.Height = size.height();
        t.MipLevels = t.ArraySize = t.SampleDesc.Count = 1;
        auto pair = [&](DXGI_FORMAT format, UINT bind, ComPtr<ID3D11Texture2D>& target, ComPtr<ID3D11Texture2D>& read) {
            t.Format = format;
            t.BindFlags = bind;
            t.Usage = D3D11_USAGE_DEFAULT;
            t.CPUAccessFlags = 0;
            if (FAILED(device->CreateTexture2D(&t, nullptr, &target))) return false;
            t.BindFlags = 0;
            t.Usage = D3D11_USAGE_STAGING;
            t.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            return SUCCEEDED(device->CreateTexture2D(&t, nullptr, &read));
        };
        D3D11_DEPTH_STENCIL_VIEW_DESC dsv{};
        dsv.Format = DXGI_FORMAT_D32_FLOAT;
        dsv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        if (!pair(DXGI_FORMAT_B8G8R8A8_UNORM, D3D11_BIND_RENDER_TARGET, next.color, next.colorRead) ||
            !pair(DXGI_FORMAT_R32_TYPELESS, D3D11_BIND_DEPTH_STENCIL, next.depth, next.depthRead) ||
            FAILED(device->CreateRenderTargetView(next.color.Get(), nullptr, &next.rtv)) ||
            FAILED(device->CreateDepthStencilView(next.depth.Get(), &dsv, &next.dsv))) return false;
        targets = std::move(next);
        return true;
    }
    bool upload(std::span<const BrushGpuVertex> data, bool cacheGeometry, ComPtr<ID3D11Buffer>& dest, unsigned& capacity) {
        if (data.empty()) return true;
        if (data.size_bytes() > std::numeric_limits<UINT>::max()) return false;
        const UINT bytes = UINT(data.size_bytes());
        if (bytes > capacity || (cacheGeometry && bytes != capacity)) {
            D3D11_BUFFER_DESC desc{};
            desc.ByteWidth = bytes;
            desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            desc.Usage = D3D11_USAGE_DYNAMIC;
            if (FAILED(device->CreateBuffer(&desc, nullptr, dest.ReleaseAndGetAddressOf()))) return false;
            capacity = bytes;
        }
        D3D11_MAPPED_SUBRESOURCE map{};
        if (FAILED(ctx->Map(dest.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return false;
        std::memcpy(map.pData, data.data(), bytes);
        ctx->Unmap(dest.Get(), 0);
        return true;
    }
    bool read(ID3D11Texture2D* staging, uchar* dest, qsizetype stride) {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(ctx->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) return false;
        const auto* src = static_cast<const uchar*>(mapped.pData);
        for (int y = 0; y < targets.size.height(); ++y)
            std::memcpy(dest + stride * y, src + qsizetype(mapped.RowPitch) * y, size_t(targets.size.width()) * 4);
        ctx->Unmap(staging, 0);
        return true;
    }
};

BrushD3d11::BrushD3d11() : state(std::make_unique<State>()) {}
BrushD3d11::~BrushD3d11() = default;
QString BrushD3d11::deviceName() const { return QStringLiteral("Direct3D 11 · ") + state->adapter; }
bool BrushD3d11::begin(QSize size, float focal, bool filter, bool masked, int gridStep, bool uvGrid) {
    auto& s = *state;
    if ((!s.device && !s.init()) || size.isEmpty() || !s.resize(size)) return false;
    s.params = {};
    s.params.lensX = 2 * focal;
    s.params.lensY = 2 * focal * size.width() / size.height();
    s.params.focalPixels = focal * size.width();
    s.params.gridStep = float(gridStep);
    s.params.uvGrid = uvGrid;
    s.params.masked = masked;
    s.useLinear = filter;
    return true;
}
void BrushD3d11::setWorld(const QMatrix4x4& view, float farClip) {
    view.copyDataTo(state->params.view);
    state->params.farClip = farClip;
    state->params.worldSpace = 1;
}
unsigned BrushD3d11::colorTexture(const QImage& rgba) {
    return state->texture(rgba.width(), rgba.height(), DXGI_FORMAT_R8G8B8A8_UNORM, rgba.constBits(), UINT(rgba.bytesPerLine()));
}
unsigned BrushD3d11::lightTexture(const WalkLightmap& light) {
    std::vector<std::array<float, 4>> values;
    values.reserve(light.colors.size());
    for (const auto& c : light.colors) values.push_back({c.x(), c.y(), c.z(), 1});
    return state->texture(light.width, light.height, DXGI_FORMAT_R32G32B32A32_FLOAT, values.data(), light.width * 16);
}
void BrushD3d11::releaseTexture(unsigned id) { state->textures.erase(id); }
bool BrushD3d11::render(std::span<const BrushGpuVertex> vertices, std::span<const BrushGpuBatch> batches,
                        WalkGpu::BrushPass pass, const ModelGpuFrame& models, float modelFarClip,
                        QImage& image, QList<float>& depth, QImage* pointIds) {
    auto& s = *state;
    if (pass != WalkGpu::BrushPass::Reuse && !s.upload(vertices, pass == WalkGpu::BrushPass::Upload, s.vertices, s.vertexCapacity)) return false;
    auto* ctx = s.ctx.Get();
    ctx->UpdateSubresource(s.constants.Get(), 0, nullptr, &s.params, 0, 0);
    ctx->VSSetShader(s.vs.Get(), nullptr, 0);
    ctx->PSSetShader(s.ps.Get(), nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, s.constants.GetAddressOf());
    ctx->PSSetConstantBuffers(0, 1, s.constants.GetAddressOf());
    ID3D11SamplerState* samplers[]{s.useLinear ? s.linear.Get() : s.nearest.Get(), s.lightSampler.Get()};
    ctx->PSSetSamplers(0, 2, samplers);
    const UINT stride = sizeof(BrushGpuVertex), offset = 0;
    ctx->IASetInputLayout(s.layout.Get());
    ctx->IASetVertexBuffers(0, 1, s.vertices.GetAddressOf(), &stride, &offset);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    auto& t = s.targets;
    D3D11_VIEWPORT viewport{0, 0, float(t.size.width()), float(t.size.height()), 0, 1};
    ctx->RSSetViewports(1, &viewport);
    ctx->RSSetState(s.params.worldSpace ? s.frontOnly.Get() : s.twoSided.Get());
    ctx->OMSetRenderTargets(1, t.rtv.GetAddressOf(), t.dsv.Get());
    ctx->OMSetDepthStencilState(s.depthTest.Get(), 0);
    const float clear[]{28 / 255.f, 34 / 255.f, 41 / 255.f, 1};
    ctx->ClearRenderTargetView(t.rtv.Get(), clear);
    ctx->ClearDepthStencilView(t.dsv.Get(), D3D11_CLEAR_DEPTH, 0, 0);
    auto drawBatch = [&](const BrushGpuBatch& batch) {
        const auto diffuse = s.textures.find(batch.diffuse ? batch.diffuse : s.white);
        const auto light = s.textures.find(batch.light ? batch.light : s.white);
        if (diffuse == s.textures.end() || light == s.textures.end()) return false;
        ID3D11ShaderResourceView* views[]{diffuse->second.Get(), light->second.Get()};
        ctx->PSSetShaderResources(0, 2, views);
        ctx->Draw(batch.count, batch.first);
        return true;
    };
    for (const auto& batch : batches)
        if (!drawBatch(batch)) return false;
    if (!models.draws.empty()) {
        if (!s.upload(models.vertices, false, s.modelVertices, s.modelCapacity)) return false;
        if (pointIds) {
            if (!t.idView) {
                D3D11_TEXTURE2D_DESC desc;
                t.color->GetDesc(&desc);
                if (FAILED(s.device->CreateTexture2D(&desc, nullptr, t.ids.ReleaseAndGetAddressOf())) ||
                    FAILED(s.device->CreateRenderTargetView(t.ids.Get(), nullptr, t.idView.ReleaseAndGetAddressOf()))) return false;
                t.colorRead->GetDesc(&desc);
                if (FAILED(s.device->CreateTexture2D(&desc, nullptr, t.idsRead.ReleaseAndGetAddressOf()))) return false;
            }
            ID3D11RenderTargetView* targets[]{t.rtv.Get(), t.idView.Get()};
            ctx->OMSetRenderTargets(2, targets, t.dsv.Get());
            const float zero[4]{};
            ctx->ClearRenderTargetView(t.idView.Get(), zero);
        }
        ctx->IASetVertexBuffers(0, 1, s.modelVertices.GetAddressOf(), &stride, &offset);
        ctx->RSSetState(s.twoSided.Get());
        auto params = s.params;
        params.worldSpace = 1;
        params.farClip = modelFarClip;
        params.gridStep = params.uvGrid = 0;
        for (const auto& draw : models.draws) {
            draw.view.copyDataTo(params.view);
            for (int i = 0; i < 4; ++i) params.pickingColor[i] = draw.pickingColor[i];
            params.modelTint = draw.selectionTint;
            ctx->UpdateSubresource(s.constants.Get(), 0, nullptr, &params, 0, 0);
            for (int i = draw.firstBatch; i < draw.endBatch; ++i)
                if (!drawBatch(models.batches[i])) return false;
        }
    }
    ctx->OMSetRenderTargets(0, nullptr, nullptr);
    ctx->CopyResource(t.colorRead.Get(), t.color.Get());
    ctx->CopyResource(t.depthRead.Get(), t.depth.Get());
    if (pointIds && !models.draws.empty()) {
        ctx->CopyResource(t.idsRead.Get(), t.ids.Get());
        if (!s.read(t.idsRead.Get(), pointIds->bits(), pointIds->bytesPerLine())) return false;
    }
    auto* pixels = image.bits();
    return s.read(t.colorRead.Get(), pixels, image.bytesPerLine()) &&
           s.read(t.depthRead.Get(), reinterpret_cast<uchar*>(depth.data()), qsizetype(t.size.width()) * sizeof(float));
}
}
