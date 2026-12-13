#pragma once

#include <windows.h>
#include <d2d1_1.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dxgi1_3.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace lume::platform::windows {

// A DirectComposition surface for one window. A flip-model swap chain carries
// the frame, a Direct2D device context draws into it on the GPU, and the visual
// tree hands it straight to the compositor: the finished frame is never read
// back or copied on the CPU. That is the whole reason this exists --
// UpdateLayeredWindow needs CPU pixels, so it costs a readback and two
// full-surface copies per frame no matter how the drawing is done.
//
// The window must not be WS_EX_LAYERED; it needs WS_EX_NOREDIRECTIONBITMAP so
// the compositor blends the premultiplied alpha against the desktop.
class GpuSurface final {
public:
    GpuSurface() = default;
    GpuSurface(const GpuSurface&) = delete;
    GpuSurface& operator=(const GpuSurface&) = delete;
    ~GpuSurface() { Release(); }

    bool Create(HWND window, unsigned width, unsigned height) {
        Release();
        if (!window || !width || !height) return false;
        // BGRA support is what lets Direct2D hand its surfaces to DirectComposition.
        const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        static const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
                                                   D3D_FEATURE_LEVEL_10_0, D3D_FEATURE_LEVEL_9_1};
        constexpr UINT levelCount = sizeof(levels) / sizeof(levels[0]);
        HRESULT created = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels,
                                            levelCount, D3D11_SDK_VERSION, device_.Put(), nullptr, nullptr);
        if (FAILED(created)) {  // no usable adapter: software rasteriser keeps the Dock working
            created = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, levels, levelCount,
                                        D3D11_SDK_VERSION, device_.Put(), nullptr, nullptr);
        }
        if (FAILED(created)) return false;
        Ref<IDXGIDevice> dxgiDevice;
        if (FAILED(device_->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void**>(dxgiDevice.Put()))))
            return false;
        Ref<ID2D1Factory1> factory;
        const D2D1_FACTORY_OPTIONS options{};
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &options,
                                     reinterpret_cast<void**>(factory.Put()))))
            return false;
        if (FAILED(factory->CreateDevice(dxgiDevice.value, d2dDevice_.Put()))) return false;
        if (FAILED(d2dDevice_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, context_.Put())))
            return false;
        Ref<IDXGIAdapter> adapter;
        if (FAILED(dxgiDevice->GetAdapter(adapter.Put()))) return false;
        Ref<IDXGIFactory2> factory2;
        if (FAILED(adapter->GetParent(IID_PPV_ARGS(factory2.Put())))) return false;
        DXGI_SWAP_CHAIN_DESC1 description{};
        description.Width = width;
        description.Height = height;
        description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        description.SampleDesc.Count = 1;
        description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        description.BufferCount = 2;
        description.Scaling = DXGI_SCALING_STRETCH;
        description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        description.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        if (FAILED(factory2->CreateSwapChainForComposition(device_.value, &description, nullptr,
                                                           swapChain_.Put())))
            return false;
        if (FAILED(DCompositionCreateDevice(dxgiDevice.value, __uuidof(IDCompositionDevice),
                                            reinterpret_cast<void**>(compositor_.Put()))))
            return false;
        if (FAILED(compositor_->CreateTargetForHwnd(window, TRUE, target_.Put()))) return false;
        if (FAILED(compositor_->CreateVisual(visual_.Put()))) return false;
        if (FAILED(visual_->SetContent(swapChain_.value))) return false;
        if (FAILED(target_->SetRoot(visual_.value))) return false;
        if (FAILED(compositor_->Commit())) return false;
        width_ = width;
        height_ = height;
        return true;
    }

    bool Resize(unsigned width, unsigned height) {
        if (!swapChain_.value || !width || !height) return false;
        if (width == width_ && height == height_) return true;
        if (context_.value) context_->SetTarget(nullptr);
        targetBitmap_.Reset();
        if (FAILED(swapChain_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0))) return false;
        width_ = width;
        height_ = height;
        return true;
    }

    // Binds a fresh back buffer to the device context and leaves it ready for a
    // BeginDraw. `dpi` makes the context's coordinate space match the DIPs the
    // widget code draws in.
    bool BeginDraw(unsigned dpi) {
        if (!context_.value || !swapChain_.value) return false;
        context_->SetTarget(nullptr);
        targetBitmap_.Reset();
        Ref<IDXGISurface> surface;
        if (FAILED(swapChain_->GetBuffer(0, IID_PPV_ARGS(surface.Put())))) return false;
        const auto properties = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            static_cast<float>(dpi), static_cast<float>(dpi));
        if (FAILED(context_->CreateBitmapFromDxgiSurface(surface.value, &properties, targetBitmap_.Put())))
            return false;
        context_->SetTarget(targetBitmap_.value);
        context_->SetDpi(static_cast<float>(dpi), static_cast<float>(dpi));
        return true;
    }

    // The drawing is already ended; hand the buffer to the compositor. Sync
    // interval 0 because the Dock paces itself against the vblank already.
    bool Present() {
        if (context_.value) context_->SetTarget(nullptr);
        targetBitmap_.Reset();
        return SUCCEEDED(swapChain_->Present(0, 0));
    }

    // Diagnostic only: copies the presented buffer to a staging texture so a
    // test can prove the Dock actually drew something on this path. Never used
    // while rendering normally.
    bool CoveredPixels(std::size_t* covered) {
        if (!device_.value || !swapChain_.value) return false;
        Ref<IDXGISurface> surface;
        if (FAILED(swapChain_->GetBuffer(0, IID_PPV_ARGS(surface.Put())))) return false;
        Ref<ID3D11Texture2D> texture;
        if (FAILED(surface->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(texture.Put()))))
            return false;
        D3D11_TEXTURE2D_DESC description{};
        texture->GetDesc(&description);
        description.Usage = D3D11_USAGE_STAGING;
        description.BindFlags = 0;
        description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        description.MiscFlags = 0;
        Ref<ID3D11Texture2D> staging;
        if (FAILED(device_->CreateTexture2D(&description, nullptr, staging.Put()))) return false;
        Ref<ID3D11DeviceContext> context;
        device_->GetImmediateContext(context.Put());
        if (!context.value) return false;
        context->CopyResource(staging.value, texture.value);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(staging.value, 0, D3D11_MAP_READ, 0, &mapped))) return false;
        std::size_t count = 0;
        const auto* base = static_cast<const std::uint8_t*>(mapped.pData);
        for (unsigned y = 0; y < description.Height; ++y) {
            const auto* row = reinterpret_cast<const std::uint32_t*>(base + static_cast<std::size_t>(y) * mapped.RowPitch);
            for (unsigned x = 0; x < description.Width; ++x)
                if ((row[x] >> 24) != 0) ++count;
        }
        context->Unmap(staging.value, 0);
        if (covered) *covered = count;
        return true;
    }

    // Diagnostic: the presented buffer copied into CPU memory, for comparing the
    // GPU output against a reference render. Never used while animating.
    bool ReadPixels(std::vector<std::uint32_t>& out) {
        if (!device_.value || !swapChain_.value) return false;
        Ref<IDXGISurface> surface;
        if (FAILED(swapChain_->GetBuffer(0, IID_PPV_ARGS(surface.Put())))) return false;
        Ref<ID3D11Texture2D> texture;
        if (FAILED(surface->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(texture.Put()))))
            return false;
        D3D11_TEXTURE2D_DESC description{};
        texture->GetDesc(&description);
        description.Usage = D3D11_USAGE_STAGING;
        description.BindFlags = 0;
        description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        description.MiscFlags = 0;
        Ref<ID3D11Texture2D> staging;
        if (FAILED(device_->CreateTexture2D(&description, nullptr, staging.Put()))) return false;
        Ref<ID3D11DeviceContext> context;
        device_->GetImmediateContext(context.Put());
        if (!context.value) return false;
        context->CopyResource(staging.value, texture.value);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(staging.value, 0, D3D11_MAP_READ, 0, &mapped))) return false;
        out.resize(static_cast<std::size_t>(description.Width) * description.Height);
        for (unsigned y = 0; y < description.Height; ++y) {
            const auto* row = reinterpret_cast<const std::uint32_t*>(
                static_cast<const std::uint8_t*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch);
            std::memcpy(out.data() + static_cast<std::size_t>(y) * description.Width, row,
                        static_cast<std::size_t>(description.Width) * sizeof(std::uint32_t));
        }
        context->Unmap(staging.value, 0);
        return true;
    }

    void* Context() const { return context_.value; }
    unsigned Width() const { return width_; }
    unsigned Height() const { return height_; }
    bool Valid() const { return context_.value && swapChain_.value; }

    void Release() {
        if (context_.value) context_->SetTarget(nullptr);
        targetBitmap_.Reset();
        visual_.Reset();
        target_.Reset();
        compositor_.Reset();
        swapChain_.Reset();
        context_.Reset();
        d2dDevice_.Reset();
        device_.Reset();
        width_ = height_ = 0;
    }

private:
    template <class T>
    struct Ref {
        T* value = nullptr;
        Ref() = default;
        Ref(const Ref&) = delete;
        Ref& operator=(const Ref&) = delete;
        ~Ref() { Reset(); }
        T* operator->() const { return value; }
        void Reset() {
            if (value) value->Release();
            value = nullptr;
        }
        T** Put() {
            Reset();
            return &value;
        }
    };
    Ref<ID3D11Device> device_;
    Ref<IDXGISwapChain1> swapChain_;
    Ref<ID2D1Device> d2dDevice_;
    Ref<ID2D1DeviceContext> context_;
    Ref<ID2D1Bitmap1> targetBitmap_;
    Ref<IDCompositionDevice> compositor_;
    Ref<IDCompositionTarget> target_;
    Ref<IDCompositionVisual> visual_;
    unsigned width_ = 0, height_ = 0;
};

}  // namespace lume::platform::windows
