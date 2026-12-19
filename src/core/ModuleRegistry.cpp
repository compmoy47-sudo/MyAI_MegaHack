#include "ModuleRegistry.hpp"

namespace myai {
    ModuleRegistry& ModuleRegistry::get() {
        static ModuleRegistry instance;
        return instance;
    }

    void ModuleRegistry::initialize() {
        if (m_initialized) return;
        m_initialized = true;

        // This is an honest capability catalogue, not a set of fake toggles.
        // Each entry becomes Available only when a real implementation is added
        // and validated against the target Geometry Dash build.
        const auto add = [this](const char* id, const char* category,
                                const char* name, const char* description) {
            m_modules.push_back({id, category, name, description, ModuleState::Unavailable});
        };

        add("player.speedhack", "PLAYER", "Speedhack", "Adjust gameplay speed.");
        add("player.noclip", "PLAYER", "Noclip", "Disable player collision.");
        add("player.freeze", "PLAYER", "Freeze Player", "Pause player simulation.");
        add("gameplay.auto-retry", "GAMEPLAY", "Auto Retry", "Automatically retry after death.");
        add("gameplay.hitboxes", "GAMEPLAY", "Show Hitboxes", "Visualize collision bounds.");
        add("creator.object-bypass", "CREATOR", "Object Bypass", "Raise editor object limits where supported.");
        add("visuals.fps-counter", "VISUALS", "FPS Counter", "Display the current frame rate.");
        add("bot.input-recorder", "BOT", "Input Recorder", "Record timestamped player input.");
        add("bot.input-playback", "BOT", "Input Playback", "Replay a recorded input stream.");
        add("misc.quick-restart", "MISC", "Quick Restart", "Restart the current attempt.");
    }

    const std::vector<ModuleDescriptor>& ModuleRegistry::modules() const noexcept {
        return m_modules;
    }
}
