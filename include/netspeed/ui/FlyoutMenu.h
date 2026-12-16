#pragma once

#include "netspeed/cli/DashboardStats.h"
#include "netspeed/model/Types.h"

#include <cstdint>
#include <functional>
#include <string>

namespace netspeed::ui {

// Interactive actions triggered by clicking controls inside the in-app flyout.
enum class FlyoutAction {
    None = 0,
    ModeDocked,
    ModeFloating,
    UnitBytes,
    UnitBits,
    ResetStats,
    Exit
};

struct FlyoutSize {
    int width  = 288;
    int height = 284;
};

struct FlyoutPalette {
    COLORREF background     = RGB(32, 32, 32);
    COLORREF cardBackground = RGB(44, 44, 44);
    COLORREF cardBorder     = RGB(64, 64, 64);
    COLORREF windowBorder   = RGB(74, 74, 74);
    COLORREF textPrimary    = RGB(248, 248, 248);
    COLORREF textSecondary  = RGB(170, 170, 170);
    COLORREF downloadAccent = RGB(96, 205, 255);
    COLORREF uploadAccent   = RGB(108, 203, 95);
    COLORREF buttonBg       = RGB(52, 52, 52);
    COLORREF buttonHover    = RGB(68, 68, 68);
    COLORREF buttonActive   = RGB(0, 103, 192);
    COLORREF buttonActiveTx = RGB(255, 255, 255);
    COLORREF dangerHover    = RGB(180, 48, 48);
    COLORREF gridLine       = RGB(62, 62, 62);
};

// DPI-scaled internal layout geometry for the flyout panels and interactive buttons.
struct FlyoutLayout {
    RECT headerRect       = {0, 0, 0, 0};
    RECT downloadCard     = {0, 0, 0, 0};
    RECT uploadCard       = {0, 0, 0, 0};
    RECT graphCard        = {0, 0, 0, 0};
    RECT graphPlotRect    = {0, 0, 0, 0};
    RECT modeDockedBtn    = {0, 0, 0, 0};
    RECT modeFloatingBtn  = {0, 0, 0, 0};
    RECT unitBytesBtn     = {0, 0, 0, 0};
    RECT unitBitsBtn      = {0, 0, 0, 0};
    RECT resetBtn         = {0, 0, 0, 0};
    RECT exitBtn          = {0, 0, 0, 0};
};

// Snapshot of live state rendered by the flyout window.
struct FlyoutViewModel {
    const cli::DashboardStats* stats       = nullptr;
    model::DisplayMode         displayMode = model::DisplayMode::Docked;
    model::SpeedUnit           speedUnit   = model::SpeedUnit::BytesPerSec;
    model::SystemTheme         theme       = model::SystemTheme::Dark;
    int                        dpiScale    = constants::kBaseDpi;
    FlyoutAction               hovered     = FlyoutAction::None;
};

// Native Windows 11-style in-app flyout dashboard & quick-action menu.
// Built purely with Win32 GDI + DWM (zero external dependencies), double-buffered,
// DPI-scaled, Light/Dark themed, and auto-dismissed on focus loss or Escape.
class FlyoutMenu {
public:
    using ActionCallback = std::function<void(FlyoutAction)>;

    FlyoutMenu() = default;
    ~FlyoutMenu();

    FlyoutMenu(const FlyoutMenu&) = delete;
    FlyoutMenu& operator=(const FlyoutMenu&) = delete;

    // Registers window class and creates the hidden flyout popup window.
    bool Initialize(HINSTANCE instance, ActionCallback onAction);

    // Destroys the flyout window and releases all cached GDI resources.
    void Shutdown() noexcept;

    // Shows the flyout anchored cleanly to widgetScreenRect inside the monitor work area.
    bool ShowAnchored(const RECT&            widgetScreenRect,
                      const FlyoutViewModel& viewModel);

    // Hides the flyout cleanly without destroying its window or cached fonts.
    void Hide() noexcept;

    // Updates live telemetry/state and repaints if currently visible.
    void UpdateState(const FlyoutViewModel& viewModel);

    bool IsVisible() const noexcept;
    bool WasJustDismissed(uint64_t withinMs = 250) const noexcept;
    HWND GetHwnd() const noexcept;

    // Headless-testable rendering entry point painting directly onto targetDc.
    bool PaintToDc(HDC                    targetDc,
                   int                    width,
                   int                    height,
                   const FlyoutViewModel& viewModel);

    // Pure static helpers (unit-testable without an HWND):
    static FlyoutSize    ComputeScaledSize(int dpi) noexcept;
    static POINT         ComputeAnchorPosition(const RECT& widgetScreenRect,
                                               const RECT& workArea,
                                               int         flyoutWidth,
                                               int         flyoutHeight,
                                               int         dpi) noexcept;
    static FlyoutLayout  ComputeLayout(int width, int height, int dpi) noexcept;
    static FlyoutAction  HitTest(int x, int y, const FlyoutLayout& layout) noexcept;
    static FlyoutPalette GetPaletteForTheme(model::SystemTheme theme) noexcept;

private:
    bool EnsureFonts(int dpi);
    void DestroyFonts() noexcept;
    void ApplyDwmAppearance(model::SystemTheme theme) const;
    void UpdateHover(int x, int y);

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT                 HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HWND            hwnd_           = nullptr;
    ActionCallback  onAction_{};
    FlyoutViewModel viewModel_{};
    FlyoutLayout    layout_{};
    bool            trackingMouse_  = false;
    bool            visible_        = false;
    uint64_t        lastHideTickMs_ = 0;

    int             fontDpi_        = 0;
    HFONT           titleFont_      = nullptr;
    HFONT           valueFont_      = nullptr;
    HFONT           labelFont_      = nullptr;
    HFONT           smallFont_      = nullptr;
};

} // namespace netspeed::ui
