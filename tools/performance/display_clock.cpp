// Standalone QA desktop sampler. No linkage with either editor.
#define NOMINMAX
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <string>
#include <vector>
#include <windows.h>
#include <dwmapi.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
int main(int argc, char **argv) {
    if (argc != 7)
        return 1;
    int left = atoi(argv[1]), top = atoi(argv[2]), width = atoi(argv[3]), height = atoi(argv[4]);
    RECT region = {left, top, left + width, top + height};
    FILE *output = fopen(argv[6], "w");
    if (!output)
        return 2;
    FILE *stripFile = fopen((std::string(argv[6]) + ".bgra").c_str(), "wb");
    if (!stripFile)
        return 2;
    setvbuf(stripFile, nullptr, _IOFBF, 1024 * 1024);
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
        return 3;
    ComPtr<IDXGIOutput> screen;
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; factory->EnumAdapters1(i, &adapter) == S_OK; ++i) {
        bool found = false;
        for (UINT j = 0; adapter->EnumOutputs(j, &screen) == S_OK; ++j) {
            DXGI_OUTPUT_DESC desc;
            screen->GetDesc(&desc);
            if (desc.AttachedToDesktop && desc.DesktopCoordinates.left == 0 && desc.DesktopCoordinates.top == 0) {
                found = true;
                break;
            }
            screen.Reset();
        }
        if (found)
            break;
        adapter.Reset();
    }
    if (!screen)
        return 4;
    DXGI_OUTPUT_DESC primary{};
    if (FAILED(screen->GetDesc(&primary)) || left < 0 || top < 0 || width < 710 || height < 145 ||
        region.right > primary.DesktopCoordinates.right || region.bottom > primary.DesktopCoordinates.bottom)
        return 4;
    ComPtr<ID3D11Device> device;
    if (FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                 &device, nullptr, nullptr)))
        return 5;
    ComPtr<IDXGIOutput1> out;
    if (FAILED(screen.As(&out)))
        return 6;
    ComPtr<IDXGIOutputDuplication> dup;
    HRESULT hr = out->DuplicateOutput(device.Get(), &dup);
    if (FAILED(hr)) {
        fprintf(stderr, "dup %lx\n", hr);
        return 6;
    }
    ComPtr<ID3D11DeviceContext> ctx;
    device->GetImmediateContext(&ctx);
    ComPtr<ID3D11Texture2D> strip;
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = 600;
    td.Height = 4;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_STAGING;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device->CreateTexture2D(&td, nullptr, &strip)))
        return 9;
    LARGE_INTEGER freq, start, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&start);
    // Optional diagnostic. Shift only the clock origin, never the measured
    // frame timestamps or the input rate. The first input is at origin + 750 ms.
    if (const auto* lead = std::getenv("GAMS_QA_REFRESH_LEAD_US")) {
        DWM_TIMING_INFO timing{};
        timing.cbSize = sizeof(timing);
        if (FAILED(DwmGetCompositionTimingInfo(nullptr, &timing)) || !timing.qpcRefreshPeriod)
            return 12;
        char* end{};
        const auto us = std::strtol(lead, &end, 10);
        if (!*lead || *end || us < 0 || us > 50000) return 12;
        const auto period = static_cast<LONGLONG>(timing.qpcRefreshPeriod);
        const auto delta = static_cast<LONGLONG>(timing.qpcVBlank) - start.QuadPart -
                           freq.QuadPart * (750000 + us) / 1000000;
        start.QuadPart += (delta % period + period) % period;
    }
    fprintf(stderr, "clock_origin %.9f\n", double(start.QuadPart) / freq.QuadPart);
    fflush(stderr);
    fprintf(output, "present_ms,accumulated,covered_fraction,dirty_count,coalesced,pixel_hash\n");
    double seconds = atof(argv[5]);
    while (true) {
        QueryPerformanceCounter(&now);
        if ((now.QuadPart - start.QuadPart) > seconds * freq.QuadPart)
            break;
        DXGI_OUTDUPL_FRAME_INFO frame = {};
        ComPtr<IDXGIResource> resource;
        hr = dup->AcquireNextFrame(80, &frame, &resource);
        if (hr == DXGI_ERROR_WAIT_TIMEOUT)
            continue;
        if (FAILED(hr)) {
            fprintf(stderr, "acquire %lx\n", hr);
            return 7;
        }
        if (frame.LastPresentTime.QuadPart) {
            std::vector<RECT> changed(frame.TotalMetadataBufferSize / sizeof(RECT) + 2);
            UINT bytes = 0;
            auto rc = dup->GetFrameDirtyRects(UINT(changed.size() * sizeof(RECT)), changed.data(), &bytes);
            if (FAILED(rc))
                return 8;
            long long area = 0;
            for (UINT i = 0; i < bytes / sizeof(RECT); ++i) {
                RECT inter;
                if (IntersectRect(&inter, &changed[i], &region))
                    area += (inter.right - inter.left) * (inter.bottom - inter.top);
            }
            unsigned long long hash = 14695981039346656037ull;
            ComPtr<ID3D11Texture2D> desktop;
            if (FAILED(resource.As(&desktop)))
                return 9;
            UINT x = (UINT)left + 110, y = (UINT)top + 141;
            D3D11_BOX box = {x, y, 0, x + 600, y + 4, 1};
            ctx->CopySubresourceRegion(strip.Get(), 0, 0, 0, 0, desktop.Get(), 0, &box);
            D3D11_MAPPED_SUBRESOURCE mapped = {};
            if (FAILED(ctx->Map(strip.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
                return 10;
            for (UINT row = 0; row < 4; ++row) {
                auto data = (const unsigned char *)mapped.pData + row * mapped.RowPitch;
                if (fwrite(data, 4, 600, stripFile) != 600)
                    return 11;
                for (UINT col = 0; col < 600 * 4; ++col) {
                    hash ^= data[col];
                    hash *= 1099511628211ull;
                }
            }
            ctx->Unmap(strip.Get(), 0);
            fprintf(output, "%.6f,%u,%.6f,%zu,%u,%016llx\n",
                    1000.0 * (frame.LastPresentTime.QuadPart - start.QuadPart) / freq.QuadPart,
                    frame.AccumulatedFrames, std::min(1.0, double(area) / (width * height)), bytes / sizeof(RECT),
                    frame.RectsCoalesced, hash);
        }
        dup->ReleaseFrame();
    }
    if (fclose(stripFile) != 0 || fclose(output) != 0)
        return 11;
}
