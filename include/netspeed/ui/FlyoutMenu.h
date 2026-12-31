#pragma once

#include "netspeed/cli/DashboardStats.h"
#include "netspeed/model/Types.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace netspeed::ui {

// Interactive actions triggered by clicking controls inside the in-app dashboard.
enum class FlyoutAction {
    None = 0,
    SelectTabNetwork,
    SelectTabSettings,
    ToggleDashboardMode,
    ModeDocked,
    ModeFloating,
    UnitBytes,
    UnitBits,
    VisBoth,
    VisDownloadOnly,
    VisUploadOnly,
    ActivityViewDomains,
    ActivityViewByApp,
    ActivityViewConnections,
    ActivityFilterBrowsers,
    ActivityFilterAll,
    ActivityFilterApps,
    ActivityFilterBackground,
    ResetStats,
    ClearHostCache,
    Exit
};

struct FlyoutHitResult {
    FlyoutAction action = FlyoutAction::None;
};

struct FlyoutSize {
    int width  = 304;
    int height = 312;
};

struct AppWindowBounds {
    int x      = constants::kUnsetWindowCoord;
    int y      = constants::kUnsetWindowCoord;
    int width  = constants::kDefaultAppWindowWidth;
    int height = constants::kDefaultAppWindowHeight;
};

struct FlyoutPalette {
    COLORREF background        = RGB(32, 32, 32);
    COLORREF sidebarBackground = RGB(24, 24, 24);
    COLORREF cardBackground    = RGB(44, 44, 44);
    COLORREF cardBorder        = RGB(64, 64, 64);
    COLORREF windowBorder      = RGB(74, 74, 74);
    COLORREF textPrimary       = RGB(248, 248, 248);
    COLORREF textSecondary     = RGB(170, 170, 170);
    COLORREF downloadAccent    = RGB(96, 205, 255);
    COLORREF uploadAccent      = RGB(108, 203, 95);
    COLORREF buttonBg          = RGB(52, 52, 52);
    COLORREF buttonHover       = RGB(68, 68, 68);
    COLORREF buttonActive      = RGB(0, 103, 192);
    COLORREF buttonActiveTx    = RGB(255, 255, 255);
    COLORREF dangerHover       = RGB(180, 48, 48);
    COLORREF warningAccent     = RGB(245, 186, 76);
    COLORREF gridLine          = RGB(62, 62, 62);
};

// DPI-scaled internal layout geometry for Network & Settings across
// compact Widget Flyout mode and Sidebar Application Window mode.
struct FlyoutLayout {
    // AppWindow sidebar containers (empty in Flyout mode)
    RECT sidebarRect      = {0, 0, 0, 0};
    RECT contentRect      = {0, 0, 0, 0};
    RECT sidebarTitleRect = {0, 0, 0, 0};

    // Shared header, mode switch button & Window sidebar tabs
    RECT headerRect     = {0, 0, 0, 0};
    RECT modeSwitchBtn  = {0, 0, 0, 0};
    RECT tabNetworkBtn  = {0, 0, 0, 0};
    RECT tabSettingsBtn = {0, 0, 0, 0};

    // Network tab content
    RECT downloadCard         = {0, 0, 0, 0};
    RECT uploadCard           = {0, 0, 0, 0};
    RECT graphCard            = {0, 0, 0, 0};
    RECT graphPlotRect        = {0, 0, 0, 0};
    RECT activityCard          = {0, 0, 0, 0};
    RECT activityHeaderRect    = {0, 0, 0, 0};
    RECT activityViewDomBtn    = {0, 0, 0, 0};
    RECT activityViewAppBtn    = {0, 0, 0, 0};
    RECT activityViewConnsBtn  = {0, 0, 0, 0};
    RECT activityFilterWebBtn  = {0, 0, 0, 0};
    RECT activityFilterAllBtn  = {0, 0, 0, 0};
    RECT activityFilterAppsBtn = {0, 0, 0, 0};
    RECT activityFilterBgBtn   = {0, 0, 0, 0};
    RECT activityListRect      = {0, 0, 0, 0};

    // Settings tab cards, labels & controls
    RECT settingsPlacementCard = {0, 0, 0, 0};
    RECT settingsPlacementLbl  = {0, 0, 0, 0};
    RECT modeDockedBtn         = {0, 0, 0, 0};
    RECT modeFloatingBtn       = {0, 0, 0, 0};
    RECT settingsUnitsCard     = {0, 0, 0, 0};
    RECT settingsUnitsLbl      = {0, 0, 0, 0};
    RECT unitBytesBtn          = {0, 0, 0, 0};
    RECT unitBitsBtn           = {0, 0, 0, 0};
    RECT settingsVisCard       = {0, 0, 0, 0};
    RECT settingsVisLbl        = {0, 0, 0, 0};
    RECT visBothBtn            = {0, 0, 0, 0};
    RECT visDownBtn            = {0, 0, 0, 0};
    RECT visUpBtn              = {0, 0, 0, 0};
    RECT settingsStatsCard     = {0, 0, 0, 0};
    RECT settingsStatsLbl      = {0, 0, 0, 0};
    RECT resetBtn              = {0, 0, 0, 0};
    RECT clearHostCacheBtn     = {0, 0, 0, 0};

    // Window sidebar Exit button
    RECT exitBtn = {0, 0, 0, 0};
};

// Snapshot of live state rendered by the flyout / application dashboard window.
struct FlyoutViewModel {
    const cli::DashboardStats*            stats           = nullptr;
    const model::NetworkActivitySnapshot* activity        = nullptr;
    model::DashboardTab                   activeTab       = model::DashboardTab::Network;
    model::DashboardMode                  dashboardMode   = model::DashboardMode::Flyout;
    model::DisplayMode                    displayMode     = model::DisplayMode::Docked;
    model::SpeedUnit                      speedUnit        = model::SpeedUnit::BytesPerSec;
    model::SpeedVisibility                speedVisibility  = model::SpeedVisibility::Both;
    model::ConnectionStatus               connectionStatus = model::ConnectionStatus::Online;
    model::SystemTheme                    theme            = model::SystemTheme::Dark;
    int                                   dpiScale        = constants::kBaseDpi;
    model::ActivityViewMode               activityView     = model::ActivityViewMode::Domains;
    model::ActivityFilter                 activityFilter   = model::ActivityFilter::BrowserDomains;
    int                                   activityScroll  = 0;
    FlyoutHitResult                       hovered{};
};

// Native Windows 11-style Network dashboard supporting both compact anchored Widget Flyout
// mode and full resizable Sidebar Application Window mode (Network + Activity Monitor + Settings).
class FlyoutMenu {
public:
    using ActionCallback        = std::function<void(FlyoutAction)>;
    using BoundsChangedCallback = std::function<void(int x, int y, int width, int height)>;

    FlyoutMenu() = default;
    ~FlyoutMenu();

    FlyoutMenu(const FlyoutMenu&) = delete;
    FlyoutMenu& operator=(const FlyoutMenu&) = delete;

    bool Initialize(HINSTANCE             instance,
                    ActionCallback        onAction,
                    BoundsChangedCallback onBoundsChanged = {},
                    model::DashboardMode  initialMode     = model::DashboardMode::Flyout);

    void Shutdown() noexcept;

    bool ShowAnchored(const RECT& widgetScreenRect, const FlyoutViewModel& viewModel);
    bool ShowForMode(const RECT&            widgetScreenRect,
                     const FlyoutViewModel& viewModel,
                     const AppWindowBounds& savedAppBounds);
    void Hide() noexcept;
    void UpdateState(const FlyoutViewModel& viewModel);

    bool                 IsVisible() const noexcept;
    bool                 WasJustDismissed(uint64_t withinMs = 250) const noexcept;
    HWND                 GetHwnd() const noexcept;
    model::DashboardMode CurrentMode() const noexcept;

    bool PaintToDc(HDC targetDc, int width, int height, const FlyoutViewModel& viewModel);

    // Pure static helpers (unit-testable without an HWND):
    static FlyoutSize      ComputeScaledSize(int dpi) noexcept;
    static POINT           ComputeAnchorPosition(const RECT& widgetScreenRect,
                                                 const RECT& workArea,
                                                 int         flyoutWidth,
                                                 int         flyoutHeight,
                                                 int         dpi) noexcept;
    static RECT            ComputeAppWindowRect(const AppWindowBounds& desired,
                                                const RECT&            workArea,
                                                int                    dpi) noexcept;
    static FlyoutLayout    ComputeLayout(int                  width,
                                         int                  height,
                                         int                  dpi,
                                         model::DashboardMode dashboardMode = model::DashboardMode::Flyout,
                                         model::DashboardTab  activeTab     = model::DashboardTab::Network) noexcept;
    static FlyoutHitResult HitTest(int                 x,
                                   int                 y,
                                   model::DashboardTab activeTab,
                                   const FlyoutLayout& layout) noexcept;
    static FlyoutPalette   GetPaletteForTheme(model::SystemTheme theme) noexcept;

private:
    bool CreateHostWindow(model::DashboardMode mode);
    void DestroyHostWindow() noexcept;
    void RecalculateLayoutFromClient();
    void NotifyAppWindowBounds();
    bool EnsureFonts(int dpi);
    void DestroyFonts() noexcept;
    void ApplyDwmAppearance(model::SystemTheme theme) const;
    void UpdateHover(int x, int y);
    void ScrollActivityList(int deltaNotches);

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT                 HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HINSTANCE             instance_       = nullptr;
    HWND                  hwnd_           = nullptr;
    model::DashboardMode  windowMode_     = model::DashboardMode::Flyout;
    ActionCallback        onAction_{};
    BoundsChangedCallback onBoundsChanged_{};
    FlyoutViewModel       viewModel_{};
    FlyoutLayout          layout_{};
    bool                  trackingMouse_  = false;
    bool                  visible_        = false;
    uint64_t              lastHideTickMs_ = 0;

    int   fontDpi_   = 0;
    HFONT titleFont_ = nullptr;
    HFONT valueFont_ = nullptr;
    HFONT labelFont_ = nullptr;
    HFONT smallFont_ = nullptr;
};

} // namespace netspeed::ui
