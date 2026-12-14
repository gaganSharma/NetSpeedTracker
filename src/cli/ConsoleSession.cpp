#include "netspeed/cli/ConsoleSession.h"

#include <atomic>
#include <cstdio>

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif

namespace netspeed::cli {

namespace {

std::atomic<bool> gInterruptRequested{false};

BOOL WINAPI ConsoleCtrlHandler(DWORD ctrlType) {
    switch (ctrlType) {
        case CTRL_C_EVENT:
        case CTRL_BREAK_EVENT:
        case CTRL_CLOSE_EVENT:
            gInterruptRequested.store(true);
            return TRUE;
        default:
            return FALSE;
    }
}

} // namespace

ConsoleSession::ConsoleSession()
    : stdOut_(GetStdHandle(STD_OUTPUT_HANDLE)),
      stdIn_(GetStdHandle(STD_INPUT_HANDLE)) {}

ConsoleSession::~ConsoleSession() {
    LeaveTuiMode();
}

bool ConsoleSession::EnterTuiMode() {
    if (inTuiMode_) {
        return true;
    }
    if (stdOut_ == INVALID_HANDLE_VALUE || stdIn_ == INVALID_HANDLE_VALUE) {
        return false;
    }

    if (!GetConsoleMode(stdOut_, &originalOutMode_) || !GetConsoleMode(stdIn_, &originalInMode_)) {
        return false;
    }

    originalOutputCp_ = GetConsoleOutputCP();
    hasOriginalModes_ = true;

    const DWORD desiredOutMode = originalOutMode_ | ENABLE_VIRTUAL_TERMINAL_PROCESSING;
    supportsColor_             = (SetConsoleMode(stdOut_, desiredOutMode) != 0);
    supportsUnicode_           = (SetConsoleOutputCP(CP_UTF8) != 0);

    // Disable line buffering and echo so hotkeys arrive immediately.
    const DWORD desiredInMode =
        (originalInMode_ & ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT)) | ENABLE_PROCESSED_INPUT;
    SetConsoleMode(stdIn_, desiredInMode);

    gInterruptRequested.store(false);
    SetConsoleCtrlHandler(&ConsoleCtrlHandler, TRUE);

    inTuiMode_ = true;
    if (supportsColor_) {
        WriteFrame("\x1b[?1049h\x1b[?25l\x1b[2J\x1b[H");
    }
    return true;
}

void ConsoleSession::LeaveTuiMode() noexcept {
    if (!inTuiMode_) {
        return;
    }

    if (supportsColor_) {
        WriteFrame("\x1b[0m\x1b[?25h\x1b[?1049l");
    }

    SetConsoleCtrlHandler(&ConsoleCtrlHandler, FALSE);

    if (hasOriginalModes_) {
        SetConsoleMode(stdOut_, originalOutMode_);
        SetConsoleMode(stdIn_, originalInMode_);
        if (originalOutputCp_ != 0) {
            SetConsoleOutputCP(originalOutputCp_);
        }
        hasOriginalModes_ = false;
    }

    inTuiMode_ = false;
}

bool ConsoleSession::IsInTuiMode() const noexcept {
    return inTuiMode_;
}

bool ConsoleSession::SupportsUnicode() const noexcept {
    return supportsUnicode_;
}

bool ConsoleSession::SupportsColor() const noexcept {
    return supportsColor_;
}

bool ConsoleSession::IsInterruptRequested() const noexcept {
    return gInterruptRequested.load();
}

TerminalSize ConsoleSession::GetTerminalSize() const noexcept {
    TerminalSize size{};
    if (stdOut_ == INVALID_HANDLE_VALUE) {
        return size;
    }

    CONSOLE_SCREEN_BUFFER_INFO info{};
    if (GetConsoleScreenBufferInfo(stdOut_, &info)) {
        const int w = info.srWindow.Right - info.srWindow.Left + 1;
        const int h = info.srWindow.Bottom - info.srWindow.Top + 1;
        if (w > 0) {
            size.width = w;
        }
        if (h > 0) {
            size.height = h;
        }
    }
    return size;
}

KeyEvent ConsoleSession::PollKeyEvent(DWORD timeoutMs) const {
    if (gInterruptRequested.load()) {
        return KeyEvent{KeyKind::Interrupt, '\0'};
    }
    if (stdIn_ == INVALID_HANDLE_VALUE) {
        if (timeoutMs > 0) {
            Sleep(timeoutMs);
        }
        return KeyEvent{};
    }

    const uint64_t deadline = GetTickCount64() + timeoutMs;
    while (true) {
        if (gInterruptRequested.load()) {
            return KeyEvent{KeyKind::Interrupt, '\0'};
        }

        const uint64_t now       = GetTickCount64();
        const DWORD    remaining = (now < deadline) ? static_cast<DWORD>(deadline - now) : 0;
        const DWORD    waitRes   = WaitForSingleObject(stdIn_, remaining);
        if (waitRes != WAIT_OBJECT_0) {
            return KeyEvent{};
        }

        INPUT_RECORD record{};
        DWORD        readCount = 0;
        if (!ReadConsoleInputW(stdIn_, &record, 1, &readCount) || readCount == 0) {
            return KeyEvent{};
        }

        if (record.EventType != KEY_EVENT || !record.Event.KeyEvent.bKeyDown) {
            if (GetTickCount64() >= deadline) {
                return KeyEvent{};
            }
            continue;
        }

        const auto& key = record.Event.KeyEvent;
        if (key.wVirtualKeyCode == VK_RETURN) {
            return KeyEvent{KeyKind::Enter, '\n'};
        }
        if (key.wVirtualKeyCode == VK_ESCAPE) {
            return KeyEvent{KeyKind::Escape, '\0'};
        }
        if (key.wVirtualKeyCode == VK_BACK) {
            return KeyEvent{KeyKind::Backspace, '\b'};
        }
        if (key.uChar.AsciiChar == 3) {
            return KeyEvent{KeyKind::Interrupt, '\0'};
        }
        if (key.uChar.UnicodeChar >= 32 && key.uChar.UnicodeChar < 127) {
            return KeyEvent{KeyKind::Character, static_cast<char>(key.uChar.UnicodeChar)};
        }

        if (GetTickCount64() >= deadline) {
            return KeyEvent{};
        }
    }
}

bool ConsoleSession::WriteFrame(const std::string& utf8Content) const {
    if (utf8Content.empty()) {
        return true;
    }
    if (stdOut_ == INVALID_HANDLE_VALUE) {
        return false;
    }

    DWORD written = 0;
    if (WriteFile(stdOut_,
                  utf8Content.data(),
                  static_cast<DWORD>(utf8Content.size()),
                  &written,
                  nullptr)) {
        return written == utf8Content.size();
    }

    const size_t n = std::fwrite(utf8Content.data(), 1, utf8Content.size(), stdout);
    std::fflush(stdout);
    return n == utf8Content.size();
}

} // namespace netspeed::cli
