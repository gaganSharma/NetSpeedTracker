#pragma once

#include "netspeed/core/Platform.h"

#include <string>

namespace netspeed::cli {

enum class KeyKind {
    None,
    Character,
    Enter,
    Escape,
    Backspace,
    Interrupt
};

struct KeyEvent {
    KeyKind kind = KeyKind::None;
    char    ch   = '\0';
};

struct TerminalSize {
    int width  = 80;
    int height = 24;
};

// RAII Win32 console manager for alternate screen buffer, VT100 ANSI sequences,
// UTF-8 code page, Ctrl+C handling, and non-blocking keyboard input.
class ConsoleSession {
public:
    ConsoleSession();
    ~ConsoleSession();

    ConsoleSession(const ConsoleSession&) = delete;
    ConsoleSession& operator=(const ConsoleSession&) = delete;

    // Configures VT processing, UTF-8 output, alternate screen buffer, hidden cursor, and Ctrl+C hook.
    bool EnterTuiMode();

    // Unconditionally restores cursor visibility, main screen buffer, console modes, and code page.
    void LeaveTuiMode() noexcept;

    bool IsInTuiMode() const noexcept;
    bool SupportsUnicode() const noexcept;
    bool SupportsColor() const noexcept;
    bool IsInterruptRequested() const noexcept;

    // Queries current console viewport dimensions (defaults to 80x24 if unavailable).
    TerminalSize GetTerminalSize() const noexcept;

    // Waits up to timeoutMs for a keypress without busy-spinning.
    KeyEvent PollKeyEvent(DWORD timeoutMs) const;

    // Flushes a complete UTF-8 frame buffer to stdout in a single write call.
    bool WriteFrame(const std::string& utf8Content) const;

private:
    HANDLE stdOut_           = INVALID_HANDLE_VALUE;
    HANDLE stdIn_            = INVALID_HANDLE_VALUE;
    DWORD  originalOutMode_  = 0;
    DWORD  originalInMode_   = 0;
    UINT   originalOutputCp_ = 0;
    bool   hasOriginalModes_ = false;
    bool   inTuiMode_        = false;
    bool   supportsUnicode_  = false;
    bool   supportsColor_    = false;
};

} // namespace netspeed::cli
