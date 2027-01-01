#include "overlay/OverlayRenderer.h"

#include "common/Logger.h"
#include "common/Strings.h"
#include "common/Utf8.h"
#include "overlay/OverlayInput.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_set>

namespace ts3vo {
namespace {

constexpr std::uintmax_t kMaxAvatarFileBytes = 10 * 1024 * 1024;
constexpr UINT           kMaxAvatarDimension = 4096;
constexpr std::size_t    kAvatarCacheSoftCap = 64;

D2D1_COLOR_F RgbToColorF(std::uint32_t rgb, float alpha = 1.0f) {
    return D2D1::ColorF(
        static_cast<float>((rgb >> 16) & 0xFFu) / 255.0f,
        static_cast<float>((rgb >> 8) & 0xFFu) / 255.0f,
        static_cast<float>(rgb & 0xFFu) / 255.0f,
        alpha);
}

struct ThemePalette {
    D2D1_COLOR_F bg;
    D2D1_COLOR_F border;
    D2D1_COLOR_F divider;
    D2D1_COLOR_F textPrimary;
    D2D1_COLOR_F textSecondary;
    D2D1_COLOR_F textMuted;
    D2D1_COLOR_F rowHover;
    D2D1_COLOR_F accent;
    D2D1_COLOR_F micMuted;
    D2D1_COLOR_F outputMuted;
    D2D1_COLOR_F outputOnlyMuted;
    D2D1_COLOR_F talkingDisabled;
};

ThemePalette GetPalette(const Settings& settings) {
    std::uint32_t accentRgb = 0x22C55Eu;
    ParseHexColor(settings.accentColorHex, accentRgb);

    ThemePalette p{};
    p.accent          = RgbToColorF(accentRgb, 1.0f);
    p.micMuted        = RgbToColorF(0xEF4444u, 1.0f);
    p.outputMuted     = RgbToColorF(0xF97316u, 1.0f);
    p.outputOnlyMuted = RgbToColorF(0xF59E0Bu, 1.0f);
    p.talkingDisabled = RgbToColorF(0xFBBF24u, 1.0f);

    switch (settings.theme) {
        case ThemePreset::Slate:
            p.bg            = RgbToColorF(0x131922u, 0.88f);
            p.border        = RgbToColorF(0x94A3B8u, 0.18f);
            p.divider       = RgbToColorF(0x94A3B8u, 0.14f);
            p.textPrimary   = RgbToColorF(0xFFFFFFu, 1.0f);
            p.textSecondary = RgbToColorF(0xE2E8F0u, 0.90f);
            p.textMuted     = RgbToColorF(0x94A3B8u, 0.80f);
            p.rowHover      = RgbToColorF(0xFFFFFFu, 0.05f);
            break;
        case ThemePreset::Midnight:
            p.bg            = RgbToColorF(0x090C12u, 0.90f);
            p.border        = RgbToColorF(0x818CF8u, 0.18f);
            p.divider       = RgbToColorF(0x818CF8u, 0.13f);
            p.textPrimary   = RgbToColorF(0xFFFFFFu, 1.0f);
            p.textSecondary = RgbToColorF(0xE0E7FFu, 0.90f);
            p.textMuted     = RgbToColorF(0x94A3B8u, 0.78f);
            p.rowHover      = RgbToColorF(0xFFFFFFu, 0.04f);
            break;
        case ThemePreset::Obsidian:
        default:
            p.bg            = RgbToColorF(0x101217u, 0.88f);
            p.border        = RgbToColorF(0xFFFFFFu, 0.10f);
            p.divider       = RgbToColorF(0xFFFFFFu, 0.09f);
            p.textPrimary   = RgbToColorF(0xFFFFFFu, 1.0f);
            p.textSecondary = RgbToColorF(0xE5E7EBu, 0.90f);
            p.textMuted     = RgbToColorF(0x9CA3AFu, 0.78f);
            p.rowHover      = RgbToColorF(0xFFFFFFu, 0.05f);
            break;
    }
    return p;
}

D2D1_RECT_F ToD2DRect(const RectF& r) {
    return D2D1::RectF(r.left, r.top, r.right, r.bottom);
}

} // namespace

OverlayRenderer::~OverlayRenderer() {
    Shutdown();
}

bool OverlayRenderer::Initialize() {
    if (!EnsureFactories()) {
        return false;
    }
    return EnsureRenderTarget();
}

void OverlayRenderer::Shutdown() {
    ReleaseSurface();
    ReleaseDeviceResources();
    dwriteFactory_.Reset();
    wicFactory_.Reset();
    d2dFactory_.Reset();
}

void OverlayRenderer::ReleaseDeviceResources() {
    avatarCache_.clear();
    ReleaseTextFormats();
    renderTarget_.Reset();
}

void OverlayRenderer::ReleaseSurface() {
    if (memDc_ && oldBitmap_) {
        SelectObject(memDc_, oldBitmap_);
        oldBitmap_ = nullptr;
    }
    if (dibBitmap_) {
        DeleteObject(dibBitmap_);
        dibBitmap_ = nullptr;
    }
    if (memDc_) {
        DeleteDC(memDc_);
        memDc_ = nullptr;
    }
    dibBits_  = nullptr;
    surfaceW_ = 0;
    surfaceH_ = 0;
}

void OverlayRenderer::ReleaseTextFormats() {
    headerFormat_.Reset();
    subtitleFormat_.Reset();
    nameFormat_.Reset();
    statusFormat_.Reset();
    initialsFormat_.Reset();
    footerFormat_.Reset();
    measureNormalFormat_.Reset();
    measureSemiBoldFormat_.Reset();
    cachedMeasureNormalPx_   = 0.0f;
    cachedMeasureSemiBoldPx_ = 0.0f;
    cachedFontScale_ = 0.0f;
    cachedFontPt_    = 0;
    cachedAvatarPx_  = 0;
}

float OverlayRenderer::MeasureTextWidth(std::wstring_view text, float fontSizePx, bool semiBold) {
    if (text.empty() || !EnsureFactories() || !dwriteFactory_) {
        return 0.0f;
    }
    const float clampedPx = (std::max)(7.0f, fontSizePx);
    auto& cachedFmt = semiBold ? measureSemiBoldFormat_ : measureNormalFormat_;
    float& cachedPx = semiBold ? cachedMeasureSemiBoldPx_ : cachedMeasureNormalPx_;
    if (!cachedFmt || std::abs(cachedPx - clampedPx) >= 0.01f) {
        cachedFmt.Reset();
        const HRESULT hrFmt = dwriteFactory_->CreateTextFormat(
            L"Segoe UI",
            nullptr,
            semiBold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            clampedPx,
            L"en-us",
            cachedFmt.GetAddressOf());
        if (FAILED(hrFmt) || !cachedFmt) {
            cachedPx = 0.0f;
            return 0.0f;
        }
        cachedFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        cachedPx = clampedPx;
    }

    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    const HRESULT hrLay = dwriteFactory_->CreateTextLayout(
        text.data(),
        static_cast<UINT32>(text.size()),
        cachedFmt.Get(),
        4096.0f,
        128.0f,
        layout.GetAddressOf());
    if (FAILED(hrLay) || !layout) {
        return 0.0f;
    }

    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(layout->GetMetrics(&metrics))) {
        return 0.0f;
    }
    return metrics.widthIncludingTrailingWhitespace;
}

bool OverlayRenderer::EnsureFactories() {
    if (!d2dFactory_) {
        const HRESULT hr = D2D1CreateFactory(
            D2D1_FACTORY_TYPE_SINGLE_THREADED,
            __uuidof(ID2D1Factory),
            reinterpret_cast<void**>(d2dFactory_.GetAddressOf()));
        if (FAILED(hr)) {
            Logger::Instance().Error("Renderer", "D2D1CreateFactory failed (hr=" + std::to_string(hr) + ")");
            return false;
        }
    }
    if (!dwriteFactory_) {
        const HRESULT hr = DWriteCreateFactory(
            DWRITE_FACTORY_TYPE_SHARED,
            __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(dwriteFactory_.GetAddressOf()));
        if (FAILED(hr)) {
            Logger::Instance().Error("Renderer", "DWriteCreateFactory failed (hr=" + std::to_string(hr) + ")");
            return false;
        }
    }
    if (!wicFactory_) {
        const HRESULT hr = CoCreateInstance(
            CLSID_WICImagingFactory,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(wicFactory_.GetAddressOf()));
        if (FAILED(hr)) {
            Logger::Instance().Warn("Renderer", "WICImagingFactory unavailable; avatars will use initials fallback");
        }
    }
    return true;
}

bool OverlayRenderer::EnsureRenderTarget() {
    if (renderTarget_) {
        return true;
    }
    if (!d2dFactory_) {
        return false;
    }

    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f,
        D2D1_RENDER_TARGET_USAGE_NONE,
        D2D1_FEATURE_LEVEL_DEFAULT);

    const HRESULT hr = d2dFactory_->CreateDCRenderTarget(&props, renderTarget_.GetAddressOf());
    if (FAILED(hr)) {
        Logger::Instance().Error("Renderer", "CreateDCRenderTarget failed (hr=" + std::to_string(hr) + ")");
        return false;
    }
    renderTarget_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    renderTarget_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    return true;
}

bool OverlayRenderer::EnsureSurface(int width, int height) {
    if (width <= 0 || height <= 0) {
        return false;
    }
    if (memDc_ && dibBitmap_ && surfaceW_ == width && surfaceH_ == height) {
        return true;
    }

    ReleaseSurface();

    HDC screenDc = GetDC(nullptr);
    memDc_ = CreateCompatibleDC(screenDc);
    ReleaseDC(nullptr, screenDc);
    if (!memDc_) {
        return false;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = width;
    bmi.bmiHeader.biHeight      = -height; // top-down DIB
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    dibBitmap_ = CreateDIBSection(memDc_, &bmi, DIB_RGB_COLORS, &dibBits_, nullptr, 0);
    if (!dibBitmap_ || !dibBits_) {
        ReleaseSurface();
        return false;
    }

    oldBitmap_ = SelectObject(memDc_, dibBitmap_);
    surfaceW_  = width;
    surfaceH_  = height;
    return true;
}

bool OverlayRenderer::EnsureTextFormats(const Settings& settings, float dpiScale) {
    if (headerFormat_ &&
        std::abs(cachedFontScale_ - dpiScale) < 0.01f &&
        cachedFontPt_ == settings.fontSizePt &&
        cachedAvatarPx_ == settings.avatarSizePx) {
        return true;
    }
    ReleaseTextFormats();

    const float basePx     = static_cast<float>(settings.fontSizePt) * dpiScale;
    const float initialsPx = (std::max)(7.5f * dpiScale, static_cast<float>(settings.avatarSizePx) * 0.44f * dpiScale);
    const wchar_t* fontFamily = L"Segoe UI";

    auto makeFmt = [&](float sizePx, DWRITE_FONT_WEIGHT weight,
                       DWRITE_TEXT_ALIGNMENT hAlign, DWRITE_PARAGRAPH_ALIGNMENT vAlign,
                       Microsoft::WRL::ComPtr<IDWriteTextFormat>& out) -> bool {
        const HRESULT hr = dwriteFactory_->CreateTextFormat(
            fontFamily, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            (std::max)(7.0f, sizePx), L"en-us", out.GetAddressOf());
        if (FAILED(hr)) {
            return false;
        }
        out->SetTextAlignment(hAlign);
        out->SetParagraphAlignment(vAlign);
        out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        return true;
    };

    const bool ok =
        makeFmt(basePx * 0.78f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, headerFormat_) &&
        makeFmt(basePx * 0.84f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, subtitleFormat_) &&
        makeFmt(basePx * 1.00f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, nameFormat_) &&
        makeFmt(basePx * 0.76f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, statusFormat_) &&
        makeFmt(initialsPx,     DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, initialsFormat_) &&
        makeFmt(basePx * 0.80f, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, footerFormat_);

    if (ok) {
        cachedFontScale_ = dpiScale;
        cachedFontPt_    = settings.fontSizePt;
        cachedAvatarPx_  = settings.avatarSizePx;
    }
    return ok;
}

ID2D1Bitmap* OverlayRenderer::GetOrLoadAvatar(const std::string& utf8Path) {
    if (utf8Path.empty() || !wicFactory_ || !renderTarget_) {
        return nullptr;
    }

    const std::filesystem::path fsPath(utf8::ToWide(utf8Path));
    std::error_code ec;
    if (!std::filesystem::is_regular_file(fsPath, ec) || ec) {
        return nullptr;
    }
    const auto fileSize = std::filesystem::file_size(fsPath, ec);
    if (ec || fileSize == 0 || fileSize > kMaxAvatarFileBytes) {
        return nullptr;
    }
    const auto writeTime = std::filesystem::last_write_time(fsPath, ec);
    if (ec) {
        return nullptr;
    }

    auto it = avatarCache_.find(utf8Path);
    if (it != avatarCache_.end() && it->second.writeTime == writeTime) {
        if (it->second.failed) {
            return nullptr;
        }
        return it->second.bitmap.Get();
    }

    AvatarCacheEntry entry;
    entry.path      = utf8Path;
    entry.writeTime = writeTime;
    entry.failed    = true;

    Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
    HRESULT hr = wicFactory_->CreateDecoderFromFilename(
        fsPath.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.GetAddressOf());
    if (SUCCEEDED(hr)) {
        Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
        hr = decoder->GetFrame(0, frame.GetAddressOf());
        UINT srcW = 0;
        UINT srcH = 0;
        if (SUCCEEDED(hr)) {
            hr = frame->GetSize(&srcW, &srcH);
        }
        if (SUCCEEDED(hr) && srcW > 0 && srcH > 0 && srcW <= kMaxAvatarDimension && srcH <= kMaxAvatarDimension) {
            const UINT targetDim = 96;
            Microsoft::WRL::ComPtr<IWICBitmapSource> source = frame;
            if (srcW > targetDim || srcH > targetDim) {
                Microsoft::WRL::ComPtr<IWICBitmapScaler> scaler;
                if (SUCCEEDED(wicFactory_->CreateBitmapScaler(scaler.GetAddressOf()))) {
                    const float aspect = static_cast<float>(srcW) / static_cast<float>(srcH);
                    UINT dstW = targetDim;
                    UINT dstH = targetDim;
                    if (aspect > 1.0f) {
                        dstH = (std::max)(1u, static_cast<UINT>(std::lround(targetDim / aspect)));
                    } else {
                        dstW = (std::max)(1u, static_cast<UINT>(std::lround(targetDim * aspect)));
                    }
                    if (SUCCEEDED(scaler->Initialize(frame.Get(), dstW, dstH, WICBitmapInterpolationModeFant))) {
                        source = scaler;
                        srcW   = dstW;
                        srcH   = dstH;
                    }
                }
            }

            Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
            hr = wicFactory_->CreateFormatConverter(converter.GetAddressOf());
            if (SUCCEEDED(hr)) {
                hr = converter->Initialize(
                    source.Get(),
                    GUID_WICPixelFormat32bppPBGRA,
                    WICBitmapDitherTypeNone,
                    nullptr,
                    0.0,
                    WICBitmapPaletteTypeCustom);
            }
            if (SUCCEEDED(hr)) {
                hr = renderTarget_->CreateBitmapFromWicBitmap(
                    converter.Get(), nullptr, entry.bitmap.GetAddressOf());
            }
            if (SUCCEEDED(hr) && entry.bitmap) {
                entry.pixelW = srcW;
                entry.pixelH = srcH;
                entry.failed = false;
            }
        }
    }

    ID2D1Bitmap* result = entry.failed ? nullptr : entry.bitmap.Get();
    avatarCache_[utf8Path] = std::move(entry);
    return result;
}

void OverlayRenderer::PruneAvatarCache(const OverlaySnapshot& snapshot) {
    if (avatarCache_.size() <= kAvatarCacheSoftCap) {
        return;
    }
    std::unordered_set<std::string> active;
    for (const auto& m : snapshot.members) {
        if (!m.avatarPath.empty()) {
            active.insert(m.avatarPath);
        }
    }
    for (auto it = avatarCache_.begin(); it != avatarCache_.end(); ) {
        if (active.find(it->first) == active.end()) {
            it = avatarCache_.erase(it);
        } else {
            ++it;
        }
    }
}

void OverlayRenderer::DrawEllipsizedText(ID2D1RenderTarget* rt,
                                         const std::wstring& text,
                                         IDWriteTextFormat* format,
                                         const RectF& rect,
                                         ID2D1Brush* brush,
                                         bool withShadow,
                                         float shadowScale) {
    const float w = (std::max)(1.0f, rect.Width());
    const float h = (std::max)(1.0f, rect.Height());

    Microsoft::WRL::ComPtr<IDWriteTextLayout> textLayout;
    if (FAILED(dwriteFactory_->CreateTextLayout(
            text.c_str(), static_cast<UINT32>(text.size()), format, w, h, textLayout.GetAddressOf()))) {
        return;
    }

    Microsoft::WRL::ComPtr<IDWriteInlineObject> ellipsis;
    if (SUCCEEDED(dwriteFactory_->CreateEllipsisTrimmingSign(format, ellipsis.GetAddressOf()))) {
        DWRITE_TRIMMING trimming{};
        trimming.granularity = DWRITE_TRIMMING_GRANULARITY_CHARACTER;
        textLayout->SetTrimming(&trimming, ellipsis.Get());
    }

    if (withShadow) {
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> shadowBrush;
        if (SUCCEEDED(rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.88f), shadowBrush.GetAddressOf())) && shadowBrush) {
            const float off = (std::max)(1.0f, 1.1f * shadowScale);
            rt->DrawTextLayout(D2D1::Point2F(rect.left + off, rect.top + off), textLayout.Get(), shadowBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
    }

    rt->DrawTextLayout(D2D1::Point2F(rect.left, rect.top), textLayout.Get(), brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void OverlayRenderer::DrawHardwareCrossBadge(ID2D1RenderTarget* rt, const RectF& box, float scale) {
    const float r          = (std::min)(box.Width(), box.Height()) * 0.5f;
    const float backStroke = (std::max)(2.0f, 2.35f * scale);
    const float fgStroke   = (std::max)(1.1f, 1.25f * scale);
    const float d          = (std::max)(1.45f * scale, r * 0.27f);
    const float inset      = d + backStroke * 0.42f;
    const float cx         = box.right - inset;
    const float cy         = box.bottom - inset;

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(0.05f, 0.06f, 0.09f, 0.96f), brush.GetAddressOf())) || !brush) {
        return;
    }

    // Dark cutout halo behind crisp steel-white 'X', kept strictly inside box so it never bleeds into icon gaps.
    rt->DrawLine(D2D1::Point2F(cx - d, cy - d), D2D1::Point2F(cx + d, cy + d), brush.Get(), backStroke);
    rt->DrawLine(D2D1::Point2F(cx - d, cy + d), D2D1::Point2F(cx + d, cy - d), brush.Get(), backStroke);

    brush->SetColor(RgbToColorF(0xE2E8F0u, 1.0f));
    rt->DrawLine(D2D1::Point2F(cx - d, cy - d), D2D1::Point2F(cx + d, cy + d), brush.Get(), fgStroke);
    rt->DrawLine(D2D1::Point2F(cx - d, cy + d), D2D1::Point2F(cx + d, cy - d), brush.Get(), fgStroke);
}

void OverlayRenderer::DrawMicIcon(ID2D1RenderTarget* rt,
                                  const RectF& box,
                                  D2D1_COLOR_F color,
                                  bool muted,
                                  bool hardwareDisabled,
                                  bool withShadow,
                                  float scale) {
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(color, brush.GetAddressOf())) || !brush) {
        return;
    }

    const float cx = (box.left + box.right) * 0.5f;
    const float cy = (box.top + box.bottom) * 0.5f;
    const float r  = (std::min)(box.Width(), box.Height()) * 0.5f;
    const float stroke = (std::max)(1.2f, 1.4f * scale);

    if (withShadow) {
        brush->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.62f));
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r * 0.94f, r * 0.94f), brush.Get());
        brush->SetColor(color);
    }

    // Microphone capsule
    const D2D1_ROUNDED_RECT cap = D2D1::RoundedRect(
        D2D1::RectF(cx - r * 0.28f, cy - r * 0.72f, cx + r * 0.28f, cy + r * 0.08f),
        r * 0.28f, r * 0.28f);
    rt->FillRoundedRectangle(cap, brush.Get());

    // U-shaped cradle arc
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> arcGeom;
    if (SUCCEEDED(d2dFactory_->CreatePathGeometry(arcGeom.GetAddressOf()))) {
        Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(arcGeom->Open(sink.GetAddressOf()))) {
            const float aw = r * 0.54f;
            sink->BeginFigure(D2D1::Point2F(cx - aw, cy - r * 0.10f), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddArc(D2D1::ArcSegment(
                D2D1::Point2F(cx + aw, cy - r * 0.10f),
                D2D1::SizeF(aw, aw * 0.92f),
                0.0f,
                D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                D2D1_ARC_SIZE_SMALL));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            rt->DrawGeometry(arcGeom.Get(), brush.Get(), stroke);
        }
    }

    // Stem + base
    rt->DrawLine(D2D1::Point2F(cx, cy + r * 0.40f), D2D1::Point2F(cx, cy + r * 0.72f), brush.Get(), stroke);
    rt->DrawLine(D2D1::Point2F(cx - r * 0.36f, cy + r * 0.72f), D2D1::Point2F(cx + r * 0.36f, cy + r * 0.72f), brush.Get(), stroke);

    if (hardwareDisabled) {
        DrawHardwareCrossBadge(rt, box, scale);
    } else if (muted) {
        rt->DrawLine(
            D2D1::Point2F(cx - r * 0.72f, cy - r * 0.72f),
            D2D1::Point2F(cx + r * 0.72f, cy + r * 0.72f),
            brush.Get(), stroke * 1.15f);
    }
}

void OverlayRenderer::DrawHeadphoneIcon(ID2D1RenderTarget* rt,
                                        const RectF& box,
                                        D2D1_COLOR_F color,
                                        bool muted,
                                        bool outputOnly,
                                        bool hardwareDisabled,
                                        bool withShadow,
                                        float scale) {
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(color, brush.GetAddressOf())) || !brush) {
        return;
    }

    const float cx = (box.left + box.right) * 0.5f;
    const float cy = (box.top + box.bottom) * 0.5f;
    const float r  = (std::min)(box.Width(), box.Height()) * 0.5f;
    const float stroke = (std::max)(1.2f, 1.4f * scale);

    if (withShadow) {
        brush->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.62f));
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r * 0.94f, r * 0.94f), brush.Get());
        brush->SetColor(color);
    }

    // Headband arc
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> band;
    if (SUCCEEDED(d2dFactory_->CreatePathGeometry(band.GetAddressOf()))) {
        Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(band->Open(sink.GetAddressOf()))) {
            const float bw = r * 0.62f;
            sink->BeginFigure(D2D1::Point2F(cx - bw, cy + r * 0.14f), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddArc(D2D1::ArcSegment(
                D2D1::Point2F(cx + bw, cy + r * 0.14f),
                D2D1::SizeF(bw, bw * 1.05f),
                0.0f,
                D2D1_SWEEP_DIRECTION_CLOCKWISE,
                D2D1_ARC_SIZE_SMALL));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            rt->DrawGeometry(band.Get(), brush.Get(), stroke);
        }
    }

    // Ear cups
    rt->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(cx - r * 0.74f, cy + r * 0.04f, cx - r * 0.40f, cy + r * 0.64f), r * 0.14f, r * 0.14f),
        brush.Get());
    rt->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(cx + r * 0.40f, cy + r * 0.04f, cx + r * 0.74f, cy + r * 0.64f), r * 0.14f, r * 0.14f),
        brush.Get());

    if (hardwareDisabled) {
        DrawHardwareCrossBadge(rt, box, scale);
    } else if (muted) {
        if (outputOnly) {
            // Subtle half-cross in upper-right to distinguish output-only mute visually.
            rt->DrawLine(
                D2D1::Point2F(cx - r * 0.48f, cy - r * 0.56f),
                D2D1::Point2F(cx + r * 0.62f, cy + r * 0.52f),
                brush.Get(), stroke * 1.05f);
            // Tiny green active-mic dot in bottom-center to signify mic may remain active.
            Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> dotBrush;
            if (SUCCEEDED(rt->CreateSolidColorBrush(RgbToColorF(0x22C55Eu, 0.9f), dotBrush.GetAddressOf()))) {
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy + r * 0.55f), r * 0.18f, r * 0.18f), dotBrush.Get());
            }
        } else {
            rt->DrawLine(
                D2D1::Point2F(cx - r * 0.76f, cy - r * 0.70f),
                D2D1::Point2F(cx + r * 0.76f, cy + r * 0.72f),
                brush.Get(), stroke * 1.15f);
        }
    }
}

void OverlayRenderer::DrawMemberIcon(ID2D1RenderTarget* rt,
                                     MemberIconKind kind,
                                     const RectF& box,
                                     D2D1_COLOR_F micMutedColor,
                                     D2D1_COLOR_F micHardwareColor,
                                     D2D1_COLOR_F outputMutedColor,
                                     D2D1_COLOR_F outputOnlyColor,
                                     D2D1_COLOR_F unknownColor,
                                     bool withShadow,
                                     float scale) {
    // Cool slate-gray body for disconnected/disabled audio hardware (#94A3B8) — unmistakably distinct
    // from soft-mute red/orange/amber slashes and the solid red recording dot (#EF4444).
    const D2D1_COLOR_F hwOffColor = RgbToColorF(0x94A3B8u, 0.92f);

    switch (kind) {
        case MemberIconKind::Unknown:
            DrawUnknownIcon(rt, box, unknownColor, withShadow, scale);
            break;
        case MemberIconKind::MicMuted:
            DrawMicIcon(rt, box, micMutedColor, true, false, withShadow, scale);
            break;
        case MemberIconKind::MicHardwareOff:
            DrawMicIcon(rt, box, micHardwareColor, false, true, withShadow, scale);
            break;
        case MemberIconKind::OutputMuted:
            DrawHeadphoneIcon(rt, box, outputMutedColor, true, false, false, withShadow, scale);
            break;
        case MemberIconKind::OutputOnlyMuted:
            DrawHeadphoneIcon(rt, box, outputOnlyColor, true, true, false, withShadow, scale);
            break;
        case MemberIconKind::OutputHardwareOff:
            DrawHeadphoneIcon(rt, box, hwOffColor, false, false, true, withShadow, scale);
            break;
        case MemberIconKind::None:
        default:
            break;
    }
}

void OverlayRenderer::DrawUnknownIcon(ID2D1RenderTarget* rt, const RectF& box, D2D1_COLOR_F color, bool withShadow, float scale) {
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(color, brush.GetAddressOf())) || !brush) {
        return;
    }
    const float cx   = (box.left + box.right) * 0.5f;
    const float cy   = (box.top + box.bottom) * 0.5f;
    const float boxR = (std::min)(box.Width(), box.Height()) * 0.5f;
    const float r    = boxR * 0.72f;
    if (withShadow) {
        brush->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.62f));
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), boxR * 0.90f, boxR * 0.90f), brush.Get());
        brush->SetColor(color);
    }
    rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), brush.Get(), (std::max)(1.0f, 1.2f * scale));
    rt->DrawLine(D2D1::Point2F(cx - r * 0.45f, cy), D2D1::Point2F(cx + r * 0.45f, cy), brush.Get(), (std::max)(1.0f, 1.2f * scale));
}

void OverlayRenderer::DrawSignalAlertIcon(ID2D1RenderTarget* rt,
                                          const RectF& box,
                                          D2D1_COLOR_F activeColor,
                                          ConnectionHealthLevel level,
                                          bool withShadow,
                                          float scale) {
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(activeColor, brush.GetAddressOf())) || !brush) {
        return;
    }

    // 3 ascending network signal bars (intentionally distinct from the solid red recording circle).
    const float w   = (std::max)(6.0f, box.Width());
    const float h   = (std::max)(6.0f, box.Height());
    const float gap = (std::max)(1.0f, w * 0.14f);
    const float barW = (w - gap * 2.0f) / 3.0f;
    const float baseBottom = box.bottom - h * 0.08f;
    const float barHeights[3] = { h * 0.34f, h * 0.60f, h * 0.86f };
    const int litBars = (level == ConnectionHealthLevel::Critical) ? 1 : 2;
    const float radius = (std::max)(0.6f, barW * 0.28f);

    if (withShadow) {
        const float pad = (std::max)(0.8f, 1.0f * scale);
        brush->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.82f));
        for (int i = 0; i < 3; ++i) {
            const float x0 = box.left + static_cast<float>(i) * (barW + gap);
            const float y0 = baseBottom - barHeights[i];
            rt->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(x0 - pad * 0.4f, y0 - pad * 0.4f, x0 + barW + pad * 0.7f, baseBottom + pad * 0.7f),
                                  radius, radius),
                brush.Get());
        }
    }

    for (int i = 0; i < 3; ++i) {
        const float x0 = box.left + static_cast<float>(i) * (barW + gap);
        const float y0 = baseBottom - barHeights[i];
        if (i < litBars) {
            brush->SetColor(activeColor);
        } else {
            brush->SetColor(D2D1::ColorF(activeColor.r, activeColor.g, activeColor.b, 0.28f));
        }
        rt->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(x0, y0, x0 + barW, baseBottom), radius, radius),
            brush.Get());
    }

    // Subtle slash across the top-right bar on Critical loss/ping so severity reads even without color vision.
    if (level == ConnectionHealthLevel::Critical) {
        const float stroke = (std::max)(1.1f, 1.3f * scale);
        brush->SetColor(activeColor);
        rt->DrawLine(
            D2D1::Point2F(box.left + w * 0.56f, box.top + h * 0.08f),
            D2D1::Point2F(box.right - w * 0.02f, box.top + h * 0.50f),
            brush.Get(), stroke);
    }
}

void OverlayRenderer::DrawGearIcon(ID2D1RenderTarget* rt, const RectF& box, D2D1_COLOR_F color, float scale) {
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(color, brush.GetAddressOf()))) {
        return;
    }
    const float cx = (box.left + box.right) * 0.5f;
    const float cy = (box.top + box.bottom) * 0.5f;
    const float r  = (std::min)(box.Width(), box.Height()) * 0.30f;
    const float stroke = (std::max)(1.2f, 1.35f * scale);

    rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), brush.Get(), stroke);
    for (int i = 0; i < 6; ++i) {
        const float angle = static_cast<float>(i) * 3.14159265f / 3.0f;
        const float cs = std::cos(angle);
        const float sn = std::sin(angle);
        rt->DrawLine(
            D2D1::Point2F(cx + cs * r * 1.05f, cy + sn * r * 1.05f),
            D2D1::Point2F(cx + cs * r * 1.55f, cy + sn * r * 1.55f),
            brush.Get(), stroke);
    }
}

void OverlayRenderer::DrawCheckIcon(ID2D1RenderTarget* rt, const RectF& box, D2D1_COLOR_F color, float scale) {
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(color, brush.GetAddressOf()))) {
        return;
    }
    const float cx = (box.left + box.right) * 0.5f;
    const float cy = (box.top + box.bottom) * 0.5f;
    const float r  = (std::min)(box.Width(), box.Height()) * 0.34f;
    const float stroke = (std::max)(1.4f, 1.6f * scale);

    rt->DrawLine(D2D1::Point2F(cx - r * 0.85f, cy + r * 0.05f), D2D1::Point2F(cx - r * 0.20f, cy + r * 0.70f), brush.Get(), stroke);
    rt->DrawLine(D2D1::Point2F(cx - r * 0.20f, cy + r * 0.70f), D2D1::Point2F(cx + r * 0.90f, cy - r * 0.65f), brush.Get(), stroke);
}

void OverlayRenderer::DrawResizeGrip(ID2D1RenderTarget* rt, const RectF& box, D2D1_COLOR_F color, float scale) {
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(color, brush.GetAddressOf()))) {
        return;
    }
    const float stroke = (std::max)(1.0f, 1.2f * scale);
    for (int i = 0; i < 3; ++i) {
        const float off = static_cast<float>(i) * 3.5f * scale;
        rt->DrawLine(
            D2D1::Point2F(box.right - 2.0f * scale - off, box.bottom - 1.5f * scale),
            D2D1::Point2F(box.right - 1.5f * scale, box.bottom - 2.0f * scale - off),
            brush.Get(), stroke);
    }
}

bool OverlayRenderer::Render(HWND hwnd,
                             const OverlaySnapshot& snapshot,
                             const OverlayLayout& layout,
                             const Settings& settings,
                             int screenX,
                             int screenY,
                             bool editMode,
                             float pulsePhase,
                             int hoverZone) {
    if (!hwnd || !EnsureFactories()) {
        return false;
    }

    const int width  = (std::max)(1, static_cast<int>(std::lround(layout.width)));
    const int height = (std::max)(1, static_cast<int>(std::lround(layout.height)));
    if (!EnsureSurface(width, height)) {
        return false;
    }

    const RECT bindRect{ 0, 0, width, height };
    const ThemePalette palette = GetPalette(settings);
    const float s = layout.scale;

    bool drawn = false;
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (!EnsureRenderTarget() || !EnsureTextFormats(settings, layout.scale)) {
            return false;
        }
        HRESULT hr = renderTarget_->BindDC(memDc_, &bindRect);
        if (FAILED(hr)) {
            ReleaseDeviceResources();
            continue;
        }

        renderTarget_->BeginDraw();
    renderTarget_->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

    const bool superCompact = settings.superCompactMode;
    const bool showAvatars  = settings.showAvatars && !superCompact;
    const bool drawCard     = !superCompact || editMode;

    // Rounded translucent card background (omitted entirely in Super Compact mode outside Edit Mode)
    const float halfBorder = layout.borderThickness * 0.5f;
    const D2D1_ROUNDED_RECT cardRect = D2D1::RoundedRect(
        D2D1::RectF(halfBorder, halfBorder, layout.width - halfBorder, layout.height - halfBorder),
        layout.cornerRadius, layout.cornerRadius);

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(renderTarget_->CreateSolidColorBrush(palette.bg, brush.GetAddressOf())) || !brush) {
        renderTarget_->EndDraw();
        return false;
    }
    if (drawCard) {
        if (superCompact && editMode) {
            // Faint drag/resize hitbox backdrop while editing Super Compact mode
            brush->SetColor(D2D1::ColorF(palette.bg.r, palette.bg.g, palette.bg.b, 0.45f));
        } else {
            brush->SetColor(palette.bg);
        }
        renderTarget_->FillRoundedRectangle(cardRect, brush.Get());

        if (editMode) {
            brush->SetColor(D2D1::ColorF(palette.accent.r, palette.accent.g, palette.accent.b, 0.85f));
            renderTarget_->DrawRoundedRectangle(cardRect, brush.Get(), layout.borderThickness * 1.5f);
        } else {
            brush->SetColor(palette.border);
            renderTarget_->DrawRoundedRectangle(cardRect, brush.Get(), layout.borderThickness);
        }
    }

        // Edit Mode control bar (omitted completely during normal gameplay)
        if (layout.showHeaderBar) {
            brush->SetColor(palette.accent);
            DrawEllipsizedText(renderTarget_.Get(),
                               strings::kOverlayEditBadge,
                               headerFormat_.Get(),
                               layout.titleRect,
                               brush.Get());

            const auto hit = static_cast<OverlayHitZone>(hoverZone);
            if (hit == OverlayHitZone::EditDoneButton) {
                brush->SetColor(D2D1::ColorF(1, 1, 1, 0.14f));
                renderTarget_->FillRoundedRectangle(D2D1::RoundedRect(ToD2DRect(layout.editBtnRect), 4.0f * s, 4.0f * s), brush.Get());
            }
            if (hit == OverlayHitZone::SettingsButton) {
                brush->SetColor(D2D1::ColorF(1, 1, 1, 0.14f));
                renderTarget_->FillRoundedRectangle(D2D1::RoundedRect(ToD2DRect(layout.settingsBtnRect), 4.0f * s, 4.0f * s), brush.Get());
            }
            DrawCheckIcon(renderTarget_.Get(), layout.editBtnRect, palette.accent, s);
            DrawGearIcon(renderTarget_.Get(), layout.settingsBtnRect, palette.textSecondary, s);
        }

        // Optional compact server / channel line
        if (layout.showChannelLine && layout.channelRect.Height() > 0.0f) {
            std::wstring line;
            if (settings.showServerName && !snapshot.serverName.empty()) {
                line += utf8::ToWide(snapshot.serverName);
            }
            if (settings.showChannelName && !snapshot.channelName.empty()) {
                if (!line.empty()) line += L" / ";
                line += utf8::ToWide(snapshot.channelName);
            }
            brush->SetColor(palette.textMuted);
            DrawEllipsizedText(renderTarget_.Get(), line, subtitleFormat_.Get(), layout.channelRect, brush.Get(), superCompact, s);
        }

        if (layout.showHeaderDivider) {
            brush->SetColor(palette.divider);
            renderTarget_->DrawLine(
                D2D1::Point2F(layout.paddingX, layout.headerDividerY),
                D2D1::Point2F(layout.width - layout.paddingX, layout.headerDividerY),
                brush.Get(), (std::max)(1.0f, 1.0f * s));
        }

        // Empty / disconnected compact pill OR 1..10 single-line member rows
        const float pulseNorm = settings.speakingPulse ? (0.55f + 0.45f * std::sin(pulsePhase)) : 1.0f;

        if (layout.rows.empty()) {
            std::wstring emptyMsg = strings::kOverlayEmptyChannel;
            if (!snapshot.connected) {
                emptyMsg = strings::kOverlayNoServer;
            } else if (!snapshot.inChannel) {
                emptyMsg = strings::kOverlayNoChannel;
            }
            const float dotR = 3.0f * s;
            const float dotX = layout.emptyStateRect.left + dotR;
            const float dotY = (layout.emptyStateRect.top + layout.emptyStateRect.bottom) * 0.5f;
            if (superCompact) {
                brush->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.72f));
                renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dotX, dotY), dotR + 1.0f * s, dotR + 1.0f * s), brush.Get());
            }
            brush->SetColor(D2D1::ColorF(palette.textMuted.r, palette.textMuted.g, palette.textMuted.b, 0.55f));
            renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dotX, dotY), dotR, dotR), brush.Get());

            const RectF msgBox{
                dotX + dotR + 6.0f * s,
                layout.emptyStateRect.top,
                layout.emptyStateRect.right,
                layout.emptyStateRect.bottom
            };
            brush->SetColor(palette.textMuted);
            DrawEllipsizedText(renderTarget_.Get(), emptyMsg, subtitleFormat_.Get(), msgBox, brush.Get(), superCompact, s);
        } else {
            for (const auto& row : layout.rows) {
                const auto& member = snapshot.members[row.memberIndex];
                const bool highlightSpeak = settings.speakingHighlight && member.isSpeaking;
                const bool highlightSelfDisabled = settings.speakingHighlight && member.isSelf && member.talkingWhileDisabled;
                const bool isAnyMuted = (member.inputMuted == TriState::True ||
                                         member.outputMuted == TriState::True ||
                                         member.outputOnlyMuted == TriState::True ||
                                         member.inputHardware == TriState::False ||
                                         member.outputHardware == TriState::False);

                // Subtle Discord-style row pill highlight when speaking (disabled in Super Compact mode)
                if (!superCompact) {
                    if (highlightSpeak) {
                        brush->SetColor(D2D1::ColorF(palette.accent.r, palette.accent.g, palette.accent.b, 0.14f + 0.07f * pulseNorm));
                        renderTarget_->FillRoundedRectangle(D2D1::RoundedRect(ToD2DRect(row.rowRect), 5.0f * s, 5.0f * s), brush.Get());
                    } else if (highlightSelfDisabled) {
                        brush->SetColor(D2D1::ColorF(palette.talkingDisabled.r, palette.talkingDisabled.g, palette.talkingDisabled.b, 0.13f));
                        renderTarget_->FillRoundedRectangle(D2D1::RoundedRect(ToD2DRect(row.rowRect), 5.0f * s, 5.0f * s), brush.Get());
                    }
                }

                // Avatar circle or minimal status dot
                const float acx = (row.avatarRect.left + row.avatarRect.right) * 0.5f;
                const float acy = (row.avatarRect.top + row.avatarRect.bottom) * 0.5f;
                const float ar  = (std::min)(row.avatarRect.Width(), row.avatarRect.Height()) * 0.5f;

                if (showAvatars) {
                    ID2D1Bitmap* avatarBmp = GetOrLoadAvatar(member.avatarPath);
                    if (avatarBmp) {
                        const D2D1_SIZE_F bmpSize = avatarBmp->GetSize();
                        const float scaleX = (ar * 2.0f) / (std::max)(1.0f, bmpSize.width);
                        const float scaleY = (ar * 2.0f) / (std::max)(1.0f, bmpSize.height);
                        const float coverScale = (std::max)(scaleX, scaleY);
                        const float drawW = bmpSize.width * coverScale;
                        const float drawH = bmpSize.height * coverScale;
                        const float tx = acx - drawW * 0.5f;
                        const float ty = acy - drawH * 0.5f;

                        Microsoft::WRL::ComPtr<ID2D1BitmapBrush> bmpBrush;
                        if (SUCCEEDED(renderTarget_->CreateBitmapBrush(
                                avatarBmp,
                                D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR),
                                D2D1::BrushProperties(isAnyMuted && !highlightSpeak ? 0.65f : 1.0f,
                                                      D2D1::Matrix3x2F::Scale(coverScale, coverScale) * D2D1::Matrix3x2F::Translation(tx, ty)),
                                bmpBrush.GetAddressOf()))) {
                            renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(acx, acy), ar, ar), bmpBrush.Get());
                        }
                    } else {
                        const std::uint32_t fallbackRgb = PickAvatarFallbackColor(member.nickname, member.clientId);
                        brush->SetColor(RgbToColorF(fallbackRgb, (isAnyMuted && !highlightSpeak) ? 0.62f : 0.90f));
                        renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(acx, acy), ar, ar), brush.Get());

                        brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.96f));
                        const std::wstring initials = BuildInitials(member.nickname);
                        renderTarget_->DrawText(
                            initials.c_str(),
                            static_cast<UINT32>(initials.size()),
                            initialsFormat_.Get(),
                            ToD2DRect(row.avatarRect),
                            brush.Get(),
                            D2D1_DRAW_TEXT_OPTIONS_CLIP);
                    }

                    // Crisp Discord-style speaking ring around avatar
                    if (highlightSpeak) {
                        brush->SetColor(D2D1::ColorF(palette.accent.r, palette.accent.g, palette.accent.b, 0.34f * pulseNorm));
                        renderTarget_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(acx, acy), ar + 1.6f * s, ar + 1.6f * s), brush.Get(), 2.2f * s);
                        brush->SetColor(D2D1::ColorF(palette.accent.r, palette.accent.g, palette.accent.b, 0.98f));
                        renderTarget_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(acx, acy), ar + 0.4f * s, ar + 0.4f * s), brush.Get(), 1.6f * s);
                    } else if (highlightSelfDisabled) {
                        brush->SetColor(palette.talkingDisabled);
                        renderTarget_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(acx, acy), ar + 0.5f * s, ar + 0.5f * s), brush.Get(), 1.6f * s);
                    }
                } else {
                    if (superCompact) {
                        // Subtle dark halo so the dot remains readable over bright game scenes
                        brush->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.72f));
                        renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(acx, acy), ar + 1.0f * s, ar + 1.0f * s), brush.Get());
                    }
                    if (highlightSpeak) {
                        if (superCompact && settings.speakingPulse) {
                            brush->SetColor(D2D1::ColorF(palette.accent.r, palette.accent.g, palette.accent.b, 0.42f * pulseNorm));
                            renderTarget_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(acx, acy), ar + 1.6f * s, ar + 1.6f * s), brush.Get(), 1.4f * s);
                        }
                        brush->SetColor(palette.accent);
                    } else if (highlightSelfDisabled) {
                        brush->SetColor(palette.talkingDisabled);
                    } else {
                        brush->SetColor(D2D1::ColorF(palette.textMuted.r, palette.textMuted.g, palette.textMuted.b, superCompact ? 0.68f : 0.50f));
                    }
                    renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(acx, acy), ar, ar), brush.Get());
                }

                // Single-line compact nickname: bright white while speaking, soft while idle, dimmed while muted
                const std::wstring wideNick = utf8::ToWide(member.nickname);
                if (highlightSpeak) {
                    brush->SetColor(superCompact ? palette.accent : palette.textPrimary);
                } else if (highlightSelfDisabled) {
                    brush->SetColor(palette.talkingDisabled);
                } else if (isAnyMuted) {
                    brush->SetColor(palette.textMuted);
                } else {
                    brush->SetColor(superCompact ? palette.textPrimary : palette.textSecondary);
                }
                DrawEllipsizedText(renderTarget_.Get(), wideNick, nameFormat_.Get(), row.textRect, brush.Get(), superCompact, s);

                // Right-side icons shown ONLY for mute / deafen / hardware-off / unknown states
                if (row.iconCount > 0) {
                    const MemberIconPlan iconPlan = ResolveMemberIcons(member);
                    const D2D1_COLOR_F micColor   = highlightSelfDisabled ? palette.talkingDisabled : palette.micMuted;
                    const D2D1_COLOR_F micHwColor = highlightSelfDisabled ? palette.talkingDisabled : RgbToColorF(0x94A3B8u, 0.92f);
                    if (iconPlan.count >= 1) {
                        DrawMemberIcon(renderTarget_.Get(), iconPlan.primary, row.statusIconRect,
                                       micColor, micHwColor, palette.outputMuted, palette.outputOnlyMuted, palette.textMuted,
                                       superCompact, s);
                    }
                    if (iconPlan.count >= 2) {
                        DrawMemberIcon(renderTarget_.Get(), iconPlan.secondary, row.secondaryIconRect,
                                       micColor, micHwColor, palette.outputMuted, palette.outputOnlyMuted, palette.textMuted,
                                       superCompact, s);
                    }
                }

                // Tiny crisp red recording dot (privacy cue for CLIENT_IS_RECORDING == 1)
                if (row.isRecording) {
                    const float rcx = (row.recordingDotRect.left + row.recordingDotRect.right) * 0.5f;
                    const float rcy = (row.recordingDotRect.top + row.recordingDotRect.bottom) * 0.5f;
                    const float rr  = (std::min)(row.recordingDotRect.Width(), row.recordingDotRect.Height()) * 0.5f;

                    // Subtle dark halo so the dot pops cleanly over bright games or green speaking rows
                    brush->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, superCompact ? 0.80f : 0.65f));
                    renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(rcx, rcy), rr + 1.0f * s, rr + 1.0f * s), brush.Get());

                    // Soft outer ring + vivid solid recording dot (0% idle CPU, no blinking)
                    brush->SetColor(D2D1::ColorF(0.94f, 0.27f, 0.27f, 0.35f));
                    renderTarget_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(rcx, rcy), rr + 1.1f * s, rr + 1.1f * s), brush.Get(), 1.1f * s);
                    brush->SetColor(RgbToColorF(0xEF4444u, 1.0f));
                    renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(rcx, rcy), rr, rr), brush.Get());
                }
            }
        }

        // Compact footer (shown automatically when > maxVisibleMembers overflow, or if showMemberCount is on)
        if (layout.showFooter) {
            if (layout.showFooterDivider) {
                brush->SetColor(palette.divider);
                renderTarget_->DrawLine(
                    D2D1::Point2F(layout.paddingX, layout.footerDividerY),
                    D2D1::Point2F(layout.width - layout.paddingX, layout.footerDividerY),
                    brush.Get(), (std::max)(1.0f, 1.0f * s));
            }

            std::wstring footerText;
            if (!settings.showMemberCount && layout.hiddenOverflowCount > 0) {
                wchar_t buf[48]{};
                std::swprintf(buf, std::size(buf), strings::kOverlayOverflowFmt, layout.hiddenOverflowCount);
                footerText = buf;
            } else {
                if (snapshot.members.size() == 1) {
                    footerText = strings::kOverlayMemberSingular;
                } else {
                    wchar_t buf[64]{};
                    std::swprintf(buf, std::size(buf), strings::kOverlayMemberPluralFmt, snapshot.members.size());
                    footerText = buf;
                }
                if (layout.hiddenOverflowCount > 0) {
                    footerText += L" (+" + std::to_wstring(layout.hiddenOverflowCount) + L")";
                }
            }
            brush->SetColor(palette.textMuted);
            DrawEllipsizedText(renderTarget_.Get(), footerText, footerFormat_.Get(), layout.footerRect, brush.Get(), superCompact, s);
        }

        // Network quality warning strip (packet loss / high ping) — amber/orange signal bars,
        // intentionally distinct from the solid red privacy recording dot (#EF4444).
        if (layout.showConnectionAlert) {
            const bool isCritical = (layout.connectionAlertLevel == ConnectionHealthLevel::Critical);
            const D2D1_COLOR_F alertColor = isCritical
                ? RgbToColorF(0xF97316u, 1.0f)   // Vivid orange (critical PL / ping)
                : RgbToColorF(0xF59E0Bu, 1.0f);  // Amber yellow (elevated PL / ping)

            if (!superCompact) {
                const D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(
                    ToD2DRect(layout.connectionAlertRect), 4.0f * s, 4.0f * s);
                brush->SetColor(D2D1::ColorF(alertColor.r, alertColor.g, alertColor.b, isCritical ? 0.19f : 0.13f));
                renderTarget_->FillRoundedRectangle(pill, brush.Get());
                brush->SetColor(D2D1::ColorF(alertColor.r, alertColor.g, alertColor.b, isCritical ? 0.44f : 0.32f));
                renderTarget_->DrawRoundedRectangle(pill, brush.Get(), (std::max)(1.0f, 0.9f * s));
            }

            DrawSignalAlertIcon(
                renderTarget_.Get(),
                layout.connectionAlertIconRect,
                alertColor,
                layout.connectionAlertLevel,
                superCompact,
                s);

            const std::wstring alertText = FormatConnectionAlertText(snapshot.connectionHealth);
            brush->SetColor(alertColor);
            DrawEllipsizedText(
                renderTarget_.Get(),
                alertText,
                footerFormat_.Get(),
                layout.connectionAlertTextRect,
                brush.Get(),
                superCompact,
                s);
        }

    if (editMode) {
        brush->SetColor(D2D1::ColorF(palette.accent.r, palette.accent.g, palette.accent.b, 0.85f));
        DrawEllipsizedText(renderTarget_.Get(), strings::kOverlayEditHint, statusFormat_.Get(), layout.editHintRect, brush.Get());
        DrawResizeGrip(renderTarget_.Get(), layout.resizeGripRect, palette.accent, s);
    }

        hr = renderTarget_->EndDraw();
        if (hr == D2DERR_RECREATE_TARGET) {
            Logger::Instance().Warn("Renderer", "Direct2D target lost; recreating resources and retrying");
            ReleaseDeviceResources();
            continue;
        }
        if (FAILED(hr)) {
            Logger::Instance().Error("Renderer", "EndDraw failed (hr=" + std::to_string(hr) + ")");
            return false;
        }
        drawn = true;
        break;
    }

    if (!drawn) {
        return false;
    }

    PruneAvatarCache(snapshot);

    // Push premultiplied BGRA surface + global opacity to the layered window without stealing focus.
    POINT dstPos{ screenX, screenY };
    SIZE  wndSize{ width, height };
    POINT srcPos{ 0, 0 };

    const int opacityClamped = std::clamp(settings.opacityPercent, 15, 100);
    const BYTE alphaByte = static_cast<BYTE>(std::lround(static_cast<double>(opacityClamped) * 2.55));
    BLENDFUNCTION blend{};
    blend.BlendOp             = AC_SRC_OVER;
    blend.BlendFlags          = 0;
    blend.SourceConstantAlpha = alphaByte;
    blend.AlphaFormat         = AC_SRC_ALPHA;

    const BOOL updated = UpdateLayeredWindow(
        hwnd, nullptr, &dstPos, &wndSize, memDc_, &srcPos, 0, &blend, ULW_ALPHA);
    if (!updated) {
        Logger::Instance().Warn("Renderer", "UpdateLayeredWindow failed (err=" + std::to_string(GetLastError()) + ")");
        return false;
    }
    return true;
}

} // namespace ts3vo
