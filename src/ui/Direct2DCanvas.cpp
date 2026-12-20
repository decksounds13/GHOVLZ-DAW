#include "ui/Direct2DCanvas.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d2d1_1.h>
#include <d2d1effects.h>

#ifndef __MINGW32__
// These CLSIDs are declared in d2d1effects.h and are not exported by d2d1.lib
// in the Windows SDK used by windows-2022.
extern "C" const GUID CLSID_D2D1GaussianBlur = {0x1feb6d69, 0x2fe6, 0x4ac9, {0x8c, 0x58, 0x1d, 0x7f, 0x93, 0xe7, 0xa6, 0xa5}};
extern "C" const GUID CLSID_D2D1Shadow = {0xC67EA361, 0x1863, 0x4e69, {0x89, 0xDB, 0x69, 0x5D, 0x3E, 0x9A, 0x5B, 0x6B}};
#endif
#include <d3d11.h>
#include <d3dcompiler.h>
#include <cstring>
#include "ui/Spectrum3D.h"
#include <dwrite.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <map>
#include <string>
#include <tuple>
#include <vector>

// SoftwareCanvas.cpp in ghovlz_ui owns the stb_image_write implementation.
extern "C" int stbi_write_png(const char*, int, int, int, const void*, std::ptrdiff_t);

using Microsoft::WRL::ComPtr;

namespace ghovlz {
namespace {

D2D1_COLOR_F toD2d(Color c) {
    return D2D1::ColorF(c.r / 255.f, c.g / 255.f, c.b / 255.f, c.a / 255.f);
}

std::wstring widen(const std::string& text) {
    if (text.empty()) return {};
    int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
    std::wstring wide(length, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), wide.data(), length);
    return wide;
}

} // namespace

#include "ui/NativeHeightField.inc"
class Direct2DCanvas final : public Canvas {
public:
    Direct2DCanvas(HWND hwnd, int w, int h, bool sync) : hwnd_(hwnd), w_(w), h_(h), sync_(sync) { ready_ = create(); }

    int width() const override { return std::max(1, w_ * 96 / dpi_); }
    int height() const override { return std::max(1, h_ * 96 / dpi_); }
    const char* backendName() const override { return warp_ ? "WARP" : (ready_ ? "D3D11" : "CPU"); }
    bool ready() const { return ready_; }
    void setDpi(int dpi) { requestedDpi_ = dpi; applyDpi(dpi); }
    void captureNext(const std::string& path) { capturePath_ = path; }

    void resize(int w, int h) {
        if (!ready_ || !swap_ || w < 1 || h < 1 || (w == w_ && h == h_))
            return;
        w_ = w;
        h_ = h;
        target_.Reset();
        dc_->SetTarget(nullptr);
        if (FAILED(swap_->ResizeBuffers(0, static_cast<UINT>(w), static_cast<UINT>(h), DXGI_FORMAT_UNKNOWN, 0))) {
            ready_ = create();
            return;
        }
        ready_ = bindTarget();
    }

    void begin() override {
        if (!dc_)
            return;
        dc_->BeginDraw();
        dc_->SetTransform(D2D1::Matrix3x2F::Identity());
    }
    void end() override {
        if (!dc_ || !swap_)
            return;
        const HRESULT drawn = dc_->EndDraw();
        if (!capturePath_.empty()) {
            if (FAILED(drawn) || !writeBackBuffer(capturePath_))
                std::fprintf(stderr, "Failed to capture Direct2D frame to %s\n", capturePath_.c_str());
            capturePath_.clear();
        }
        const HRESULT presented = swap_->Present(sync_?1:0, 0);
        if (drawn == D2DERR_RECREATE_TARGET || presented == DXGI_ERROR_DEVICE_REMOVED || presented == DXGI_ERROR_DEVICE_RESET)
            ready_ = create();
    }

    void clear(Color color) override {
        if (dc_)
            dc_->Clear(toD2d(themed(color)));
    }
    void fillRect(Rect r, Color color) override {
        auto brush = fill(color);
        if (brush)
            dc_->FillRectangle(D2D1::RectF(r.x, r.y, r.x + r.w, r.y + r.h), brush);
    }
    void strokeRect(Rect r, Color color, float thickness) override {
        auto brush = fill(color);
        if (brush)
            dc_->DrawRectangle(D2D1::RectF(r.x, r.y, r.x + r.w, r.y + r.h), brush, thickness);
    }
    void fillRoundRect(Rect r, float radius, Color color) override {
        auto brush = fill(color);
        if (!brush)
            return;
        D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(r.x, r.y, r.x + r.w, r.y + r.h), radius, radius);
        dc_->FillRoundedRectangle(rr, brush);
    }
    void glass(Rect r,float radius,float opacity) override {
        if(!dc_ || r.h<=0 || r.w<=0) return;
        // One reusable brush per graphics device. The centre is transparent,
        // so the selected theme and the track colour supply the midtones.
        if(!glass_) {
            const D2D1_GRADIENT_STOP stops[]={
                {0,{1,1,1,.081f}},{.38f,{1,1,1,.012f}},{.52f,{1,1,1,0}},
                {.54f,{0,0,0,0}},{1,{0,0,0,.115f}}};
            ComPtr<ID2D1GradientStopCollection> ramp;
            if(FAILED(dc_->CreateGradientStopCollection(stops,5,D2D1_GAMMA_2_2,
                    D2D1_EXTEND_MODE_CLAMP,&ramp))) return;
            if(FAILED(dc_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
                    D2D1::Point2F(),D2D1::Point2F(0,1)),ramp.Get(),&glass_))) return;
        }
        glass_->SetOpacity(opacity);
        glass_->SetStartPoint(D2D1::Point2F(0,r.y));
        glass_->SetEndPoint(D2D1::Point2F(0,r.y+r.h));
        dc_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.x,r.y,r.x+r.w,r.y+r.h),
                                  radius,radius),glass_.Get());
    }
    void clipTitle(const std::string& name,Rect r,Color ink) override {
        if(!dc_ || name.empty() || r.w<12) return;
        auto* line=layout(name,14,true,true);
        if(!line) return;
        if(line->width!=r.w){
            line->layout->SetMaxWidth(r.w);
            line->layout->SetMaxHeight(r.h);
            line->width=r.w;
        }
        if(auto brush=fill(ink))
            dc_->DrawTextLayout(D2D1::Point2F(r.x,r.y),line->layout.Get(),brush,D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    void fillEllipse(float cx, float cy, float rx, float ry, Color color) override {
        auto brush = fill(color);
        if (brush)
            dc_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rx, ry), brush);
    }
    void line(float x0, float y0, float x1, float y1, Color color, float thickness) override {
        auto brush = fill(color);
        if (brush)
            dc_->DrawLine(D2D1::Point2F(x0, y0), D2D1::Point2F(x1, y1), brush, thickness);
    }
    void arc(float cx, float cy, float radius, float a0, float a1, Color color, float thickness) override {
        if (!factory_ || !dc_ || a1 <= a0)
            return;
        auto* brush = fill(color);
        if (!brush) return;
        const auto key = std::make_tuple(cx, cy, radius, a0, a1);
        if (auto found = arcs_.find(key); found != arcs_.end()) {
            dc_->DrawGeometry(found->second.Get(), brush, thickness);
            return;
        }
        ComPtr<ID2D1PathGeometry> geo;
        if (FAILED(factory_->CreatePathGeometry(&geo)))
            return;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(geo->Open(&sink)))
            return;
        const D2D1_POINT_2F start{cx + std::cos(a0) * radius, cy + std::sin(a0) * radius};
        const D2D1_POINT_2F end{cx + std::cos(a1) * radius, cy + std::sin(a1) * radius};
        sink->BeginFigure(start, D2D1_FIGURE_BEGIN_HOLLOW);
        D2D1_ARC_SEGMENT seg{};
        seg.point = end;
        seg.size = D2D1::SizeF(radius, radius);
        seg.sweepDirection = D2D1_SWEEP_DIRECTION_CLOCKWISE;
        seg.arcSize = (a1 - a0) > 3.14159265f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL;
        sink->AddArc(seg);
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        if (FAILED(sink->Close())) return;
        dc_->DrawGeometry(geo.Get(), brush, thickness);
        if (arcs_.size() >= 512) arcs_.clear();
        arcs_.emplace(key, std::move(geo));
    }
    void clip(Rect r) override {
        if (!dc_)
            return;
        dc_->PushAxisAlignedClip(D2D1::RectF(r.x, r.y, r.x + r.w, r.y + r.h), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        ++clipDepth_;
    }
    void resetClip() override {
        if (!dc_)
            return;
        while (clipDepth_ > 0) {
            dc_->PopAxisAlignedClip();
            --clipDepth_;
        }
    }
    void drawText(const std::string& text, float x, float y, float size, Color color, bool bold) override {
        if (!dc_ || text.empty()) return;
        if (auto* line = layout(text, size, bold))
            if (auto* brush = fill(color))
                dc_->DrawTextLayout(D2D1::Point2F(x, y), line->layout.Get(), brush);
    }
    float textWidth(const std::string& text, float size, bool bold) const override {
        if (text.empty()) return 0;
        auto* line = layout(text, size, bold);
        if (!line) return text.size() * size * 0.5f;
        if (line->width < 0) {
            DWRITE_TEXT_METRICS metrics{};
            if (FAILED(line->layout->GetMetrics(&metrics))) return text.size() * size * 0.5f;
            line->width = metrics.width;
        }
        return line->width;
    }
    void dropShadow(Rect r, float radius, float blur, Color color) override {
        if (!dc_)
            return;
        const Key key{r.w, r.h, blur, radius, std::bit_cast<uint32_t>(color)};
        const auto fallback = [&] { fillRoundRect({r.x, r.y + 4, r.w, r.h}, radius, color); };
        auto it = shadows_.find(key);
        if (it == shadows_.end()) {
            ComPtr<ID2D1BitmapRenderTarget> rt;
            D2D1_SIZE_F sz = D2D1::SizeF(std::max(1.f, r.w), std::max(1.f, r.h));
            if (FAILED(dc_->CreateCompatibleRenderTarget(sz, &rt))) {
                fillRoundRect({r.x, r.y + 4, r.w, r.h}, radius, color);
                return;
            }
            ComPtr<ID2D1SolidColorBrush> white;
            if (FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &white))) return fallback();
            rt->BeginDraw();
            rt->Clear(D2D1::ColorF(0, 0, 0, 0));
            D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(0, 0, r.w, r.h), radius, radius);
            rt->FillRoundedRectangle(rr, white.Get());
            if (FAILED(rt->EndDraw())) return fallback();
            ComPtr<ID2D1Bitmap> bmp;
            if (FAILED(rt->GetBitmap(&bmp))) return fallback();
            ComPtr<ID2D1Effect> effect;
            if (FAILED(dc_->CreateEffect(CLSID_D2D1Shadow, &effect))) {
                fillRoundRect({r.x, r.y + 4, r.w, r.h}, radius, color);
                return;
            }
            effect->SetInput(0, bmp.Get());
            const float deviation = std::max(0.5f, blur);
            if (FAILED(effect->SetValue(D2D1_SHADOW_PROP_BLUR_STANDARD_DEVIATION, D2D1_PROPERTY_TYPE_FLOAT,
                             reinterpret_cast<const BYTE*>(&deviation), sizeof(deviation)))) return fallback();
            const float rgba[4] = {color.r / 255.f, color.g / 255.f, color.b / 255.f, color.a / 255.f};
            if (FAILED(effect->SetValue(D2D1_SHADOW_PROP_COLOR, D2D1_PROPERTY_TYPE_VECTOR4,
                                        reinterpret_cast<const BYTE*>(rgba), sizeof(rgba)))) return fallback();
            if (shadows_.size() >= 4) shadows_.clear();
            it = shadows_.emplace(key, std::move(effect)).first;
        }
        dc_->DrawImage(it->second.Get(), D2D1::Point2F(r.x, r.y + 3.f));
    }
    void blurRect(const std::string& cacheKey, Rect r, float sigma) override {
        if (!dc_)
            return;
        auto it = blurs_.find(cacheKey);
        if (it == blurs_.end()) {
            ComPtr<ID2D1Bitmap> src;
            if (FAILED(dc_->CreateBitmap(D2D1::SizeU(static_cast<UINT32>(std::max(1.f, r.w)), static_cast<UINT32>(std::max(1.f, r.h))),
                                         nullptr, 0,
                                         D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
                                         &src)))
                return;
            D2D1_POINT_2U dest{0, 0};
            D2D1_RECT_U srcRect{static_cast<UINT32>(std::max(0.f, r.x)), static_cast<UINT32>(std::max(0.f, r.y)),
                                static_cast<UINT32>(std::max(0.f, r.x + r.w)), static_cast<UINT32>(std::max(0.f, r.y + r.h))};
            src->CopyFromRenderTarget(&dest, dc_.Get(), &srcRect);
            ComPtr<ID2D1Effect> effect;
            if (FAILED(dc_->CreateEffect(CLSID_D2D1GaussianBlur, &effect)))
                return;
            effect->SetInput(0, src.Get());
            const float deviation = std::max(0.5f, sigma);
            effect->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, D2D1_PROPERTY_TYPE_FLOAT,
                             reinterpret_cast<const BYTE*>(&deviation), sizeof(deviation));
            it = blurs_.emplace(cacheKey, effect).first;
        }
        dc_->DrawImage(it->second.Get(), D2D1::Point2F(r.x, r.y));
    }
    void drawImage(const Image& image, Rect srcRect, Rect dst) override {
        if (!dc_ || image.w < 1 || image.h < 1)
            return;
        // The stitched knob is 22,000 px tall. Upload just the requested tile
        // and reuse it for subsequent draws of the same immutable artwork.
        const int sx = static_cast<int>(srcRect.x), sy = static_cast<int>(srcRect.y);
        const int w = static_cast<int>(srcRect.w), h = static_cast<int>(srcRect.h);
        if (sx < 0 || sy < 0 || w < 1 || h < 1 || sx > image.w - w || sy > image.h - h)
            return;
        const auto key = std::make_tuple(image.rgba.data(), sx, sy, w, h);
        auto& bmp = tiles_[key];
        if (!bmp) {
            std::vector<uint8_t> bgra(static_cast<size_t>(w) * h * 4);
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    const auto* src = image.rgba.data() + (static_cast<size_t>(sy + y) * image.w + sx + x) * 4;
                    auto* dstPixel = bgra.data() + (static_cast<size_t>(y) * w + x) * 4;
                    dstPixel[0] = static_cast<uint8_t>(src[2] * src[3] / 255);
                    dstPixel[1] = static_cast<uint8_t>(src[1] * src[3] / 255);
                    dstPixel[2] = static_cast<uint8_t>(src[0] * src[3] / 255);
                    dstPixel[3] = src[3];
                }
            }
            dc_->CreateBitmap(D2D1::SizeU(w, h), bgra.data(), w * 4,
                              D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                                                                      D2D1_ALPHA_MODE_PREMULTIPLIED)),
                              &bmp);
        }
        if (bmp)
            dc_->DrawBitmap(bmp.Get(), D2D1::RectF(dst.x, dst.y, dst.x + dst.w, dst.y + dst.h), 1.f,
                            D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, D2D1::RectF(0, 0, float(w), float(h)));
    }
    // A single mutable bitmap for the analyzer. The artwork cache is keyed by
    // source address and would otherwise show the first frame indefinitely.
    void drawLiveImage(const Image& image, Rect dst) override {
        if(!dc_ || image.w<=0 || image.h<=0 || image.rgba.size()!=size_t(image.w)*image.h*4) return;
        const auto dim=D2D1::SizeU(image.w,image.h);
        if(!live_ || live_->GetPixelSize().width!=dim.width || live_->GetPixelSize().height!=dim.height) {
            live_.Reset();
            if(FAILED(dc_->CreateBitmap(dim,nullptr,0,
                D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_IGNORE)),&live_))) return;
        }
        livePixels_.resize(size_t(image.w)*image.h);
        for(size_t i=0;i<livePixels_.size();++i) {
            const auto* v=&image.rgba[i*4];
            livePixels_[i]=0xff000000u | (uint32_t(v[0])<<16) | (uint32_t(v[1])<<8) | v[2];
        }
        if(SUCCEEDED(live_->CopyFromMemory(nullptr,livePixels_.data(),dim.width*4)))
            dc_->DrawBitmap(live_.Get(),D2D1::RectF(dst.x,dst.y,dst.x+dst.w,dst.y+dst.h),1.f,
                            D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
    bool drawSpectrum3D(const Spectrum3D& scene,Rect rect) override {
        return field_.draw(device_.Get(),context_.Get(),dc_.Get(),scene,rect,dpi_/96.f);
    }
    bool savePng(const std::string&) override { return false; }

private:
    // Read only this renderer's own swap-chain buffer. With FLIP_DISCARD the
    // contents are undefined after Present, including for hidden test windows.
    bool writeBackBuffer(const std::string& path) {
        ComPtr<ID3D11Texture2D> source;
        if (FAILED(swap_->GetBuffer(0, IID_PPV_ARGS(&source)))) return false;
        D3D11_TEXTURE2D_DESC desc{};
        source->GetDesc(&desc);
        if (desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM || desc.SampleDesc.Count != 1) return false;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        desc.MiscFlags = 0;
        ComPtr<ID3D11Texture2D> staging;
        if (FAILED(device_->CreateTexture2D(&desc, nullptr, &staging))) return false;
        context_->CopyResource(staging.Get(), source.Get());

        const int stride = static_cast<int>(desc.Width) * 4;
        std::vector<uint8_t> rgba(static_cast<size_t>(stride) * desc.Height);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
        for (size_t y = 0; y < desc.Height; ++y) {
            const auto* src = static_cast<const uint8_t*>(mapped.pData) + y * mapped.RowPitch;
            auto* dst = rgba.data() + y * stride;
            for (UINT x = 0; x < desc.Width; ++x, src += 4, dst += 4) {
                dst[0] = src[2];
                dst[1] = src[1];
                dst[2] = src[0];
                dst[3] = 255; // The swap chain presents with DXGI_ALPHA_MODE_IGNORE.
            }
        }
        context_->Unmap(staging.Get(), 0);
        return stbi_write_png(path.c_str(), static_cast<int>(desc.Width), static_cast<int>(desc.Height),
                              4, rgba.data(), stride) != 0;
    }

    using Key = std::tuple<float, float, float, float, uint32_t>;
    struct TextLine {
        ComPtr<IDWriteTextLayout> layout;
        float width = -1;
    };
    using Layouts = std::map<std::tuple<float, bool, bool, std::string>, TextLine, std::less<>>;

    TextLine* layout(const std::string& text, float size, bool bold,bool title=false) const {
        if (!write_) return nullptr;
        const auto key = std::tie(size, bold, title, text);
        if (auto it = layouts_.find(key); it != layouts_.end()) return &it->second;
        // Rotate generations so changing time displays don't evict every static label.
        if (layouts_.size() >= 1024) {
            previousLayouts_.clear();
            previousLayouts_.swap(layouts_);
        }
        if (auto it = previousLayouts_.find(key); it != previousLayouts_.end())
            return &layouts_.insert(previousLayouts_.extract(it)).position->second;
        const auto& format = font(size, bold,title);
        if (!format) return nullptr;
        const auto wide = widen(text);
        TextLine line;
        if (FAILED(write_->CreateTextLayout(wide.c_str(), static_cast<UINT32>(wide.size()),
                   format.Get(), 4000.f, size * 2.f, &line.layout))) return nullptr;
        if(title) {
            line.layout->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            line.layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            const DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};
            ComPtr<IDWriteInlineObject> dots;
            if(SUCCEEDED(write_->CreateEllipsisTrimmingSign(format.Get(),&dots)))
                line.layout->SetTrimming(&trim,dots.Get());
        }
        return &layouts_.emplace(key, std::move(line)).first->second;
    }

    const ComPtr<IDWriteTextFormat>& font(float size, bool bold,bool title) const {
        auto& format=formats_[{size,bold,title}];
        if (!format)
            write_->CreateTextFormat((title || size>=22.f)?L"Bahnschrift":L"Segoe UI", nullptr,
                title?DWRITE_FONT_WEIGHT_SEMI_BOLD:bold?DWRITE_FONT_WEIGHT_BOLD:DWRITE_FONT_WEIGHT_NORMAL,
                DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,size,L"en-us",&format);
        return format;
    }
    ID2D1SolidColorBrush* fill(Color color) {
        color=themed(color);
        const auto key = std::bit_cast<uint32_t>(color);
        if (!brush_) {
            if (!dc_ || FAILED(dc_->CreateSolidColorBrush(toD2d(color), &brush_))) return nullptr;
        } else if (key != brushColor_) {
            brush_->SetColor(toD2d(color));
        }
        brushColor_ = key;
        return brush_.Get();
    }

    bool create() {
        ready_ = false;
        warp_ = false;
        clipDepth_ = 0;
        arcs_.clear();
        layouts_.clear();
        previousLayouts_.clear();
        tiles_.clear();live_.Reset();field_={};
        glass_.Reset();
        brush_.Reset();
        shadows_.clear();
        blurs_.clear();
        target_.Reset();
        dc_.Reset();
        d2dDevice_.Reset();
        swap_.Reset();
        context_.Reset();
        device_.Reset();
        D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
        D3D_FEATURE_LEVEL got = D3D_FEATURE_LEVEL_11_0;
        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels, 2, D3D11_SDK_VERSION,
                                       &device_, &got, &context_);
        if (FAILED(hr)) {
            hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, levels, 2, D3D11_SDK_VERSION, &device_, &got, &context_);
            warp_ = SUCCEEDED(hr);
        }
        if (FAILED(hr))
            return false;
        ComPtr<IDXGIDevice> dxgi;
        device_.As(&dxgi);
        ComPtr<IDXGIAdapter> adapter;
        dxgi->GetAdapter(&adapter);
        ComPtr<IDXGIFactory2> factory;
        adapter->GetParent(IID_PPV_ARGS(&factory));
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = static_cast<UINT>(std::max(1, w_));
        desc.Height = static_cast<UINT>(std::max(1, h_));
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        desc.Scaling = DXGI_SCALING_STRETCH;
        desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        if (FAILED(factory->CreateSwapChainForHwnd(device_.Get(), hwnd_, &desc, nullptr, nullptr, &swap_)))
            return false;
        factory->MakeWindowAssociation(hwnd_, DXGI_MWA_NO_ALT_ENTER);
        if (!factory_) {
            D2D1_FACTORY_OPTIONS options{};
            if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &options,
                                        reinterpret_cast<void**>(factory_.GetAddressOf()))))
                return false;
        }
        if (FAILED(factory_->CreateDevice(dxgi.Get(), &d2dDevice_)))
            return false;
        if (FAILED(d2dDevice_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc_)))
            return false;
        if (!write_)
            DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(write_.GetAddressOf()));
        // Preserve the application's scale override across device recreation.
        int dpi = requestedDpi_;
        if (!dpi) {
            if (auto getDpi = reinterpret_cast<UINT(WINAPI*)(HWND)>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow")))
                dpi = static_cast<int>(getDpi(hwnd_));
        }
        applyDpi(dpi ? dpi : 96);
        return bindTarget();
    }

    void applyDpi(int dpi) {
        dpi = std::max(72, dpi);
        if (dpi != dpi_) {
            shadows_.clear();
            blurs_.clear();
        }
        dpi_ = dpi;
        if (dc_)
            dc_->SetDpi(static_cast<float>(dpi_), static_cast<float>(dpi_));
    }

    bool bindTarget() {
        ComPtr<IDXGISurface> surface;
        if (FAILED(swap_->GetBuffer(0, IID_PPV_ARGS(&surface))))
            return false;
        D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        target_.Reset();
        if (FAILED(dc_->CreateBitmapFromDxgiSurface(surface.Get(), &props, &target_)))
            return false;
        dc_->SetTarget(target_.Get());
        return true;
    }

    HWND hwnd_ = nullptr;
    int w_ = 0;
    int h_ = 0;
    int dpi_ = 96;
    int requestedDpi_ = 0;
    std::string capturePath_;
    bool ready_ = false;
    bool warp_ = false;
    bool sync_ = true;
    int clipDepth_ = 0;
    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<IDXGISwapChain1> swap_;
    ComPtr<ID2D1Factory1> factory_;
    ComPtr<ID2D1Device> d2dDevice_;
    ComPtr<ID2D1DeviceContext> dc_;
    ComPtr<ID2D1Bitmap1> target_;
    ComPtr<IDWriteFactory> write_;
    ComPtr<ID2D1SolidColorBrush> brush_;
    ComPtr<ID2D1LinearGradientBrush> glass_;
    uint32_t brushColor_ = 0;
    std::map<std::tuple<float, float, float, float, float>, ComPtr<ID2D1PathGeometry>> arcs_;
    mutable std::map<std::tuple<float,bool,bool>,ComPtr<IDWriteTextFormat>> formats_;
    mutable Layouts layouts_, previousLayouts_;
    NativeHeightField field_;
    ComPtr<ID2D1Bitmap> live_;
    std::vector<uint32_t> livePixels_;
    std::map<std::tuple<const uint8_t*, int, int, int, int>, ComPtr<ID2D1Bitmap>> tiles_;
    std::map<Key, ComPtr<ID2D1Effect>> shadows_;
    std::map<std::string, ComPtr<ID2D1Effect>> blurs_;
};

std::unique_ptr<Canvas> makeDirect2DCanvas(void* hwnd, int width, int height, bool sync) {
    auto canvas = std::make_unique<Direct2DCanvas>(static_cast<HWND>(hwnd), width, height, sync);
    if (!canvas->ready())
        return nullptr;
    return canvas;
}

void resizeDirect2DCanvas(Canvas& canvas, int width, int height) {
    if (auto* d2d = dynamic_cast<Direct2DCanvas*>(&canvas))
        d2d->resize(width, height);
}

void setDirect2DDpi(Canvas& canvas, int dpi) {
    if (auto* d2d = dynamic_cast<Direct2DCanvas*>(&canvas))
        d2d->setDpi(dpi);
}

void captureNextDirect2DFrame(Canvas& canvas, const std::string& path) {
    if (auto* d2d = dynamic_cast<Direct2DCanvas*>(&canvas))
        d2d->captureNext(path);
}

} // namespace ghovlz
