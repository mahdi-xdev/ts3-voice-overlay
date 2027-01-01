#pragma once

#include "core/UserState.h"
#include "overlay/OverlayLayout.h"
#include "settings/Settings.h"

#include <Windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>

namespace ts3vo {

struct AvatarCacheEntry {
    std::string                                        path;
    std::filesystem::file_time_type                    writeTime{};
    bool                                               failed = false;
    UINT                                               pixelW = 0;
    UINT                                               pixelH = 0;
    Microsoft::WRL::ComPtr<ID2D1Bitmap>                bitmap;
};

class OverlayRenderer {
public:
    OverlayRenderer() = default;
    ~OverlayRenderer();

    bool Initialize();
    void Shutdown();
    void ReleaseDeviceResources();

    float MeasureTextWidth(std::wstring_view text, float fontSizePx, bool semiBold);

    // Renders snapshot into a premultiplied 32-bit BGRA surface and updates the layered HWND.
    bool Render(HWND hwnd,
                const OverlaySnapshot& snapshot,
                const OverlayLayout& layout,
                const Settings& settings,
                int screenX,
                int screenY,
                bool editMode,
                float pulsePhase,
                int hoverZone);

    const std::uint32_t* GetSurfacePixels(int& outWidth, int& outHeight) const {
        outWidth  = surfaceW_;
        outHeight = surfaceH_;
        return static_cast<const std::uint32_t*>(dibBits_);
    }

private:
    bool EnsureFactories();
    bool EnsureRenderTarget();
    bool EnsureSurface(int width, int height);
    void ReleaseSurface();

    bool EnsureTextFormats(const Settings& settings, float dpiScale);
    void ReleaseTextFormats();

    ID2D1Bitmap* GetOrLoadAvatar(const std::string& utf8Path);
    void PruneAvatarCache(const OverlaySnapshot& snapshot);

    void DrawMicIcon(ID2D1RenderTarget* rt,
                     const RectF& box,
                     D2D1_COLOR_F color,
                     bool muted,
                     bool hardwareDisabled,
                     bool withShadow,
                     float scale);
    void DrawHeadphoneIcon(ID2D1RenderTarget* rt,
                           const RectF& box,
                           D2D1_COLOR_F color,
                           bool muted,
                           bool outputOnly,
                           bool hardwareDisabled,
                           bool withShadow,
                           float scale);
    void DrawHardwareCrossBadge(ID2D1RenderTarget* rt, const RectF& box, float scale);
    void DrawMemberIcon(ID2D1RenderTarget* rt,
                        MemberIconKind kind,
                        const RectF& box,
                        D2D1_COLOR_F micMutedColor,
                        D2D1_COLOR_F micHardwareColor,
                        D2D1_COLOR_F outputMutedColor,
                        D2D1_COLOR_F outputOnlyColor,
                        D2D1_COLOR_F unknownColor,
                        bool withShadow,
                        float scale);
    void DrawUnknownIcon(ID2D1RenderTarget* rt, const RectF& box, D2D1_COLOR_F color, bool withShadow, float scale);
    void DrawSignalAlertIcon(ID2D1RenderTarget* rt,
                             const RectF& box,
                             D2D1_COLOR_F activeColor,
                             ConnectionHealthLevel level,
                             bool withShadow,
                             float scale);
    void DrawGearIcon(ID2D1RenderTarget* rt, const RectF& box, D2D1_COLOR_F color, float scale);
    void DrawCheckIcon(ID2D1RenderTarget* rt, const RectF& box, D2D1_COLOR_F color, float scale);
    void DrawResizeGrip(ID2D1RenderTarget* rt, const RectF& box, D2D1_COLOR_F color, float scale);
    void DrawEllipsizedText(ID2D1RenderTarget* rt,
                            const std::wstring& text,
                            IDWriteTextFormat* format,
                            const RectF& rect,
                            ID2D1Brush* brush,
                            bool withShadow = false,
                            float shadowScale = 1.0f);

    Microsoft::WRL::ComPtr<ID2D1Factory>        d2dFactory_;
    Microsoft::WRL::ComPtr<IDWriteFactory>      dwriteFactory_;
    Microsoft::WRL::ComPtr<IWICImagingFactory>  wicFactory_;
    Microsoft::WRL::ComPtr<ID2D1DCRenderTarget> renderTarget_;

    // Cached text formats keyed by fontSizePt + avatarSizePx + dpiScale
    float                                       cachedFontScale_  = 0.0f;
    int                                         cachedFontPt_     = 0;
    int                                         cachedAvatarPx_   = 0;
    Microsoft::WRL::ComPtr<IDWriteTextFormat>   headerFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat>   subtitleFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat>   nameFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat>   statusFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat>   initialsFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat>   footerFormat_;
    float                                       cachedMeasureNormalPx_   = 0.0f;
    float                                       cachedMeasureSemiBoldPx_ = 0.0f;
    Microsoft::WRL::ComPtr<IDWriteTextFormat>   measureNormalFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat>   measureSemiBoldFormat_;

    // 32-bit top-down premultiplied BGRA DIB surface
    HDC     memDc_        = nullptr;
    HBITMAP dibBitmap_    = nullptr;
    HGDIOBJ oldBitmap_    = nullptr;
    void*   dibBits_      = nullptr;
    int     surfaceW_     = 0;
    int     surfaceH_     = 0;

    std::unordered_map<std::string, AvatarCacheEntry> avatarCache_;
};

} // namespace ts3vo
