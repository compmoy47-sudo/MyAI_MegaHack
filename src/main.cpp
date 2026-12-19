#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/UILayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/GameManager.hpp>
#include <Geode/cocos/CCDirector.h>
#include <Geode/ui/Label.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <utility>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "core/ModuleRegistry.hpp"

using namespace geode::prelude;

namespace {
    int g_myaiInputClicks = 0;
    unsigned long long g_myaiNoclipDeathsAvoided = 0;
    int g_myaiStartPosIndex = -1;

    enum class MacroMode { Idle, Recording, Playback };

    struct MacroInputEvent {
        std::uint64_t frame = 0;
        int button = 0;
        bool player1 = true;
        bool down = false;
    };

    struct MacroHeldInput {
        int button = 0;
        bool player1 = true;
    };

    struct MacroState {
        MacroMode mode = MacroMode::Idle;
        std::vector<MacroInputEvent> events;
        std::vector<MacroHeldInput> held;
        std::size_t playbackIndex = 0;
        std::uint64_t frame = 0;
        int levelId = -1;
        bool stopRequested = false;
        bool injecting = false;
    };

    MacroState g_myaiMacro;

    int currentMacroLevelId() {
        auto* layer = PlayLayer::get();
        if (!layer || !layer->m_level) return -1;
        return static_cast<int>(layer->m_level->m_levelID);
    }

    auto macroFilePath(int levelId) {
        return Mod::get()->getSaveDir() / "macros" / fmt::format("level-{}.macro", levelId);
    }

    bool cycleStartPosition(int direction) {
        auto* layer = PlayLayer::get();
        if (!layer || !layer->m_isPracticeMode || !layer->m_objects || direction == 0) {
            return false;
        }

        std::vector<StartPosObject*> positions;
        const auto count = layer->m_objects->count();
        positions.reserve(count);

        for (unsigned int i = 0; i < count; ++i) {
            auto* object = typeinfo_cast<GameObject*>(layer->m_objects->objectAtIndex(i));
            if (!object || !object->m_isStartPos) continue;

            if (auto* startPos = typeinfo_cast<StartPosObject*>(object)) {
                positions.push_back(startPos);
            }
        }

        std::sort(positions.begin(), positions.end(),
            [](StartPosObject* left, StartPosObject* right) {
                return left->getPositionX() < right->getPositionX();
            });

        if (positions.empty()) return false;

        if (g_myaiStartPosIndex < 0 ||
            g_myaiStartPosIndex >= static_cast<int>(positions.size())) {
            g_myaiStartPosIndex = 0;
        } else {
            const int size = static_cast<int>(positions.size());
            g_myaiStartPosIndex = (g_myaiStartPosIndex + direction + size) % size;
        }

        layer->switchToStartPosObject(positions[g_myaiStartPosIndex]);
        layer->resetLevelFromStart();
        return true;
    }

    bool startMacroRecording() {
        const int levelId = currentMacroLevelId();
        if (levelId < 0) return false;
        if (g_myaiMacro.mode == MacroMode::Playback) return false;

        g_myaiMacro.mode = MacroMode::Recording;
        g_myaiMacro.events.clear();
        g_myaiMacro.held.clear();
        g_myaiMacro.playbackIndex = 0;
        g_myaiMacro.frame = 0;
        g_myaiMacro.levelId = levelId;
        g_myaiMacro.stopRequested = false;
        g_myaiMacro.injecting = false;
        return true;
    }

    void requestMacroStop() {
        if (g_myaiMacro.mode == MacroMode::Idle) return;
        g_myaiMacro.stopRequested = true;
    }

    bool saveMacro() {
        if (g_myaiMacro.mode == MacroMode::Recording) {
            g_myaiMacro.mode = MacroMode::Idle;
        }
        if (g_myaiMacro.events.empty() || g_myaiMacro.levelId < 0) return false;

        auto folder = Mod::get()->getSaveDir() / "macros";
        auto directoryResult = geode::utils::file::createDirectoryAll(folder);
        if (!directoryResult) return false;

        std::ostringstream out;
        out << "MYAI_MACRO 1\n" << g_myaiMacro.levelId << "\n";
        for (auto const& event : g_myaiMacro.events) {
            out << event.frame << ' ' << event.button << ' '
                << (event.player1 ? 1 : 0) << ' ' << (event.down ? 1 : 0) << '\n';
        }

        auto result = geode::utils::file::writeString(macroFilePath(g_myaiMacro.levelId), out.str());
        return static_cast<bool>(result);
    }

    bool loadMacro() {
        const int levelId = currentMacroLevelId();
        if (levelId < 0) return false;

        auto data = geode::utils::file::readString(macroFilePath(levelId));
        if (!data) return false;

        std::istringstream input(data.unwrap());
        std::string header;
        if (!std::getline(input, header) || header != "MYAI_MACRO 1") return false;

        int storedLevelId = -1;
        if (!(input >> storedLevelId) || storedLevelId != levelId) return false;
        input.ignore(std::numeric_limits<std::streamsize>::max(), '\n');

        std::vector<MacroInputEvent> loaded;
        loaded.reserve(1024);
        std::string line;
        while (std::getline(input, line)) {
            if (loaded.size() >= 200000) return false;
            if (line.empty()) continue;

            std::istringstream row(line);
            MacroInputEvent event;
            int player = 1;
            int pressed = 0;
            if (!(row >> event.frame >> event.button >> player >> pressed)) return false;
            if (event.button < 0 || event.button > 64 || (player != 0 && player != 1) ||
                (pressed != 0 && pressed != 1)) {
                return false;
            }
            event.player1 = player == 1;
            event.down = pressed == 1;
            loaded.push_back(event);
        }

        if (loaded.empty()) return false;
        g_myaiMacro.events = std::move(loaded);
        g_myaiMacro.levelId = levelId;
        g_myaiMacro.playbackIndex = 0;
        g_myaiMacro.frame = 0;
        g_myaiMacro.held.clear();
        g_myaiMacro.stopRequested = false;
        return true;
    }

    bool startMacroPlayback() {
        const int levelId = currentMacroLevelId();
        if (levelId < 0 || g_myaiMacro.mode == MacroMode::Recording) return false;
        if (g_myaiMacro.levelId != levelId || g_myaiMacro.events.empty()) {
            if (!loadMacro()) return false;
        }
        if (g_myaiMacro.events.empty() || g_myaiMacro.levelId != levelId) return false;

        g_myaiMacro.mode = MacroMode::Playback;
        g_myaiMacro.playbackIndex = 0;
        g_myaiMacro.frame = 0;
        g_myaiMacro.held.clear();
        g_myaiMacro.stopRequested = false;
        g_myaiMacro.injecting = false;
        return true;
    }

    static constexpr const char* CATEGORIES[] = {
        "PLAYER", "GAMEPLAY", "CREATOR", "VISUALS", "BOT", "MISC", "TRIGGERS"
    };
    static constexpr size_t CATEGORY_COUNT = sizeof(CATEGORIES) / sizeof(CATEGORIES[0]);

    static constexpr const char* PROFILE_BOOL_KEYS[] = {
        "auto-checkpoint", "auto-clicker", "auto-retry", "auto-practice",
        "jump-hack", "startpos-switcher",
        "practice-music-sync",
        "no-respawn-delay", "disable-ghost-effect",
        "disable-player-fx", "disable-player-particles", "disable-player-trail",
        "disable-shake", "disable-spider-dash-effect", "disable-triggers",
        "hide-pause-button",
        "hide-pause-button",
        "no-shaders", "no-player-glow", "no-particles", "no-glow",
        "no-wave-trail", "no-wave-pulse", "solid-wave-trail", "force-visibility",
        "safe-mode", "auto-safe-mode", "no-respawn-flash", "show-level-info",
        "speedhack-audio",
        "icon-bypass",
        "show-best-run", "show-attempt-counter", "show-custom-text",
        "force-low-detail", "freeze-player", "hide-attempt-label",
        "hide-attempts-progress", "hide-background", "hide-death-markers",
        "hide-ground", "hide-ground-1", "hide-ground-2", "hide-info-label",
        "hide-level-objects", "hide-middleground", "hide-onscreen-controls",
        "hide-percentage-label", "hide-player", "hide-player-2", "hide-progress-bar",
        "hide-progress-fill", "hold-jump", "no-advanced-follow-triggers",
        "no-area-effect-triggers", "no-audio-visualizer", "no-background-art-follow",
        "no-camera-offset", "no-camera-rotation", "no-camera-zoom",
        "no-checkpoint-triggers", "no-color-triggers", "no-death-effect",
        "no-dual-mode", "no-event-link-triggers", "no-gameplay-rotation",
        "no-gradient-triggers", "no-gravity-flip", "no-group-triggers",
        "no-item-triggers", "no-keyframe-triggers", "no-mirror", "no-mode-portals",
        "no-move-triggers", "no-object-rotation", "no-orbs", "no-particle-triggers",
        "no-player-control-triggers", "no-player-rotation", "no-reverse",
        "no-rotate-triggers", "no-sfx-triggers", "no-shader-triggers",
        "no-song-triggers", "no-spawn-group-triggers", "no-spawn-object-triggers",
        "no-teleport", "no-time-warp", "no-timer-triggers", "no-transform-triggers",
        "noclip", "show-hitbox-trail", "show-hitboxes"
    };

    struct KeybindOption {
        std::string key;
        std::string label;
    };

    const std::vector<KeybindOption>& getKeybindOptions() {
        static const std::vector<KeybindOption> options = [] {
            std::vector<KeybindOption> result;
            auto const& modules = myai::ModuleRegistry::get().modules();

            for (auto const* key : PROFILE_BOOL_KEYS) {
                std::string label = key;
                for (auto const& module : modules) {
                    if (module.state != myai::ModuleState::Experimental) continue;
                    const auto separator = module.id.find('.');
                    if (separator == std::string::npos) continue;
                    if (module.id.substr(separator + 1) == key) {
                        label = module.name;
                        break;
                    }
                }
                result.push_back({key, label});
            }

            result.push_back({"speedhack", "Speedhack"});
            result.push_back({"instant-complete", "Instant Complete"});
            result.push_back({"quick-restart", "Quick Restart"});
            result.push_back({"uncomplete-level", "Uncomplete Level"});
            result.push_back({"startpos-prev", "Previous StartPos"});
            result.push_back({"startpos-next", "Next StartPos"});
            result.push_back({"macro-record", "Record Macro"});
            result.push_back({"macro-playback", "Macro Playback"});
            result.push_back({"macro-stop", "Stop Macro"});
            return result;
        }();
        return options;
    }

    const char* uiText(const char* english, const char* russian) {
        return Mod::get()->getSavedValue<int>("language", 0) == 1 ? russian : english;
    }

    const char* getUIFont() {
        switch (Mod::get()->getSavedValue<int>("font-index", 0)) {
            case 1: return "bigFont.fnt";
            case 2: return "goldFont.fnt";
            default: return "chatFont.fnt";
        }
    }

    float getUIScale() {
        static constexpr float scales[] = {.85f, .95f, 1.f, 1.05f, 1.15f};
        int index = Mod::get()->getSavedValue<int>("interface-scale", 2);
        if (index < 0 || index >= 5) index = 2;
        return scales[index];
    }

    ccColor3B getAccentColor() {
        switch (Mod::get()->getSavedValue<int>("accent-color", 0)) {
            case 1: return {177, 115, 255};
            case 2: return {75, 210, 145};
            case 3: return {255, 170, 70};
            case 4: return {245, 90, 105};
            default: return {70, 155, 255};
        }
    }

    ccColor4B getPanelColor() {
        int opacity = Mod::get()->getSavedValue<int>("background-opacity", 2);
        static constexpr GLubyte alphas[] = {145, 180, 215, 245};
        if (opacity < 0 || opacity >= 4) opacity = 2;
        const auto alpha = alphas[opacity];
        if (Mod::get()->getSavedValue<int>("theme", 0) == 1) {
            return {224, 229, 239, alpha};
        }
        return {17, 20, 29, alpha};
    }

    ccColor4B getSidebarColor() {
        if (Mod::get()->getSavedValue<int>("theme", 0) == 1) {
            return {192, 202, 220, 245};
        }
        return {11, 14, 22, 250};
    }

    double g_myaiOriginalFrameInterval = 1.0 / 60.0;
    bool g_myaiOriginalFrameIntervalCaptured = false;

    void applyFPSBypass() {
        auto* director = CCDirector::get();
        if (!director) return;

        if (!g_myaiOriginalFrameIntervalCaptured) {
            g_myaiOriginalFrameInterval = director->getAnimationInterval();
            g_myaiOriginalFrameIntervalCaptured = true;
        }

        static constexpr int FPS_TARGETS[] = {0, 60, 120, 144, 165, 240, 360};
        int index = Mod::get()->getSavedValue<int>("fps-cap-index", 0);
        if (index < 0 || index >= static_cast<int>(std::size(FPS_TARGETS))) index = 0;

        if (FPS_TARGETS[index] == 0) {
            director->setAnimationInterval(g_myaiOriginalFrameInterval);
        } else {
            director->setAnimationInterval(1.0 / static_cast<double>(FPS_TARGETS[index]));
        }
    }

    void syncSpeedhackAudio(float speedFactor, bool isGameplayActive) {
        static float lastAppliedPitch = -1.f;

        const bool syncAudio = isGameplayActive &&
            Mod::get()->getSavedValue<bool>("speedhack-audio", false);
        const float targetPitch = syncAudio ? speedFactor : 1.f;

        if (std::abs(targetPitch - lastAppliedPitch) < .001f) return;

        if (auto* engine = FMODAudioEngine::sharedEngine()) {
            engine->setChannelPitch(0, AudioTargetType::MusicChannel, targetPitch);
            lastAppliedPitch = targetPitch;
        }
    }

    bool shouldHideMyAILaunchers() {
        return Mod::get()->getSavedValue<bool>("hide-menu", false) ||
            Mod::get()->getSavedValue<bool>("stream-proof", false);
    }

    std::string lowerCopy(std::string value) {
        std::transform(value.begin(), value.end(), value.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return value;
    }

    std::string localizedCategory(const std::string& category) {
        if (Mod::get()->getSavedValue<int>("language", 0) != 1) return category;
        if (category == "PLAYER") return "ИГРОК";
        if (category == "GAMEPLAY") return "ГЕЙМПЛЕЙ";
        if (category == "CREATOR") return "СОЗДАТЕЛЬ";
        if (category == "VISUALS") return "ВИЗУАЛ";
        if (category == "BOT") return "БОТ";
        if (category == "MISC") return "РАЗНОЕ";
        if (category == "TRIGGERS") return "ТРИГГЕРЫ";
        return category;
    }

    std::string buildCategoryText(const std::string& category) {
        auto const& modules = myai::ModuleRegistry::get().modules();
        std::ostringstream out;
        size_t count = 0;
        const bool showDescriptions = Mod::get()->getSavedValue<bool>("show-tooltips", false);

        for (auto const& module : modules) {
            if (module.category != category) continue;

            ++count;
            const char* status = "DISABLED — NOT IMPLEMENTED";
            if (module.state == myai::ModuleState::Available) {
                status = "READY";
            } else if (module.state == myai::ModuleState::Experimental) {
                status = "EXPERIMENTAL";
            }

            out << module.name << " — " << status << "\n";
            if (showDescriptions) out << "  " << module.description << "\n";
        }

        if (count == 0) out << "No features in this category yet.";
        return out.str();
    }

    std::string buildSearchText(const std::string& query) {
        auto const& modules = myai::ModuleRegistry::get().modules();
        const auto wanted = lowerCopy(query);
        std::ostringstream out;
        size_t count = 0;
        const bool showDescriptions = Mod::get()->getSavedValue<bool>("show-tooltips", false);

        for (auto const& module : modules) {
            const auto haystack = lowerCopy(
                module.name + " " + module.id + " " + module.description + " " + module.category
            );
            if (haystack.find(wanted) == std::string::npos) continue;

            ++count;
            const char* status = "NOT IMPLEMENTED";
            if (module.state == myai::ModuleState::Available) status = "READY";
            else if (module.state == myai::ModuleState::Experimental) status = "EXPERIMENTAL";

            out << module.name << " [" << module.category << "] — " << status << "\n";
            if (showDescriptions) out << "  " << module.description << "\n";
        }

        if (count == 0) out << "No matching cheats found.";
        else out << "\nMatches: " << count;
        return out.str();
    }

    bool hasGameplayCheatEnabled() {
        static constexpr const char* keys[] = {
            "noclip", "freeze-player", "auto-clicker", "hold-jump", "auto-retry",
            "auto-checkpoint", "auto-practice", "no-respawn-delay", "jump-hack",
            "startpos-switcher", "practice-music-sync",
            "no-gravity-flip", "no-time-warp", "no-mode-portals", "no-teleport",
            "icon-bypass",
            "no-gameplay-rotation", "no-dual-mode", "no-reverse", "no-orbs",
            "disable-triggers"
        };
        for (auto key : keys) {
            if (Mod::get()->getSavedValue<bool>(key, false)) return true;
        }
        return Mod::get()->getSavedValue<int>("speed-level", 0) != 0;
    }

    bool hasVisualCheatEnabled() {
        static constexpr const char* keys[] = {
            "no-death-effect", "disable-shake", "hide-player", "hide-player-2",
            "hide-attempts-progress", "hide-attempt-label", "hide-percentage-label",
            "hide-progress-bar", "hide-progress-fill", "hide-info-label",
            "hide-death-markers", "disable-player-trail", "disable-player-particles",
            "disable-ghost-effect", "disable-spider-dash-effect", "disable-player-fx",
            "no-wave-trail", "no-wave-pulse", "solid-wave-trail",
            "hide-pause-button", "no-respawn-flash", "no-player-glow", "no-particles",
            "no-glow", "no-shaders",
            "hide-background", "hide-ground", "hide-ground-1", "hide-ground-2",
            "hide-middleground", "hide-level-objects", "force-low-detail",
            "show-hitboxes", "show-hitbox-trail"
        };
        for (auto key : keys) {
            if (Mod::get()->getSavedValue<bool>(key, false)) return true;
        }
        return false;
    }

    bool hasAnyCheatEnabled() {
        return hasGameplayCheatEnabled() || hasVisualCheatEnabled() ||
            Mod::get()->getSavedValue<bool>("instant-complete-active", false);
    }

    bool isSafeModeActive() {
        const bool manual = Mod::get()->getSavedValue<bool>("safe-mode", false);
        const bool automatic = Mod::get()->getSavedValue<bool>("auto-safe-mode", false);
        return manual || (automatic && hasAnyCheatEnabled());
    }

    void dispatchKeybind(const KeybindOption& option) {
        auto mod = Mod::get();
        const std::string_view key = option.key;

        if (key == "speedhack") {
            int value = mod->getSavedValue<int>("speed-level", 0);
            mod->setSavedValue<int>("speed-level", (value + 1) % 7);
            return;
        }
        if (key == "instant-complete") {
            mod->setSavedValue<bool>("instant-complete-active", true);
            if (auto* layer = PlayLayer::get()) layer->levelComplete();
            mod->setSavedValue<bool>("instant-complete-active", false);
            return;
        }
        if (key == "quick-restart") {
            if (auto* layer = PlayLayer::get()) layer->resetLevel();
            return;
        }
        if (key == "uncomplete-level") {
            if (auto* layer = PlayLayer::get(); layer && layer->m_level) {
                GameStatsManager::sharedState()->uncompleteLevel(layer->m_level);
            }
            return;
        }
        if (key == "startpos-prev") { cycleStartPosition(-1); return; }
        if (key == "startpos-next") { cycleStartPosition(1); return; }
        if (key == "macro-record") { startMacroRecording(); return; }
        if (key == "macro-playback") { startMacroPlayback(); return; }
        if (key == "macro-stop") { requestMacroStop(); return; }

        const bool enabled = mod->getSavedValue<bool>(key, false);
        mod->setSavedValue<bool>(key, !enabled);
    }
}

class SystemPopup final : public Popup {
protected:
    enum class Page : int { General, Interface, Profiles, Keybinds, Status, Display };

    CCLayerColor* m_background = nullptr;
    Label* m_pageLabel = nullptr;
    Label* m_infoLabel = nullptr;
    TextInput* m_profileNameInput = nullptr;
    TextInput* m_customTextInput = nullptr;
    std::vector<CCMenuItemSpriteExtra*> m_dynamicButtons;
    Page m_page = Page::General;
    int m_keybindTarget = 0;
    bool m_waitingForKey = false;

    void addControl(std::string const& label, float x, float y, SEL_MenuHandler callback, float scale = .56f) {
        auto sprite = ButtonSprite::create(label.c_str());
        if (!sprite) return;
        sprite->setScale(scale);
        auto button = CCMenuItemSpriteExtra::create(sprite, this, callback);
        if (!button) return;
        m_buttonMenu->addChildAtPosition(button, Anchor::Center, {x, y});
        m_dynamicButtons.push_back(button);
    }

    void clearControls() {
        for (auto* button : m_dynamicButtons) {
            if (button) m_buttonMenu->removeChild(button, true);
        }
        m_dynamicButtons.clear();
    }

    int getSelectedKeybind() const {
        return Mod::get()->getSavedValue<int>("keybind-target-index", 0);
    }

    std::string selectedKeybindKey() const {
        int index = getSelectedKeybind();
        if (index < 0 || index >= static_cast<int>(getKeybindOptions().size())) index = 0;
        return getKeybindOptions()[index].key;
    }

    void saveProfile(int slot) {
        auto mod = Mod::get();
        const std::string name = m_profileNameInput ? m_profileNameInput->getString() : "";
        for (auto key : PROFILE_BOOL_KEYS) {
            const auto destination = fmt::format("myai-profile-{}-{}", slot, key);
            mod->setSavedValue<bool>(destination, mod->getSavedValue<bool>(key, false));
        }
        for (auto key : {"speed-level", "auto-clicker-rate", "player-scale-level", "player-opacity-level"}) {
            const auto destination = fmt::format("myai-profile-{}-{}", slot, key);
            mod->setSavedValue<int>(destination, mod->getSavedValue<int>(key, 0));
        }
        mod->setSavedValue<std::string>(
            fmt::format("myai-profile-{}-name", slot),
            name.empty() ? fmt::format("Profile {}", slot) : name
        );
        mod->setSavedValue<std::string>(
            fmt::format("myai-profile-{}-custom-hud-text", slot),
            mod->getSavedValue<std::string>("custom-hud-text", "")
        );
        mod->setSavedValue<bool>(fmt::format("myai-profile-{}-exists", slot), true);

        if (m_infoLabel) m_infoLabel->setText(fmt::format("Saved profile slot {}.", slot));
    }

    void loadProfile(int slot) {
        auto mod = Mod::get();
        if (!mod->getSavedValue<bool>(fmt::format("myai-profile-{}-exists", slot), false)) {
            if (m_infoLabel) m_infoLabel->setText(fmt::format("Profile slot {} is empty.", slot));
            return;
        }

        for (auto key : PROFILE_BOOL_KEYS) {
            const auto source = fmt::format("myai-profile-{}-{}", slot, key);
            mod->setSavedValue<bool>(key, mod->getSavedValue<bool>(source, false));
        }
        for (auto key : {"speed-level", "auto-clicker-rate", "player-scale-level", "player-opacity-level"}) {
            const auto source = fmt::format("myai-profile-{}-{}", slot, key);
            mod->setSavedValue<int>(key, mod->getSavedValue<int>(source, 0));
        }

        mod->setSavedValue<std::string>(
            "custom-hud-text",
            mod->getSavedValue<std::string>(fmt::format("myai-profile-{}-custom-hud-text", slot), "")
        );
        const auto name = mod->getSavedValue<std::string>(
            fmt::format("myai-profile-{}-name", slot), fmt::format("Profile {}", slot)
        );
        if (m_profileNameInput) m_profileNameInput->setString(name);
        if (m_infoLabel) m_infoLabel->setText(fmt::format("Loaded: {}", name));
    }

    void refreshPage() {
        clearControls();
        if (m_profileNameInput) m_profileNameInput->setVisible(m_page == Page::Profiles);
        if (m_customTextInput) {
            m_customTextInput->setVisible(m_page == Page::Status);
            m_customTextInput->setString(Mod::get()->getSavedValue<std::string>("custom-hud-text", ""));
        }

        switch (m_page) {
            case Page::General: {
                m_pageLabel->setString(uiText("GENERAL", "ОБЩЕЕ"));
                addControl(
                    fmt::format("{}: {}", uiText("Language", "Язык"),
                        uiText("English", "Русский")),
                    0.f, 95.f, menu_selector(SystemPopup::onCycleLanguage), .60f
                );
                addControl(
                    fmt::format("{}: {}", uiText("Stream Proof", "Режим стрима"),
                        Mod::get()->getSavedValue<bool>("stream-proof", false) ? "ON" : "OFF"),
                    0.f, 45.f, menu_selector(SystemPopup::onToggleStreamProof), .60f
                );
                addControl(
                    fmt::format("{}: {}", uiText("Hide Menu", "Скрыть меню"),
                        Mod::get()->getSavedValue<bool>("hide-menu", false) ? "ON" : "OFF"),
                    0.f, -5.f, menu_selector(SystemPopup::onToggleHideMenu), .60f
                );
                addControl(
                    fmt::format("{}: {}", uiText("Cheat Indicator", "Индикатор читов"),
                        Mod::get()->getSavedValue<bool>("show-cheat-indicator", false) ? "ON" : "OFF"),
                    0.f, -55.f, menu_selector(SystemPopup::onToggleCheatIndicator), .60f
                );
                addControl(
                    fmt::format("{}: {}", uiText("Safe Mode", "Безопасный режим"),
                        Mod::get()->getSavedValue<bool>("safe-mode", false) ? "ON" : "OFF"),
                    0.f, -105.f, menu_selector(SystemPopup::onToggleSafeMode), .60f
                );
                addControl(
                    fmt::format("{}: {}", uiText("Auto Safe Mode", "Авто-безопасный режим"),
                        Mod::get()->getSavedValue<bool>("auto-safe-mode", false) ? "ON" : "OFF"),
                    0.f, -155.f, menu_selector(SystemPopup::onToggleAutoSafeMode), .58f
                );
                addControl(
                    uiText("Open Status Settings", "Настройки статуса"),
                    0.f, -205.f, menu_selector(SystemPopup::onOpenStatusPage), .58f
                );
                break;
            }
            case Page::Interface: {
                static constexpr const char* themes[] = {"Dark", "Light"};
                static constexpr const char* accents[] = {"Blue", "Purple", "Green", "Orange", "Red"};
                static constexpr const char* fonts[] = {"Chat", "Big", "Gold"};
                static constexpr const char* scales[] = {"85%", "95%", "100%", "105%", "115%"};
                static constexpr const char* opacities[] = {"60%", "75%", "90%", "100%"};
                static constexpr const char* animations[] = {"0.5x", "1.0x", "1.5x", "2.0x"};

                int theme = Mod::get()->getSavedValue<int>("theme", 0); if (theme < 0 || theme > 1) theme = 0;
                int accent = Mod::get()->getSavedValue<int>("accent-color", 0); if (accent < 0 || accent > 4) accent = 0;
                int font = Mod::get()->getSavedValue<int>("font-index", 0); if (font < 0 || font > 2) font = 0;
                int scale = Mod::get()->getSavedValue<int>("interface-scale", 2); if (scale < 0 || scale > 4) scale = 2;
                int opacity = Mod::get()->getSavedValue<int>("background-opacity", 2); if (opacity < 0 || opacity > 3) opacity = 2;
                int animation = Mod::get()->getSavedValue<int>("animation-speed", 1); if (animation < 0 || animation > 3) animation = 1;

                m_pageLabel->setString(uiText("INTERFACE", "ИНТЕРФЕЙС"));
                addControl(fmt::format("Theme: {}", themes[theme]), 0.f, 112.f, menu_selector(SystemPopup::onCycleTheme));
                addControl(fmt::format("Accent Color: {}", accents[accent]), 0.f, 67.f, menu_selector(SystemPopup::onCycleAccent));
                addControl(fmt::format("Font: {}", fonts[font]), 0.f, 22.f, menu_selector(SystemPopup::onCycleFont));
                addControl(fmt::format("Menu Scale: {}", scales[scale]), 0.f, -23.f, menu_selector(SystemPopup::onCycleScale));
                addControl(fmt::format("Background Opacity: {}", opacities[opacity]), 0.f, -68.f, menu_selector(SystemPopup::onCycleOpacity));
                addControl(fmt::format("Animation Speed: {}", animations[animation]), 0.f, -113.f, menu_selector(SystemPopup::onCycleAnimation));
                addControl(
                    fmt::format("{}: {}", uiText("Show Tooltips", "Описания функций"),
                        Mod::get()->getSavedValue<bool>("show-tooltips", false) ? "ON" : "OFF"),
                    0.f, -158.f, menu_selector(SystemPopup::onToggleTooltips), .54f
                );
                addControl(uiText("Sort Windows / Center", "Сортировать окна / Центрировать"),
                    0.f, -203.f, menu_selector(SystemPopup::onSortWindows), .48f);
                if (m_infoLabel) m_infoLabel->setString(uiText(
                    "Blur needs a dedicated shader and is not enabled yet.",
                    "Размытие требует отдельного шейдера и пока недоступно."
                ));
                break;
            }
            case Page::Profiles: {
                m_pageLabel->setString(uiText("PROFILES", "ПРОФИЛИ"));
                addControl(uiText("SAVE SLOT 1", "СОХРАНИТЬ СЛОТ 1"), -92.f, 48.f, menu_selector(SystemPopup::onSave1), .54f);
                addControl(uiText("LOAD SLOT 1", "ЗАГРУЗИТЬ СЛОТ 1"), 92.f, 48.f, menu_selector(SystemPopup::onLoad1), .54f);
                addControl(uiText("SAVE SLOT 2", "СОХРАНИТЬ СЛОТ 2"), -92.f, -4.f, menu_selector(SystemPopup::onSave2), .54f);
                addControl(uiText("LOAD SLOT 2", "ЗАГРУЗИТЬ СЛОТ 2"), 92.f, -4.f, menu_selector(SystemPopup::onLoad2), .54f);
                addControl(uiText("SAVE SLOT 3", "СОХРАНИТЬ СЛОТ 3"), -92.f, -56.f, menu_selector(SystemPopup::onSave3), .54f);
                addControl(uiText("LOAD SLOT 3", "ЗАГРУЗИТЬ СЛОТ 3"), 92.f, -56.f, menu_selector(SystemPopup::onLoad3), .54f);
                if (m_infoLabel) m_infoLabel->setString(uiText(
                    "Type a name, then save the current enabled feature set.",
                    "Введи название и сохрани текущий набор включённых функций."
                ));
                break;
            }
            case Page::Keybinds: {
                const int target = getSelectedKeybind();
                const auto& option = getKeybindOptions()[(target >= 0 && target < static_cast<int>(getKeybindOptions().size())) ? target : 0];
                const auto bindValue = Mod::get()->getSavedValue<int>(fmt::format("myai-keybind-{}", option.key), -1);
                const auto boundLabel = bindValue < 0 ? std::string("UNBOUND") : fmt::format("KEY CODE {}", bindValue);

                m_pageLabel->setString(uiText("KEYBINDS", "КЛАВИШИ"));
                addControl(fmt::format("{}: {}", uiText("Target", "Функция"), option.label),
                    0.f, 105.f, menu_selector(SystemPopup::onCycleKeybindTarget), .54f);
                addControl(fmt::format("{}: {}", uiText("Current Key", "Текущая клавиша"), boundLabel),
                    0.f, 58.f, menu_selector(SystemPopup::onCaptureKey), .54f);
                addControl(uiText("CAPTURE NEXT KEY", "НАЗНАЧИТЬ КЛАВИШУ"),
                    0.f, 10.f, menu_selector(SystemPopup::onCaptureKey), .60f);
                addControl(
                    fmt::format("{}: {}", uiText("Lock Keybinds", "Блокировка биндов"),
                        Mod::get()->getSavedValue<bool>("lock-keybinds", false) ? "ON" : "OFF"),
                    0.f, -40.f, menu_selector(SystemPopup::onToggleLockKeybinds), .58f
                );
                addControl(uiText("UNBIND SELECTED", "ОТВЯЗАТЬ КЛАВИШУ"),
                    0.f, -90.f, menu_selector(SystemPopup::onUnbindSelected), .58f);
                if (m_infoLabel) m_infoLabel->setString(uiText(
                    "Keyboard bindings are supported. Mouse binding is not added yet.",
                    "Поддерживаются клавиши клавиатуры. Бинды мыши пока не добавлены."
                ));
                break;
            }
            case Page::Display: {
                static constexpr const char* labels[] = {
                    "Default", "60 FPS", "120 FPS", "144 FPS", "165 FPS", "240 FPS", "360 FPS"
                };
                int index = Mod::get()->getSavedValue<int>("fps-cap-index", 0);
                if (index < 0 || index >= static_cast<int>(std::size(labels))) index = 0;

                m_pageLabel->setString(uiText("DISPLAY", "ЭКРАН"));
                addControl(
                    fmt::format("FPS Bypass: {}", labels[index]),
                    0.f, 95.f, menu_selector(SystemPopup::onCycleFPSCap), .58f
                );
                addControl(
                    fmt::format("{}: {}", uiText("Speedhack Audio", "Аудио Speedhack"),
                        Mod::get()->getSavedValue<bool>("speedhack-audio", false) ? "ON" : "OFF"),
                    0.f, 45.f, menu_selector(SystemPopup::onToggleSpeedhackAudio), .58f
                );
                if (m_infoLabel) m_infoLabel->setString(uiText(
                    "Sets the Cocos render interval. VSync and 240 TPS physics are separate.",
                    "Меняет интервал отрисовки Cocos. VSync и физические 240 TPS — отдельно."
                ));
                break;
            }
            case Page::Status: {
                m_pageLabel->setString(uiText("STATUS", "СТАТУС"));
                addControl(
                    fmt::format("{}: {}", uiText("FPS Counter", "Счётчик FPS"),
                        Mod::get()->getSavedValue<bool>("show-fps-counter", false) ? "ON" : "OFF"),
                    0.f, 95.f, menu_selector(SystemPopup::onToggleFPS), .58f
                );
                addControl(
                    fmt::format("{}: {}", uiText("CPS Counter", "Счётчик CPS"),
                        Mod::get()->getSavedValue<bool>("show-cps-counter", false) ? "ON" : "OFF"),
                    0.f, 45.f, menu_selector(SystemPopup::onToggleCPS), .58f
                );
                addControl(
                    fmt::format("{}: {}", uiText("Noclip Deaths Avoided", "Предотвращённые смерти"),
                        Mod::get()->getSavedValue<bool>("show-noclip-deaths", false) ? "ON" : "OFF"),
                    0.f, -5.f, menu_selector(SystemPopup::onToggleNoclipDeaths), .52f
                );
                addControl(
                    fmt::format("{}: {}", uiText("Session Time", "Время сессии"),
                        Mod::get()->getSavedValue<bool>("show-session-time", false) ? "ON" : "OFF"),
                    0.f, -55.f, menu_selector(SystemPopup::onToggleSessionTime), .58f
                );
                addControl(
                    fmt::format("{}: {}", uiText("Level Info", "Информация об уровне"),
                        Mod::get()->getSavedValue<bool>("show-level-info", false) ? "ON" : "OFF"),
                    0.f, -105.f, menu_selector(SystemPopup::onToggleLevelInfo), .58f
                );
                addControl(
                    fmt::format("{}: {}", uiText("Best Run", "Лучший забег"),
                        Mod::get()->getSavedValue<bool>("show-best-run", false) ? "ON" : "OFF"),
                    0.f, -195.f, menu_selector(SystemPopup::onToggleBestRun), .58f
                );
                addControl(
                    fmt::format("{}: {}", uiText("Attempt Counter", "Счётчик попыток"),
                        Mod::get()->getSavedValue<bool>("show-attempt-counter", false) ? "ON" : "OFF"),
                    0.f, -245.f, menu_selector(SystemPopup::onToggleAttemptCounter), .56f
                );
                addControl(
                    fmt::format("{}: {}", uiText("Custom Text HUD", "Пользовательский текст"),
                        Mod::get()->getSavedValue<bool>("show-custom-text", false) ? "ON" : "OFF"),
                    0.f, -295.f, menu_selector(SystemPopup::onToggleCustomText), .52f
                );
                addControl(
                    fmt::format("{}: {}", uiText("Ruleset", "Правила"),
                        uiText(
                            Mod::get()->getSavedValue<int>("ruleset", 0) == 1 ? "Pointercrate" :
                            Mod::get()->getSavedValue<int>("ruleset", 0) == 2 ? "AREDl" : "General",
                            Mod::get()->getSavedValue<int>("ruleset", 0) == 1 ? "Pointercrate" :
                            Mod::get()->getSavedValue<int>("ruleset", 0) == 2 ? "AREDl" : "Общие"
                        )),
                    0.f, -335.f, menu_selector(SystemPopup::onCycleRuleset), .58f
                );
                if (m_infoLabel) m_infoLabel->setString(uiText(
                    "Indicator colors are local heuristics, not an official leaderboard validator.",
                    "Цвет индикатора — локальная оценка, а не официальная проверка правил."
                ));
                break;
            }
        }

        if (m_profileNameInput) m_profileNameInput->setVisible(m_page == Page::Profiles);
        if (m_background) m_background->setColor({getPanelColor().r, getPanelColor().g, getPanelColor().b});
        if (m_background) m_background->setOpacity(getPanelColor().a);
        if (m_pageLabel) m_pageLabel->setColor(getAccentColor());
    }

    void setPage(Page page) {
        m_page = page;
        refreshPage();
    }

    void saveProfileAndRefresh(int slot) {
        saveProfile(slot);
    }

    void loadProfileAndRefresh(int slot) {
        loadProfile(slot);
    }

public:
    bool init() override {
        if (!Popup::init(520.f, 760.f)) return false;
        m_bgSprite->setVisible(false);

        m_background = CCLayerColor::create(getPanelColor(), 520.f, 760.f);
        if (!m_background) return false;
        m_mainLayer->addChildAtPosition(m_background, Anchor::Center);
        m_background->setZOrder(-2);

        this->setTitle(uiText("MyAI Settings", "Настройки MyAI"), getUIFont(), .62f, 19.f);
        this->setScale(getUIScale());

        m_pageLabel = Label::create("GENERAL", getUIFont());
        m_pageLabel->setScale(.64f);
        m_pageLabel->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(m_pageLabel, Anchor::Center, {0.f, 245.f});

        m_profileNameInput = TextInput::create(260.f, uiText("Profile name", "Название профиля"), "chatFont.fnt");
        if (m_profileNameInput) {
            m_profileNameInput->setCommonFilter(CommonFilter::Text);
            m_profileNameInput->setMaxCharCount(32);
            m_profileNameInput->setScale(.72f);
            m_mainLayer->addChildAtPosition(m_profileNameInput, Anchor::Center, {0.f, 105.f});
            m_profileNameInput->setVisible(false);
        }

        m_customTextInput = TextInput::create(300.f, uiText("Custom HUD text", "Текст на экране"), "chatFont.fnt");
        if (m_customTextInput) {
            m_customTextInput->setCommonFilter(CommonFilter::Text);
            m_customTextInput->setMaxCharCount(48);
            m_customTextInput->setScale(.68f);
            m_customTextInput->setCallback([](std::string const& value) {
                Mod::get()->setSavedValue<std::string>("custom-hud-text", value);
            });
            m_mainLayer->addChildAtPosition(m_customTextInput, Anchor::Center, {0.f, 135.f});
            m_customTextInput->setVisible(false);
        }

        m_infoLabel = Label::create("", "chatFont.fnt");
        if (m_infoLabel) {
            m_infoLabel->setScale(.40f);
            m_infoLabel->setMaxWidth(450.f);
            m_infoLabel->setColor({185, 193, 205});
            m_mainLayer->addChildAtPosition(m_infoLabel, Anchor::Bottom, {0.f, 13.f});
        }

        static constexpr const char* PAGE_NAMES[] = {
            "GENERAL", "INTERFACE", "PROFILES", "KEYBINDS", "STATUS", "DISPLAY"
        };
        for (int i = 0; i < 6; ++i) {
            auto sprite = ButtonSprite::create(
                uiText(PAGE_NAMES[i],
                    i == 0 ? "ОБЩЕЕ" : i == 1 ? "ИНТЕРФЕЙС" : i == 2 ? "ПРОФИЛИ" : i == 3 ? "КЛАВИШИ" : i == 4 ? "СТАТУС" : "ЭКРАН")
            );
            if (!sprite) continue;
            sprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                sprite, this, menu_selector(SystemPopup::onPage)
            );
            if (!button) continue;
            button->setTag(i);
            m_buttonMenu->addChildAtPosition(button, Anchor::Center,
                {-180.f + static_cast<float>(i) * 72.f, 195.f});
        }

        refreshPage();
        return true;
    }

    void onPage(CCObject* sender) {
        auto node = static_cast<CCNode*>(sender);
        if (!node) return;
        const int page = node->getTag();
        if (page < 0 || page > 5) return;
        setPage(static_cast<Page>(page));
    }

    void onCycleLanguage(CCObject*) {
        const int next = (Mod::get()->getSavedValue<int>("language", 0) + 1) % 2;
        Mod::get()->setSavedValue<int>("language", next);
        refreshPage();
    }

    void onToggleStreamProof(CCObject*) {
        const bool value = Mod::get()->getSavedValue<bool>("stream-proof", false);
        Mod::get()->setSavedValue<bool>("stream-proof", !value);
        this->onClose(nullptr);
    }

    void onToggleHideMenu(CCObject*) {
        const bool value = Mod::get()->getSavedValue<bool>("hide-menu", false);
        Mod::get()->setSavedValue<bool>("hide-menu", !value);
        this->onClose(nullptr);
    }

    void onToggleCheatIndicator(CCObject*) {
        const bool value = Mod::get()->getSavedValue<bool>("show-cheat-indicator", false);
        Mod::get()->setSavedValue<bool>("show-cheat-indicator", !value);
        refreshPage();
    }

    void onToggleSafeMode(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("safe-mode", false);
        Mod::get()->setSavedValue<bool>("safe-mode", !enabled);
        refreshPage();
    }

    void onToggleAutoSafeMode(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("auto-safe-mode", false);
        Mod::get()->setSavedValue<bool>("auto-safe-mode", !enabled);
        refreshPage();
    }

    void onOpenStatusPage(CCObject*) { setPage(Page::Status); }

    void onCycleTheme(CCObject*) {
        Mod::get()->setSavedValue<int>("theme", (Mod::get()->getSavedValue<int>("theme", 0) + 1) % 2);
        refreshPage();
    }

    void onCycleAccent(CCObject*) {
        Mod::get()->setSavedValue<int>("accent-color", (Mod::get()->getSavedValue<int>("accent-color", 0) + 1) % 5);
        refreshPage();
    }

    void onCycleFont(CCObject*) {
        Mod::get()->setSavedValue<int>("font-index", (Mod::get()->getSavedValue<int>("font-index", 0) + 1) % 3);
        refreshPage();
    }

    void onCycleScale(CCObject*) {
        Mod::get()->setSavedValue<int>("interface-scale", (Mod::get()->getSavedValue<int>("interface-scale", 2) + 1) % 5);
        refreshPage();
    }

    void onCycleOpacity(CCObject*) {
        Mod::get()->setSavedValue<int>("background-opacity", (Mod::get()->getSavedValue<int>("background-opacity", 2) + 1) % 4);
        refreshPage();
    }

    void onCycleAnimation(CCObject*) {
        Mod::get()->setSavedValue<int>("animation-speed", (Mod::get()->getSavedValue<int>("animation-speed", 1) + 1) % 4);
        refreshPage();
    }

    void onToggleTooltips(CCObject*) {
        const bool value = Mod::get()->getSavedValue<bool>("show-tooltips", false);
        Mod::get()->setSavedValue<bool>("show-tooltips", !value);
        refreshPage();
    }

    void onSortWindows(CCObject*) {
        const auto size = CCDirector::sharedDirector()->getWinSize();
        this->setPosition({size.width / 2.f, size.height / 2.f});
        if (m_infoLabel) m_infoLabel->setString(uiText(
            "Centered the active MyAI window. Only one MyAI settings window is open at a time.",
            "Активное окно MyAI выровнено по центру. Одновременно открывается одно окно настроек."
        ));
    }

    void onSave1(CCObject*) { saveProfileAndRefresh(1); }
    void onSave2(CCObject*) { saveProfileAndRefresh(2); }
    void onSave3(CCObject*) { saveProfileAndRefresh(3); }
    void onLoad1(CCObject*) { loadProfileAndRefresh(1); }
    void onLoad2(CCObject*) { loadProfileAndRefresh(2); }
    void onLoad3(CCObject*) { loadProfileAndRefresh(3); }

    void onCycleKeybindTarget(CCObject*) {
        const int next = (getSelectedKeybind() + 1) % static_cast<int>(getKeybindOptions().size());
        Mod::get()->setSavedValue<int>("keybind-target-index", next);
        refreshPage();
    }

    void onCaptureKey(CCObject*) {
        if (Mod::get()->getSavedValue<bool>("lock-keybinds", false)) {
            if (m_infoLabel) m_infoLabel->setString(uiText(
                "Unlock keybinds before capturing a new key.",
                "Сначала разблокируй бинды."
            ));
            return;
        }
        m_waitingForKey = true;
        if (m_profileNameInput) m_profileNameInput->detachWithIME();
        if (m_infoLabel) m_infoLabel->setString(uiText(
            "Press any keyboard key to bind it. Escape cancels.",
            "Нажми клавишу для назначения. Escape отменяет."
        ));
    }

    void onToggleLockKeybinds(CCObject*) {
        const bool value = Mod::get()->getSavedValue<bool>("lock-keybinds", false);
        Mod::get()->setSavedValue<bool>("lock-keybinds", !value);
        refreshPage();
    }

    void onUnbindSelected(CCObject*) {
        const auto key = selectedKeybindKey();
        Mod::get()->setSavedValue<int>(fmt::format("myai-keybind-{}", key), -1);
        refreshPage();
    }

    void onToggleFPS(CCObject*) {
        const bool value = Mod::get()->getSavedValue<bool>("show-fps-counter", false);
        Mod::get()->setSavedValue<bool>("show-fps-counter", !value);
        refreshPage();
    }

    void onToggleCPS(CCObject*) {
        const bool value = Mod::get()->getSavedValue<bool>("show-cps-counter", false);
        Mod::get()->setSavedValue<bool>("show-cps-counter", !value);
        refreshPage();
    }

    void onToggleNoclipDeaths(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("show-noclip-deaths", false);
        Mod::get()->setSavedValue<bool>("show-noclip-deaths", !enabled);
        refreshPage();
    }

    void onToggleLevelInfo(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("show-level-info", false);
        Mod::get()->setSavedValue<bool>("show-level-info", !enabled);
        refreshPage();
    }

    void onToggleSessionTime(CCObject*) {
        const bool value = Mod::get()->getSavedValue<bool>("show-session-time", false);
        Mod::get()->setSavedValue<bool>("show-session-time", !value);
        refreshPage();
    }

    void onToggleCustomText(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("show-custom-text", false);
        Mod::get()->setSavedValue<bool>("show-custom-text", !enabled);
        refreshPage();
    }

    void onToggleBestRun(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("show-best-run", false);
        Mod::get()->setSavedValue<bool>("show-best-run", !enabled);
        refreshPage();
    }

    void onToggleAttemptCounter(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("show-attempt-counter", false);
        Mod::get()->setSavedValue<bool>("show-attempt-counter", !enabled);
        refreshPage();
    }

    void onToggleSpeedhackAudio(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("speedhack-audio", false);
        Mod::get()->setSavedValue<bool>("speedhack-audio", !enabled);
        refreshPage();
    }

    void onCycleFPSCap(CCObject*) {
        const int next = (Mod::get()->getSavedValue<int>("fps-cap-index", 0) + 1) % 7;
        Mod::get()->setSavedValue<int>("fps-cap-index", next);
        applyFPSBypass();
        refreshPage();
    }

    void onCycleRuleset(CCObject*) {
        Mod::get()->setSavedValue<int>("ruleset", (Mod::get()->getSavedValue<int>("ruleset", 0) + 1) % 3);
        refreshPage();
    }

    void keyDown(enumKeyCodes key, double timestamp) override {
        if (m_waitingForKey) {
            m_waitingForKey = false;
            if (key == KEY_Escape) {
                if (m_infoLabel) m_infoLabel->setString(uiText("Key capture cancelled.", "Назначение отменено."));
            } else {
                const auto feature = selectedKeybindKey();
                Mod::get()->setSavedValue<int>(
                    fmt::format("myai-keybind-{}", feature), static_cast<int>(key)
                );
                if (m_infoLabel) m_infoLabel->setText(
                    fmt::format("{}: key code {}", feature, static_cast<int>(key))
                );
                refreshPage();
            }
            return;
        }
        Popup::keyDown(key, timestamp);
    }

    static SystemPopup* create() {
        auto popup = new SystemPopup();
        if (popup && popup->init()) {
            popup->autorelease();
            return popup;
        }
        delete popup;
        return nullptr;
    }
};

class FeaturePopup final : public Popup {
protected:
    Label* m_categoryLabel = nullptr;
    Label* m_featureList = nullptr;
    TextInput* m_searchInput = nullptr;
    CCLayerColor* m_panelBackground = nullptr;
    CCLayerColor* m_sidebarBackground = nullptr;
    CCMenuItemSpriteExtra* m_noDeathEffectToggle = nullptr;
    CCMenuItemSpriteExtra* m_disableShakeToggle = nullptr;
    CCMenuItemSpriteExtra* m_autoRetryToggle = nullptr;
    CCMenuItemSpriteExtra* m_noReverseToggle = nullptr;
    CCMenuItemSpriteExtra* m_noCameraRotationToggle = nullptr;
    CCMenuItemSpriteExtra* m_noDualModeToggle = nullptr;
    CCMenuItemSpriteExtra* m_noMirrorToggle = nullptr;
    CCMenuItemSpriteExtra* m_noclipToggle = nullptr;
    CCMenuItemSpriteExtra* m_speedButton = nullptr;
    CCMenuItemSpriteExtra* m_freezeToggle = nullptr;
    CCMenuItemSpriteExtra* m_noRotationToggle = nullptr;
    CCMenuItemSpriteExtra* m_hidePlayerToggle = nullptr;
    CCMenuItemSpriteExtra* m_hidePlayer2Toggle = nullptr;
    CCMenuItemSpriteExtra* m_noGravityToggle = nullptr;
    CCMenuItemSpriteExtra* m_noTimeWarpToggle = nullptr;
    CCMenuItemSpriteExtra* m_jumpHackToggle = nullptr;
    CCMenuItemSpriteExtra* m_startPosToggle = nullptr;
    CCMenuItemSpriteExtra* m_noModePortalsToggle = nullptr;
    CCMenuItemSpriteExtra* m_playerScaleButton = nullptr;
    CCMenuItemSpriteExtra* m_playerOpacityButton = nullptr;
    CCMenuItemSpriteExtra* m_noTeleportToggle = nullptr;
    CCMenuItemSpriteExtra* m_noGameplayRotationToggle = nullptr;
    CCMenuItemSpriteExtra* m_noCameraZoomToggle = nullptr;
    CCMenuItemSpriteExtra* m_noCameraOffsetToggle = nullptr;
    CCMenuItemSpriteExtra* m_hideAttemptLabelToggle = nullptr;
    CCMenuItemSpriteExtra* m_hidePercentageToggle = nullptr;
    CCMenuItemSpriteExtra* m_hideProgressFillToggle = nullptr;
    CCMenuItemSpriteExtra* m_hideDeathMarkersToggle = nullptr;
    CCMenuItemSpriteExtra* m_hideControlsToggle = nullptr;
    CCMenuItemSpriteExtra* m_forceLdmToggle = nullptr;
    CCMenuItemSpriteExtra* m_autoClickerToggle = nullptr;
    CCMenuItemSpriteExtra* m_autoClickerRateButton = nullptr;
    CCMenuItemSpriteExtra* m_macroRecordButton = nullptr;
    CCMenuItemSpriteExtra* m_macroStopButton = nullptr;
    CCMenuItemSpriteExtra* m_macroSaveButton = nullptr;
    CCMenuItemSpriteExtra* m_macroLoadButton = nullptr;
    CCMenuItemSpriteExtra* m_macroPlayButton = nullptr;
    CCMenuItemSpriteExtra* m_holdJumpToggle = nullptr;
    CCMenuItemSpriteExtra* m_quickRestartButton = nullptr;
    CCMenuItemSpriteExtra* m_hidePauseButtonToggle = nullptr;
    CCMenuItemSpriteExtra* m_uncompleteLevelButton = nullptr;
    CCMenuItemSpriteExtra* m_hideBackgroundToggle = nullptr;
    CCMenuItemSpriteExtra* m_hideGroundToggle = nullptr;
    CCMenuItemSpriteExtra* m_hideMiddlegroundToggle = nullptr;
    CCMenuItemSpriteExtra* m_showHitboxesToggle = nullptr;
    CCMenuItemSpriteExtra* m_showHitboxTrailToggle = nullptr;
    CCMenuItemSpriteExtra* m_disableTriggersToggle = nullptr;
    CCMenuItemSpriteExtra* m_hideObjectsToggle = nullptr;
    CCMenuItemSpriteExtra* m_noColorTriggersToggle = nullptr;
    CCMenuItemSpriteExtra* m_noPlayerControlTriggersToggle = nullptr;
    CCMenuItemSpriteExtra* m_noMoveTriggersToggle = nullptr;
    CCMenuItemSpriteExtra* m_noRotateTriggersToggle = nullptr;
    CCMenuItemSpriteExtra* m_autoCheckpointToggle = nullptr;
    CCMenuItemSpriteExtra* m_autoPracticeToggle = nullptr;
    CCMenuItemSpriteExtra* m_noRespawnDelayToggle = nullptr;
    CCMenuItemSpriteExtra* m_practiceMusicToggle = nullptr;
    CCMenuItemSpriteExtra* m_noOrbsToggle = nullptr;
    CCMenuItemSpriteExtra* m_noSfxToggle = nullptr;
    CCMenuItemSpriteExtra* m_noSongToggle = nullptr;
    CCMenuItemSpriteExtra* m_noItemTriggersToggle = nullptr;
    CCMenuItemSpriteExtra* m_noObjectRotationToggle = nullptr;
    CCMenuItemSpriteExtra* m_noTimerTriggersToggle = nullptr;
    CCMenuItemSpriteExtra* m_noEventLinkTriggersToggle = nullptr;
    CCMenuItemSpriteExtra* m_noKeyframeTriggersToggle = nullptr;
    CCMenuItemSpriteExtra* m_noGroupTriggersToggle = nullptr;
    CCMenuItemSpriteExtra* m_noSpawnGroupTriggersToggle = nullptr;
    CCMenuItemSpriteExtra* m_noSpawnObjectTriggersToggle = nullptr;
    CCMenuItemSpriteExtra* m_noCheckpointTriggersToggle = nullptr;
    CCMenuItemSpriteExtra* m_noParticleTriggersToggle = nullptr;
    CCMenuItemSpriteExtra* m_noGradientTriggersToggle = nullptr;
    CCMenuItemSpriteExtra* m_noShaderTriggersToggle = nullptr;
    CCMenuItemSpriteExtra* m_noTransformTriggersToggle = nullptr;
    CCMenuItemSpriteExtra* m_noAreaEffectTriggersToggle = nullptr;
    CCMenuItemSpriteExtra* m_noAdvancedFollowToggle = nullptr;
    CCMenuItemSpriteExtra* m_noAudioVisualizerToggle = nullptr;
    CCMenuItemSpriteExtra* m_noBackgroundArtToggle = nullptr;
    CCMenuItemSpriteExtra* m_instantCompleteButton = nullptr;
    CCMenuItemSpriteExtra* m_hideAttemptsToggle = nullptr;
    CCMenuItemSpriteExtra* m_noTrailToggle = nullptr;
    CCMenuItemSpriteExtra* m_noWaveTrailToggle = nullptr;
    CCMenuItemSpriteExtra* m_noWavePulseToggle = nullptr;
    CCMenuItemSpriteExtra* m_solidWaveTrailToggle = nullptr;
    CCMenuItemSpriteExtra* m_forceVisibilityToggle = nullptr;
    CCMenuItemSpriteExtra* m_noParticlesToggle = nullptr;
    CCMenuItemSpriteExtra* m_noGhostToggle = nullptr;
    CCMenuItemSpriteExtra* m_noSpiderDashToggle = nullptr;
    CCMenuItemSpriteExtra* m_disablePlayerFxToggle = nullptr;
    CCMenuItemSpriteExtra* m_noRespawnFlashToggle = nullptr;
    CCMenuItemSpriteExtra* m_noShadersToggle = nullptr;
    CCMenuItemSpriteExtra* m_noPlayerGlowToggle = nullptr;
    CCMenuItemSpriteExtra* m_noParticlesGlobalToggle = nullptr;
    CCMenuItemSpriteExtra* m_noGlowGlobalToggle = nullptr;
    CCMenuItemSpriteExtra* m_iconBypassToggle = nullptr;
    CCMenuItemSpriteExtra* m_hideProgressBarToggle = nullptr;
    CCMenuItemSpriteExtra* m_hideInfoLabelToggle = nullptr;
    size_t m_selectedCategory = 0;

    void visit() override {
        const auto panel = getPanelColor();
        const auto sidebar = getSidebarColor();
        if (m_panelBackground) {
            m_panelBackground->setColor({panel.r, panel.g, panel.b});
            m_panelBackground->setOpacity(panel.a);
        }
        if (m_sidebarBackground) {
            m_sidebarBackground->setColor({sidebar.r, sidebar.g, sidebar.b});
            m_sidebarBackground->setOpacity(sidebar.a);
        }
        if (m_categoryLabel) m_categoryLabel->setColor(getAccentColor());

        const bool hide = shouldHideMyAILaunchers();
        this->setVisible(!hide);
        Popup::visit();
    }

    bool init() override {
        if (!Popup::init(460.f, 920.f)) {
            return false;
        }

        // Draw a consistent dark panel instead of the default bright popup frame.
        m_bgSprite->setVisible(false);

        m_panelBackground = CCLayerColor::create(getPanelColor(), 460.f, 920.f);
        if (!m_panelBackground) return false;
        m_mainLayer->addChildAtPosition(m_panelBackground, Anchor::Center);
        m_panelBackground->setZOrder(-2);

        m_sidebarBackground = CCLayerColor::create(getSidebarColor(), 126.f, 868.f);
        if (!m_sidebarBackground) return false;
        m_mainLayer->addChildAtPosition(m_sidebarBackground, Anchor::Left, {63.f, -8.f});
        m_sidebarBackground->setZOrder(-1);

        this->setTitle("MyAI MegaHack", getUIFont(), .62f, 19.f);
        this->setScale(getUIScale());

        m_categoryLabel = Label::create("PLAYER", getUIFont());
        if (!m_categoryLabel) return false;
        m_categoryLabel->setScale(.52f);
        m_categoryLabel->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(m_categoryLabel, Anchor::Center, {82.f, 88.f});

        m_searchInput = TextInput::create(280.f,
            uiText("Search all cheats...", "Поиск по всем читам..."), "chatFont.fnt");
        if (!m_searchInput) return false;
        m_searchInput->setScale(.68f);
        m_searchInput->setCommonFilter(CommonFilter::Text);
        m_searchInput->setMaxCharCount(80);
        m_searchInput->setCallback([this](std::string const& query) {
            if (query.empty()) {
                updateCategory();
            } else {
                if (m_categoryLabel) m_categoryLabel->setText(uiText("SEARCH RESULTS", "РЕЗУЛЬТАТЫ ПОИСКА"));
                if (m_featureList) m_featureList->setText(buildSearchText(query));
            }
        });
        m_mainLayer->addChildAtPosition(m_searchInput, Anchor::Center, {86.f, 137.f});

        m_featureList = Label::create("", getUIFont());
        if (!m_featureList) return false;
        m_featureList->setAlignment(Label::Alignment::Left);
        m_featureList->setMaxWidth(282.f);
        m_featureList->setScale(.44f);
        m_mainLayer->addChildAtPosition(m_featureList, Anchor::Center, {86.f, 0.f});

        for (size_t i = 0; i < CATEGORY_COUNT; ++i) {
            auto sprite = ButtonSprite::create(CATEGORIES[i]);
            if (!sprite) continue;
            sprite->setScale(.68f);

            auto button = CCMenuItemSpriteExtra::create(
                sprite,
                this,
                menu_selector(FeaturePopup::onCategory)
            );
            if (!button) continue;

            button->setTag(static_cast<int>(i));
            m_buttonMenu->addChildAtPosition(
                button,
                Anchor::Center,
                {-169.f, 70.f - static_cast<float>(i) * 29.f}
            );
        }

        auto settingsSprite = ButtonSprite::create(uiText("SETTINGS", "НАСТРОЙКИ"));
        if (settingsSprite) {
            settingsSprite->setScale(.62f);
            auto settingsButton = CCMenuItemSpriteExtra::create(
                settingsSprite, this, menu_selector(FeaturePopup::onOpenSettings)
            );
            if (settingsButton) {
                m_buttonMenu->addChildAtPosition(settingsButton, Anchor::Center, {-169.f, -154.f});
            }
        }

        updateCategory();
        return true;
    }

    void updateNoDeathEffectToggle() {
        if (m_noDeathEffectToggle) {
            m_buttonMenu->removeChild(m_noDeathEffectToggle, true);
            m_noDeathEffectToggle = nullptr;
        }

        if (m_selectedCategory != 1) return;

        const bool enabled = Mod::get()->getSavedValue<bool>("no-death-effect", false);
        auto sprite = ButtonSprite::create(
            enabled ? "NO DEATH EFFECT: ON" : "NO DEATH EFFECT: OFF"
        );
        if (!sprite) return;
        sprite->setScale(.56f);

        auto toggle = CCMenuItemSpriteExtra::create(
            sprite,
            this,
            menu_selector(FeaturePopup::onToggleNoDeathEffect)
        );
        if (!toggle) return;

        m_noDeathEffectToggle = toggle;
        m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {25.f, -76.f});
    }

    void updateDisableShakeToggle() {
        if (m_disableShakeToggle) {
            m_buttonMenu->removeChild(m_disableShakeToggle, true);
            m_disableShakeToggle = nullptr;
        }

        if (m_selectedCategory != 1) return;

        const bool enabled = Mod::get()->getSavedValue<bool>("disable-shake", false);
        auto sprite = ButtonSprite::create(enabled ? "DISABLE SHAKE: ON" : "DISABLE SHAKE: OFF");
        if (!sprite) return;
        sprite->setScale(.52f);

        auto toggle = CCMenuItemSpriteExtra::create(
            sprite,
            this,
            menu_selector(FeaturePopup::onToggleDisableShake)
        );
        if (!toggle) return;

        m_disableShakeToggle = toggle;
        m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {145.f, -76.f});
    }

    void updateAutoCheckpointToggle() {
        if (m_autoCheckpointToggle) {
            m_buttonMenu->removeChild(m_autoCheckpointToggle, true);
            m_autoCheckpointToggle = nullptr;
        }
        if (m_selectedCategory != 1) return;

        const bool enabled = Mod::get()->getSavedValue<bool>("auto-checkpoint", false);
        auto sprite = ButtonSprite::create(enabled ? "AUTO CHECKPOINT: ON" : "AUTO CHECKPOINT: OFF");
        if (!sprite) return;
        sprite->setScale(.5f);

        auto toggle = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(FeaturePopup::onToggleAutoCheckpoint)
        );
        if (!toggle) return;

        m_autoCheckpointToggle = toggle;
        m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {86.f, -222.f});
    }

    void updateAutoRetryToggle() {
        if (m_autoRetryToggle) {
            m_buttonMenu->removeChild(m_autoRetryToggle, true);
            m_autoRetryToggle = nullptr;
        }
        if (m_selectedCategory != 1) return;

        const bool enabled = Mod::get()->getSavedValue<bool>("auto-retry", false);
        auto sprite = ButtonSprite::create(enabled ? "AUTO RETRY: ON" : "AUTO RETRY: OFF");
        if (!sprite) return;
        sprite->setScale(.52f);

        auto toggle = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(FeaturePopup::onToggleAutoRetry)
        );
        if (!toggle) return;

        m_autoRetryToggle = toggle;
        m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {145.f, -106.f});
    }

    void updateTriggerCheatToggles() {
        auto remove = [this](CCMenuItemSpriteExtra*& node) {
            if (node) {
                m_buttonMenu->removeChild(node, true);
                node = nullptr;
            }
        };
        remove(m_noSfxToggle);
        remove(m_noSongToggle);
        remove(m_noItemTriggersToggle);
        remove(m_noObjectRotationToggle);
        remove(m_noColorTriggersToggle);
        remove(m_noPlayerControlTriggersToggle);
        remove(m_noMoveTriggersToggle);
        remove(m_noRotateTriggersToggle);
        remove(m_noTimerTriggersToggle);
        remove(m_noEventLinkTriggersToggle);
        remove(m_noKeyframeTriggersToggle);
        remove(m_noGroupTriggersToggle);
        remove(m_noSpawnGroupTriggersToggle);
        remove(m_noSpawnObjectTriggersToggle);
        remove(m_noCheckpointTriggersToggle);
        remove(m_noParticleTriggersToggle);
        remove(m_noGradientTriggersToggle);
        remove(m_noShaderTriggersToggle);
        remove(m_noTransformTriggersToggle);
        remove(m_noAreaEffectTriggersToggle);
        remove(m_noAdvancedFollowToggle);
        remove(m_noAudioVisualizerToggle);
        remove(m_noBackgroundArtToggle);

        if (m_selectedCategory != 6) return;

        auto addToggle = [this](
            CCMenuItemSpriteExtra*& node,
            const char* key,
            const char* label,
            SEL_MenuHandler handler,
            float x,
            float y
        ) {
            const bool enabled = Mod::get()->getSavedValue<bool>(key, false);
            auto sprite = ButtonSprite::create(
                fmt::format("{}: {}", label, enabled ? "OFF" : "ON").c_str()
            );
            if (!sprite) return;
            sprite->setScale(.40f);
            node = CCMenuItemSpriteExtra::create(sprite, this, handler);
            if (node) m_buttonMenu->addChildAtPosition(node, Anchor::Center, {x, y});
        };

        static constexpr float ROWS[] = {
            -72.f, -96.f, -120.f, -144.f, -168.f, -192.f,
            -216.f, -240.f, -264.f, -288.f, -312.f, -336.f
        };
        addToggle(m_noSfxToggle, "no-sfx-triggers", "NO SFX", menu_selector(FeaturePopup::onToggleNoSfx), 25.f, ROWS[0]);
        addToggle(m_noSongToggle, "no-song-triggers", "NO SONG", menu_selector(FeaturePopup::onToggleNoSong), 145.f, ROWS[0]);
        addToggle(m_noItemTriggersToggle, "no-item-triggers", "NO ITEM", menu_selector(FeaturePopup::onToggleNoItemTriggers), 25.f, ROWS[1]);
        addToggle(m_noObjectRotationToggle, "no-object-rotation", "NO OBJECT ROTATION", menu_selector(FeaturePopup::onToggleNoObjectRotation), 145.f, ROWS[1]);
        addToggle(m_noColorTriggersToggle, "no-color-triggers", "NO COLOR", menu_selector(FeaturePopup::onToggleNoColorTriggers), 25.f, ROWS[2]);
        addToggle(m_noPlayerControlTriggersToggle, "no-player-control-triggers", "NO PLAYER CONTROL", menu_selector(FeaturePopup::onToggleNoPlayerControlTriggers), 145.f, ROWS[2]);
        addToggle(m_noMoveTriggersToggle, "no-move-triggers", "NO MOVE", menu_selector(FeaturePopup::onToggleNoMoveTriggers), 25.f, ROWS[3]);
        addToggle(m_noRotateTriggersToggle, "no-rotate-triggers", "NO ROTATE", menu_selector(FeaturePopup::onToggleNoRotateTriggers), 145.f, ROWS[3]);
        addToggle(m_noTimerTriggersToggle, "no-timer-triggers", "NO TIMER", menu_selector(FeaturePopup::onToggleNoTimerTriggers), 25.f, ROWS[4]);
        addToggle(m_noEventLinkTriggersToggle, "no-event-link-triggers", "NO EVENT", menu_selector(FeaturePopup::onToggleNoEventLinkTriggers), 145.f, ROWS[4]);
        addToggle(m_noKeyframeTriggersToggle, "no-keyframe-triggers", "NO KEYFRAME", menu_selector(FeaturePopup::onToggleNoKeyframeTriggers), 25.f, ROWS[5]);
        addToggle(m_noGroupTriggersToggle, "no-group-triggers", "NO GROUP", menu_selector(FeaturePopup::onToggleNoGroupTriggers), 145.f, ROWS[5]);
        addToggle(m_noSpawnGroupTriggersToggle, "no-spawn-group-triggers", "NO SPAWN GROUP", menu_selector(FeaturePopup::onToggleNoSpawnGroupTriggers), 25.f, ROWS[6]);
        addToggle(m_noSpawnObjectTriggersToggle, "no-spawn-object-triggers", "NO SPAWN OBJECT", menu_selector(FeaturePopup::onToggleNoSpawnObjectTriggers), 145.f, ROWS[6]);
        addToggle(m_noCheckpointTriggersToggle, "no-checkpoint-triggers", "NO CHECKPOINT", menu_selector(FeaturePopup::onToggleNoCheckpointTriggers), 25.f, ROWS[7]);
        addToggle(m_noParticleTriggersToggle, "no-particle-triggers", "NO PARTICLES", menu_selector(FeaturePopup::onToggleNoParticleTriggers), 145.f, ROWS[7]);
        addToggle(m_noGradientTriggersToggle, "no-gradient-triggers", "NO GRADIENT", menu_selector(FeaturePopup::onToggleNoGradientTriggers), 25.f, ROWS[8]);
        addToggle(m_noShaderTriggersToggle, "no-shader-triggers", "NO SHADER", menu_selector(FeaturePopup::onToggleNoShaderTriggers), 145.f, ROWS[8]);
        addToggle(m_noTransformTriggersToggle, "no-transform-triggers", "NO TRANSFORM", menu_selector(FeaturePopup::onToggleNoTransformTriggers), 25.f, ROWS[9]);
        addToggle(m_noAreaEffectTriggersToggle, "no-area-effect-triggers", "NO AREA FX", menu_selector(FeaturePopup::onToggleNoAreaEffectTriggers), 145.f, ROWS[9]);
        addToggle(m_noAdvancedFollowToggle, "no-advanced-follow-triggers", "NO ADV FOLLOW", menu_selector(FeaturePopup::onToggleNoAdvancedFollow), 25.f, ROWS[10]);
        addToggle(m_noAudioVisualizerToggle, "no-audio-visualizer", "NO AUDIO VIS", menu_selector(FeaturePopup::onToggleNoAudioVisualizer), 145.f, ROWS[10]);
        addToggle(m_noBackgroundArtToggle, "no-background-art-follow", "NO BG ART FOLLOW", menu_selector(FeaturePopup::onToggleNoBackgroundArt), 86.f, ROWS[11]);
    }

    void updateNoOrbsToggle() {
        if (m_noOrbsToggle) {
            m_buttonMenu->removeChild(m_noOrbsToggle, true);
            m_noOrbsToggle = nullptr;
        }
        if (m_selectedCategory != 1) return;

        const bool enabled = Mod::get()->getSavedValue<bool>("no-orbs", false);
        auto sprite = ButtonSprite::create(enabled ? "NO ORBS: ON" : "NO ORBS: OFF");
        if (!sprite) return;
        sprite->setScale(.5f);

        auto toggle = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(FeaturePopup::onToggleNoOrbs)
        );
        if (!toggle) return;

        m_noOrbsToggle = toggle;
        m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {86.f, -248.f});
    }

    void updateNoReverseToggle() {
        if (m_noReverseToggle) {
            m_buttonMenu->removeChild(m_noReverseToggle, true);
            m_noReverseToggle = nullptr;
        }
        if (m_selectedCategory != 1) return;

        const bool enabled = Mod::get()->getSavedValue<bool>("no-reverse", false);
        auto sprite = ButtonSprite::create(enabled ? "NO REVERSE: ON" : "NO REVERSE: OFF");
        if (!sprite) return;
        sprite->setScale(.52f);

        auto toggle = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(FeaturePopup::onToggleNoReverse)
        );
        if (!toggle) return;

        m_noReverseToggle = toggle;
        m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {25.f, -136.f});
    }

    void updateNoDualModeToggle() {
        if (m_noDualModeToggle) {
            m_buttonMenu->removeChild(m_noDualModeToggle, true);
            m_noDualModeToggle = nullptr;
        }
        if (m_selectedCategory != 1) return;

        const bool enabled = Mod::get()->getSavedValue<bool>("no-dual-mode", false);
        auto sprite = ButtonSprite::create(enabled ? "NO DUAL MODE: ON" : "NO DUAL MODE: OFF");
        if (!sprite) return;
        sprite->setScale(.5f);

        auto toggle = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(FeaturePopup::onToggleNoDualMode)
        );
        if (!toggle) return;

        m_noDualModeToggle = toggle;
        m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {86.f, -166.f});
    }

    void updateNoCameraRotationToggle() {
        if (m_noCameraRotationToggle) {
            m_buttonMenu->removeChild(m_noCameraRotationToggle, true);
            m_noCameraRotationToggle = nullptr;
        }
        if (m_selectedCategory != 1) return;

        const bool enabled = Mod::get()->getSavedValue<bool>("no-camera-rotation", false);
        auto sprite = ButtonSprite::create(enabled ? "CAMERA ROTATION: OFF" : "CAMERA ROTATION: ON");
        if (!sprite) return;
        sprite->setScale(.48f);

        auto toggle = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(FeaturePopup::onToggleNoCameraRotation)
        );
        if (!toggle) return;

        m_noCameraRotationToggle = toggle;
        m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {145.f, -136.f});
    }

    void updateNoMirrorToggle() {
        if (m_noMirrorToggle) {
            m_buttonMenu->removeChild(m_noMirrorToggle, true);
            m_noMirrorToggle = nullptr;
        }
        if (m_selectedCategory != 1) return;

        const bool enabled = Mod::get()->getSavedValue<bool>("no-mirror", false);
        auto sprite = ButtonSprite::create(enabled ? "NO MIRROR: ON" : "NO MIRROR: OFF");
        if (!sprite) return;
        sprite->setScale(.52f);

        auto toggle = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(FeaturePopup::onToggleNoMirror)
        );
        if (!toggle) return;

        m_noMirrorToggle = toggle;
        m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {25.f, -106.f});
    }

    void updateHideAttemptsToggle() {
        if (m_hideAttemptsToggle) {
            m_buttonMenu->removeChild(m_hideAttemptsToggle, true);
            m_hideAttemptsToggle = nullptr;
        }

        if (m_selectedCategory != 3) return;

        const bool enabled = Mod::get()->getSavedValue<bool>("hide-attempts-progress", false);
        auto sprite = ButtonSprite::create(
            enabled ? "HIDE ATTEMPTS: ON" : "HIDE ATTEMPTS: OFF"
        );
        if (!sprite) return;
        sprite->setScale(.56f);

        auto toggle = CCMenuItemSpriteExtra::create(
            sprite,
            this,
            menu_selector(FeaturePopup::onToggleHideAttempts)
        );
        if (!toggle) return;

        m_hideAttemptsToggle = toggle;
        m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {86.f, -75.f});
    }

    void updateVisualToggles() {
        if (m_noTrailToggle) {
            m_buttonMenu->removeChild(m_noTrailToggle, true);
            m_noTrailToggle = nullptr;
        }
        if (m_noWaveTrailToggle) {
            m_buttonMenu->removeChild(m_noWaveTrailToggle, true);
            m_noWaveTrailToggle = nullptr;
        }
        if (m_noWavePulseToggle) {
            m_buttonMenu->removeChild(m_noWavePulseToggle, true);
            m_noWavePulseToggle = nullptr;
        }
        if (m_solidWaveTrailToggle) {
            m_buttonMenu->removeChild(m_solidWaveTrailToggle, true);
            m_solidWaveTrailToggle = nullptr;
        }
        if (m_forceVisibilityToggle) {
            m_buttonMenu->removeChild(m_forceVisibilityToggle, true);
            m_forceVisibilityToggle = nullptr;
        }
        if (m_noParticlesToggle) {
            m_buttonMenu->removeChild(m_noParticlesToggle, true);
            m_noParticlesToggle = nullptr;
        }
        if (m_noGhostToggle) {
            m_buttonMenu->removeChild(m_noGhostToggle, true);
            m_noGhostToggle = nullptr;
        }
        if (m_noSpiderDashToggle) {
            m_buttonMenu->removeChild(m_noSpiderDashToggle, true);
            m_noSpiderDashToggle = nullptr;
        }
        if (m_disablePlayerFxToggle) {
            m_buttonMenu->removeChild(m_disablePlayerFxToggle, true);
            m_disablePlayerFxToggle = nullptr;
        }
        if (m_noRespawnFlashToggle) {
            m_buttonMenu->removeChild(m_noRespawnFlashToggle, true);
            m_noRespawnFlashToggle = nullptr;
        }
        if (m_noShadersToggle) {
            m_buttonMenu->removeChild(m_noShadersToggle, true);
            m_noShadersToggle = nullptr;
        }
        if (m_noPlayerGlowToggle) {
            m_buttonMenu->removeChild(m_noPlayerGlowToggle, true);
            m_noPlayerGlowToggle = nullptr;
        }
        if (m_noParticlesGlobalToggle) {
            m_buttonMenu->removeChild(m_noParticlesGlobalToggle, true);
            m_noParticlesGlobalToggle = nullptr;
        }
        if (m_noGlowGlobalToggle) {
            m_buttonMenu->removeChild(m_noGlowGlobalToggle, true);
            m_noGlowGlobalToggle = nullptr;
        }
        if (m_hideProgressBarToggle) {
            m_buttonMenu->removeChild(m_hideProgressBarToggle, true);
            m_hideProgressBarToggle = nullptr;
        }
        if (m_hideInfoLabelToggle) {
            m_buttonMenu->removeChild(m_hideInfoLabelToggle, true);
            m_hideInfoLabelToggle = nullptr;
        }
        if (m_noCameraZoomToggle) {
            m_buttonMenu->removeChild(m_noCameraZoomToggle, true);
            m_noCameraZoomToggle = nullptr;
        }
        if (m_noCameraOffsetToggle) {
            m_buttonMenu->removeChild(m_noCameraOffsetToggle, true);
            m_noCameraOffsetToggle = nullptr;
        }
        if (m_hideControlsToggle) {
            m_buttonMenu->removeChild(m_hideControlsToggle, true);
            m_hideControlsToggle = nullptr;
        }
        if (m_forceLdmToggle) {
            m_buttonMenu->removeChild(m_forceLdmToggle, true);
            m_forceLdmToggle = nullptr;
        }
        if (m_selectedCategory != 3) return;

        const bool noTrail = Mod::get()->getSavedValue<bool>("disable-player-trail", false);
        auto trailSprite = ButtonSprite::create(noTrail ? "PLAYER TRAIL: OFF" : "PLAYER TRAIL: ON");
        if (trailSprite) {
            trailSprite->setScale(.52f);
            auto button = CCMenuItemSpriteExtra::create(
                trailSprite, this, menu_selector(FeaturePopup::onToggleNoTrail)
            );
            if (button) {
                m_noTrailToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {25.f, -108.f});
            }
        }
        const bool forceVisibility = Mod::get()->getSavedValue<bool>("force-visibility", false);
        auto visibilitySprite = ButtonSprite::create(forceVisibility ? "FORCE VISIBILITY: ON" : "FORCE VISIBILITY: OFF");
        if (visibilitySprite) {
            visibilitySprite->setScale(.46f);
            auto button = CCMenuItemSpriteExtra::create(
                visibilitySprite, this, menu_selector(FeaturePopup::onToggleForceVisibility)
            );
            if (button) {
                m_forceVisibilityToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, -448.f});
            }
        }

        const bool noWavePulse = Mod::get()->getSavedValue<bool>("no-wave-pulse", false);
        auto pulseSprite = ButtonSprite::create(noWavePulse ? "WAVE PULSE: OFF" : "WAVE PULSE: ON");
        if (pulseSprite) {
            pulseSprite->setScale(.46f);
            auto button = CCMenuItemSpriteExtra::create(
                pulseSprite, this, menu_selector(FeaturePopup::onToggleNoWavePulse)
            );
            if (button) {
                m_noWavePulseToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {25.f, -420.f});
            }
        }

        const bool solidWave = Mod::get()->getSavedValue<bool>("solid-wave-trail", false);
        auto solidSprite = ButtonSprite::create(solidWave ? "SOLID WAVE: ON" : "SOLID WAVE: OFF");
        if (solidSprite) {
            solidSprite->setScale(.46f);
            auto button = CCMenuItemSpriteExtra::create(
                solidSprite, this, menu_selector(FeaturePopup::onToggleSolidWave)
            );
            if (button) {
                m_solidWaveTrailToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {145.f, -420.f});
            }
        }

        const bool noWaveTrail = Mod::get()->getSavedValue<bool>("no-wave-trail", false);
        auto waveSprite = ButtonSprite::create(noWaveTrail ? "WAVE TRAIL: OFF" : "WAVE TRAIL: ON");
        if (waveSprite) {
            waveSprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                waveSprite, this, menu_selector(FeaturePopup::onToggleNoWaveTrail)
            );
            if (button) {
                m_noWaveTrailToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {145.f, -108.f});
            }
        }

        const bool noParticles = Mod::get()->getSavedValue<bool>("disable-player-particles", false);
        auto particlesSprite = ButtonSprite::create(noParticles ? "PARTICLES: OFF" : "PARTICLES: ON");
        if (particlesSprite) {
            particlesSprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                particlesSprite, this, menu_selector(FeaturePopup::onToggleNoParticles)
            );
            if (button) {
                m_noParticlesToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, -134.f});
            }
        }

        const bool noGhost = Mod::get()->getSavedValue<bool>("disable-ghost-effect", false);
        auto ghostSprite = ButtonSprite::create(noGhost ? "GHOST FX: OFF" : "GHOST FX: ON");
        if (ghostSprite) {
            ghostSprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                ghostSprite, this, menu_selector(FeaturePopup::onToggleNoGhost)
            );
            if (button) {
                m_noGhostToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {25.f, -134.f});
            }
        }

        const bool noSpiderDash = Mod::get()->getSavedValue<bool>("disable-spider-dash-effect", false);
        auto spiderSprite = ButtonSprite::create(noSpiderDash ? "SPIDER FX: OFF" : "SPIDER FX: ON");
        if (spiderSprite) {
            spiderSprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                spiderSprite, this, menu_selector(FeaturePopup::onToggleNoSpiderDash)
            );
            if (button) {
                m_noSpiderDashToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {145.f, -134.f});
            }
        }

        const bool noPlayerFx = Mod::get()->getSavedValue<bool>("disable-player-fx", false);
        auto fxSprite = ButtonSprite::create(noPlayerFx ? "PLAYER FX: OFF" : "PLAYER FX: ON");
        if (fxSprite) {
            fxSprite->setScale(.5f);
            auto button = CCMenuItemSpriteExtra::create(
                fxSprite, this, menu_selector(FeaturePopup::onTogglePlayerFx)
            );
            if (button) {
                m_disablePlayerFxToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, -160.f});
            }
        }

        const bool hideBar = Mod::get()->getSavedValue<bool>("hide-progress-bar", false);
        auto barSprite = ButtonSprite::create(hideBar ? "PROGRESS BAR: OFF" : "PROGRESS BAR: ON");
        if (barSprite) {
            barSprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                barSprite, this, menu_selector(FeaturePopup::onToggleHideProgressBar)
            );
            if (button) {
                m_hideProgressBarToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {25.f, -190.f});
            }
        }

        const bool hideInfo = Mod::get()->getSavedValue<bool>("hide-info-label", false);
        auto infoSprite = ButtonSprite::create(hideInfo ? "INFO LABEL: OFF" : "INFO LABEL: ON");
        if (infoSprite) {
            infoSprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                infoSprite, this, menu_selector(FeaturePopup::onToggleHideInfoLabel)
            );
            if (button) {
                m_hideInfoLabelToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {145.f, -190.f});
            }
        }

        const bool noRespawnFlash = Mod::get()->getSavedValue<bool>("no-respawn-flash", false);
        auto respawnSprite = ButtonSprite::create(noRespawnFlash ? "RESPAWN FLASH: OFF" : "RESPAWN FLASH: ON");
        if (respawnSprite) {
            respawnSprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                respawnSprite, this, menu_selector(FeaturePopup::onToggleNoRespawnFlash)
            );
            if (button) {
                m_noRespawnFlashToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {25.f, -220.f});
            }
        }

        const bool noShaders = Mod::get()->getSavedValue<bool>("no-shaders", false);
        auto shadersSprite = ButtonSprite::create(noShaders ? "SHADERS: OFF" : "SHADERS: ON");
        if (shadersSprite) {
            shadersSprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                shadersSprite, this, menu_selector(FeaturePopup::onToggleNoShaders)
            );
            if (button) {
                m_noShadersToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {145.f, -248.f});
            }
        }

        const bool noGlow = Mod::get()->getSavedValue<bool>("no-player-glow", false);
        auto glowSprite = ButtonSprite::create(noGlow ? "PLAYER GLOW: OFF" : "PLAYER GLOW: ON");
        if (glowSprite) {
            glowSprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                glowSprite, this, menu_selector(FeaturePopup::onToggleNoPlayerGlow)
            );
            if (button) {
                m_noPlayerGlowToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, -276.f});
            }
        }

        const bool noParticlesGlobal = Mod::get()->getSavedValue<bool>("no-particles", false);
        auto particlesGlobalSprite = ButtonSprite::create(noParticlesGlobal ? "NO PARTICLES: ON" : "NO PARTICLES: OFF");
        if (particlesGlobalSprite) {
            particlesGlobalSprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                particlesGlobalSprite, this, menu_selector(FeaturePopup::onToggleNoParticlesGlobal)
            );
            if (button) {
                m_noParticlesGlobalToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {25.f, -304.f});
            }
        }

        const bool noGlowGlobal = Mod::get()->getSavedValue<bool>("no-glow", false);
        auto glowGlobalSprite = ButtonSprite::create(noGlowGlobal ? "NO GLOW: ON" : "NO GLOW: OFF");
        if (glowGlobalSprite) {
            glowGlobalSprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                glowGlobalSprite, this, menu_selector(FeaturePopup::onToggleNoGlowGlobal)
            );
            if (button) {
                m_noGlowGlobalToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {145.f, -304.f});
            }
        }

        const bool hideZoom = Mod::get()->getSavedValue<bool>("no-camera-zoom", false);
        auto zoomSprite = ButtonSprite::create(hideZoom ? "CAMERA ZOOM: OFF" : "CAMERA ZOOM: ON");
        if (zoomSprite) {
            zoomSprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                zoomSprite, this, menu_selector(FeaturePopup::onToggleNoCameraZoom)
            );
            if (button) {
                m_noCameraZoomToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, -220.f});
            }
        }

        const bool noOffset = Mod::get()->getSavedValue<bool>("no-camera-offset", false);
        auto offsetSprite = ButtonSprite::create(noOffset ? "CAMERA OFFSET: OFF" : "CAMERA OFFSET: ON");
        if (offsetSprite) {
            offsetSprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                offsetSprite, this, menu_selector(FeaturePopup::onToggleNoCameraOffset)
            );
            if (button) {
                m_noCameraOffsetToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, -246.f});
            }
        }

        const bool forceLdm = Mod::get()->getSavedValue<bool>("force-low-detail", false);
        auto ldmSprite = ButtonSprite::create(forceLdm ? "LOW DETAIL: ON" : "LOW DETAIL: OFF");
        if (ldmSprite) {
            ldmSprite->setScale(.5f);
            auto button = CCMenuItemSpriteExtra::create(
                ldmSprite, this, menu_selector(FeaturePopup::onToggleForceLdm)
            );
            if (button) {
                m_forceLdmToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, -276.f});
            }
        }

        const bool hideControls = Mod::get()->getSavedValue<bool>("hide-onscreen-controls", false);
        auto controlsSprite = ButtonSprite::create(hideControls ? "CONTROLS: OFF" : "CONTROLS: ON");
        if (controlsSprite) {
            controlsSprite->setScale(.5f);
            auto button = CCMenuItemSpriteExtra::create(
                controlsSprite, this, menu_selector(FeaturePopup::onToggleHideControls)
            );
            if (button) {
                m_hideControlsToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, -304.f});
            }
        }

        auto addHudToggle = [this](
            CCMenuItemSpriteExtra*& node, const char* key, const char* label,
            SEL_MenuHandler handler, float y
        ) {
            if (node) {
                m_buttonMenu->removeChild(node, true);
                node = nullptr;
            }
            const bool enabled = Mod::get()->getSavedValue<bool>(key, false);
            auto sprite = ButtonSprite::create(enabled ? fmt::format("{}: OFF", label).c_str()
                                                       : fmt::format("{}: ON", label).c_str());
            if (!sprite) return;
            sprite->setScale(.42f);
            node = CCMenuItemSpriteExtra::create(sprite, this, handler);
            if (node) m_buttonMenu->addChildAtPosition(node, Anchor::Center, {86.f, y});
        };
        addHudToggle(m_hideAttemptLabelToggle, "hide-attempt-label", "ATTEMPT LABEL", menu_selector(FeaturePopup::onToggleHideAttemptLabel), -328.f);
        addHudToggle(m_hidePercentageToggle, "hide-percentage-label", "PERCENT LABEL", menu_selector(FeaturePopup::onToggleHidePercentage), -350.f);
        addHudToggle(m_hideProgressFillToggle, "hide-progress-fill", "PROGRESS FILL", menu_selector(FeaturePopup::onToggleHideProgressFill), -372.f);
        addHudToggle(m_hideDeathMarkersToggle, "hide-death-markers", "DEATH MARKERS", menu_selector(FeaturePopup::onToggleHideDeathMarkers), -394.f);
    }

    int getSpeedLevel() {
        int level = Mod::get()->getSavedValue<int>("speed-level", 0);
        if (level < 0 || level > 6) level = 0;
        return level;
    }

    const char* speedLevelLabel(int level) {
        static constexpr const char* labels[] = {
            "SPEED: 1.0X",
            "SPEED: 0.5X",
            "SPEED: 0.75X",
            "SPEED: 1.25X",
            "SPEED: 1.5X",
            "SPEED: 2.0X",
            "SPEED: 3.0X"
        };
        if (level < 0 || level > 6) level = 0;
        return labels[level];
    }

    int getPlayerScaleLevel() {
        int value = Mod::get()->getSavedValue<int>("player-scale-level", 0);
        return (value >= 0 && value <= 5) ? value : 0;
    }

    int getPlayerOpacityLevel() {
        int value = Mod::get()->getSavedValue<int>("player-opacity-level", 0);
        return (value >= 0 && value <= 4) ? value : 0;
    }

    void updatePlayerAppearanceControls() {
        if (m_playerScaleButton) {
            m_buttonMenu->removeChild(m_playerScaleButton, true);
            m_playerScaleButton = nullptr;
        }
        if (m_playerOpacityButton) {
            m_buttonMenu->removeChild(m_playerOpacityButton, true);
            m_playerOpacityButton = nullptr;
        }
        if (m_selectedCategory != 0) return;

        const bool hidePlayer2 = Mod::get()->getSavedValue<bool>("hide-player-2", false);
        auto player2Sprite = ButtonSprite::create(hidePlayer2 ? "PLAYER 2: HIDDEN" : "PLAYER 2: VISIBLE");
        if (player2Sprite) {
            player2Sprite->setScale(.46f);
            auto toggle = CCMenuItemSpriteExtra::create(
                player2Sprite, this, menu_selector(FeaturePopup::onToggleHidePlayer2)
            );
            if (toggle) {
                m_hidePlayer2Toggle = toggle;
                m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {86.f, -334.f});
            }
        }

        static constexpr const char* scaleLabels[] = {
            "PLAYER SCALE: 1.0X", "PLAYER SCALE: 0.5X", "PLAYER SCALE: 0.75X",
            "PLAYER SCALE: 1.25X", "PLAYER SCALE: 1.5X", "PLAYER SCALE: 2.0X"
        };
        auto scaleSprite = ButtonSprite::create(scaleLabels[getPlayerScaleLevel()]);
        if (scaleSprite) {
            scaleSprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                scaleSprite, this, menu_selector(FeaturePopup::onCyclePlayerScale)
            );
            if (button) {
                m_playerScaleButton = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, -278.f});
            }
        }

        static constexpr const char* opacityLabels[] = {
            "PLAYER OPACITY: 100%", "PLAYER OPACITY: 75%", "PLAYER OPACITY: 50%",
            "PLAYER OPACITY: 25%", "PLAYER OPACITY: 0%"
        };
        auto opacitySprite = ButtonSprite::create(opacityLabels[getPlayerOpacityLevel()]);
        if (opacitySprite) {
            opacitySprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                opacitySprite, this, menu_selector(FeaturePopup::onCyclePlayerOpacity)
            );
            if (button) {
                m_playerOpacityButton = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, -308.f});
            }
        }
    }

    void updatePlayerToggles() {
        if (m_noclipToggle) {
            m_buttonMenu->removeChild(m_noclipToggle, true);
            m_noclipToggle = nullptr;
        }
        if (m_speedButton) {
            m_buttonMenu->removeChild(m_speedButton, true);
            m_speedButton = nullptr;
        }
        if (m_freezeToggle) {
            m_buttonMenu->removeChild(m_freezeToggle, true);
            m_freezeToggle = nullptr;
        }
        if (m_noRotationToggle) {
            m_buttonMenu->removeChild(m_noRotationToggle, true);
            m_noRotationToggle = nullptr;
        }
        if (m_hidePlayerToggle) {
            m_buttonMenu->removeChild(m_hidePlayerToggle, true);
            m_hidePlayerToggle = nullptr;
        }
        if (m_noGravityToggle) {
            m_buttonMenu->removeChild(m_noGravityToggle, true);
            m_noGravityToggle = nullptr;
        }
        if (m_noTimeWarpToggle) {
            m_buttonMenu->removeChild(m_noTimeWarpToggle, true);
            m_noTimeWarpToggle = nullptr;
        }
        if (m_noTeleportToggle) {
            m_buttonMenu->removeChild(m_noTeleportToggle, true);
            m_noTeleportToggle = nullptr;
        }
        if (m_noGameplayRotationToggle) {
            m_buttonMenu->removeChild(m_noGameplayRotationToggle, true);
            m_noGameplayRotationToggle = nullptr;
        }
        if (m_noModePortalsToggle) {
            m_buttonMenu->removeChild(m_noModePortalsToggle, true);
            m_noModePortalsToggle = nullptr;
        }

        if (m_selectedCategory != 0) return;

        const bool noclipEnabled = Mod::get()->getSavedValue<bool>("noclip", false);
        auto noclipSprite = ButtonSprite::create(
            noclipEnabled ? "NOCLIP: ON" : "NOCLIP: OFF"
        );
        if (noclipSprite) {
            noclipSprite->setScale(.56f);
            auto toggle = CCMenuItemSpriteExtra::create(
                noclipSprite,
                this,
                menu_selector(FeaturePopup::onToggleNoclip)
            );
            if (toggle) {
                m_noclipToggle = toggle;
                m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {86.f, -96.f});
            }
        }

        const int speedLevel = getSpeedLevel();
        auto speedSprite = ButtonSprite::create(speedLevelLabel(speedLevel));
        if (speedSprite) {
            speedSprite->setScale(.56f);
            auto button = CCMenuItemSpriteExtra::create(
                speedSprite,
                this,
                menu_selector(FeaturePopup::onCycleSpeed)
            );
            if (button) {
                m_speedButton = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {145.f, -90.f});
            }
        }

        const bool freeze = Mod::get()->getSavedValue<bool>("freeze-player", false);
        auto freezeSprite = ButtonSprite::create(freeze ? "FREEZE: ON" : "FREEZE: OFF");
        if (freezeSprite) {
            freezeSprite->setScale(.52f);
            auto button = CCMenuItemSpriteExtra::create(
                freezeSprite, this, menu_selector(FeaturePopup::onToggleFreeze)
            );
            if (button) {
                m_freezeToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {25.f, -120.f});
            }
        }

        const bool noRotation = Mod::get()->getSavedValue<bool>("no-player-rotation", false);
        auto rotationSprite = ButtonSprite::create(noRotation ? "ROTATION: OFF" : "ROTATION: ON");
        if (rotationSprite) {
            rotationSprite->setScale(.52f);
            auto button = CCMenuItemSpriteExtra::create(
                rotationSprite, this, menu_selector(FeaturePopup::onToggleNoRotation)
            );
            if (button) {
                m_noRotationToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {145.f, -120.f});
            }
        }

        const bool hidePlayer = Mod::get()->getSavedValue<bool>("hide-player", false);
        auto hideSprite = ButtonSprite::create(hidePlayer ? "HIDE PLAYER: ON" : "HIDE PLAYER: OFF");
        if (hideSprite) {
            hideSprite->setScale(.52f);
            auto button = CCMenuItemSpriteExtra::create(
                hideSprite, this, menu_selector(FeaturePopup::onToggleHidePlayer)
            );
            if (button) {
                m_hidePlayerToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, -198.f});
            }
        }

        const bool noGravityFlip = Mod::get()->getSavedValue<bool>("no-gravity-flip", false);
        auto gravitySprite = ButtonSprite::create(noGravityFlip ? "GRAVITY FLIP: OFF" : "GRAVITY FLIP: ON");
        if (gravitySprite) {
            gravitySprite->setScale(.52f);
            auto button = CCMenuItemSpriteExtra::create(
                gravitySprite, this, menu_selector(FeaturePopup::onToggleNoGravity)
            );
            if (button) {
                m_noGravityToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, -174.f});
            }
        }

        const bool startPosEnabled = Mod::get()->getSavedValue<bool>("startpos-switcher", false);
        auto startPosSprite = ButtonSprite::create(startPosEnabled ? "STARTPOS Q/E: ON" : "STARTPOS Q/E: OFF");
        if (startPosSprite) {
            startPosSprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                startPosSprite, this, menu_selector(FeaturePopup::onToggleStartPosSwitcher)
            );
            if (button) {
                m_startPosToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {145.f, -278.f});
            }
        }

        const bool jumpHack = Mod::get()->getSavedValue<bool>("jump-hack", false);
        auto jumpSprite = ButtonSprite::create(jumpHack ? "JUMP HACK: ON" : "JUMP HACK: OFF");
        if (jumpSprite) {
            jumpSprite->setScale(.5f);
            auto button = CCMenuItemSpriteExtra::create(
                jumpSprite, this, menu_selector(FeaturePopup::onToggleJumpHack)
            );
            if (button) {
                m_jumpHackToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {25.f, -278.f});
            }
        }

        const bool noTimeWarp = Mod::get()->getSavedValue<bool>("no-time-warp", false);
        auto warpSprite = ButtonSprite::create(noTimeWarp ? "TIME WARP: OFF" : "TIME WARP: ON");
        if (warpSprite) {
            warpSprite->setScale(.52f);
            auto button = CCMenuItemSpriteExtra::create(
                warpSprite, this, menu_selector(FeaturePopup::onToggleNoTimeWarp)
            );
            if (button) {
                m_noTimeWarpToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {145.f, -180.f});
            }
        }

        const bool noTeleport = Mod::get()->getSavedValue<bool>("no-teleport", false);
        auto teleportSprite = ButtonSprite::create(noTeleport ? "TELEPORT: OFF" : "TELEPORT: ON");
        if (teleportSprite) {
            teleportSprite->setScale(.5f);
            auto button = CCMenuItemSpriteExtra::create(
                teleportSprite, this, menu_selector(FeaturePopup::onToggleNoTeleport)
            );
            if (button) {
                m_noTeleportToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {25.f, -224.f});
            }
        }

        const bool noGameplayRotation = Mod::get()->getSavedValue<bool>("no-gameplay-rotation", false);
        auto gameplayRotationSprite = ButtonSprite::create(noGameplayRotation ? "ROTATE: OFF" : "ROTATE: ON");
        if (gameplayRotationSprite) {
            gameplayRotationSprite->setScale(.5f);
            auto button = CCMenuItemSpriteExtra::create(
                gameplayRotationSprite, this, menu_selector(FeaturePopup::onToggleNoGameplayRotation)
            );
            if (button) {
                m_noGameplayRotationToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {145.f, -224.f});
            }
        }

        const bool noModePortals = Mod::get()->getSavedValue<bool>("no-mode-portals", false);
        auto modeSprite = ButtonSprite::create(noModePortals ? "MODE PORTALS: OFF" : "MODE PORTALS: ON");
        if (modeSprite) {
            modeSprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                modeSprite, this, menu_selector(FeaturePopup::onToggleNoModePortals)
            );
            if (button) {
                m_noModePortalsToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, -250.f});
            }
        }
    }

    void updateInstantCompleteButton() {
        if (m_instantCompleteButton) {
            m_buttonMenu->removeChild(m_instantCompleteButton, true);
            m_instantCompleteButton = nullptr;
        }
        if (m_selectedCategory != 1) return;

        auto sprite = ButtonSprite::create("INSTANT COMPLETE");
        if (!sprite) return;
        sprite->setScale(.52f);

        auto button = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(FeaturePopup::onInstantComplete)
        );
        if (!button) return;

        m_instantCompleteButton = button;
        m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, -150.f});
    }

    int getAutoClickerRateIndex() {
        int value = Mod::get()->getSavedValue<int>("auto-clicker-rate", 1);
        if (value < 0 || value > 4) value = 1;
        return value;
    }

    int getAutoClickerRate() {
        static constexpr int rates[] = {5, 10, 15, 20, 30};
        return rates[getAutoClickerRateIndex()];
    }

    void updateHoldJumpToggle() {
        if (m_holdJumpToggle) {
            m_buttonMenu->removeChild(m_holdJumpToggle, true);
            m_holdJumpToggle = nullptr;
        }
        if (m_selectedCategory != 4) return;

        const bool enabled = Mod::get()->getSavedValue<bool>("hold-jump", false);
        auto sprite = ButtonSprite::create(enabled ? "HOLD JUMP: ON" : "HOLD JUMP: OFF");
        if (!sprite) return;
        sprite->setScale(.56f);

        auto toggle = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(FeaturePopup::onToggleHoldJump)
        );
        if (!toggle) return;

        m_holdJumpToggle = toggle;
        m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {86.f, -154.f});
    }

    void updateReplayControls() {
        auto clearButton = [this](CCMenuItemSpriteExtra*& button) {
            if (button) m_buttonMenu->removeChild(button, true);
            button = nullptr;
        };
        clearButton(m_macroRecordButton);
        clearButton(m_macroStopButton);
        clearButton(m_macroSaveButton);
        clearButton(m_macroLoadButton);
        clearButton(m_macroPlayButton);

        if (m_selectedCategory != 4) return;

        auto addReplayButton = [this](const char* title, float y, SEL_MenuHandler handler,
                                      CCMenuItemSpriteExtra*& storage) {
            auto sprite = ButtonSprite::create(title);
            if (!sprite) return;
            sprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(sprite, this, handler);
            if (!button) return;
            storage = button;
            m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, y});
        };

        addReplayButton("RECORD", -190.f, menu_selector(FeaturePopup::onMacroRecord), m_macroRecordButton);
        addReplayButton("STOP", -220.f, menu_selector(FeaturePopup::onMacroStop), m_macroStopButton);
        addReplayButton("SAVE MACRO", -250.f, menu_selector(FeaturePopup::onMacroSave), m_macroSaveButton);
        addReplayButton("LOAD MACRO", -280.f, menu_selector(FeaturePopup::onMacroLoad), m_macroLoadButton);
        addReplayButton("PLAY MACRO", -310.f, menu_selector(FeaturePopup::onMacroPlay), m_macroPlayButton);
    }

    void updateAutoClickerControls() {
        if (m_autoClickerToggle) {
            m_buttonMenu->removeChild(m_autoClickerToggle, true);
            m_autoClickerToggle = nullptr;
        }
        if (m_autoClickerRateButton) {
            m_buttonMenu->removeChild(m_autoClickerRateButton, true);
            m_autoClickerRateButton = nullptr;
        }
        if (m_selectedCategory != 4) return;

        const bool enabled = Mod::get()->getSavedValue<bool>("auto-clicker", false);
        auto toggleSprite = ButtonSprite::create(enabled ? "AUTO CLICKER: ON" : "AUTO CLICKER: OFF");
        if (toggleSprite) {
            toggleSprite->setScale(.56f);
            auto toggle = CCMenuItemSpriteExtra::create(
                toggleSprite, this, menu_selector(FeaturePopup::onToggleAutoClicker)
            );
            if (toggle) {
                m_autoClickerToggle = toggle;
                m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {86.f, -90.f});
            }
        }

        auto rateSprite = ButtonSprite::create(
            fmt::format("CLICK RATE: {} CPS", getAutoClickerRate()).c_str()
        );
        if (rateSprite) {
            rateSprite->setScale(.56f);
            auto rateButton = CCMenuItemSpriteExtra::create(
                rateSprite, this, menu_selector(FeaturePopup::onCycleAutoClickerRate)
            );
            if (rateButton) {
                m_autoClickerRateButton = rateButton;
                m_buttonMenu->addChildAtPosition(rateButton, Anchor::Center, {86.f, -122.f});
            }
        }
    }

    void updateUncompleteLevelButton() {
        if (m_uncompleteLevelButton) {
            m_buttonMenu->removeChild(m_uncompleteLevelButton, true);
            m_uncompleteLevelButton = nullptr;
        }
        if (m_selectedCategory != 5) return;

        auto sprite = ButtonSprite::create("UNCOMPLETE LEVEL");
        if (!sprite) return;
        sprite->setScale(.5f);

        auto button = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(FeaturePopup::onUncompleteLevel)
        );
        if (!button) return;

        m_uncompleteLevelButton = button;
        m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, -336.f});
    }

    void updateHidePauseButtonToggle() {
        if (m_hidePauseButtonToggle) {
            m_buttonMenu->removeChild(m_hidePauseButtonToggle, true);
            m_hidePauseButtonToggle = nullptr;
        }
        if (m_selectedCategory != 5) return;

        const bool enabled = Mod::get()->getSavedValue<bool>("hide-pause-button", false);
        auto sprite = ButtonSprite::create(enabled ? "PAUSE BUTTON: HIDDEN" : "PAUSE BUTTON: VISIBLE");
        if (!sprite) return;
        sprite->setScale(.48f);

        auto toggle = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(FeaturePopup::onToggleHidePauseButton)
        );
        if (!toggle) return;

        m_hidePauseButtonToggle = toggle;
        m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {86.f, -155.f});
    }

    void updateQuickRestartButton() {
        if (m_quickRestartButton) {
            m_buttonMenu->removeChild(m_quickRestartButton, true);
            m_quickRestartButton = nullptr;
        }
        if (m_hideBackgroundToggle) {
            m_buttonMenu->removeChild(m_hideBackgroundToggle, true);
            m_hideBackgroundToggle = nullptr;
        }
        if (m_hideGroundToggle) {
            m_buttonMenu->removeChild(m_hideGroundToggle, true);
            m_hideGroundToggle = nullptr;
        }
        if (m_hideMiddlegroundToggle) {
            m_buttonMenu->removeChild(m_hideMiddlegroundToggle, true);
            m_hideMiddlegroundToggle = nullptr;
        }
        if (m_showHitboxesToggle) {
            m_buttonMenu->removeChild(m_showHitboxesToggle, true);
            m_showHitboxesToggle = nullptr;
        }
        if (m_showHitboxTrailToggle) {
            m_buttonMenu->removeChild(m_showHitboxTrailToggle, true);
            m_showHitboxTrailToggle = nullptr;
        }
        if (m_disableTriggersToggle) {
            m_buttonMenu->removeChild(m_disableTriggersToggle, true);
            m_disableTriggersToggle = nullptr;
        }
        if (m_hideObjectsToggle) {
            m_buttonMenu->removeChild(m_hideObjectsToggle, true);
            m_hideObjectsToggle = nullptr;
        }
        if (m_noColorTriggersToggle) {
            m_buttonMenu->removeChild(m_noColorTriggersToggle, true);
            m_noColorTriggersToggle = nullptr;
        }
        if (m_noPlayerControlTriggersToggle) {
            m_buttonMenu->removeChild(m_noPlayerControlTriggersToggle, true);
            m_noPlayerControlTriggersToggle = nullptr;
        }
        if (m_noMoveTriggersToggle) {
            m_buttonMenu->removeChild(m_noMoveTriggersToggle, true);
            m_noMoveTriggersToggle = nullptr;
        }
        if (m_noRotateTriggersToggle) {
            m_buttonMenu->removeChild(m_noRotateTriggersToggle, true);
            m_noRotateTriggersToggle = nullptr;
        }
        if (m_selectedCategory != 5) return;

        auto sprite = ButtonSprite::create("QUICK RESTART");
        if (!sprite) return;
        sprite->setScale(.56f);

        auto button = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(FeaturePopup::onQuickRestart)
        );
        if (!button) return;

        m_quickRestartButton = button;
        m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, -90.f});
    }

    void updateWorldVisibilityToggles() {
        if (m_selectedCategory != 3) return;

        const bool hideBackground = Mod::get()->getSavedValue<bool>("hide-background", false);
        auto backgroundSprite = ButtonSprite::create(hideBackground ? "BACKGROUND: OFF" : "BACKGROUND: ON");
        if (backgroundSprite) {
            backgroundSprite->setScale(.5f);
            auto toggle = CCMenuItemSpriteExtra::create(
                backgroundSprite, this, menu_selector(FeaturePopup::onToggleHideBackground)
            );
            if (toggle) {
                m_hideBackgroundToggle = toggle;
                m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {25.f, -124.f});
            }
        }

        const bool hideGround = Mod::get()->getSavedValue<bool>("hide-ground", false);
        auto groundSprite = ButtonSprite::create(hideGround ? "GROUND: OFF" : "GROUND: ON");
        if (groundSprite) {
            groundSprite->setScale(.5f);
            auto toggle = CCMenuItemSpriteExtra::create(
                groundSprite, this, menu_selector(FeaturePopup::onToggleHideGround)
            );
            if (toggle) {
                m_hideGroundToggle = toggle;
                m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {145.f, -124.f});
            }
        }

        const bool hideGround1 = Mod::get()->getSavedValue<bool>("hide-ground-1", false);
        auto ground1Sprite = ButtonSprite::create(hideGround1 ? "GROUND 1: OFF" : "GROUND 1: ON");
        if (ground1Sprite) {
            ground1Sprite->setScale(.46f);
            auto toggle = CCMenuItemSpriteExtra::create(
                ground1Sprite, this, menu_selector(FeaturePopup::onToggleHideGround1)
            );
            if (toggle) m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {25.f, -280.f});
        }

        const bool hideGround2 = Mod::get()->getSavedValue<bool>("hide-ground-2", false);
        auto ground2Sprite = ButtonSprite::create(hideGround2 ? "GROUND 2: OFF" : "GROUND 2: ON");
        if (ground2Sprite) {
            ground2Sprite->setScale(.46f);
            auto toggle = CCMenuItemSpriteExtra::create(
                ground2Sprite, this, menu_selector(FeaturePopup::onToggleHideGround2)
            );
            if (toggle) m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {145.f, -280.f});
        }

        const bool hideMiddleground = Mod::get()->getSavedValue<bool>("hide-middleground", false);
        auto mgSprite = ButtonSprite::create(hideMiddleground ? "MIDGROUND: OFF" : "MIDGROUND: ON");
        if (mgSprite) {
            mgSprite->setScale(.5f);
            auto toggle = CCMenuItemSpriteExtra::create(
                mgSprite, this, menu_selector(FeaturePopup::onToggleHideMiddleground)
            );
            if (toggle) {
                m_hideMiddlegroundToggle = toggle;
                m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {86.f, -158.f});
            }
        }

        const bool showHitboxes = Mod::get()->getSavedValue<bool>("show-hitboxes", false);
        auto hitboxesSprite = ButtonSprite::create(showHitboxes ? "HITBOXES: ON" : "HITBOXES: OFF");
        if (hitboxesSprite) {
            hitboxesSprite->setScale(.5f);
            auto toggle = CCMenuItemSpriteExtra::create(
                hitboxesSprite, this, menu_selector(FeaturePopup::onToggleShowHitboxes)
            );
            if (toggle) {
                m_showHitboxesToggle = toggle;
                m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {25.f, -192.f});
            }
        }

        const bool showTrail = Mod::get()->getSavedValue<bool>("show-hitbox-trail", false);
        auto trailSprite = ButtonSprite::create(showTrail ? "HITBOX TRAIL: ON" : "HITBOX TRAIL: OFF");
        if (trailSprite) {
            trailSprite->setScale(.48f);
            auto toggle = CCMenuItemSpriteExtra::create(
                trailSprite, this, menu_selector(FeaturePopup::onToggleShowHitboxTrail)
            );
            if (toggle) {
                m_showHitboxTrailToggle = toggle;
                m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {145.f, -192.f});
            }
        }

        const bool disableTriggers = Mod::get()->getSavedValue<bool>("disable-triggers", false);
        auto triggersSprite = ButtonSprite::create(disableTriggers ? "TRIGGERS: OFF" : "TRIGGERS: ON");
        if (triggersSprite) {
            triggersSprite->setScale(.5f);
            auto toggle = CCMenuItemSpriteExtra::create(
                triggersSprite, this, menu_selector(FeaturePopup::onToggleDisableTriggers)
            );
            if (toggle) {
                m_disableTriggersToggle = toggle;
                m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {86.f, -226.f});
            }
        }

        const bool hideObjects = Mod::get()->getSavedValue<bool>("hide-level-objects", false);
        auto objectsSprite = ButtonSprite::create(hideObjects ? "LEVEL OBJECTS: OFF" : "LEVEL OBJECTS: ON");
        if (objectsSprite) {
            objectsSprite->setScale(.48f);
            auto toggle = CCMenuItemSpriteExtra::create(
                objectsSprite, this, menu_selector(FeaturePopup::onToggleHideObjects)
            );
            if (toggle) {
                m_hideObjectsToggle = toggle;
                m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {86.f, -254.f});
            }
        }

    }

    void updateLevelToggles() {
        if (m_autoPracticeToggle) {
            m_buttonMenu->removeChild(m_autoPracticeToggle, true);
            m_autoPracticeToggle = nullptr;
        }
        if (m_noRespawnDelayToggle) {
            m_buttonMenu->removeChild(m_noRespawnDelayToggle, true);
            m_noRespawnDelayToggle = nullptr;
        }
        if (m_selectedCategory != 1) return;

        const bool autoPractice = Mod::get()->getSavedValue<bool>("auto-practice", false);
        auto practiceSprite = ButtonSprite::create(autoPractice ? "AUTO PRACTICE: ON" : "AUTO PRACTICE: OFF");
        if (practiceSprite) {
            practiceSprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                practiceSprite, this, menu_selector(FeaturePopup::onToggleAutoPractice)
            );
            if (button) {
                m_autoPracticeToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, -278.f});
            }
        }

        const bool noDelay = Mod::get()->getSavedValue<bool>("no-respawn-delay", false);
        auto delaySprite = ButtonSprite::create(noDelay ? "RESPAWN DELAY: OFF" : "RESPAWN DELAY: ON");
        if (delaySprite) {
            delaySprite->setScale(.48f);
            auto button = CCMenuItemSpriteExtra::create(
                delaySprite, this, menu_selector(FeaturePopup::onToggleNoRespawnDelay)
            );
            if (button) {
                m_noRespawnDelayToggle = button;
                m_buttonMenu->addChildAtPosition(button, Anchor::Center, {86.f, -308.f});
            }
        }
    }

    void updateIconBypassToggle() {
        if (m_iconBypassToggle) {
            m_buttonMenu->removeChild(m_iconBypassToggle, true);
            m_iconBypassToggle = nullptr;
        }
        if (m_selectedCategory != 5) return;

        const bool enabled = Mod::get()->getSavedValue<bool>("icon-bypass", false);
        auto sprite = ButtonSprite::create(enabled ? "ICON BYPASS: ON" : "ICON BYPASS: OFF");
        if (!sprite) return;
        sprite->setScale(.5f);

        auto toggle = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(FeaturePopup::onToggleIconBypass)
        );
        if (!toggle) return;

        m_iconBypassToggle = toggle;
        m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {86.f, -306.f});
    }

    void updatePracticeMusicToggle() {
        if (m_practiceMusicToggle) {
            m_buttonMenu->removeChild(m_practiceMusicToggle, true);
            m_practiceMusicToggle = nullptr;
        }
        if (m_selectedCategory != 1) return;

        const bool enabled = Mod::get()->getSavedValue<bool>("practice-music-sync", false);
        auto sprite = ButtonSprite::create(enabled ? "PRACTICE MUSIC SYNC: ON" : "PRACTICE MUSIC SYNC: OFF");
        if (!sprite) return;
        sprite->setScale(.48f);

        auto toggle = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(FeaturePopup::onTogglePracticeMusic)
        );
        if (!toggle) return;

        m_practiceMusicToggle = toggle;
        m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {86.f, -336.f});
    }

    void updateCategory() {
        if (m_selectedCategory >= CATEGORY_COUNT) {
            m_selectedCategory = 0;
        }

        const std::string category = CATEGORIES[m_selectedCategory];
        if (m_categoryLabel) {
            m_categoryLabel->setText(localizedCategory(category));
            m_categoryLabel->setColor(getAccentColor());
        }
        if (m_featureList) {
            m_featureList->setText(buildCategoryText(category));
        }
        updateNoDeathEffectToggle();
        updateDisableShakeToggle();
        updateAutoRetryToggle();
        updateAutoCheckpointToggle();
        updateLevelToggles();
        updatePracticeMusicToggle();
        updateNoOrbsToggle();
        updateTriggerCheatToggles();
        updateNoReverseToggle();
        updateNoCameraRotationToggle();
        updateNoDualModeToggle();
        updateNoMirrorToggle();
        updateInstantCompleteButton();
        updatePlayerToggles();
        updatePlayerAppearanceControls();
        updateHideAttemptsToggle();
        updateVisualToggles();
        updateAutoClickerControls();
        updateReplayControls();
        updateHoldJumpToggle();
        updateQuickRestartButton();
        updateUncompleteLevelButton();
        updateHidePauseButtonToggle();
        updateWorldVisibilityToggles();
        updateIconBypassToggle();
    }

    void onToggleIconBypass(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("icon-bypass", false);
        Mod::get()->setSavedValue<bool>("icon-bypass", !enabled);
        updateCategory();
    }

    void onToggleHoldJump(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("hold-jump", false);
        Mod::get()->setSavedValue<bool>("hold-jump", !enabled);
        updateCategory();
    }

    void onToggleNoColorTriggers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-color-triggers", false);
        Mod::get()->setSavedValue<bool>("no-color-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoPlayerControlTriggers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-player-control-triggers", false);
        Mod::get()->setSavedValue<bool>("no-player-control-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoMoveTriggers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-move-triggers", false);
        Mod::get()->setSavedValue<bool>("no-move-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoRotateTriggers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-rotate-triggers", false);
        Mod::get()->setSavedValue<bool>("no-rotate-triggers", !enabled);
        updateCategory();
    }

    void onToggleHideObjects(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("hide-level-objects", false);
        Mod::get()->setSavedValue<bool>("hide-level-objects", !enabled);
        updateCategory();
    }

    void onToggleDisableTriggers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("disable-triggers", false);
        Mod::get()->setSavedValue<bool>("disable-triggers", !enabled);
        updateCategory();
    }

    void onToggleShowHitboxes(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("show-hitboxes", false);
        Mod::get()->setSavedValue<bool>("show-hitboxes", !enabled);
        updateCategory();
    }

    void onToggleShowHitboxTrail(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("show-hitbox-trail", false);
        Mod::get()->setSavedValue<bool>("show-hitbox-trail", !enabled);
        updateCategory();
    }

    void onToggleHideGround1(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("hide-ground-1", false);
        Mod::get()->setSavedValue<bool>("hide-ground-1", !enabled);
        updateCategory();
    }

    void onToggleHideGround2(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("hide-ground-2", false);
        Mod::get()->setSavedValue<bool>("hide-ground-2", !enabled);
        updateCategory();
    }

    void onToggleHideBackground(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("hide-background", false);
        Mod::get()->setSavedValue<bool>("hide-background", !enabled);
        updateCategory();
    }

    void onToggleHideGround(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("hide-ground", false);
        Mod::get()->setSavedValue<bool>("hide-ground", !enabled);
        updateCategory();
    }

    void onToggleHideMiddleground(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("hide-middleground", false);
        Mod::get()->setSavedValue<bool>("hide-middleground", !enabled);
        updateCategory();
    }

    void onUncompleteLevel(CCObject*) {
        if (auto* layer = PlayLayer::get(); layer && layer->m_level) {
            GameStatsManager::sharedState()->uncompleteLevel(layer->m_level);
            log::info("MyAI MegaHack: current level completion record was reset locally.");
            updateCategory();
        }
    }

    void onToggleHidePauseButton(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("hide-pause-button", false);
        Mod::get()->setSavedValue<bool>("hide-pause-button", !enabled);
        updateCategory();
    }

    void onQuickRestart(CCObject*) {
        auto layer = PlayLayer::get();
        this->onClose(nullptr);
        if (layer) {
            layer->resetLevel();
        }
    }

    void onMacroRecord(CCObject*) {
        const bool success = startMacroRecording();
        if (m_featureList) m_featureList->setText(success ?
            "Recording input events..." : "Cannot record: start a level first or stop playback.");
    }

    void onMacroStop(CCObject*) {
        requestMacroStop();
        if (m_featureList) m_featureList->setText("Macro stop requested.");
    }

    void onMacroSave(CCObject*) {
        const bool success = saveMacro();
        if (m_featureList) m_featureList->setText(success ?
            "Macro saved in the MyAI save folder." : "Save failed: record a macro first.");
    }

    void onMacroLoad(CCObject*) {
        const bool success = loadMacro();
        if (m_featureList) m_featureList->setText(success ?
            fmt::format("Macro loaded: {} events.", g_myaiMacro.events.size()) :
            "Load failed: no valid macro for this level.");
    }

    void onMacroPlay(CCObject*) {
        const bool success = startMacroPlayback();
        if (m_featureList) m_featureList->setText(success ?
            "Macro playback started. Physical input is temporarily ignored." :
            "Playback failed: load a macro for this level first.");
    }

    void onToggleAutoClicker(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("auto-clicker", false);
        Mod::get()->setSavedValue<bool>("auto-clicker", !enabled);
        updateCategory();
    }

    void onCycleAutoClickerRate(CCObject*) {
        const int nextIndex = (getAutoClickerRateIndex() + 1) % 5;
        Mod::get()->setSavedValue<int>("auto-clicker-rate", nextIndex);
        updateCategory();
    }

    void onToggleDisableShake(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("disable-shake", false);
        Mod::get()->setSavedValue<bool>("disable-shake", !enabled);
        updateCategory();
    }

    void onToggleFreeze(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("freeze-player", false);
        Mod::get()->setSavedValue<bool>("freeze-player", !enabled);
        updateCategory();
    }

    void onToggleNoRotation(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-player-rotation", false);
        Mod::get()->setSavedValue<bool>("no-player-rotation", !enabled);
        updateCategory();
    }

    void onToggleNoDualMode(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-dual-mode", false);
        Mod::get()->setSavedValue<bool>("no-dual-mode", !enabled);
        updateCategory();
    }

    void onToggleNoTimerTriggers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-timer-triggers", false);
        Mod::get()->setSavedValue<bool>("no-timer-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoEventLinkTriggers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-event-link-triggers", false);
        Mod::get()->setSavedValue<bool>("no-event-link-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoKeyframeTriggers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-keyframe-triggers", false);
        Mod::get()->setSavedValue<bool>("no-keyframe-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoGroupTriggers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-group-triggers", false);
        Mod::get()->setSavedValue<bool>("no-group-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoSpawnGroupTriggers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-spawn-group-triggers", false);
        Mod::get()->setSavedValue<bool>("no-spawn-group-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoSpawnObjectTriggers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-spawn-object-triggers", false);
        Mod::get()->setSavedValue<bool>("no-spawn-object-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoCheckpointTriggers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-checkpoint-triggers", false);
        Mod::get()->setSavedValue<bool>("no-checkpoint-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoParticleTriggers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-particle-triggers", false);
        Mod::get()->setSavedValue<bool>("no-particle-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoGradientTriggers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-gradient-triggers", false);
        Mod::get()->setSavedValue<bool>("no-gradient-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoShaderTriggers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-shader-triggers", false);
        Mod::get()->setSavedValue<bool>("no-shader-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoTransformTriggers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-transform-triggers", false);
        Mod::get()->setSavedValue<bool>("no-transform-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoAreaEffectTriggers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-area-effect-triggers", false);
        Mod::get()->setSavedValue<bool>("no-area-effect-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoAdvancedFollow(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-advanced-follow-triggers", false);
        Mod::get()->setSavedValue<bool>("no-advanced-follow-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoAudioVisualizer(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-audio-visualizer", false);
        Mod::get()->setSavedValue<bool>("no-audio-visualizer", !enabled);
        updateCategory();
    }

    void onToggleNoBackgroundArt(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-background-art-follow", false);
        Mod::get()->setSavedValue<bool>("no-background-art-follow", !enabled);
        updateCategory();
    }

    void onToggleNoSfx(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-sfx-triggers", false);
        Mod::get()->setSavedValue<bool>("no-sfx-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoSong(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-song-triggers", false);
        Mod::get()->setSavedValue<bool>("no-song-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoItemTriggers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-item-triggers", false);
        Mod::get()->setSavedValue<bool>("no-item-triggers", !enabled);
        updateCategory();
    }

    void onToggleNoObjectRotation(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-object-rotation", false);
        Mod::get()->setSavedValue<bool>("no-object-rotation", !enabled);
        updateCategory();
    }

    void onToggleNoOrbs(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-orbs", false);
        Mod::get()->setSavedValue<bool>("no-orbs", !enabled);
        updateCategory();
    }

    void onToggleNoReverse(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-reverse", false);
        Mod::get()->setSavedValue<bool>("no-reverse", !enabled);
        updateCategory();
    }

    void onToggleNoCameraRotation(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-camera-rotation", false);
        Mod::get()->setSavedValue<bool>("no-camera-rotation", !enabled);
        updateCategory();
    }

    void onTogglePracticeMusic(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("practice-music-sync", false);
        Mod::get()->setSavedValue<bool>("practice-music-sync", !enabled);
        updateCategory();
    }

    void onToggleAutoPractice(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("auto-practice", false);
        Mod::get()->setSavedValue<bool>("auto-practice", !enabled);
        updateCategory();
    }

    void onToggleNoRespawnDelay(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-respawn-delay", false);
        Mod::get()->setSavedValue<bool>("no-respawn-delay", !enabled);
        updateCategory();
    }

    void onToggleAutoCheckpoint(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("auto-checkpoint", false);
        Mod::get()->setSavedValue<bool>("auto-checkpoint", !enabled);
        updateCategory();
    }

    void onToggleAutoRetry(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("auto-retry", false);
        Mod::get()->setSavedValue<bool>("auto-retry", !enabled);
        updateCategory();
    }

    void onToggleNoTimeWarp(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-time-warp", false);
        Mod::get()->setSavedValue<bool>("no-time-warp", !enabled);
        updateCategory();
    }

    void onToggleStartPosSwitcher(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("startpos-switcher", false);
        Mod::get()->setSavedValue<bool>("startpos-switcher", !enabled);
        g_myaiStartPosIndex = -1;
        updateCategory();
    }

    void onToggleJumpHack(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("jump-hack", false);
        Mod::get()->setSavedValue<bool>("jump-hack", !enabled);
        updateCategory();
    }

    void onToggleNoGravity(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-gravity-flip", false);
        Mod::get()->setSavedValue<bool>("no-gravity-flip", !enabled);
        updateCategory();
    }

    void onToggleNoModePortals(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-mode-portals", false);
        Mod::get()->setSavedValue<bool>("no-mode-portals", !enabled);
        updateCategory();
    }

    void onCyclePlayerScale(CCObject*) {
        const int next = (getPlayerScaleLevel() + 1) % 6;
        Mod::get()->setSavedValue<int>("player-scale-level", next);
        updateCategory();
    }

    void onCyclePlayerOpacity(CCObject*) {
        const int next = (getPlayerOpacityLevel() + 1) % 5;
        Mod::get()->setSavedValue<int>("player-opacity-level", next);
        updateCategory();
    }

    void onToggleNoTeleport(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-teleport", false);
        Mod::get()->setSavedValue<bool>("no-teleport", !enabled);
        updateCategory();
    }

    void onToggleNoGameplayRotation(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-gameplay-rotation", false);
        Mod::get()->setSavedValue<bool>("no-gameplay-rotation", !enabled);
        updateCategory();
    }

    void onToggleHideControls(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("hide-onscreen-controls", false);
        Mod::get()->setSavedValue<bool>("hide-onscreen-controls", !enabled);
        updateCategory();
    }

    void onToggleForceLdm(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("force-low-detail", false);
        Mod::get()->setSavedValue<bool>("force-low-detail", !enabled);
        updateCategory();
    }

    void onToggleNoCameraOffset(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-camera-offset", false);
        Mod::get()->setSavedValue<bool>("no-camera-offset", !enabled);
        updateCategory();
    }

    void onToggleNoCameraZoom(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-camera-zoom", false);
        Mod::get()->setSavedValue<bool>("no-camera-zoom", !enabled);
        updateCategory();
    }

    void onToggleHidePlayer2(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("hide-player-2", false);
        Mod::get()->setSavedValue<bool>("hide-player-2", !enabled);
        updateCategory();
    }

    void onToggleHidePlayer(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("hide-player", false);
        Mod::get()->setSavedValue<bool>("hide-player", !enabled);
        updateCategory();
    }

    void onInstantComplete(CCObject*) {
        Mod::get()->setSavedValue<bool>("instant-complete-active", true);
        if (auto* layer = PlayLayer::get()) {
            layer->levelComplete();
        }
        Mod::get()->setSavedValue<bool>("instant-complete-active", false);
    }

    void onToggleHideAttemptLabel(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("hide-attempt-label", false);
        Mod::get()->setSavedValue<bool>("hide-attempt-label", !enabled);
        updateCategory();
    }

    void onToggleHidePercentage(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("hide-percentage-label", false);
        Mod::get()->setSavedValue<bool>("hide-percentage-label", !enabled);
        updateCategory();
    }

    void onToggleHideProgressFill(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("hide-progress-fill", false);
        Mod::get()->setSavedValue<bool>("hide-progress-fill", !enabled);
        updateCategory();
    }

    void onToggleHideDeathMarkers(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("hide-death-markers", false);
        Mod::get()->setSavedValue<bool>("hide-death-markers", !enabled);
        updateCategory();
    }

    void onToggleHideProgressBar(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("hide-progress-bar", false);
        Mod::get()->setSavedValue<bool>("hide-progress-bar", !enabled);
        updateCategory();
    }

    void onToggleHideInfoLabel(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("hide-info-label", false);
        Mod::get()->setSavedValue<bool>("hide-info-label", !enabled);
        updateCategory();
    }

    void onToggleNoParticlesGlobal(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-particles", false);
        Mod::get()->setSavedValue<bool>("no-particles", !enabled);
        updateCategory();
    }

    void onToggleNoGlowGlobal(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-glow", false);
        Mod::get()->setSavedValue<bool>("no-glow", !enabled);
        updateCategory();
    }

    void onToggleNoShaders(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-shaders", false);
        Mod::get()->setSavedValue<bool>("no-shaders", !enabled);
        updateCategory();
    }

    void onToggleNoPlayerGlow(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-player-glow", false);
        Mod::get()->setSavedValue<bool>("no-player-glow", !enabled);
        updateCategory();
    }

    void onToggleNoRespawnFlash(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-respawn-flash", false);
        Mod::get()->setSavedValue<bool>("no-respawn-flash", !enabled);
        updateCategory();
    }

    void onTogglePlayerFx(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("disable-player-fx", false);
        Mod::get()->setSavedValue<bool>("disable-player-fx", !enabled);
        updateCategory();
    }

    void onToggleNoGhost(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("disable-ghost-effect", false);
        Mod::get()->setSavedValue<bool>("disable-ghost-effect", !enabled);
        updateCategory();
    }

    void onToggleNoSpiderDash(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("disable-spider-dash-effect", false);
        Mod::get()->setSavedValue<bool>("disable-spider-dash-effect", !enabled);
        updateCategory();
    }

    void onToggleForceVisibility(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("force-visibility", false);
        Mod::get()->setSavedValue<bool>("force-visibility", !enabled);
        updateCategory();
    }

    void onToggleNoWavePulse(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-wave-pulse", false);
        Mod::get()->setSavedValue<bool>("no-wave-pulse", !enabled);
        updateCategory();
    }

    void onToggleSolidWave(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("solid-wave-trail", false);
        Mod::get()->setSavedValue<bool>("solid-wave-trail", !enabled);
        updateCategory();
    }

    void onToggleNoWaveTrail(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-wave-trail", false);
        Mod::get()->setSavedValue<bool>("no-wave-trail", !enabled);
        updateCategory();
    }

    void onToggleNoTrail(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("disable-player-trail", false);
        Mod::get()->setSavedValue<bool>("disable-player-trail", !enabled);
        updateCategory();
    }

    void onToggleNoParticles(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("disable-player-particles", false);
        Mod::get()->setSavedValue<bool>("disable-player-particles", !enabled);
        updateCategory();
    }

    void onToggleNoMirror(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("no-mirror", false);
        Mod::get()->setSavedValue<bool>("no-mirror", !enabled);
        updateCategory();
    }

    void onToggleNoclip(CCObject*) {
        const bool enabled = Mod::get()->getSavedValue<bool>("noclip", false);
        Mod::get()->setSavedValue<bool>("noclip", !enabled);
        updateCategory();
    }

    void onCycleSpeed(CCObject*) {
        const int nextLevel = (getSpeedLevel() + 1) % 7;
        Mod::get()->setSavedValue<int>("speed-level", nextLevel);
        updateCategory();
    }

    void onToggleNoDeathEffect(CCObject*) {
        const bool currentlyEnabled =
            Mod::get()->getSavedValue<bool>("no-death-effect", false);
        Mod::get()->setSavedValue<bool>("no-death-effect", !currentlyEnabled);
        updateCategory();
    }

    void onToggleHideAttempts(CCObject*) {
        const bool currentlyEnabled =
            Mod::get()->getSavedValue<bool>("hide-attempts-progress", false);
        Mod::get()->setSavedValue<bool>("hide-attempts-progress", !currentlyEnabled);
        updateCategory();
    }

    void onOpenSettings(CCObject*) {
        auto popup = SystemPopup::create();
        if (popup) popup->show();
    }

    void onCategory(CCObject* sender) {
        if (m_searchInput) m_searchInput->setString("");
        auto node = static_cast<CCNode*>(sender);
        if (!node) return;

        const int tag = node->getTag();
        if (tag < 0 || static_cast<size_t>(tag) >= CATEGORY_COUNT) return;

        m_selectedCategory = static_cast<size_t>(tag);
        updateCategory();
    }

public:
    static FeaturePopup* create() {
        auto popup = new FeaturePopup();
        if (popup && popup->init()) {
            popup->autorelease();
            return popup;
        }

        delete popup;
        return nullptr;
    }
};

class $modify(MyAI_GameManager, GameManager) {
    bool isIconUnlocked(int id, IconType type) {
        if (Mod::get()->getSavedValue<bool>("icon-bypass", false)) {
            return true;
        }

        return GameManager::isIconUnlocked(id, type);
    }

    bool isColorUnlocked(int id, UnlockType type) {
        if (Mod::get()->getSavedValue<bool>("icon-bypass", false)) {
            return true;
        }

        return GameManager::isColorUnlocked(id, type);
    }
};

class $modify(MyAI_PlayerObject, PlayerObject) {
    bool pushButton(PlayerButton button) {
        if (button == PlayerButton::Jump &&
            Mod::get()->getSavedValue<bool>("jump-hack", false) &&
            PlayLayer::get() && !m_isDead && !m_isOnGround) {
            const bool wasOnGround = m_isOnGround;
            m_isOnGround = true;
            const bool result = PlayerObject::pushButton(button);
            m_isOnGround = wasOnGround;
            return result;
        }

        return PlayerObject::pushButton(button);
    }

    struct Fields {
        bool desiredVisible = true;
        bool visibilityKnown = false;
        bool hiddenByMod = false;
        float baseScale = 1.f;
        bool scaleOverrideApplied = false;
        GLubyte baseOpacity = 255;
        bool opacityOverrideApplied = false;
        HardStreak* capturedWaveTrail = nullptr;
        float originalWavePulseSize = 0.f;
        bool originalWaveSolid = false;
        bool waveTrailSettingsCaptured = false;
    };

    void setVisible(bool visible) {
        m_fields->desiredVisible = visible;
        m_fields->visibilityKnown = true;

        const bool shouldHide = Mod::get()->getSavedValue<bool>("hide-player", false) ||
            (Mod::get()->getSavedValue<bool>("hide-player-2", false) && this->isPlayer2());
        if (shouldHide) {
            m_fields->hiddenByMod = true;
            PlayerObject::setVisible(false);
            return;
        }

        m_fields->hiddenByMod = false;
        PlayerObject::setVisible(visible);
    }

    void update(float dt) {
        PlayerObject::update(dt);

        const bool hidePlayer = Mod::get()->getSavedValue<bool>("hide-player", false) ||
            (Mod::get()->getSavedValue<bool>("hide-player-2", false) && this->isPlayer2());
        if (hidePlayer) {
            if (!m_fields->hiddenByMod) {
                m_fields->desiredVisible = this->isVisible();
                m_fields->visibilityKnown = true;
            }
            m_fields->hiddenByMod = true;
            PlayerObject::setVisible(false);
        } else if (m_fields->hiddenByMod) {
            PlayerObject::setVisible(
                m_fields->visibilityKnown ? m_fields->desiredVisible : true
            );
            m_fields->hiddenByMod = false;
        }

        if (Mod::get()->getSavedValue<bool>("disable-player-trail", false) ||
            (Mod::get()->getSavedValue<bool>("no-wave-trail", false) && this->m_isDart)) {
            this->deactivateStreak(true);
        }

        if (Mod::get()->getSavedValue<bool>("no-player-rotation", false)) {
            PlayerObject::setRotation(0.f);
        }

        if (Mod::get()->getSavedValue<bool>("no-player-glow", false) &&
            this->m_hasCustomGlowColor) {
            this->m_hasCustomGlowColor = false;
            PlayerObject::disableCustomGlowColor();
        }
        const bool noWavePulse = Mod::get()->getSavedValue<bool>("no-wave-pulse", false);
        const bool solidWaveTrail = Mod::get()->getSavedValue<bool>("solid-wave-trail", false);

        if (this->m_waveTrail) {
            if (!m_fields->waveTrailSettingsCaptured ||
                m_fields->capturedWaveTrail != this->m_waveTrail) {
                m_fields->capturedWaveTrail = this->m_waveTrail;
                m_fields->originalWavePulseSize = this->m_waveTrail->m_pulseSize;
                m_fields->originalWaveSolid = this->m_waveTrail->m_isSolid;
                m_fields->waveTrailSettingsCaptured = true;
            }

            if (noWavePulse) this->m_waveTrail->m_pulseSize = 0.f;
            if (solidWaveTrail) this->m_waveTrail->m_isSolid = true;
        } else if (m_fields->waveTrailSettingsCaptured) {
            m_fields->waveTrailSettingsCaptured = false;
            m_fields->capturedWaveTrail = nullptr;
        }

        if (m_fields->waveTrailSettingsCaptured && this->m_waveTrail) {
            if (!noWavePulse) {
                this->m_waveTrail->m_pulseSize = m_fields->originalWavePulseSize;
            }
            if (!solidWaveTrail) {
                this->m_waveTrail->m_isSolid = m_fields->originalWaveSolid;
            }

            if (!noWavePulse && !solidWaveTrail) {
                m_fields->waveTrailSettingsCaptured = false;
                m_fields->capturedWaveTrail = nullptr;
            }
        }

        static constexpr float SCALE_FACTORS[] = {
            1.f, .5f, .75f, 1.25f, 1.5f, 2.f
        };
        int scaleLevel = Mod::get()->getSavedValue<int>("player-scale-level", 0);
        if (scaleLevel < 0 || scaleLevel >= 6) scaleLevel = 0;
        if (this->m_isDead) {
            if (m_fields->scaleOverrideApplied) {
                PlayerObject::setScale(m_fields->baseScale);
                m_fields->scaleOverrideApplied = false;
            }
        } else {
            if (scaleLevel != 0 && !m_fields->scaleOverrideApplied) {
                m_fields->baseScale = this->getScale();
            }
            if (scaleLevel != 0) {
                PlayerObject::setScale(m_fields->baseScale * SCALE_FACTORS[scaleLevel]);
                m_fields->scaleOverrideApplied = true;
            } else if (m_fields->scaleOverrideApplied) {
                PlayerObject::setScale(m_fields->baseScale);
                m_fields->scaleOverrideApplied = false;
            }
        }

        static constexpr float OPACITY_FACTORS[] = {
            1.f, .75f, .5f, .25f, 0.f
        };
        int opacityLevel = Mod::get()->getSavedValue<int>("player-opacity-level", 0);
        if (opacityLevel < 0 || opacityLevel >= 5) opacityLevel = 0;
        if (this->m_isDead) {
            // Let the game's own death fade and opacity animation run normally.
            m_fields->opacityOverrideApplied = false;
        } else if (opacityLevel != 0 && !m_fields->opacityOverrideApplied) {
            m_fields->baseOpacity = this->getOpacity();
        }
        if (!this->m_isDead && opacityLevel != 0) {
            PlayerObject::setOpacity(static_cast<GLubyte>(
                static_cast<float>(m_fields->baseOpacity) * OPACITY_FACTORS[opacityLevel]
            ));
            m_fields->opacityOverrideApplied = true;
        } else if (!this->m_isDead && m_fields->opacityOverrideApplied) {
            PlayerObject::setOpacity(m_fields->baseOpacity);
            m_fields->opacityOverrideApplied = false;
        }
    }

    void setRotation(float rotation) {
        if (Mod::get()->getSavedValue<bool>("no-player-rotation", false)) {
            PlayerObject::setRotation(0.f);
            return;
        }

        PlayerObject::setRotation(rotation);
    }

    void activateStreak() {
        if (Mod::get()->getSavedValue<bool>("disable-player-trail", false) ||
            (Mod::get()->getSavedValue<bool>("no-wave-trail", false) && this->m_isDart)) {
            this->deactivateStreak(true);
            return;
        }

        PlayerObject::activateStreak();
    }

    void addAllParticles() {
        if (Mod::get()->getSavedValue<bool>("disable-player-particles", false)) {
            return;
        }

        PlayerObject::addAllParticles();
    }

    void toggleGhostEffect(GhostType type) {
        if (Mod::get()->getSavedValue<bool>("disable-ghost-effect", false)) {
            return;
        }

        PlayerObject::toggleGhostEffect(type);
    }

    void playSpiderDashEffect(CCPoint from, CCPoint to) {
        if (Mod::get()->getSavedValue<bool>("disable-spider-dash-effect", false)) {
            return;
        }

        PlayerObject::playSpiderDashEffect(from, to);
    }

    void playSpawnEffect() {
        if (Mod::get()->getSavedValue<bool>("disable-player-fx", false) ||
            Mod::get()->getSavedValue<bool>("no-respawn-flash", false)) {
            return;
        }
        PlayerObject::playSpawnEffect();
    }

    void playBumpEffect(int objectType, GameObject* object) {
        if (Mod::get()->getSavedValue<bool>("disable-player-fx", false)) return;
        PlayerObject::playBumpEffect(objectType, object);
    }

    void toggleBirdMode(bool enable, bool noEffects) {
        if (enable && Mod::get()->getSavedValue<bool>("no-mode-portals", false)) {
            return;
        }

        PlayerObject::toggleBirdMode(enable, noEffects);
    }

    void toggleDartMode(bool enable, bool noEffects) {
        if (enable && Mod::get()->getSavedValue<bool>("no-mode-portals", false)) {
            return;
        }

        PlayerObject::toggleDartMode(enable, noEffects);
    }

    void toggleFlyMode(bool enable, bool noEffects) {
        if (enable && Mod::get()->getSavedValue<bool>("no-mode-portals", false)) {
            return;
        }

        PlayerObject::toggleFlyMode(enable, noEffects);
    }

    void toggleRobotMode(bool enable, bool noEffects) {
        if (enable && Mod::get()->getSavedValue<bool>("no-mode-portals", false)) {
            return;
        }

        PlayerObject::toggleRobotMode(enable, noEffects);
    }

    void toggleRollMode(bool enable, bool noEffects) {
        if (enable && Mod::get()->getSavedValue<bool>("no-mode-portals", false)) {
            return;
        }

        PlayerObject::toggleRollMode(enable, noEffects);
    }

    void toggleSpiderMode(bool enable, bool noEffects) {
        if (enable && Mod::get()->getSavedValue<bool>("no-mode-portals", false)) {
            return;
        }

        PlayerObject::toggleSpiderMode(enable, noEffects);
    }

    void toggleSwingMode(bool enable, bool noEffects) {
        if (enable && Mod::get()->getSavedValue<bool>("no-mode-portals", false)) {
            return;
        }

        PlayerObject::toggleSwingMode(enable, noEffects);
    }

    void flipGravity(bool flip, bool noEffects) {
        if (Mod::get()->getSavedValue<bool>("no-gravity-flip", false)) {
            return;
        }

        PlayerObject::flipGravity(flip, noEffects);
    }

    void playDeathEffect() {
        if (Mod::get()->getSavedValue<bool>("no-death-effect", false)) {
            return;
        }

        PlayerObject::playDeathEffect();
    }
};

class $modify(MyAI_GameObject, GameObject) {
    struct Fields {
        unsigned char requestedOpacity = 255;
        bool overriddenByForceVisibility = false;
    };

    void setOpacity(unsigned char opacity) {
        m_fields->requestedOpacity = opacity;
        if (Mod::get()->getSavedValue<bool>("force-visibility", false) && opacity == 0) {
            m_fields->overriddenByForceVisibility = true;
            GameObject::setOpacity(255);
            return;
        }

        m_fields->overriddenByForceVisibility = false;
        GameObject::setOpacity(opacity);
    }

    void syncForceVisibility() {
        const bool enabled = Mod::get()->getSavedValue<bool>("force-visibility", false);
        if (enabled && this->getOpacity() == 0) {
            m_fields->overriddenByForceVisibility = true;
            GameObject::setOpacity(255);
        } else if (!enabled && m_fields->overriddenByForceVisibility) {
            GameObject::setOpacity(m_fields->requestedOpacity);
            m_fields->overriddenByForceVisibility = false;
        }
    }
};

class $modify(MyAI_GJBaseGameLayer, GJBaseGameLayer) {
    struct Fields {
        float autoClickerTimer = 0.f;
        bool autoClickerHeld = false;
        bool holdJumpLatched = false;
        bool lowDetailOverrideApplied = false;
        bool practiceMusicOverrideApplied = false;
        bool originalPracticeMusicSync = false;
        bool originalLowDetailMode = false;
        bool originalExtraLowDetailMode = false;
        double nextAutoCheckpointTime = 0.0;
        bool backgroundHiddenByMod = false;
        bool backgroundWasVisible = true;
        bool ground1HiddenByMod = false;
        bool ground1WasVisible = true;
        bool ground2HiddenByMod = false;
        bool ground2WasVisible = true;
        bool middlegroundHiddenByMod = false;
        bool middlegroundWasVisible = true;
        bool objectLayerHiddenByMod = false;
        bool objectLayerWasVisible = true;
        bool inShaderLayerHiddenByMod = false;
        bool inShaderLayerWasVisible = true;
        bool aboveShaderLayerHiddenByMod = false;
        bool aboveShaderLayerWasVisible = true;
        bool uiLayerHiddenByMod = false;
        bool uiLayerWasVisible = true;
        std::array<bool, 20> particleLayersHiddenByMod{};
        std::array<bool, 20> particleLayersWasVisible{};
        std::array<bool, 9> glowLayersHiddenByMod{};
        std::array<bool, 9> glowLayersWasVisible{};
        bool pauseButtonHiddenByMod = false;
        bool pauseButtonWasVisible = true;
        bool forceVisibilityStateInitialized = false;
        bool forceVisibilityWasEnabled = false;
    };

    void syncNodeVisibility(
        CCNode* node, bool hide, bool& hiddenByMod, bool& previousVisibility
    ) {
        if (!node) return;

        if (hide) {
            if (!hiddenByMod) {
                previousVisibility = node->isVisible();
                hiddenByMod = true;
            }
            node->setVisible(false);
        } else if (hiddenByMod) {
            node->setVisible(previousVisibility);
            hiddenByMod = false;
        }
    }

    void applyWorldVisibility() {
        syncNodeVisibility(
            m_background,
            Mod::get()->getSavedValue<bool>("hide-background", false),
            m_fields->backgroundHiddenByMod,
            m_fields->backgroundWasVisible
        );
        syncNodeVisibility(
            m_groundLayer,
            Mod::get()->getSavedValue<bool>("hide-ground", false) ||
                Mod::get()->getSavedValue<bool>("hide-ground-1", false),
            m_fields->ground1HiddenByMod,
            m_fields->ground1WasVisible
        );
        syncNodeVisibility(
            m_groundLayer2,
            Mod::get()->getSavedValue<bool>("hide-ground", false) ||
                Mod::get()->getSavedValue<bool>("hide-ground-2", false),
            m_fields->ground2HiddenByMod,
            m_fields->ground2WasVisible
        );
        syncNodeVisibility(
            m_middleground,
            Mod::get()->getSavedValue<bool>("hide-middleground", false),
            m_fields->middlegroundHiddenByMod,
            m_fields->middlegroundWasVisible
        );
        const bool hideObjects =
            Mod::get()->getSavedValue<bool>("hide-level-objects", false);
        syncNodeVisibility(
            m_objectLayer, hideObjects,
            m_fields->objectLayerHiddenByMod,
            m_fields->objectLayerWasVisible
        );
        const bool hideShaders = hideObjects ||
            Mod::get()->getSavedValue<bool>("no-shaders", false);
        syncNodeVisibility(
            m_inShaderObjectLayer, hideShaders,
            m_fields->inShaderLayerHiddenByMod,
            m_fields->inShaderLayerWasVisible
        );
        syncNodeVisibility(
            m_aboveShaderObjectLayer, hideShaders,
            m_fields->aboveShaderLayerHiddenByMod,
            m_fields->aboveShaderLayerWasVisible
        );
        syncNodeVisibility(
            m_uiLayer,
            Mod::get()->getSavedValue<bool>("hide-onscreen-controls", false),
            m_fields->uiLayerHiddenByMod,
            m_fields->uiLayerWasVisible
        );
        static constexpr size_t PARTICLE_LAYER_COUNT = 20;
        CCNode* particleLayers[PARTICLE_LAYER_COUNT] = {
            m_particleBlendingLayerT5,
            m_particleLayerT4, m_particleBlendingLayerT4,
            m_particleLayerT3, m_particleBlendingLayerT3,
            m_particleLayerT2, m_particleBlendingLayerT2,
            m_particleLayerT1, m_particleBlendingLayerT1,
            m_particleBlendingLayerB0,
            m_particleLayerB1, m_particleBlendingLayerB1,
            m_particleLayerB2, m_particleBlendingLayerB2,
            m_particleLayerB3, m_particleBlendingLayerB3,
            m_particleLayerB4, m_particleBlendingLayerB4,
            m_particleLayerB5, m_particleBlendingLayerB5
        };
        const bool hideParticles = Mod::get()->getSavedValue<bool>("no-particles", false);
        for (size_t i = 0; i < PARTICLE_LAYER_COUNT; ++i) {
            syncNodeVisibility(
                particleLayers[i], hideParticles,
                m_fields->particleLayersHiddenByMod[i],
                m_fields->particleLayersWasVisible[i]
            );
        }

        static constexpr size_t GLOW_LAYER_COUNT = 9;
        CCNode* glowLayers[GLOW_LAYER_COUNT] = {
            m_glowLayerT4, m_glowLayerT3, m_glowLayerT2, m_glowLayerT1,
            m_glowLayerB1, m_glowLayerB2, m_glowLayerB3, m_glowLayerB4, m_glowLayerB5
        };
        const bool hideGlow = Mod::get()->getSavedValue<bool>("no-glow", false);
        for (size_t i = 0; i < GLOW_LAYER_COUNT; ++i) {
            syncNodeVisibility(
                glowLayers[i], hideGlow,
                m_fields->glowLayersHiddenByMod[i],
                m_fields->glowLayersWasVisible[i]
            );
        }

        const bool forceVisibilityEnabled =
            Mod::get()->getSavedValue<bool>("force-visibility", false);
        if (!m_fields->forceVisibilityStateInitialized ||
            m_fields->forceVisibilityWasEnabled != forceVisibilityEnabled) {
            if (m_objects) {
                const auto objectCount = m_objects->count();
                for (unsigned int i = 0; i < objectCount; ++i) {
                    auto* object = typeinfo_cast<GameObject*>(m_objects->objectAtIndex(i));
                    if (object) static_cast<MyAI_GameObject*>(object)->syncForceVisibility();
                }
            }

            m_fields->forceVisibilityStateInitialized = true;
            m_fields->forceVisibilityWasEnabled = forceVisibilityEnabled;
        }
        if (auto* ui = UILayer::get(); ui && ui->m_pauseBtn) {
            const bool hidePause = Mod::get()->getSavedValue<bool>("hide-pause-button", false);
            if (hidePause) {
                if (!m_fields->pauseButtonHiddenByMod) {
                    m_fields->pauseButtonWasVisible = ui->m_pauseBtn->isVisible();
                    m_fields->pauseButtonHiddenByMod = true;
                }
                ui->m_pauseBtn->setVisible(false);
            } else if (m_fields->pauseButtonHiddenByMod) {
                ui->m_pauseBtn->setVisible(m_fields->pauseButtonWasVisible);
                m_fields->pauseButtonHiddenByMod = false;
            }
        }

    }

    void handleButton(bool down, int button, bool isPlayer1) {
        const bool isActivePlayLayer = PlayLayer::get() &&
            static_cast<GJBaseGameLayer*>(PlayLayer::get()) == this;

        if (isActivePlayLayer && !g_myaiMacro.injecting) {
            if (g_myaiMacro.mode == MacroMode::Playback) return;

            if (g_myaiMacro.mode == MacroMode::Recording) {
                if (g_myaiMacro.events.size() < 200000) {
                    g_myaiMacro.events.push_back({
                        g_myaiMacro.frame, button, isPlayer1, down
                    });
                } else {
                    g_myaiMacro.mode = MacroMode::Idle;
                    log::warn("MyAI Replay: input limit reached; recording stopped.");
                }
            }
        }

        if (down && isPlayer1 && PlayLayer::get()) {
            ++g_myaiInputClicks;
        }
        const bool isJumpButton = button == static_cast<int>(PlayerButton::Jump) && isPlayer1;
        const bool holdJumpEnabled = isActivePlayLayer &&
            Mod::get()->getSavedValue<bool>("hold-jump", false) &&
            !(PlayLayer::get() && PlayLayer::get()->m_isPaused) && m_player1 && !m_player1->m_isDead;

        if (isJumpButton && holdJumpEnabled) {
            if (down) {
                GJBaseGameLayer::handleButton(true, button, isPlayer1);
                m_fields->holdJumpLatched = true;
            } else if (!m_fields->holdJumpLatched) {
                GJBaseGameLayer::handleButton(false, button, isPlayer1);
            }
            return;
        }

        if (isJumpButton && m_fields->holdJumpLatched) {
            GJBaseGameLayer::handleButton(false, button, isPlayer1);
            m_fields->holdJumpLatched = false;
            if (!down) return;
        }

        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    void update(float dt) {
        static constexpr float SPEED_FACTORS[] = {
            1.0f, 0.5f, 0.75f, 1.25f, 1.5f, 2.0f, 3.0f
        };

        int speedLevel = Mod::get()->getSavedValue<int>("speed-level", 0);
        if (speedLevel < 0 || speedLevel > 6) speedLevel = 0;

        const bool isActivePlayLayer = PlayLayer::get() &&
            static_cast<GJBaseGameLayer*>(PlayLayer::get()) == this;

        if (isActivePlayLayer && g_myaiMacro.mode != MacroMode::Idle) {
            const bool attemptUnavailable =
                (PlayLayer::get() && PlayLayer::get()->m_isPaused) ||
                !m_player1 || m_player1->m_isDead;

            auto releaseMacroInputs = [this] {
                g_myaiMacro.injecting = true;
                for (auto const& held : g_myaiMacro.held) {
                    GJBaseGameLayer::handleButton(false, held.button, held.player1);
                }
                g_myaiMacro.injecting = false;
                g_myaiMacro.held.clear();
            };

            if (g_myaiMacro.stopRequested || attemptUnavailable) {
                releaseMacroInputs();
                g_myaiMacro.mode = MacroMode::Idle;
                g_myaiMacro.stopRequested = false;
            } else if (g_myaiMacro.mode == MacroMode::Playback) {
                while (g_myaiMacro.playbackIndex < g_myaiMacro.events.size() &&
                       g_myaiMacro.events[g_myaiMacro.playbackIndex].frame <= g_myaiMacro.frame) {
                    const auto event = g_myaiMacro.events[g_myaiMacro.playbackIndex++];
                    g_myaiMacro.injecting = true;
                    GJBaseGameLayer::handleButton(event.down, event.button, event.player1);
                    g_myaiMacro.injecting = false;

                    auto held = std::find_if(
                        g_myaiMacro.held.begin(), g_myaiMacro.held.end(),
                        [&event](MacroHeldInput const& item) {
                            return item.button == event.button && item.player1 == event.player1;
                        }
                    );
                    if (event.down && held == g_myaiMacro.held.end()) {
                        g_myaiMacro.held.push_back({event.button, event.player1});
                    } else if (!event.down && held != g_myaiMacro.held.end()) {
                        g_myaiMacro.held.erase(held);
                    }
                }
                ++g_myaiMacro.frame;
                if (g_myaiMacro.playbackIndex >= g_myaiMacro.events.size()) {
                    releaseMacroInputs();
                    g_myaiMacro.mode = MacroMode::Idle;
                }
            } else if (g_myaiMacro.mode == MacroMode::Recording) {
                ++g_myaiMacro.frame;
            }
        }

        const bool practiceMusicEnabled = isActivePlayLayer && m_isPracticeMode &&
            Mod::get()->getSavedValue<bool>("practice-music-sync", false);

        if (practiceMusicEnabled) {
            if (!m_fields->practiceMusicOverrideApplied) {
                m_fields->originalPracticeMusicSync = m_practiceMusicSync;
                m_fields->practiceMusicOverrideApplied = true;
            }
            m_practiceMusicSync = true;
        } else if (m_fields->practiceMusicOverrideApplied) {
            m_practiceMusicSync = m_fields->originalPracticeMusicSync;
            m_fields->practiceMusicOverrideApplied = false;
        }

        const bool forceLowDetail = isActivePlayLayer &&
            Mod::get()->getSavedValue<bool>("force-low-detail", false);
        if (forceLowDetail && !m_fields->lowDetailOverrideApplied) {
            m_fields->originalLowDetailMode = m_lowDetailMode;
            m_fields->originalExtraLowDetailMode = m_extraLDM;
            m_lowDetailMode = true;
            m_extraLDM = true;
            m_fields->lowDetailOverrideApplied = true;
        } else if (!forceLowDetail && m_fields->lowDetailOverrideApplied) {
            m_lowDetailMode = m_fields->originalLowDetailMode;
            m_extraLDM = m_fields->originalExtraLowDetailMode;
            m_fields->lowDetailOverrideApplied = false;
        }

        const bool frozen = isActivePlayLayer &&
            Mod::get()->getSavedValue<bool>("freeze-player", false);
        const bool playerCanReceiveInput = isActivePlayLayer && !frozen &&
            m_player1 && !m_player1->m_isDead && !(PlayLayer::get() && PlayLayer::get()->m_isPaused);

        const bool holdJumpEnabled = playerCanReceiveInput &&
            Mod::get()->getSavedValue<bool>("hold-jump", false) &&
            g_myaiMacro.mode != MacroMode::Playback;
        if (m_fields->holdJumpLatched && !holdJumpEnabled) {
            GJBaseGameLayer::handleButton(
                false, static_cast<int>(PlayerButton::Jump), true
            );
            m_fields->holdJumpLatched = false;
        }

        const bool autoCheckpointEnabled =
            isActivePlayLayer && !frozen && m_isPracticeMode &&
            Mod::get()->getSavedValue<bool>("auto-checkpoint", false) &&
            m_player1 && !m_player1->m_isDead &&
            !(PlayLayer::get() && PlayLayer::get()->m_isPaused);

        if (autoCheckpointEnabled) {
            if (auto* layer = PlayLayer::get()) {
                if (layer->m_currentTime >= m_fields->nextAutoCheckpointTime) {
                    layer->markCheckpoint();
                    m_fields->nextAutoCheckpointTime = layer->m_currentTime + 5.0;
                }
            }
        } else if (!Mod::get()->getSavedValue<bool>("auto-checkpoint", false) ||
                   !isActivePlayLayer) {
            m_fields->nextAutoCheckpointTime = 0.0;
        }

        const bool clickerEnabled = playerCanReceiveInput &&
            Mod::get()->getSavedValue<bool>("auto-clicker", false) &&
            g_myaiMacro.mode != MacroMode::Playback;

        if (clickerEnabled) {
            const float interval = 1.f / static_cast<float>(
                [] {
                    const int index = Mod::get()->getSavedValue<int>("auto-clicker-rate", 1);
                    static constexpr int rates[] = {5, 10, 15, 20, 30};
                    return rates[(index >= 0 && index < 5) ? index : 1];
                }()
            );

            m_fields->autoClickerTimer += dt;
            if (!m_fields->autoClickerHeld && m_fields->autoClickerTimer >= interval * .5f) {
                GJBaseGameLayer::handleButton(true, 1, true);
                m_fields->autoClickerHeld = true;
            } else if (m_fields->autoClickerHeld && m_fields->autoClickerTimer >= interval) {
                GJBaseGameLayer::handleButton(false, 1, true);
                m_fields->autoClickerHeld = false;
                m_fields->autoClickerTimer = 0.f;
            }
        } else {
            if (m_fields->autoClickerHeld) {
                GJBaseGameLayer::handleButton(false, 1, true);
                m_fields->autoClickerHeld = false;
            }
            m_fields->autoClickerTimer = 0.f;
        }

        const float factor = isActivePlayLayer ? SPEED_FACTORS[speedLevel] : 1.0f;
        syncSpeedhackAudio(factor, isActivePlayLayer && !frozen);

        if (frozen) {
            applyWorldVisibility();
            return;
        }

        GJBaseGameLayer::update(dt * factor);
        applyWorldVisibility();
    }

    void updateCameraOffsetX(float offsetX, float duration, int easingType, float easingRate, int uniqueID, int controlID) {
        if (Mod::get()->getSavedValue<bool>("no-camera-offset", false)) return;
        GJBaseGameLayer::updateCameraOffsetX(offsetX, duration, easingType, easingRate, uniqueID, controlID);
    }

    void updateCameraOffsetY(float offsetY, float duration, int easingType, float easingRate, int uniqueID, int controlID) {
        if (Mod::get()->getSavedValue<bool>("no-camera-offset", false)) return;
        GJBaseGameLayer::updateCameraOffsetY(offsetY, duration, easingType, easingRate, uniqueID, controlID);
    }

    void teleportPlayer(TeleportPortalObject* object, PlayerObject* player) {
        if (Mod::get()->getSavedValue<bool>("no-teleport", false)) {
            return;
        }

        GJBaseGameLayer::teleportPlayer(object, player);
    }

    void rotateGameplay(RotateGameplayGameObject* object) {
        if (Mod::get()->getSavedValue<bool>("no-gameplay-rotation", false)) {
            return;
        }

        GJBaseGameLayer::rotateGameplay(object);
    }

    void updateZoom(float zoom, float duration, int easing, float rate, int uniqueID, int controlID) {
        if (Mod::get()->getSavedValue<bool>("no-camera-zoom", false)) {
            return;
        }

        GJBaseGameLayer::updateZoom(zoom, duration, easing, rate, uniqueID, controlID);
    }

    void playerTouchedTrigger(PlayerObject* player, EffectGameObject* object) {
        if (Mod::get()->getSavedValue<bool>("disable-triggers", false)) {
            return;
        }

        GJBaseGameLayer::playerTouchedTrigger(player, object);
    }

    bool shouldDrawDebugHitboxes() {
        if (Mod::get()->getSavedValue<bool>("show-hitboxes", false)) {
            return true;
        }

        return GJBaseGameLayer::shouldDrawDebugHitboxes();
    }

    bool shouldDrawHitboxTrail() {
        if (Mod::get()->getSavedValue<bool>("show-hitbox-trail", false)) {
            return true;
        }

        return GJBaseGameLayer::shouldDrawHitboxTrail();
    }

    bool shouldRecordHitboxTrail() {
        if (Mod::get()->getSavedValue<bool>("show-hitbox-trail", false)) {
            return true;
        }

        return GJBaseGameLayer::shouldRecordHitboxTrail();
    }

    bool isActiveGameplayLayer() {
        auto* play = PlayLayer::get();
        return play && static_cast<GJBaseGameLayer*>(play) == this;
    }

    void updateColor(
        ccColor3B& color, float fadeTime, int colorID, bool blending, float opacity,
        ccHSVValue& copyHSV, int colorIDToCopy, bool copyOpacity,
        EffectGameObject* callerObject, int unk1, int unk2
    ) {
        if (isActiveGameplayLayer() &&
            Mod::get()->getSavedValue<bool>("no-color-triggers", false)) return;
        GJBaseGameLayer::updateColor(
            color, fadeTime, colorID, blending, opacity, copyHSV,
            colorIDToCopy, copyOpacity, callerObject, unk1, unk2
        );
    }

    void activatePlayerControlTrigger(PlayerControlGameObject* object) {
        if (isActiveGameplayLayer() &&
            Mod::get()->getSavedValue<bool>("no-player-control-triggers", false)) return;
        GJBaseGameLayer::activatePlayerControlTrigger(object);
    }

    void triggerMoveCommand(EffectGameObject* object) {
        if (isActiveGameplayLayer() &&
            Mod::get()->getSavedValue<bool>("no-move-triggers", false)) return;
        GJBaseGameLayer::triggerMoveCommand(object);
    }

    void triggerRotateCommand(EnhancedTriggerObject* object) {
        if (isActiveGameplayLayer() &&
            Mod::get()->getSavedValue<bool>("no-rotate-triggers", false)) return;
        GJBaseGameLayer::triggerRotateCommand(object);
    }

    void triggerDynamicRotateCommand(EnhancedTriggerObject* object) {
        if (isActiveGameplayLayer() &&
            Mod::get()->getSavedValue<bool>("no-rotate-triggers", false)) return;
        GJBaseGameLayer::triggerDynamicRotateCommand(object);
    }

    cocos2d::CCParticleSystemQuad* spawnParticle(
        char const* plist, int zOrder, cocos2d::tCCPositionType positionType, cocos2d::CCPoint position
    ) {
        if (isActiveGameplayLayer() && Mod::get()->getSavedValue<bool>("no-particle-triggers", false)) return nullptr;
        return GJBaseGameLayer::spawnParticle(plist, zOrder, positionType, position);
    }

    void spawnParticleTrigger(int particleID, cocos2d::CCPoint position, float rotation, float scale) {
        if (isActiveGameplayLayer() && Mod::get()->getSavedValue<bool>("no-particle-triggers", false)) return;
        GJBaseGameLayer::spawnParticleTrigger(particleID, position, rotation, scale);
    }

    void triggerGradientCommand(GradientTriggerObject* object) {
        if (isActiveGameplayLayer() && Mod::get()->getSavedValue<bool>("no-gradient-triggers", false)) return;
        GJBaseGameLayer::triggerGradientCommand(object);
    }

    void triggerShaderCommand(ShaderGameObject* object) {
        if (isActiveGameplayLayer() && Mod::get()->getSavedValue<bool>("no-shader-triggers", false)) return;
        GJBaseGameLayer::triggerShaderCommand(object);
    }

    void triggerTransformCommand(TransformTriggerGameObject* object) {
        if (isActiveGameplayLayer() && Mod::get()->getSavedValue<bool>("no-transform-triggers", false)) return;
        GJBaseGameLayer::triggerTransformCommand(object);
    }

    void triggerAreaEffect(EnterEffectObject* object) {
        if (isActiveGameplayLayer() && Mod::get()->getSavedValue<bool>("no-area-effect-triggers", false)) return;
        GJBaseGameLayer::triggerAreaEffect(object);
    }

    void triggerAdvancedFollowEditCommand(AdvancedFollowEditObject* object) {
        if (isActiveGameplayLayer() && Mod::get()->getSavedValue<bool>("no-advanced-follow-triggers", false)) return;
        GJBaseGameLayer::triggerAdvancedFollowEditCommand(object);
    }

    void toggleAudioVisualizer(bool visible) {
        if (isActiveGameplayLayer() && Mod::get()->getSavedValue<bool>("no-audio-visualizer", false)) return;
        GJBaseGameLayer::toggleAudioVisualizer(visible);
    }

    void updateAudioVisualizer() {
        if (isActiveGameplayLayer() && Mod::get()->getSavedValue<bool>("no-audio-visualizer", false)) return;
        GJBaseGameLayer::updateAudioVisualizer();
    }

    void updateCameraBGArt(cocos2d::CCPoint position, float zoom) {
        if (isActiveGameplayLayer() && Mod::get()->getSavedValue<bool>("no-background-art-follow", false)) return;
        GJBaseGameLayer::updateCameraBGArt(position, zoom);
    }

    void activateTimerTrigger(TimerTriggerGameObject* object, std::vector<int> const& remapKeys) {
        if (isActiveGameplayLayer() && Mod::get()->getSavedValue<bool>("no-timer-triggers", false)) return;
        GJBaseGameLayer::activateTimerTrigger(object, remapKeys);
    }

    void activateEventTrigger(EventLinkTrigger* object, std::vector<int> const& remapKeys) {
        if (isActiveGameplayLayer() && Mod::get()->getSavedValue<bool>("no-event-link-triggers", false)) return;
        GJBaseGameLayer::activateEventTrigger(object, remapKeys);
    }

    void playKeyframeAnimation(KeyframeAnimTriggerObject* object, std::vector<int> const& remapKeys) {
        if (isActiveGameplayLayer() && Mod::get()->getSavedValue<bool>("no-keyframe-triggers", false)) return;
        GJBaseGameLayer::playKeyframeAnimation(object, remapKeys);
    }

    void toggleGroupTriggered(int group, bool activate, std::vector<int> const& remapKeys, int triggerID, int controlID) {
        if (isActiveGameplayLayer() && Mod::get()->getSavedValue<bool>("no-group-triggers", false)) return;
        GJBaseGameLayer::toggleGroupTriggered(group, activate, remapKeys, triggerID, controlID);
    }

    void spawnGroup(int group, bool ordered, double delay, std::vector<int> const& remapKeys, int triggerID, int controlID) {
        if (isActiveGameplayLayer() && Mod::get()->getSavedValue<bool>("no-spawn-group-triggers", false)) return;
        GJBaseGameLayer::spawnGroup(group, ordered, delay, remapKeys, triggerID, controlID);
    }

    void spawnObject(GameObject* object, double delay, std::vector<int> const& remapKeys) {
        if (isActiveGameplayLayer() && Mod::get()->getSavedValue<bool>("no-spawn-object-triggers", false)) return;
        GJBaseGameLayer::spawnObject(object, delay, remapKeys);
    }

    void checkpointActivated(CheckpointGameObject* object) {
        if (isActiveGameplayLayer() && Mod::get()->getSavedValue<bool>("no-checkpoint-triggers", false)) return;
        GJBaseGameLayer::checkpointActivated(object);
    }

    void activatedAudioTrigger(SFXTriggerGameObject* object) {
        if (isActiveGameplayLayer() &&
            Mod::get()->getSavedValue<bool>("no-sfx-triggers", false)) return;
        GJBaseGameLayer::activatedAudioTrigger(object);
    }

    void activateSFXTrigger(SFXTriggerGameObject* object) {
        if (isActiveGameplayLayer() &&
            Mod::get()->getSavedValue<bool>("no-sfx-triggers", false)) return;
        GJBaseGameLayer::activateSFXTrigger(object);
    }

    void activateSFXEditTrigger(SFXTriggerGameObject* object) {
        if (isActiveGameplayLayer() &&
            Mod::get()->getSavedValue<bool>("no-sfx-triggers", false)) return;
        GJBaseGameLayer::activateSFXEditTrigger(object);
    }

    void activateSongTrigger(SongTriggerGameObject* object) {
        if (isActiveGameplayLayer() &&
            Mod::get()->getSavedValue<bool>("no-song-triggers", false)) return;
        GJBaseGameLayer::activateSongTrigger(object);
    }

    void activateSongEditTrigger(SongTriggerGameObject* object) {
        if (isActiveGameplayLayer() &&
            Mod::get()->getSavedValue<bool>("no-song-triggers", false)) return;
        GJBaseGameLayer::activateSongEditTrigger(object);
    }

    void activateItemCompareTrigger(ItemTriggerGameObject* object, std::vector<int> const& remapKeys) {
        if (isActiveGameplayLayer() &&
            Mod::get()->getSavedValue<bool>("no-item-triggers", false)) return;
        GJBaseGameLayer::activateItemCompareTrigger(object, remapKeys);
    }

    void activateItemEditTrigger(ItemTriggerGameObject* object) {
        if (isActiveGameplayLayer() &&
            Mod::get()->getSavedValue<bool>("no-item-triggers", false)) return;
        GJBaseGameLayer::activateItemEditTrigger(object);
    }

    void activatePersistentItemTrigger(ItemTriggerGameObject* object) {
        if (isActiveGameplayLayer() &&
            Mod::get()->getSavedValue<bool>("no-item-triggers", false)) return;
        GJBaseGameLayer::activatePersistentItemTrigger(object);
    }

    void rotateObject(GameObject* object, float rotation) {
        if (isActiveGameplayLayer() &&
            Mod::get()->getSavedValue<bool>("no-object-rotation", false)) return;
        GJBaseGameLayer::rotateObject(object, rotation);
    }

    void rotateObjects(CCArray* objects, float rotation, CCPoint position, CCPoint offset, bool finished, bool unused) {
        if (isActiveGameplayLayer() &&
            Mod::get()->getSavedValue<bool>("no-object-rotation", false)) return;
        GJBaseGameLayer::rotateObjects(objects, rotation, position, offset, finished, unused);
    }

    void playerTouchedRing(PlayerObject* player, RingObject* ring) {
        if (Mod::get()->getSavedValue<bool>("no-orbs", false)) {
            return;
        }

        GJBaseGameLayer::playerTouchedRing(player, ring);
    }

    void toggleDualMode(GameObject* object, bool dual, PlayerObject* player, bool noEffects) {
        if (dual && Mod::get()->getSavedValue<bool>("no-dual-mode", false)) {
            return;
        }

        GJBaseGameLayer::toggleDualMode(object, dual, player, noEffects);
    }

    void updateTimeWarp(float timeWarp) {
        if (Mod::get()->getSavedValue<bool>("no-time-warp", false)) {
            GJBaseGameLayer::updateTimeWarp(1.f);
            return;
        }

        GJBaseGameLayer::updateTimeWarp(timeWarp);
    }

    void applyTimeWarp(float timeWarp) {
        if (Mod::get()->getSavedValue<bool>("no-time-warp", false)) {
            GJBaseGameLayer::applyTimeWarp(1.f);
            return;
        }

        GJBaseGameLayer::applyTimeWarp(timeWarp);
    }

    void reverseDirection(EffectGameObject* object) {
        if (Mod::get()->getSavedValue<bool>("no-reverse", false)) {
            return;
        }

        GJBaseGameLayer::reverseDirection(object);
    }

    void updateScreenRotation(
        float rotation, bool add, bool convert, float duration,
        int easingType, float easingRate, int uniqueID, int controlID
    ) {
        if (Mod::get()->getSavedValue<bool>("no-camera-rotation", false)) {
            return;
        }

        GJBaseGameLayer::updateScreenRotation(
            rotation, add, convert, duration, easingType, easingRate, uniqueID, controlID
        );
    }

    void shakeCamera(float duration, float strength, float interval) {
        if (Mod::get()->getSavedValue<bool>("disable-shake", false)) {
            return;
        }

        GJBaseGameLayer::shakeCamera(duration, strength, interval);
    }
};

class $modify(MyAI_PlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;

        if (Mod::get()->getSavedValue<bool>("auto-practice", false)) {
            this->togglePracticeMode(true);
        }

        return true;
    }

    void delayedResetLevel() {
        if (Mod::get()->getSavedValue<bool>("no-respawn-delay", false)) {
            this->resetLevel();
            return;
        }

        PlayLayer::delayedResetLevel();
    }

    struct Fields {
        Label* statusWidget = nullptr;
        float statusElapsed = 0.f;
        float statusSessionSeconds = 0.f;
        float statusFPS = 0.f;
        float statusCPS = 0.f;
        int statusFrames = 0;
        int statusClicks = 0;
        bool autoRetryPending = false;
        int bestRunStartPercent = 0;
        int bestRunEndPercent = 0;
        bool bestRunInitialized = false;
        bool labelsHiddenByMod = false;
        bool attemptWasVisible = true;
        bool percentageLabelHiddenByMod = false;
        bool percentageWasVisible = true;
        bool progressBarHiddenByMod = false;
        bool progressBarWasVisible = true;
        bool progressFillWasVisible = true;
        bool progressFillHiddenByMod = false;
        bool infoLabelHiddenByMod = false;
        bool infoLabelWasVisible = true;
        bool localDeathMarkersHiddenByMod = false;
        bool localDeathMarkersWasVisible = true;
        bool globalDeathMarkersHiddenByMod = false;
        bool globalDeathMarkersWasVisible = true;
    };

    void keyDown(enumKeyCodes key, double timestamp) {
        if (Mod::get()->getSavedValue<bool>("startpos-switcher", false)) {
            if (key == KEY_Q) {
                cycleStartPosition(-1);
                return;
            }
            if (key == KEY_E) {
                cycleStartPosition(1);
                return;
            }
        }

        if (key == KEY_F10) {
            Mod::get()->setSavedValue<bool>("hide-menu", false);
            Mod::get()->setSavedValue<bool>("stream-proof", false);
            if (auto popup = FeaturePopup::create()) popup->show();
            return;
        }

        if (!Mod::get()->getSavedValue<bool>("lock-keybinds", false)) {
            for (auto const& option : getKeybindOptions()) {
                const auto savedKey = Mod::get()->getSavedValue<int>(
                    fmt::format("myai-keybind-{}", option.key), -1
                );
                if (savedKey == static_cast<int>(key)) {
                    dispatchKeybind(option);
                }
            }
        }

        PlayLayer::keyDown(key, timestamp);
    }

    void updateStatusWidget(float dt) {
        m_fields->statusElapsed += dt;
        m_fields->statusSessionSeconds += dt;
        ++m_fields->statusFrames;

        if (m_fields->statusElapsed >= .5f) {
            m_fields->statusFPS = static_cast<float>(m_fields->statusFrames) / m_fields->statusElapsed;
            m_fields->statusCPS = static_cast<float>(g_myaiInputClicks) / m_fields->statusElapsed;
            m_fields->statusFrames = 0;
            g_myaiInputClicks = 0;
            m_fields->statusElapsed = 0.f;
        }

        const bool indicator = Mod::get()->getSavedValue<bool>("show-cheat-indicator", false);
        const bool showFPS = Mod::get()->getSavedValue<bool>("show-fps-counter", false);
        const bool showCPS = Mod::get()->getSavedValue<bool>("show-cps-counter", false);
        const bool showClock = Mod::get()->getSavedValue<bool>("show-session-time", false);
        const bool showNoclipDeaths = Mod::get()->getSavedValue<bool>("show-noclip-deaths", false);
        const bool showLevelInfo = Mod::get()->getSavedValue<bool>("show-level-info", false);
        const bool showBestRun = Mod::get()->getSavedValue<bool>("show-best-run", false);
        const bool showAttemptCounter = Mod::get()->getSavedValue<bool>("show-attempt-counter", false);
        const bool showCustomText = Mod::get()->getSavedValue<bool>("show-custom-text", false);
        const bool visible = (indicator || showFPS || showCPS || showClock || showNoclipDeaths ||
            showLevelInfo || showBestRun || showAttemptCounter || showCustomText) &&
            !shouldHideMyAILaunchers();

        if (!visible) {
            if (m_fields->statusWidget) m_fields->statusWidget->setVisible(false);
            return;
        }

        if (!m_fields->statusWidget) {
            m_fields->statusWidget = Label::create("", getUIFont());
            if (!m_fields->statusWidget) return;
            m_fields->statusWidget->setScale(.48f);
            m_fields->statusWidget->setAnchorPoint({0.f, 1.f});
            this->addChild(m_fields->statusWidget, 10000);
        }

        std::ostringstream out;
        bool hasText = false;
        const bool red = hasGameplayCheatEnabled();
        const bool yellow = !red && hasVisualCheatEnabled();

        if (indicator) {
            const int ruleset = Mod::get()->getSavedValue<int>("ruleset", 0);
            const char* rulesetTag = ruleset == 1 ? "PTR" : ruleset == 2 ? "AREDl" : "LOCAL";
            out << rulesetTag << ": " << (red ? "CHEATS" : yellow ? "VISUAL" : "SAFE");
            hasText = true;
        }
        if (showFPS) {
            if (hasText) out << "  |  ";
            out << "FPS " << static_cast<int>(m_fields->statusFPS + .5f);
            hasText = true;
        }
        if (showCPS) {
            if (hasText) out << "  |  ";
            out << "CPS " << static_cast<int>(m_fields->statusCPS + .5f);
            hasText = true;
        }
        if (showClock) {
            if (hasText) out << "  |  ";
            const int seconds = static_cast<int>(m_fields->statusSessionSeconds);
            out << "TIME " << (seconds / 60) << ":" << (seconds % 60 < 10 ? "0" : "") << (seconds % 60);
            hasText = true;
        }
        if (showNoclipDeaths) {
            if (hasText) out << "  |  ";
            out << "NOCLIP SAVES " << g_myaiNoclipDeathsAvoided;
            hasText = true;
        }
        if (showLevelInfo && m_level) {
            if (hasText) out << "  |  ";
            out << m_level->m_levelName
                << " | " << m_level->m_creatorName
                << " | ID " << static_cast<int>(m_level->m_levelID)
                << " | SONG " << m_level->m_songID;
            hasText = true;
        }
        if (showBestRun) {
            if (hasText) out << "  |  ";
            out << "BEST " << m_fields->bestRunStartPercent
                << "% -> " << m_fields->bestRunEndPercent << "%";
            hasText = true;
        }
        if (showAttemptCounter && m_attemptLabel && m_attemptLabel->getString()) {
            if (hasText) out << "  |  ";
            out << m_attemptLabel->getString();
            hasText = true;
        }
        if (showCustomText) {
            const auto customText = Mod::get()->getSavedValue<std::string>("custom-hud-text", "");
            if (!customText.empty()) {
                if (hasText) out << "  |  ";
                out << customText;
            }
        }

        m_fields->statusWidget->setMaxWidth(780.f);
        m_fields->statusWidget->setText(out.str());
        m_fields->statusWidget->setColor(red ? ccColor3B{245, 80, 90} :
            yellow ? ccColor3B{245, 190, 65} : ccColor3B{80, 210, 130});
        const auto size = CCDirector::sharedDirector()->getWinSize();
        m_fields->statusWidget->setPosition({12.f, size.height - 12.f});
        m_fields->statusWidget->setVisible(true);
    }

    void levelComplete() {
        if (isSafeModeActive()) {
            log::info("MyAI Safe Mode: prevented level completion while a gameplay cheat is active.");
            return;
        }

        PlayLayer::levelComplete();
    }

    void onAutoRetry(float) {
        m_fields->autoRetryPending = false;

        if (!Mod::get()->getSavedValue<bool>("auto-retry", false)) return;
        if (PlayLayer::get() != this) return;
        if (m_hasCompletedLevel || m_isPaused) return;

        this->resetLevel();
    }

    void toggleFlipped(bool flip, bool noEffects) {
        if (Mod::get()->getSavedValue<bool>("no-mirror", false)) {
            return;
        }

        PlayLayer::toggleFlipped(flip, noEffects);
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (Mod::get()->getSavedValue<bool>("noclip", false) &&
            player && !m_levelEndAnimationStarted) {
            ++g_myaiNoclipDeathsAvoided;
            return;
        }

        PlayLayer::destroyPlayer(player, object);

        if (!player ||
            !Mod::get()->getSavedValue<bool>("auto-retry", false) ||
            m_fields->autoRetryPending) {
            return;
        }

        m_fields->autoRetryPending = true;
        this->scheduleOnce(
            schedule_selector(MyAI_PlayLayer::onAutoRetry),
            .4f
        );
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);

        const int currentPercent = this->getCurrentPercentInt();
        if (!m_fields->bestRunInitialized || currentPercent > m_fields->bestRunEndPercent) {
            m_fields->bestRunStartPercent = m_attemptStartPercent;
            m_fields->bestRunEndPercent = currentPercent;
            m_fields->bestRunInitialized = true;
        }

        updateStatusWidget(dt);

        const bool hideAttempt =
            Mod::get()->getSavedValue<bool>("hide-attempts-progress", false) ||
            Mod::get()->getSavedValue<bool>("hide-attempt-label", false);
        if (hideAttempt) {
            if (!m_fields->labelsHiddenByMod) {
                m_fields->attemptWasVisible = m_attemptLabel && m_attemptLabel->isVisible();
                m_fields->labelsHiddenByMod = true;
            }
            if (m_attemptLabel) m_attemptLabel->setVisible(false);
        } else if (m_fields->labelsHiddenByMod) {
            if (m_attemptLabel) m_attemptLabel->setVisible(m_fields->attemptWasVisible);
            m_fields->labelsHiddenByMod = false;
        }

        const bool hidePercentage =
            Mod::get()->getSavedValue<bool>("hide-attempts-progress", false) ||
            Mod::get()->getSavedValue<bool>("hide-percentage-label", false);
        if (hidePercentage) {
            if (!m_fields->percentageLabelHiddenByMod) {
                m_fields->percentageWasVisible = m_percentageLabel && m_percentageLabel->isVisible();
                m_fields->percentageLabelHiddenByMod = true;
            }
            if (m_percentageLabel) m_percentageLabel->setVisible(false);
        } else if (m_fields->percentageLabelHiddenByMod) {
            if (m_percentageLabel) m_percentageLabel->setVisible(m_fields->percentageWasVisible);
            m_fields->percentageLabelHiddenByMod = false;
        }

        const bool hideProgressBar =
            Mod::get()->getSavedValue<bool>("hide-progress-bar", false);

        if (hideProgressBar) {
            if (!m_fields->progressBarHiddenByMod) {
                m_fields->progressBarWasVisible = m_progressBar && m_progressBar->isVisible();
                m_fields->progressFillWasVisible = m_progressFill && m_progressFill->isVisible();
                m_fields->progressBarHiddenByMod = true;
            }
            if (m_progressBar) m_progressBar->setVisible(false);
            if (m_progressFill) m_progressFill->setVisible(false);
        } else if (m_fields->progressBarHiddenByMod) {
            if (m_progressBar) m_progressBar->setVisible(m_fields->progressBarWasVisible);
            if (m_progressFill) m_progressFill->setVisible(m_fields->progressFillWasVisible);
            m_fields->progressBarHiddenByMod = false;
        }

        const bool hideProgressFill =
            Mod::get()->getSavedValue<bool>("hide-progress-fill", false);
        if (hideProgressFill) {
            if (!m_fields->progressFillHiddenByMod) {
                m_fields->progressFillWasVisible = m_progressFill && m_progressFill->isVisible();
                m_fields->progressFillHiddenByMod = true;
            }
            if (m_progressFill) m_progressFill->setVisible(false);
        } else if (m_fields->progressFillHiddenByMod) {
            if (m_progressFill) m_progressFill->setVisible(m_fields->progressFillWasVisible);
            m_fields->progressFillHiddenByMod = false;
        }

        const bool hideInfoLabel =
            Mod::get()->getSavedValue<bool>("hide-info-label", false);

        if (hideInfoLabel) {
            if (!m_fields->infoLabelHiddenByMod) {
                m_fields->infoLabelWasVisible = m_infoLabel && m_infoLabel->isVisible();
                m_fields->infoLabelHiddenByMod = true;
            }
            if (m_infoLabel) m_infoLabel->setVisible(false);
        } else if (m_fields->infoLabelHiddenByMod) {
            if (m_infoLabel) m_infoLabel->setVisible(m_fields->infoLabelWasVisible);
            m_fields->infoLabelHiddenByMod = false;
        }

        if (auto* localMarkers = m_localDeathMarkerLayer) {
            const bool hideLocal = Mod::get()->getSavedValue<bool>("hide-death-markers", false);
            if (hideLocal) {
                if (!m_fields->localDeathMarkersHiddenByMod) {
                    m_fields->localDeathMarkersWasVisible = localMarkers->isVisible();
                    m_fields->localDeathMarkersHiddenByMod = true;
                }
                localMarkers->setVisible(false);
            } else if (m_fields->localDeathMarkersHiddenByMod) {
                localMarkers->setVisible(m_fields->localDeathMarkersWasVisible);
                m_fields->localDeathMarkersHiddenByMod = false;
            }
        }

        if (auto* globalMarkers = m_globalDeathMarkerLayer) {
            const bool hideGlobal = Mod::get()->getSavedValue<bool>("hide-death-markers", false);
            if (hideGlobal) {
                if (!m_fields->globalDeathMarkersHiddenByMod) {
                    m_fields->globalDeathMarkersWasVisible = globalMarkers->isVisible();
                    m_fields->globalDeathMarkersHiddenByMod = true;
                }
                globalMarkers->setVisible(false);
            } else if (m_fields->globalDeathMarkersHiddenByMod) {
                globalMarkers->setVisible(m_fields->globalDeathMarkersWasVisible);
                m_fields->globalDeathMarkersHiddenByMod = false;
            }
        }
    }
};

class $modify(MyAI_PauseLayer, PauseLayer) {
    struct Fields {
        CCMenuItemSpriteExtra* launcher = nullptr;
    };

    void updateLauncherVisibility(float) {
        if (m_fields->launcher) m_fields->launcher->setVisible(!shouldHideMyAILaunchers());
    }

    void keyDown(enumKeyCodes key, double timestamp) {
        if (key == KEY_F10 && shouldHideMyAILaunchers()) {
            Mod::get()->setSavedValue<bool>("hide-menu", false);
            Mod::get()->setSavedValue<bool>("stream-proof", false);
            if (auto popup = FeaturePopup::create()) popup->show();
            return;
        }
        PauseLayer::keyDown(key, timestamp);
    }

    void customSetup() {
        PauseLayer::customSetup();

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        auto menu = CCMenu::create();
        if (!menu) return;

        menu->setID("myai-pause-menu"_spr);
        menu->setPosition({32.f, winSize.height - 32.f});

        auto sprite = ButtonSprite::create(
            "MyAI",
            "goldFont.fnt",
            "GJ_button_01.png",
            0.6f
        );
        if (!sprite) return;

        auto button = CCMenuItemSpriteExtra::create(
            sprite,
            this,
            menu_selector(MyAI_PauseLayer::onOpenMyAI)
        );
        if (!button) return;

        button->setID("myai-pause-button"_spr);
        menu->addChild(button);
        this->addChild(menu, 100);
        m_fields->launcher = button;
        this->schedule(schedule_selector(MyAI_PauseLayer::updateLauncherVisibility), .25f);
    }

    void onOpenMyAI(CCObject*) {
        auto popup = FeaturePopup::create();
        if (popup) {
            popup->show();
        } else {
            log::error("MyAI MegaHack: failed to create the in-level feature window.");
        }
    }
};

class $modify(MyAI_MenuLayer, MenuLayer) {
    struct Fields {
        CCMenuItemSpriteExtra* launcher = nullptr;
    };

    void updateLauncherVisibility(float) {
        if (m_fields->launcher) m_fields->launcher->setVisible(!shouldHideMyAILaunchers());
    }

    void keyDown(enumKeyCodes key, double timestamp) {
        if (key == KEY_F10 && shouldHideMyAILaunchers()) {
            Mod::get()->setSavedValue<bool>("hide-menu", false);
            Mod::get()->setSavedValue<bool>("stream-proof", false);
            if (auto popup = FeaturePopup::create()) popup->show();
            return;
        }
        MenuLayer::keyDown(key, timestamp);
    }

    bool init() {
        if (!MenuLayer::init()) return false;

        auto menu = this->getChildByID("bottom-menu");
        if (!menu) {
            log::warn("MyAI MegaHack: bottom-menu was not found; menu button was skipped.");
            return true;
        }

        auto sprite = ButtonSprite::create("MyAI");
        if (!sprite) {
            log::warn("MyAI MegaHack: unable to create menu button sprite.");
            return true;
        }

        auto button = CCMenuItemSpriteExtra::create(
            sprite,
            this,
            menu_selector(MyAI_MenuLayer::onMyAI)
        );
        if (!button) {
            log::warn("MyAI MegaHack: unable to create menu button.");
            return true;
        }

        button->setID("myai-megahack-button"_spr);
        menu->addChild(button);
        menu->updateLayout();
        m_fields->launcher = button;
        this->schedule(schedule_selector(MyAI_MenuLayer::updateLauncherVisibility), .25f);
        return true;
    }

    void onMyAI(CCObject*) {
        auto popup = FeaturePopup::create();
        if (popup) {
            popup->show();
        } else {
            log::error("MyAI MegaHack: failed to create the feature window.");
        }
    }
};

$on_mod(Loaded) {
    auto& registry = myai::ModuleRegistry::get();
    registry.initialize();
    applyFPSBypass();

    log::info("MyAI MegaHack 1.0 loaded.");
    log::info("Registered {} feature descriptors; unimplemented features remain unavailable.",
        registry.modules().size());
}
