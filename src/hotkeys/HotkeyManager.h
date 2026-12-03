#pragma once
#include <Windows.h>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ffxv {
struct KeyChord {
    int vk = 0;
    bool ctrl = false, alt = false, shift = false;
    std::string text;
};
struct HotkeyCaptureResult {
    bool assigned = false;
    std::string id;
    std::string chord;
    std::string conflictId;
};
struct HotkeyAction {
    std::string id;
    std::string label;
    KeyChord chord;
    std::function<void()> callback;
    bool wasDown = false;
};
class HotkeyManager {
public:
    bool add(std::string id, std::string label, std::string chord, std::function<void()> cb);
    void tick(bool suppressGameActions);
    std::vector<HotkeyAction>& actions() { return actions_; }
    const std::vector<HotkeyAction>& actions() const { return actions_; }
    void beginCapture(const std::string& id);
    bool unbind(const std::string& id);
    bool remove(const std::string& id);
    bool isCapturing(const std::string& id) const { return capturing_ == id; }
    bool capturing() const { return !capturing_.empty(); }
    void cancelCapture() { capturing_.clear(); clearCaptureConflict(); }
    std::optional<HotkeyCaptureResult> captureTick();
    void removePrefix(const std::string& prefix);
    void clearCaptureConflict() { lastConflictChord_.clear(); lastConflictId_.clear(); }
    const std::string& lastConflictChord() const { return lastConflictChord_; }
    const std::string& lastConflictId() const { return lastConflictId_; }
    static KeyChord parse(std::string text);
    static std::string keyName(int vk);
private:
    std::vector<HotkeyAction> actions_;
    std::string capturing_;
    std::string lastConflictChord_;
    std::string lastConflictId_;
};
}
