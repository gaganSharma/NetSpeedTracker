#include "netspeed/ui/WidgetRenderer.h"

#include "netspeed/core/Constants.h"

#include <cstdint>
#include <iostream>
#include <string>

namespace {

int gRendererFailures = 0;

void ExpectTrue(bool condition, const char* name) {
    if (!condition) {
        std::cerr << "[FAIL] " << name << ": expected true, got false\n";
        ++gRendererFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void ExpectEqInt(int actual, int expected, const char* name) {
    if (actual != expected) {
        std::cerr << "[FAIL] " << name << ": expected " << expected << ", got " << actual << "\n";
        ++gRendererFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void ExpectEqWstr(const std::wstring& actual, const std::wstring& expected, const char* name) {
    if (actual != expected) {
        std::wcerr << L"[FAIL] " << name << L": expected '" << expected << L"', got '" << actual
                   << L"'\n";
        ++gRendererFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

// Lightweight 32-bit top-down DIB surface for pixel-level verification of PaintToDc().
struct TestDibSurface {
    HDC       dc     = nullptr;
    HBITMAP   bmp    = nullptr;
    HGDIOBJ   oldBmp = nullptr;
    uint32_t* pixels = nullptr;
    int       width  = 0;
    int       height = 0;

    bool Create(int w, int h) {
        Destroy();
        dc = CreateCompatibleDC(nullptr);
        if (dc == nullptr) {
            return false;
        }

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth       = w;
        bmi.bmiHeader.biHeight      = -h; // top-down
        bmi.bmiHeader.biPlanes      = 1;
        bmi.bmiHeader.biBitCount    = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        void* rawBits = nullptr;
        bmp           = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &rawBits, nullptr, 0);
        if (bmp == nullptr || rawBits == nullptr) {
            Destroy();
            return false;
        }

        oldBmp = SelectObject(dc, bmp);
        pixels = static_cast<uint32_t*>(rawBits);
        width  = w;
        height = h;
        return true;
    }

    void Destroy() {
        if (dc != nullptr) {
            if (oldBmp != nullptr) {
                SelectObject(dc, oldBmp);
                oldBmp = nullptr;
            }
            if (bmp != nullptr) {
                DeleteObject(bmp);
                bmp = nullptr;
            }
            DeleteDC(dc);
            dc = nullptr;
        }
        pixels = nullptr;
        width  = 0;
        height = 0;
    }

    ~TestDibSurface() { Destroy(); }

    COLORREF PixelAt(int x, int y) const noexcept {
        const uint32_t bgra = pixels[y * width + x];
        const BYTE     b    = static_cast<BYTE>(bgra & 0xFF);
        const BYTE     g    = static_cast<BYTE>((bgra >> 8) & 0xFF);
        const BYTE     r    = static_cast<BYTE>((bgra >> 16) & 0xFF);
        return RGB(r, g, b);
    }

    int CountNonColorInRect(const RECT& r, COLORREF bg) const noexcept {
        int count = 0;
        for (int y = r.top; y < r.bottom && y < height; ++y) {
            for (int x = r.left; x < r.right && x < width; ++x) {
                if (PixelAt(x, y) != bg) {
                    ++count;
                }
            }
        }
        return count;
    }
};

void TestPaletteInvariants() {
    using netspeed::constants::kTransparencyColorKey;
    using netspeed::model::DisplayMode;
    using netspeed::model::SystemTheme;
    using netspeed::ui::WidgetRenderer;

    const auto dockedDark  = WidgetRenderer::GetPaletteForTheme(SystemTheme::Dark, DisplayMode::Docked);
    const auto dockedLight = WidgetRenderer::GetPaletteForTheme(SystemTheme::Light, DisplayMode::Docked);
    const auto floatDark   = WidgetRenderer::GetPaletteForTheme(SystemTheme::Dark, DisplayMode::Floating);
    const auto floatLight  = WidgetRenderer::GetPaletteForTheme(SystemTheme::Light, DisplayMode::Floating);

    ExpectTrue(dockedDark.backgroundColor == kTransparencyColorKey,
               "Palette_DockedDarkUsesColorKey");
    ExpectTrue(dockedLight.backgroundColor == kTransparencyColorKey,
               "Palette_DockedLightUsesColorKey");
    ExpectTrue(floatDark.backgroundColor != kTransparencyColorKey &&
                   floatLight.backgroundColor != kTransparencyColorKey &&
                   floatDark.backgroundColor != floatLight.backgroundColor,
               "Palette_FloatingThemesDistinctNonColorKey");

    // ADR-002: no foreground or border colour may ever collide with the transparency colour key
    auto noCollision = [](const netspeed::ui::ThemePalette& p) {
        return p.downloadColor != kTransparencyColorKey &&
               p.uploadColor != kTransparencyColorKey &&
               p.downloadArrowColor != kTransparencyColorKey &&
               p.uploadArrowColor != kTransparencyColorKey &&
               p.borderColor != kTransparencyColorKey;
    };
    ExpectTrue(noCollision(dockedDark) && noCollision(dockedLight),
               "Palette_NoForegroundColorKeyCollision");
}

void TestFontAndLayoutMath() {
    using netspeed::ui::WidgetRenderer;

    ExpectEqInt(WidgetRenderer::ComputeFontHeightPx(96), -12, "FontHeight_96Dpi");
    ExpectEqInt(WidgetRenderer::ComputeFontHeightPx(120), -15, "FontHeight_120Dpi");
    ExpectEqInt(WidgetRenderer::ComputeFontHeightPx(144), -18, "FontHeight_144Dpi");
    ExpectEqInt(WidgetRenderer::ComputeFontHeightPx(192), -24, "FontHeight_192Dpi");
    ExpectEqInt(WidgetRenderer::ComputeFontHeightPx(0), -12, "FontHeight_ZeroFallback");

    const auto layout = WidgetRenderer::ComputeRowLayout(88, 36, 96);
    ExpectTrue(layout.downloadArrow.left >= 2 && layout.downloadArrow.right > layout.downloadArrow.left,
               "RowLayout_DownloadArrowValid");
    ExpectTrue(layout.downloadValue.left == layout.downloadArrow.right &&
                   layout.downloadValue.right < 88,
               "RowLayout_DownloadValueAdjacent");
    ExpectTrue(layout.uploadArrow.top == layout.downloadArrow.bottom &&
                   layout.uploadArrow.bottom <= 36,
               "RowLayout_RowsNonOverlapping");

    // Single-row visibility modes center the active row and leave the hidden row empty
    const auto downOnly =
        WidgetRenderer::ComputeRowLayout(88, 36, 96, netspeed::model::SpeedVisibility::DownloadOnly);
    ExpectTrue(downOnly.downloadArrow.top == layout.downloadArrow.top &&
                   downOnly.downloadArrow.bottom == layout.uploadArrow.bottom &&
                   downOnly.uploadArrow.top == downOnly.uploadArrow.bottom,
               "RowLayout_DownloadOnlyCentersAndHidesUpload");

    const auto upOnly =
        WidgetRenderer::ComputeRowLayout(88, 36, 96, netspeed::model::SpeedVisibility::UploadOnly);
    ExpectTrue(upOnly.uploadArrow.top == layout.downloadArrow.top &&
                   upOnly.uploadArrow.bottom == layout.uploadArrow.bottom &&
                   upOnly.downloadArrow.top == upOnly.downloadArrow.bottom,
               "RowLayout_UploadOnlyCentersAndHidesDownload");

    // SplitSpeedRow tests
    const auto sDown = WidgetRenderer::SplitSpeedRow(L"\x2193 12.4 KB/s");
    ExpectEqWstr(sDown.arrow, L"\x2193", "SplitSpeedRow_DownloadArrow");
    ExpectEqWstr(sDown.value, L"12.4 KB/s", "SplitSpeedRow_DownloadValue");

    const auto sUp = WidgetRenderer::SplitSpeedRow(L"\x2191 0 B/s");
    ExpectEqWstr(sUp.arrow, L"\x2191", "SplitSpeedRow_UploadArrow");
    ExpectEqWstr(sUp.value, L"0 B/s", "SplitSpeedRow_UploadValue");

    const auto sPlain = WidgetRenderer::SplitSpeedRow(L"5.2 MB/s");
    ExpectEqWstr(sPlain.arrow, L"", "SplitSpeedRow_PlainNoArrow");
    ExpectEqWstr(sPlain.value, L"5.2 MB/s", "SplitSpeedRow_PlainValue");
}

void TestOffscreenDibRenderingAndCache() {
    using netspeed::constants::kTransparencyColorKey;
    using netspeed::model::DisplayContext;
    using netspeed::model::DisplayMode;
    using netspeed::model::FormattedSpeeds;
    using netspeed::model::SystemTheme;
    using netspeed::ui::WidgetRenderer;

    WidgetRenderer renderer;
    DisplayContext ctx{};
    ctx.dpiScale    = 96;
    ctx.systemTheme = SystemTheme::Dark;

    FormattedSpeeds speeds{};
    speeds.downloadText = L"\x2193 12.4 MB/s";
    speeds.uploadText   = L"\x2191 1.8 MB/s";

    // 1. Docked mode pixel verification on 88x36 DIB
    TestDibSurface dib;
    ExpectTrue(dib.Create(88, 36), "DibSurface_Create88x36");

    ExpectTrue(renderer.PaintToDc(dib.dc, 88, 36, ctx, speeds, DisplayMode::Docked),
               "PaintToDc_DockedSuccess");
    ExpectTrue(renderer.HasFont(), "Renderer_HasFontAfterPaint");
    ExpectTrue(renderer.HasBackBuffer(), "Renderer_HasBackBufferAfterPaint");
    ExpectEqInt(static_cast<int>(renderer.BackBufferAllocCount()),
                1,
                "Renderer_BackBufferAllocCountFirst");

    // Corner pixel must be exact colour key RGB(1, 1, 1)
    ExpectTrue(dib.PixelAt(0, 0) == kTransparencyColorKey, "PaintToDc_DockedCornerIsColorKey");

    // Both top (download) and bottom (upload) halves must contain rendered non-colour-key pixels
    const int topInk    = dib.CountNonColorInRect(RECT{0, 0, 88, 18}, kTransparencyColorKey);
    const int bottomInk = dib.CountNonColorInRect(RECT{0, 18, 88, 36}, kTransparencyColorKey);
    ExpectTrue(topInk > 20, "PaintToDc_DockedDownloadRowRendered");
    ExpectTrue(bottomInk > 20, "PaintToDc_DockedUploadRowRendered");

    // 2. Second paint at same dimensions must reuse cached back-buffer (zero GDI reallocations!)
    ExpectTrue(renderer.PaintToDc(dib.dc, 88, 36, ctx, speeds, DisplayMode::Floating),
               "PaintToDc_FloatingReuseSuccess");
    ExpectEqInt(static_cast<int>(renderer.BackBufferAllocCount()),
                1,
                "Renderer_BackBufferReusedOnSameSize");

    const auto floatDark = WidgetRenderer::GetPaletteForTheme(SystemTheme::Dark, DisplayMode::Floating);
    ExpectTrue(dib.PixelAt(0, 0) == floatDark.borderColor, "PaintToDc_FloatingDrawsBorderPixel");
    ExpectTrue(dib.PixelAt(1, 1) == floatDark.backgroundColor,
               "PaintToDc_FloatingDrawsSurfaceBackground");

    // 3. Resizing to 144 DPI dimensions (132x54) reallocates cached back-buffer cleanly
    ctx.dpiScale = 144;
    TestDibSurface dibHiDpi;
    ExpectTrue(dibHiDpi.Create(132, 54), "DibSurface_Create132x54");
    ExpectTrue(renderer.PaintToDc(dibHiDpi.dc, 132, 54, ctx, speeds, DisplayMode::Docked),
               "PaintToDc_HiDpiResizeSuccess");
    ExpectEqInt(static_cast<int>(renderer.BackBufferAllocCount()),
                2,
                "Renderer_BackBufferReallocatedOnResize");
    ExpectEqInt(renderer.CurrentDpi(), 144, "Renderer_UpdatedDpiTo144");

    // 4. Premultiplied ARGB layered surface verification (alpha=1 Docked background = full-container hit-test!)
    ctx.dpiScale    = 96;
    ctx.systemTheme = SystemTheme::Dark;
    ExpectTrue(renderer.RenderArgbSurface(88, 36, ctx, speeds, DisplayMode::Docked),
               "RenderArgbSurface_DockedSuccess");
    const uint32_t* argb = renderer.ArgbPixels();
    ExpectTrue(argb != nullptr, "RenderArgbSurface_PixelsNonNull");
    if (argb != nullptr) {
        const uint8_t cornerAlpha = static_cast<uint8_t>((argb[0] >> 24) & 0xFFu);
        ExpectEqInt(cornerAlpha,
                    WidgetRenderer::kDockedHitTestAlpha,
                    "RenderArgbSurface_DockedCornerHasHitTestAlpha1");

        int highAlphaTextPixels = 0;
        for (int i = 0; i < 88 * 36; ++i) {
            if (((argb[i] >> 24) & 0xFFu) > 128u) {
                ++highAlphaTextPixels;
            }
        }
        ExpectTrue(highAlphaTextPixels > 40, "RenderArgbSurface_DockedTextPixelsHaveHighAlpha");
    }

    // 4b. Single-speed visibility modes render cleanly on ARGB surface
    ExpectTrue(renderer.RenderArgbSurface(
                   88, 36, ctx, speeds, DisplayMode::Docked, netspeed::model::SpeedVisibility::DownloadOnly),
               "RenderArgbSurface_DownloadOnlySuccess");
    ExpectTrue(renderer.RenderArgbSurface(
                   88, 36, ctx, speeds, DisplayMode::Docked, netspeed::model::SpeedVisibility::UploadOnly),
               "RenderArgbSurface_UploadOnlySuccess");

    // 4c. Offline and LocalOnly states render cleanly on ARGB and DIB surfaces
    FormattedSpeeds offlineSpeeds{};
    offlineSpeeds.downloadText     = L"\x00D7 Offline";
    offlineSpeeds.uploadText       = L"\x00D7 No Net";
    offlineSpeeds.connectionStatus = netspeed::model::ConnectionStatus::Offline;
    ExpectTrue(renderer.RenderArgbSurface(88, 36, ctx, offlineSpeeds, DisplayMode::Docked),
               "RenderArgbSurface_OfflineSuccess");
    ExpectTrue(renderer.PaintToDc(dib.dc, 88, 36, ctx, offlineSpeeds, DisplayMode::Docked),
               "PaintToDc_OfflineSuccess");

    const auto splitOffline = WidgetRenderer::SplitSpeedRow(L"\x00D7 Offline");
    ExpectTrue(splitOffline.arrow == L"\x00D7" && splitOffline.value == L"Offline",
               "SplitSpeedRow_OfflineGlyphSplit");

    // 5. Clean GDI teardown on Shutdown()
    renderer.Shutdown();
    ExpectTrue(!renderer.HasFont(), "Renderer_ShutdownReleasesFont");
    ExpectTrue(!renderer.HasBackBuffer(), "Renderer_ShutdownReleasesBackBuffer");
}

} // namespace

int RunRendererTests() {
    TestPaletteInvariants();
    TestFontAndLayoutMath();
    TestOffscreenDibRenderingAndCache();
    return gRendererFailures;
}
