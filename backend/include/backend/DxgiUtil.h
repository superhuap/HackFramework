//
// Created by superhuap on 2026/11/18.
// Adapted from Universal-Dear-ImGui-Hook (MIT), src/windows/dxgi.cpp.
// Header-only: shared by the DX10/DX11/DX12 backends (one DLL each).
//

#ifndef HACKFRAMEWORK_DXGIUTIL_H
#define HACKFRAMEWORK_DXGIUTIL_H

#include <windows.h>
#include <dxgi1_6.h>

#include <cstdint>
#include <mutex>

#include "backend/ImGuiColors.h"
#include "core/WinUtil.h"

namespace Dxgi
{

    // Virtual method indices of IDXGISwapChain / IDXGISwapChain1 / IDXGISwapChain3.
    constexpr size_t kPresentIndex = 8;
    constexpr size_t kResizeBuffersIndex = 13;
    constexpr size_t kPresent1Index = 22;
    constexpr size_t kSetColorSpace1Index = 38;
    constexpr size_t kResizeBuffers1Index = 39;

    // The window of the swap chain. A swap chain created for composition has
    // none: find the window of the process with the size of the back buffer.
    inline HWND SwapChainWindow(IDXGISwapChain* swapChain, const DXGI_SWAP_CHAIN_DESC& desc)
    {
        if (desc.OutputWindow)
            return desc.OutputWindow;

        static std::mutex mutex;
        static IDXGISwapChain* known = nullptr;
        static HWND window = nullptr;
        std::lock_guard<std::mutex> lock(mutex);
        if (known != swapChain || !IsWindow(window))
        {
            known = swapChain;
            window = Core::FindProcessWindow(desc.BufferDesc.Width, desc.BufferDesc.Height);
        }
        return window;
    }

    // Format usable for a render target view on a swap chain buffer.
    inline DXGI_FORMAT RenderTargetFormat(DXGI_FORMAT format)
    {
        switch (format)
        {
        case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
        case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
        case DXGI_FORMAT_B8G8R8X8_TYPELESS: return DXGI_FORMAT_B8G8R8X8_UNORM;
        case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
        case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
        default: return format;
        }
    }

    // True for render target formats that store linear values: Dear ImGui
    // produces sRGB vertex colors, which must be converted before drawing.
    inline bool StoresLinear(DXGI_FORMAT format)
    {
        switch (format)
        {
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        case DXGI_FORMAT_R16G16B16A16_FLOAT:
        case DXGI_FORMAT_R32G32B32A32_FLOAT:
            return true;
        default:
            return false;
        }
    }

    // Which DLL a state belongs to. Each backend has its own private data GUID
    // on the swap chain, so a DX11 and a DX12 DLL injected together do not
    // overwrite the color space the other recorded.
    enum class Family : uint32_t
    {
        Dx10,
        Dx11,
        Dx12,
    };

    inline const GUID& ColorSpaceId(Family family)
    {
        static const GUID ids[] = {
            // {6B1E4C52-3F7A-4D2B-9C61-8E0A5D7F2B10}
            {0x6b1e4c52, 0x3f7a, 0x4d2b, {0x9c, 0x61, 0x8e, 0x0a, 0x5d, 0x7f, 0x2b, 0x10}},
            // {6B1E4C52-3F7A-4D2B-9C61-8E0A5D7F2B11}
            {0x6b1e4c52, 0x3f7a, 0x4d2b, {0x9c, 0x61, 0x8e, 0x0a, 0x5d, 0x7f, 0x2b, 0x11}},
            // {6B1E4C52-3F7A-4D2B-9C61-8E0A5D7F2B12}
            {0x6b1e4c52, 0x3f7a, 0x4d2b, {0x9c, 0x61, 0x8e, 0x0a, 0x5d, 0x7f, 0x2b, 0x12}},
        };
        return ids[static_cast<size_t>(family)];
    }

    // The color spaces the game set on its swap chains: an HDR10 swap chain
    // stores BT.2020 colors encoded with the PQ curve. DXGI has no getter for
    // the color space, so the hook keeps it on the swap chain as private data:
    // it goes with the swap chain, and a new one created at the address of a
    // released one does not inherit it. A mark left by an earlier Install() is
    // ignored, since the game may have changed the color space while the hooks
    // were off.
    class ColorSpaceState
    {
    public:
        explicit ColorSpaceState(Family family) : family_(family) {}

        // Unique to each Initialize(): a mark written by an earlier session of
        // the hook no longer counts.
        void BeginInstall()
        {
            LARGE_INTEGER now{};
            QueryPerformanceCounter(&now);
            install_ = static_cast<uint64_t>(now.QuadPart);
            checkedChain_ = nullptr;
            checked_ = 0;
            hdr_ = false;
        }

        // From the SetColorSpace1 hook, after the game's call succeeded.
        void Record(IDXGISwapChain* swapChain, DXGI_COLOR_SPACE_TYPE colorSpace)
        {
            if (!swapChain)
                return;
            ColorSpaceMark mark{};
            mark.install = install_;
            mark.pq = colorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
            swapChain->SetPrivateData(ColorSpaceId(family_), sizeof(mark), &mark);
        }

        // Converts the vertex colors for the back buffer of `swapChain`, of
        // `format`: to linear values, or to PQ when the swap chain is HDR10.
        void Encode(IDXGISwapChain* swapChain, DXGI_FORMAT format, ImDrawData* drawData, HWND window)
        {
            if (StoresLinear(format))
            {
                ImGuiColors::LinearizeColors(drawData);
                return;
            }
            if (format != DXGI_FORMAT_R10G10B10A2_UNORM && format != DXGI_FORMAT_R10G10B10A2_TYPELESS)
                return;
            int set = -1;
            ColorSpaceMark mark{};
            UINT size = sizeof(mark);
            if (install_ && swapChain &&
                SUCCEEDED(swapChain->GetPrivateData(ColorSpaceId(family_), &size, &mark)) &&
                size == sizeof(mark) && mark.install == install_)
                set = mark.pq != 0;
            if (set < 0)
                set = OnHdrOutput(swapChain);
            if (set)
                ImGuiColors::EncodePqColors(drawData, Core::SdrWhiteNits(window));
        }

    private:
        struct ColorSpaceMark
        {
            uint64_t install;
            uint32_t pq;
        };

        // For a swap chain whose color space was set before the hook: a 10-bit
        // swap chain on a display in HDR mode is HDR10, as games set it.
        // Checked again every 2 seconds, since the window may move to another
        // display.
        bool OnHdrOutput(IDXGISwapChain* swapChain)
        {
            const ULONGLONG now = GetTickCount64();
            if (swapChain == checkedChain_ && now - checked_ < 2000)
                return hdr_;
            checkedChain_ = swapChain;
            checked_ = now;
            hdr_ = false;
            IDXGIOutput* output = nullptr;
            IDXGIOutput6* output6 = nullptr;
            DXGI_OUTPUT_DESC1 desc{};
            if (swapChain && SUCCEEDED(swapChain->GetContainingOutput(&output)) &&
                SUCCEEDED(output->QueryInterface(IID_PPV_ARGS(&output6))) && SUCCEEDED(output6->GetDesc1(&desc)))
                hdr_ = desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
            Core::Release(output6);
            Core::Release(output);
            return hdr_;
        }

        Family family_;
        uint64_t install_ = 0;
        IDXGISwapChain* checkedChain_ = nullptr;
        ULONGLONG checked_ = 0;
        bool hdr_ = false;
    };

} // namespace Dxgi

#endif // HACKFRAMEWORK_DXGIUTIL_H
