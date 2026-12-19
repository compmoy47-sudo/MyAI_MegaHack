#include "ModuleRegistry.hpp"

namespace myai {
    ModuleRegistry& ModuleRegistry::get() {
        static ModuleRegistry instance;
        return instance;
    }

    void ModuleRegistry::initialize() {
        if (m_initialized) return;
        m_initialized = true;

        // Catalogue entries are not executable toggles. A feature is promoted
        // only after its implementation and target-build validation are complete.
        const auto add = [this](const char* id, const char* category,
                                const char* name, const char* description,
                                ModuleState state = ModuleState::Unavailable) {
            m_modules.push_back({id, category, name, description, state});
        };

        // PLAYER
        add("player.speedhack", "PLAYER", "Speedhack", "Adjust gameplay speed from 1.0x to 3.0x.", ModuleState::Experimental);
        add("player.noclip", "PLAYER", "Noclip", "Ignore player death collisions.", ModuleState::Experimental);
        add("player.instant-complete", "PLAYER", "Instant Complete", "Complete the current level immediately.", ModuleState::Experimental);
        add("player.freeze", "PLAYER", "Freeze Player", "Pause active level simulation.", ModuleState::Experimental);
        add("player.reverse", "PLAYER", "Reverse Gameplay", "Reverse gameplay direction.");
        add("player.mirror", "PLAYER", "Mirror Mode", "Mirror the gameplay view and controls.");
        add("player.no-mirror", "PLAYER", "No Mirror", "Block gameplay mirror toggles.", ModuleState::Experimental);
        add("player.gravity", "PLAYER", "Gravity", "Adjust player gravity.");
        add("player.scale", "PLAYER", "Player Scale", "Adjust player size.", ModuleState::Experimental);
        add("player.opacity", "PLAYER", "Player Opacity", "Adjust player sprite opacity.", ModuleState::Experimental);
        add("player.no-rotation", "PLAYER", "No Player Rotation", "Keep the player sprite at zero rotation.", ModuleState::Experimental);
        add("player.no-gravity-flip", "PLAYER", "No Gravity Flip", "Block gravity flip triggers.", ModuleState::Experimental);
        add("player.jump-hack", "PLAYER", "Jump Hack", "Allow jump-button actions while airborne.", ModuleState::Experimental);
        add("player.no-time-warp", "PLAYER", "No Time Warp", "Neutralize time-warp portal multipliers.", ModuleState::Experimental);
        add("player.no-teleport", "PLAYER", "No Teleport", "Block teleport portal movement.", ModuleState::Experimental);
        add("player.no-gameplay-rotation", "PLAYER", "No Gameplay Rotation", "Block gameplay rotation triggers.", ModuleState::Experimental);
        add("player.no-mode-portals", "PLAYER", "No Mode Portals", "Block entry into ship, wave, UFO, robot, ball, spider and swing modes.", ModuleState::Experimental);
        add("player.hide", "PLAYER", "Hide Player", "Hide the player sprite.", ModuleState::Experimental);

        // GAMEPLAY
        add("gameplay.practice-music", "GAMEPLAY", "Practice Music Sync", "Use the built-in practice music synchronization flag.", ModuleState::Experimental);
        add("gameplay.auto-checkpoint", "GAMEPLAY", "Auto Checkpoint", "Place a checkpoint every five seconds in Practice Mode.", ModuleState::Experimental);
        add("gameplay.auto-practice", "GAMEPLAY", "Auto Practice Mode", "Automatically enable Practice Mode when a level starts.", ModuleState::Experimental);
        add("gameplay.startpos-switcher", "GAMEPLAY", "StartPos Switcher", "Cycle level StartPos objects by horizontal position with Q/E in Practice Mode.", ModuleState::Experimental);
        add("gameplay.no-respawn-delay", "GAMEPLAY", "No Respawn Delay", "Immediately reset after a death instead of using the delayed reset path.", ModuleState::Experimental);
        add("gameplay.start-position", "GAMEPLAY", "Start Position Switcher", "Manage saved start positions.");
        add("gameplay.hitboxes", "GAMEPLAY", "Show Hitboxes", "Visualize collision bounds.");
        add("gameplay.trajectory", "GAMEPLAY", "Trajectory", "Preview the predicted player path.");
        add("gameplay.auto-retry", "GAMEPLAY", "Auto Retry", "Automatically retry after death.", ModuleState::Experimental);
        add("gameplay.no-death-effect", "GAMEPLAY", "No Death Effect", "Suppress the player death effect.", ModuleState::Experimental);
        add("gameplay.safe-mode", "GAMEPLAY", "Safe Mode", "Block level completion while an unsafe cheat configuration is active.", ModuleState::Experimental);
        add("gameplay.auto-safe-mode", "GAMEPLAY", "Auto Safe Mode", "Automatically enable Safe Mode when a gameplay or visual cheat is active.", ModuleState::Experimental);
        add("gameplay.disable-shake", "GAMEPLAY", "Disable Shake", "Suppress screen shake.", ModuleState::Experimental);
        add("gameplay.no-reverse", "GAMEPLAY", "No Reverse", "Block reverse-direction triggers.", ModuleState::Experimental);
        add("gameplay.no-camera-rotation", "GAMEPLAY", "No Camera Rotation", "Block gameplay screen rotation triggers.", ModuleState::Experimental);
        add("gameplay.no-dual-mode", "GAMEPLAY", "No Dual Mode", "Block entering dual mode while allowing exit.", ModuleState::Experimental);
        add("gameplay.no-orbs", "GAMEPLAY", "No Orbs", "Block player ring activation.", ModuleState::Experimental);
        add("gameplay.no-sfx-triggers", "TRIGGERS", "No SFX Triggers", "Block sound-effect trigger playback.", ModuleState::Experimental);
        add("gameplay.no-song-triggers", "TRIGGERS", "No Song Triggers", "Block music trigger changes.", ModuleState::Experimental);
        add("gameplay.no-item-triggers", "TRIGGERS", "No Item Triggers", "Block item compare, edit and persistent-item triggers.", ModuleState::Experimental);
        add("gameplay.no-object-rotation", "TRIGGERS", "No Object Rotation", "Block gameplay object rotation trigger methods.", ModuleState::Experimental);
        add("triggers.no-timer-triggers", "TRIGGERS", "No Timer Triggers", "Block timer trigger activation.", ModuleState::Experimental);
        add("triggers.no-event-link-triggers", "TRIGGERS", "No Event Link Triggers", "Block event-link trigger activation.", ModuleState::Experimental);
        add("triggers.no-keyframe-triggers", "TRIGGERS", "No Keyframe Triggers", "Block keyframe animation trigger playback.", ModuleState::Experimental);
        add("triggers.no-group-triggers", "TRIGGERS", "No Group Triggers", "Block group activation and deactivation.", ModuleState::Experimental);
        add("triggers.no-spawn-group-triggers", "TRIGGERS", "No Spawn Group Triggers", "Block delayed and ordered group spawning.", ModuleState::Experimental);
        add("triggers.no-spawn-object-triggers", "TRIGGERS", "No Spawn Object Triggers", "Block individual object spawning.", ModuleState::Experimental);
        add("triggers.no-checkpoint-triggers", "TRIGGERS", "No Checkpoint Triggers", "Block checkpoint activation.", ModuleState::Experimental);
        add("triggers.no-particle-triggers", "TRIGGERS", "No Particle Triggers", "Block particle trigger creation.", ModuleState::Experimental);
        add("triggers.no-gradient-triggers", "TRIGGERS", "No Gradient Triggers", "Block gradient trigger commands.", ModuleState::Experimental);
        add("triggers.no-shader-triggers", "TRIGGERS", "No Shader Triggers", "Block shader trigger commands.", ModuleState::Experimental);
        add("triggers.no-transform-triggers", "TRIGGERS", "No Transform Triggers", "Block transform trigger commands.", ModuleState::Experimental);
        add("triggers.no-area-effect-triggers", "TRIGGERS", "No Area Effect Triggers", "Block area effect triggers.", ModuleState::Experimental);
        add("triggers.no-advanced-follow-triggers", "TRIGGERS", "No Advanced Follow", "Block advanced follow edit trigger commands.", ModuleState::Experimental);
        add("triggers.no-audio-visualizer", "TRIGGERS", "No Audio Visualizer", "Block the built-in audio visualizer.", ModuleState::Experimental);
        add("triggers.no-background-art-follow", "TRIGGERS", "No Background Art Follow", "Block camera-driven background art movement.", ModuleState::Experimental);

        // CREATOR
        add("creator.object-bypass", "CREATOR", "Object Bypass", "Raise editor object limits where supported.");
        add("creator.editor-extensions", "CREATOR", "Editor Extensions", "Add editor workflow extensions.");
        add("creator.copy-hack", "CREATOR", "Copy / Verify Hack", "Unlock supported copy and verification workflows.");
        add("creator.level-edit", "CREATOR", "Level Edit Tools", "Provide additional level editing tools.");
        add("creator.extended-zoom", "CREATOR", "Extended Zoom", "Expand the editor zoom range.");

        // VISUALS
        add("visuals.fps-counter", "VISUALS", "FPS Counter", "Display the current frame rate.", ModuleState::Experimental);
        add("visuals.fps-bypass", "VISUALS", "FPS Bypass", "Adjust the Cocos animation interval from Default to 360 FPS presets.", ModuleState::Experimental);
        add("visuals.cps-counter", "VISUALS", "CPS Counter", "Display input presses per second.", ModuleState::Experimental);
        add("misc.cheat-indicator", "MISC", "Cheat Indicator", "Display a local session indicator based on active MyAI toggles.", ModuleState::Experimental);
        add("visuals.hide-attempts", "VISUALS", "Hide Attempts / Progress", "Hide attempt and progress labels.", ModuleState::Experimental);
        add("visuals.hide-progress-bar", "VISUALS", "Hide Progress Bar", "Hide the level progress bar.", ModuleState::Experimental);
        add("visuals.hide-info-label", "VISUALS", "Hide Info Label", "Hide the in-level info label.", ModuleState::Experimental);
        add("visuals.no-camera-zoom", "VISUALS", "No Camera Zoom", "Block camera zoom triggers.", ModuleState::Experimental);
        add("visuals.no-camera-offset", "VISUALS", "No Camera Offset", "Block camera offset trigger effects.", ModuleState::Experimental);
        add("visuals.force-low-detail", "VISUALS", "Force Low Detail", "Force the built-in low-detail rendering flags on the active level.", ModuleState::Experimental);
        add("visuals.hide-onscreen-controls", "VISUALS", "Hide On-Screen Controls", "Hide and restore the touch control layer.", ModuleState::Experimental);
        add("visuals.hide-attempt-label", "VISUALS", "Hide Attempt Label", "Hide and restore the attempt counter label.", ModuleState::Experimental);
        add("visuals.hide-percentage-label", "VISUALS", "Hide Percentage Label", "Hide and restore the level percentage label.", ModuleState::Experimental);
        add("visuals.hide-progress-fill", "VISUALS", "Hide Progress Fill", "Hide and restore only the progress bar fill.", ModuleState::Experimental);
        add("visuals.hide-death-markers", "VISUALS", "Hide Death Markers", "Hide and restore local and global death markers.", ModuleState::Experimental);
        add("player.hide-player-2", "PLAYER", "Hide Player 2", "Hide only the second player while preserving its prior visibility.", ModuleState::Experimental);
        add("misc.hide-ground-1", "MISC", "Hide Ground 1", "Hide and restore the first ground layer.", ModuleState::Experimental);
        add("misc.hide-ground-2", "MISC", "Hide Ground 2", "Hide and restore the second ground layer.", ModuleState::Experimental);
        add("visuals.custom-trail", "VISUALS", "Custom Trail", "Customize the player trail.");
        add("visuals.disable-player-trail", "VISUALS", "Disable Player Trail", "Suppress creation of the player streak.", ModuleState::Experimental);
        add("visuals.no-wave-trail", "VISUALS", "No Wave Trail", "Suppress the streak only while the player is in Wave mode.", ModuleState::Experimental);
        add("visuals.no-wave-pulse", "VISUALS", "No Wave Pulse", "Set the Wave streak pulse size to zero while enabled.", ModuleState::Experimental);
        add("visuals.solid-wave-trail", "VISUALS", "Solid Wave Trail", "Enable the Wave streak solid-render flag while enabled.", ModuleState::Experimental);
        add("visuals.custom-background", "VISUALS", "Custom Background", "Customize the level background.");
        add("visuals.disable-particles", "VISUALS", "Disable Particles / Effects", "Reduce selected visual effects.");
        add("visuals.disable-player-particles", "VISUALS", "Disable Player Particles", "Suppress player particle emission.", ModuleState::Experimental);
        add("visuals.disable-ghost-effect", "VISUALS", "Disable Ghost Effect", "Suppress player ghost effect toggles.", ModuleState::Experimental);
        add("visuals.disable-spider-dash-effect", "VISUALS", "Disable Spider Dash FX", "Suppress the spider dash visual effect.", ModuleState::Experimental);
        add("visuals.disable-player-fx", "VISUALS", "Disable Player FX", "Suppress player spawn and bump effects.", ModuleState::Experimental);
        add("visuals.no-respawn-flash", "VISUALS", "No Respawn Flash", "Suppress player spawn/respawn effect creation.", ModuleState::Experimental);
        add("visuals.no-shaders", "VISUALS", "No Shaders", "Hide the in-shader and above-shader level object layers.", ModuleState::Experimental);
        add("visuals.no-player-glow", "VISUALS", "No Player Glow", "Disable the player's custom glow effect.", ModuleState::Experimental);
        add("visuals.force-visibility", "VISUALS", "Force Visibility", "Make objects with zero opacity visible and restore their requested opacity when disabled.", ModuleState::Experimental);
        add("visuals.no-particles", "VISUALS", "No Particles", "Hide the game's particle rendering layers.", ModuleState::Experimental);
        add("visuals.no-glow", "VISUALS", "No Glow", "Hide the game's glow rendering layers.", ModuleState::Experimental);

        // BOT
        add("bot.auto-clicker", "BOT", "Auto Clicker", "Generate configurable automated input.", ModuleState::Experimental);
        add("bot.hold-jump", "BOT", "Hold Jump", "Keep jump held after a release until disabled or the attempt ends.", ModuleState::Experimental);
        add("bot.input-recorder", "BOT", "Input Recorder", "Record frame-indexed button events for the current level.", ModuleState::Experimental);
        add("bot.input-playback", "BOT", "Input Playback", "Replay recorded frame-indexed input for the same level.", ModuleState::Experimental);
        add("bot.frame-step", "BOT", "Frame-by-frame", "Advance gameplay one frame at a time.");
        add("bot.tas", "BOT", "TAS Tools", "Create and replay saved frame-indexed input sequences.", ModuleState::Experimental);
        add("bot.save-load-macro", "BOT", "Save / Load Macro", "Persist and restore input macros from the mod save folder.", ModuleState::Experimental);

        // MISC
        add("misc.unlock-all", "MISC", "Unlock All", "Unlock supported local progression content.");
        add("misc.icons-colors", "MISC", "Unlock Icons / Colors", "Unlock supported icon and color options.", ModuleState::Experimental);
        add("misc.hide-pause-menu", "MISC", "Hide Pause Menu", "Hide the standard pause menu.");
        add("misc.hide-pause-button", "MISC", "Hide Pause Button", "Hide the on-screen pause button while keeping Escape available.", ModuleState::Experimental);
        add("misc.custom-pause-menu", "MISC", "Custom Pause Menu", "Replace the pause menu presentation.");
        add("misc.quick-restart", "MISC", "Quick Restart", "Restart the current attempt.", ModuleState::Experimental);
        add("misc.uncomplete-level", "MISC", "Uncomplete Level", "Reset the local completion record for the current level.", ModuleState::Experimental);
        add("misc.icon-bypass", "MISC", "Icon Bypass", "Locally report all icons and colors as unlocked in selection interfaces.", ModuleState::Experimental);
        add("misc.hide-background", "MISC", "Hide Background", "Hide and restore the level background.", ModuleState::Experimental);
        add("misc.hide-ground", "MISC", "Hide Ground", "Hide and restore both ground layers.", ModuleState::Experimental);
        add("misc.hide-middleground", "MISC", "Hide Middleground", "Hide and restore the middleground layer.", ModuleState::Experimental);
        add("misc.show-hitboxes", "MISC", "Show Hitboxes", "Enable the built-in hitbox debug rendering.", ModuleState::Experimental);
        add("misc.show-hitbox-trail", "MISC", "Show Hitbox Trail", "Enable the built-in hitbox trail rendering.", ModuleState::Experimental);
        add("misc.disable-triggers", "MISC", "Disable Triggers", "Block trigger activation caused by player contact.", ModuleState::Experimental);
        add("misc.hide-level-objects", "MISC", "Hide Level Objects", "Hide object and shader object layers while preserving their prior visibility.", ModuleState::Experimental);
        add("misc.no-color-triggers", "TRIGGERS", "No Color Triggers", "Block gameplay color trigger updates.", ModuleState::Experimental);
        add("misc.no-player-control-triggers", "TRIGGERS", "No Player Control Triggers", "Block player-control trigger commands.", ModuleState::Experimental);
        add("misc.no-move-triggers", "TRIGGERS", "No Move Triggers", "Block move trigger commands.", ModuleState::Experimental);
        add("misc.no-rotate-triggers", "TRIGGERS", "No Rotate Triggers", "Block rotate and dynamic-rotate trigger commands.", ModuleState::Experimental);
        add("misc.level-info", "MISC", "Level Information", "Display additional level metadata.");
    }

    const std::vector<ModuleDescriptor>& ModuleRegistry::modules() const noexcept {
        return m_modules;
    }
}
