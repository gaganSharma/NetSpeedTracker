#include "netspeed/todo/TodoStore.h"

#include "netspeed/core/Platform.h"

#include <iostream>
#include <string>

namespace {

int gTodoFailures = 0;

void ExpectTrue(bool condition, const char* name) {
    if (!condition) {
        std::cerr << "[FAIL] " << name << ": expected true, got false\n";
        ++gTodoFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void ExpectEqSize(size_t actual, size_t expected, const char* name) {
    if (actual != expected) {
        std::cerr << "[FAIL] " << name << ": expected " << expected << ", got " << actual << "\n";
        ++gTodoFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void ExpectEqWstr(const std::wstring& actual, const std::wstring& expected, const char* name) {
    if (actual != expected) {
        std::wcerr << L"[FAIL] " << name << L": expected '" << expected << L"', got '" << actual
                   << L"'\n";
        ++gTodoFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

struct TempFileGuard {
    std::wstring path;
    explicit TempFileGuard(std::wstring p) : path(std::move(p)) {}
    ~TempFileGuard() {
        if (!path.empty()) {
            DeleteFileW(path.c_str());
        }
    }
};

void TestTodoPureLogicAndOrdering() {
    using netspeed::todo::TodoStore;

    ExpectEqWstr(TodoStore::TrimWhitespace(L"  hello world \t\r\n "),
                 L"hello world",
                 "Todo_TrimWhitespace");

    const std::wstring tempPath =
        L"build\\todo_unit_test_" + std::to_wstring(GetCurrentProcessId()) + L".tsv";
    TempFileGuard guard(tempPath);

    TodoStore store(tempPath);

    // Reject empty / whitespace-only tasks
    ExpectTrue(store.AddTask(L"   \t  ") == 0, "Todo_RejectsEmptyTask");
    ExpectEqSize(store.Items().size(), 0, "Todo_EmptyAfterReject");

    // Add tasks: newest MUST be inserted at index 0 (top of list)
    const uint64_t id1 = store.AddTask(L"First task");
    const std::wstring longText(300, L'A');
    const uint64_t id2 = store.AddTask(L"  " + longText + L"  ");
    const uint64_t id3 = store.AddTask(L"Top task with\ttab and \\slash");

    ExpectTrue(id1 != 0 && id2 != 0 && id3 != 0, "Todo_ValidIdsAssigned");
    ExpectEqSize(store.Items().size(), 3, "Todo_ThreeTasksStored");
    ExpectEqWstr(store.Items()[0].text, L"Top task with\ttab and \\slash", "Todo_NewestAtTop");
    ExpectEqWstr(store.Items()[1].text, longText, "Todo_LongTextPreserved");
    ExpectEqWstr(store.Items()[2].text, L"First task", "Todo_OldestAtBottom");

    // Toggle completion & counts
    ExpectTrue(store.ToggleTask(id2), "Todo_ToggleExistingTask");
    ExpectEqSize(store.PendingCount(), 2, "Todo_PendingCountAfterToggle");
    ExpectEqSize(store.CompletedCount(), 1, "Todo_CompletedCountAfterToggle");

    // Reload from disk in a fresh TodoStore instance to verify lossless serialization
    TodoStore reloaded(tempPath);
    ExpectTrue(reloaded.Load(), "Todo_DiskReloadSuccess");
    ExpectEqSize(reloaded.Items().size(), 3, "Todo_DiskReloadCountMatches");
    ExpectEqWstr(reloaded.Items()[0].text,
                 L"Top task with\ttab and \\slash",
                 "Todo_DiskReloadEscapedCharsPreserved");
    ExpectEqWstr(reloaded.Items()[1].text, longText, "Todo_DiskReloadLongTextPreserved");
    ExpectTrue(reloaded.Items()[1].completed, "Todo_DiskReloadCompletedFlagPreserved");

    // ClearCompleted & DeleteTask
    ExpectEqSize(reloaded.ClearCompleted(), 1, "Todo_ClearCompletedRemovesChecked");
    ExpectEqSize(reloaded.Items().size(), 2, "Todo_TwoRemainingAfterClear");
    ExpectTrue(reloaded.DeleteTask(id1), "Todo_DeleteExistingTask");
    ExpectEqSize(reloaded.Items().size(), 1, "Todo_OneRemainingAfterDelete");
    ExpectTrue(!reloaded.DeleteTask(999999), "Todo_DeleteMissingReturnsFalse");
}

} // namespace

int RunTodoTests() {
    TestTodoPureLogicAndOrdering();
    return gTodoFailures;
}
