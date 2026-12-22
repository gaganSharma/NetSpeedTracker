#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace netspeed::todo {

struct TodoItem {
    uint64_t     id        = 0;
    std::wstring text;
    bool         completed = false;
};

// Zero-dependency persistent To-Do checklist store.
// Persists items as UTF-8 escaped TSV lines under %LOCALAPPDATA%\NetSpeedTaskbar\todos.tsv
// (or an injected path for isolated unit testing). New tasks are always inserted at index 0 (top).
class TodoStore {
public:
    explicit TodoStore(std::wstring storagePath = {});
    ~TodoStore() = default;

    // Loads tasks from storagePath_ (no-op if file does not exist yet).
    bool Load();

    // Saves current task list to storagePath_ (creating parent directory if needed).
    bool Save() const;

    // Trims whitespace, rejects empty text, inserts new task at the TOP (index 0), and saves.
    // Returns the newly assigned task ID, or 0 if text was empty/whitespace-only.
    uint64_t AddTask(const std::wstring& rawText);

    // Toggles completed state of the task with the given ID and saves.
    bool ToggleTask(uint64_t id);

    // Deletes the task with the given ID and saves.
    bool DeleteTask(uint64_t id);

    // Removes all completed tasks and saves. Returns number of removed tasks.
    size_t ClearCompleted();

    const std::vector<TodoItem>& Items() const noexcept;
    size_t                       PendingCount() const noexcept;
    size_t                       CompletedCount() const noexcept;

    // Pure helpers (unit-testable without disk I/O):
    static std::wstring          TrimWhitespace(const std::wstring& text);
    static std::string           Serialize(const std::vector<TodoItem>& items);
    static std::vector<TodoItem> Deserialize(const std::string& content);
    static std::wstring          ResolveDefaultStoragePath();

private:
    std::wstring          storagePath_;
    std::vector<TodoItem> items_{};
    uint64_t              nextId_ = 1;
};

} // namespace netspeed::todo
