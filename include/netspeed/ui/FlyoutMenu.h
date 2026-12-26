#pragma once

#include "netspeed/cli/DashboardStats.h"
#include "netspeed/model/Types.h"
#include "netspeed/todo/TodoStore.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace netspeed::ui {

// Interactive actions triggered by clicking controls inside the in-app flyout.
enum class FlyoutAction {
    None = 0,
    SelectTabNetwork,
    SelectTabTodo,
    SelectTabSettings,
    ToggleDashboardMode,
    ToggleOptionsSection,
    ModeDocked,
    ModeFloating,
    UnitBytes,
    UnitBits,
    VisBoth,
    VisDownloadOnly,
    VisUploadOnly,
    ActivityViewByApp,
    ActivityViewConnections,
    ActivityFilterAll,
    ActivityFilterBrowsers,
    ActivityFilterBackground,
    ResetStats,
    ClearHostCache,
    TodoStartAdd,
    TodoAcceptInput,
    TodoClearCompleted,
    TodoToggleItem,
    TodoDeleteItem,
    Exit
};

struct FlyoutHitResult {
    FlyoutAction action = FlyoutAction::None;
    uint64_t     itemId = 0; // Set for TodoToggleItem / TodoDeleteItem
};

struct FlyoutSize {
    int width  = 304;
    int height = 336;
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
    COLORREF acceptBg       = RGB(16, 124, 65);
    COLORREF acceptHover    = RGB(24, 152, 82);
    COLORREF dangerHover    = RGB(180, 48, 48);
    COLORREF gridLine       = RGB(62, 62, 62);
    COLORREF inputBg        = RGB(38, 38, 38);
};

struct TodoRowRects {
    uint64_t itemId    = 0;
    RECT     rowRect   = {0, 0, 0, 0};
    RECT     checkRect = {0, 0, 0, 0};
    RECT     textRect  = {0, 0, 0, 0};
    RECT     deleteBtn = {0, 0, 0, 0};
};

// DPI-scaled internal layout geometry for both tabs (Network & To-Do) across
// compact Widget Flyout mode and Sidebar Application Window mode.
struct FlyoutLayout {
    // AppWindow sidebar containers & expandable options header (empty in Flyout mode)
    RECT sidebarRect         = {0, 0, 0, 0};
    RECT contentRect         = {0, 0, 0, 0};
    RECT sidebarTitleRect    = {0, 0, 0, 0};
    RECT optionsToggleBtn    = {0, 0, 0, 0};
    RECT optionsPlacementLbl = {0, 0, 0, 0};
    RECT optionsUnitsLbl     = {0, 0, 0, 0};

    // Shared header, mode switch button & tab bar
    RECT headerRect      = {0, 0, 0, 0};
    RECT modeSwitchBtn   = {0, 0, 0, 0};
    RECT tabNetworkBtn   = {0, 0, 0, 0};
    RECT tabTodoBtn      = {0, 0, 0, 0};
    RECT tabSettingsBtn  = {0, 0, 0, 0};

    // Network & Settings shared controls
    RECT downloadCard          = {0, 0, 0, 0};
    RECT uploadCard            = {0, 0, 0, 0};
    RECT graphCard             = {0, 0, 0, 0};
    RECT graphPlotRect         = {0, 0, 0, 0};
    RECT activityCard          = {0, 0, 0, 0};
    RECT activityHeaderRect    = {0, 0, 0, 0};
    RECT activityViewAppBtn    = {0, 0, 0, 0};
    RECT activityViewConnsBtn  = {0, 0, 0, 0};
    RECT activityFilterAllBtn  = {0, 0, 0, 0};
    RECT activityFilterWebBtn  = {0, 0, 0, 0};
    RECT activityFilterBgBtn   = {0, 0, 0, 0};
    RECT activityListRect      = {0, 0, 0, 0};
    RECT modeDockedBtn         = {0, 0, 0, 0};
    RECT modeFloatingBtn       = {0, 0, 0, 0};
    RECT unitBytesBtn          = {0, 0, 0, 0};
    RECT unitBitsBtn           = {0, 0, 0, 0};
    RECT resetBtn              = {0, 0, 0, 0};

    // Settings tab cards, labels & widget speed visibility controls
    RECT settingsPlacementCard = {0, 0, 0, 0};
    RECT settingsPlacementLbl  = {0, 0, 0, 0};
    RECT settingsUnitsCard     = {0, 0, 0, 0};
    RECT settingsUnitsLbl      = {0, 0, 0, 0};
    RECT settingsVisCard       = {0, 0, 0, 0};
    RECT settingsVisLbl        = {0, 0, 0, 0};
    RECT visBothBtn            = {0, 0, 0, 0};
    RECT visDownBtn            = {0, 0, 0, 0};
    RECT visUpBtn              = {0, 0, 0, 0};
    RECT settingsStatsCard     = {0, 0, 0, 0};
    RECT settingsStatsLbl      = {0, 0, 0, 0};
    RECT clearHostCacheBtn     = {0, 0, 0, 0};

    // To-Do tab controls
    RECT todoHeaderRect  = {0, 0, 0, 0};
    RECT todoAddBtn      = {0, 0, 0, 0};
    RECT todoInputBox    = {0, 0, 0, 0};
    RECT todoEditRect    = {0, 0, 0, 0};
    RECT todoAcceptBtn   = {0, 0, 0, 0};
    RECT todoListRect    = {0, 0, 0, 0};
    RECT todoClearBtn    = {0, 0, 0, 0};

    // Shared footer Exit button
    RECT exitBtn         = {0, 0, 0, 0};
};

// Snapshot of live state rendered by the flyout / application dashboard window.
struct FlyoutViewModel {
    const cli::DashboardStats*            stats           = nullptr;
    const model::NetworkActivitySnapshot* activity        = nullptr;
    const std::vector<todo::TodoItem>*    todos           = nullptr;
    model::DashboardTab                   activeTab       = model::DashboardTab::Network;
    model::DashboardMode                  dashboardMode   = model::DashboardMode::Flyout;
    model::DisplayMode                    displayMode     = model::DisplayMode::Docked;
    model::SpeedUnit                      speedUnit       = model::SpeedUnit::BytesPerSec;
    model::SpeedVisibility                speedVisibility = model::SpeedVisibility::Both;
    model::SystemTheme                    theme           = model::SystemTheme::Dark;
    int                                   dpiScale        = constants::kBaseDpi;
    bool                                  addingTodo      = false;
    bool                                  optionsExpanded = true;
    int                                   todoScroll      = 0;
    model::ActivityViewMode               activityView    = model::ActivityViewMode::ByApp;
    model::ActivityFilter                 activityFilter  = model::ActivityFilter::All;
    int                                   activityScroll  = 0;
    FlyoutHitResult                       hovered{};
};

// Native Windows 11-style tabbed dashboard supporting both compact anchored Widget Flyout
// mode and full resizable Application Window mode (Network + To-Do).
// Built purely with Win32 GDI + DWM + native EDIT control (zero external dependencies).
class FlyoutMenu {
public:
    using ActionCallback        = std::function<void(FlyoutAction, uint64_t)>;
    using TodoAddCallback       = std::function<void(const std::wstring&)>;
    using BoundsChangedCallback = std::function<void(int x, int y, int width, int height)>;

    FlyoutMenu() = default;
    ~FlyoutMenu();

    FlyoutMenu(const FlyoutMenu&) = delete;
    FlyoutMenu& operator=(const FlyoutMenu&) = delete;

    // Registers window class and creates the hidden dashboard host window and child EDIT input.
    bool Initialize(HINSTANCE             instance,
                    ActionCallback        onAction,
                    TodoAddCallback       onTodoAdd       = {},
                    BoundsChangedCallback onBoundsChanged = {},
                    model::DashboardMode  initialMode     = model::DashboardMode::Flyout);

    // Destroys the dashboard window and releases all cached GDI resources.
    void Shutdown() noexcept;

    // Shows the dashboard anchored cleanly to widgetScreenRect in compact Flyout mode.
    bool ShowAnchored(const RECT& widgetScreenRect, const FlyoutViewModel& viewModel);

    // Shows the dashboard in either Flyout or resizable Application Window mode, recreating
    // the underlying Win32 HWND cleanly if the presentation mode changed.
    bool ShowForMode(const RECT&            widgetScreenRect,
                     const FlyoutViewModel& viewModel,
                     const AppWindowBounds& savedAppBounds);

    // Hides the dashboard cleanly without destroying its window or cached fonts.
    void Hide() noexcept;

    // Updates live telemetry/todo state and repaints if currently visible.
    void UpdateState(const FlyoutViewModel& viewModel);

    bool                 IsVisible() const noexcept;
    bool                 WasJustDismissed(uint64_t withinMs = 250) const noexcept;
    HWND                 GetHwnd() const noexcept;
    model::DashboardMode CurrentMode() const noexcept;

    // Headless-testable rendering entry point painting directly onto targetDc.
    bool PaintToDc(HDC                    targetDc,
                   int                    width,
                   int                    height,
                   const FlyoutViewModel& viewModel);

    // Pure static helpers (unit-testable without an HWND):
    static FlyoutSize                ComputeScaledSize(int dpi) noexcept;
    static POINT                     ComputeAnchorPosition(const RECT& widgetScreenRect,
                                                           const RECT& workArea,
                                                           int         flyoutWidth,
                                                           int         flyoutHeight,
                                                           int         dpi) noexcept;
    static RECT                      ComputeAppWindowRect(const AppWindowBounds& desired,
                                                          const RECT&            workArea,
                                                          int                    dpi) noexcept;
    static FlyoutLayout              ComputeLayout(int                  width,
                                                   int                  height,
                                                   int                  dpi,
                                                   bool                 addingTodo      = false,
                                                   model::DashboardMode dashboardMode   = model::DashboardMode::Flyout,
                                                   model::DashboardTab  activeTab       = model::DashboardTab::Network,
                                                   bool                 optionsExpanded = true) noexcept;
    static std::vector<TodoRowRects> ComputeTodoRows(const RECT&                        listRect,
                                                     const std::vector<todo::TodoItem>& items,
                                                     int                                scrollOffset,
                                                     int                                dpi,
                                                     bool                               includeDeleteBtn = true);
    static FlyoutHitResult           HitTest(int                                x,
                                             int                                y,
                                             model::DashboardTab                activeTab,
                                             bool                               addingTodo,
                                             const FlyoutLayout&                layout,
                                             const std::vector<TodoRowRects>&   todoRows = {}) noexcept;
    static FlyoutPalette             GetPaletteForTheme(model::SystemTheme theme) noexcept;

private:
    bool CreateHostWindow(model::DashboardMode mode);
    void DestroyHostWindow() noexcept;
    void RecalculateLayoutFromClient();
    void NotifyAppWindowBounds();
    bool EnsureFonts(int dpi);
    void DestroyFonts() noexcept;
    void EnsureInputBrush(COLORREF bgColor);
    void DestroyInputBrush() noexcept;
    void ApplyDwmAppearance(model::SystemTheme theme) const;
    void SyncEditControlVisibility();
    void BeginTodoInput();
    void CommitTodoInput();
    void CancelTodoInput();
    void UpdateHover(int x, int y);
    void ScrollTodoList(int deltaNotches);
    void ScrollActivityList(int deltaNotches);

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT                 HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    static LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HINSTANCE                 instance_       = nullptr;
    HWND                      hwnd_           = nullptr;
    HWND                      editHwnd_       = nullptr;
    WNDPROC                   origEditProc_   = nullptr;
    model::DashboardMode      windowMode_     = model::DashboardMode::Flyout;
    ActionCallback            onAction_{};
    TodoAddCallback           onTodoAdd_{};
    BoundsChangedCallback     onBoundsChanged_{};
    FlyoutViewModel           viewModel_{};
    FlyoutLayout              layout_{};
    std::vector<TodoRowRects> todoRows_{};
    bool                      trackingMouse_  = false;
    bool                      visible_        = false;
    uint64_t                  lastHideTickMs_ = 0;

    int      fontDpi_         = 0;
    HFONT    titleFont_       = nullptr;
    HFONT    valueFont_       = nullptr;
    HFONT    labelFont_       = nullptr;
    HFONT    smallFont_       = nullptr;
    HFONT    strikeFont_      = nullptr;
    HBRUSH   inputBrush_      = nullptr;
    COLORREF inputBrushColor_ = CLR_INVALID;
};

} // namespace netspeed::ui
