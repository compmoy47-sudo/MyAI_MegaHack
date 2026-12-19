# MyAI MegaHack 1.0

A Windows x64 Geometry Dash mod built on the Geode SDK.

## Target

- Windows 10/11 x64
- Geometry Dash 2.2091 (target declared in `mod.json`)
- C++23
- Geode SDK 6.1.0

## Current implementation

- GitHub Actions builds on a native Windows runner for the Windows x64 target.
- The Geometry Dash main menu has a `MyAI` button.
- The in-game window uses seven cheat categories: PLAYER, GAMEPLAY, CREATOR, VISUALS, BOT, MISC, and TRIGGERS. It can be opened from the main menu or the in-level pause screen. The new SETTINGS button opens a separate system panel.
- **Search** filters the full catalogue by feature name, ID, category or description.
- **System settings** include English/Russian labels, dark/light theme, accent palette, font selection, menu scale, background opacity, animation-speed preference, inline feature descriptions, Stream Proof, Hide Menu, manual/automatic Safe Mode and a local ruleset indicator. The Display page includes an experimental FPS Bypass with Default/60/120/144/165/240/360 FPS render-interval presets.
- **Profiles** save and restore the implemented boolean feature toggles plus speed, auto-clicker rate, player scale and opacity across three named slots.
- **Keybinds** support keyboard bindings for common player/gameplay/BOT actions, including a lock that disables bound hotkeys. F10 restores the launcher when it is hidden. Mouse-button binding is not implemented yet.
- **Status HUD** can show FPS, CPS, session time, Noclip saves, best run, the current attempt label, a colored local cheat indicator, current level metadata (name, author, Level ID and Song ID), and user-defined Custom Text saved in profiles. The indicator is a local heuristic and does not certify compliance with any leaderboard policy.
- Feature entries display their actual implementation state. Unimplemented entries cannot be toggled.
- **No Death Effect** is an experimental gameplay option. Its saved toggle suppresses the player's death-effect method while leaving normal death and level logic intact.
- **Safe Mode** blocks the active PlayLayer completion method; the level does not complete or reward progress through that path while Safe Mode is active.
- **Auto Safe Mode** automatically activates that completion block when a MyAI gameplay or visual cheat is enabled, including the Instant Complete action.
- **FPS Bypass** sets the Cocos director animation interval; it does not turn off GPU/driver VSync or alter the fixed physics tick rate. **FPS Counter**, **CPS Counter** and **Cheat Indicator** are experimental status widgets. They display live FPS/input rate and a local SAFE/VISUAL/CHEATS heuristic; Stream Proof hides the widgets.
- **Hide Attempts / Progress**, **Hide Attempt Label** and **Hide Percentage Label** are experimental visual options. Each hides its selected HUD label(s) and restores prior visibility when disabled.
- **Hide Progress Bar** and **Hide Progress Fill** are experimental visual options. They hide the whole bar or only its fill and restore prior visibility when disabled.
- **Hide Info Label** and **Hide Death Markers** are experimental visual options. They hide the in-level info label or local/global death markers, restoring prior visibility when disabled.
- **No Camera Zoom** is an experimental visual option. It blocks camera zoom trigger calls while enabled.
- **No Camera Offset** is an experimental visual option. It blocks camera X/Y offset trigger calls while enabled.
- **Force Low Detail** is an experimental visual option. It enables the built-in low-detail flags on the active level and restores their prior values when disabled.
- **Hide On-Screen Controls** is an experimental visual option. It hides the touch input layer and restores its previous visibility when disabled; it does not block keyboard input.
- **Disable Player Trail** is an experimental visual option. It suppresses trail activation and deactivates the current player streak while enabled.
- **No Wave Trail** is an experimental visual option. It suppresses the player's streak only while its Wave-mode flag is active; other modes retain their trail.
- **No Wave Pulse** is an experimental visual option. It sets the Wave trail's pulse size to zero and restores the previous size when disabled.
- **Solid Wave Trail** is an experimental visual option. It sets the Wave trail's solid-render flag and restores the original value when disabled.
- **Force Visibility** is an experimental visual option. It overrides object opacity 0 to 255 while enabled, tracks requested alpha and restores it when disabled.
- **Disable Player Particles** is an experimental visual option. It suppresses calls that create the player's particle effects.
- **Disable Ghost Effect** is an experimental visual option. It suppresses the player's ghost-effect toggle method.
- **Disable Spider Dash FX** is an experimental visual option. It suppresses the spider dash visual effect without changing the dash movement.
- **Disable Player FX** is an experimental visual option. It suppresses player spawn and bump effects without changing teleportation or movement.
- **No Respawn Flash** is an experimental visual option. It suppresses the player's spawn/respawn effect method; the exact appearance depends on the game's spawn path.
- **No Shaders** is an experimental visual option. It hides the in-shader and above-shader level object layers while leaving the regular object layer visible.
- **No Player Glow** is an experimental visual option. It removes the player's custom glow while enabled; it is not a global shader filter.
- **No Particles** is an experimental visual option. It hides the game's particle batch layers across its rendered depth tiers; it is broader than Disable Player Particles.
- **No Glow** is an experimental visual option. It hides the game's glow batch layers across its rendered depth tiers.
- **Noclip** is an experimental player option. It skips the `PlayLayer::destroyPlayer` death path while enabled, except when there is no player object or the level-end animation has begun. The optional Noclip HUD counter counts death events prevented by this hook; it is not an accuracy estimate.
- **Freeze Player** is an experimental player option. It pauses the active PlayLayer simulation; it can be switched off through the pause menu.
- **No Player Rotation** is an experimental player option. It forces the player's sprite rotation to zero while enabled.
- **Player Scale** is an experimental player option. It cycles through 0.5×, 0.75×, 1.0×, 1.25×, 1.5× and 2.0× while preserving game-requested scale changes.
- **Player Opacity** is an experimental player option. It cycles through 100%, 75%, 50%, 25% and 0% opacity while preserving game-requested opacity changes.
- **Hide Player** and **Hide Player 2** are experimental player options. They remember the last game-requested visibility state while hidden and restore it when switched off.
- **No Gravity Flip** is an experimental player option. It blocks gravity-flip calls while enabled; enable before entering a level with gravity portals for predictable results.
- **Jump Hack** is an experimental player option. It temporarily satisfies the player's grounded check for an airborne jump-button press; compatibility with all modes and platformer physics still requires runtime testing.
- **No Time Warp** is an experimental player option. It sends a normal 1× multiplier to time-warp updates while enabled; enable before entering a level with time-warp portals for predictable results.
- **No Teleport** is an experimental player option. It blocks teleport portal movement while enabled.
- **No Gameplay Rotation** is an experimental player option. It blocks gameplay rotation trigger calls while enabled.
- **No Mode Portals** is an experimental player option. It blocks activation of ship, wave, UFO, robot, ball, spider and swing forms while allowing mode-exit calls. It may make levels designed around those forms impossible to complete.
- **Instant Complete** is an experimental action available from `GAMEPLAY`. It invokes the active PlayLayer's level-completion method; use only in test/local contexts until runtime behaviour is confirmed.
- **Auto Retry** is an experimental gameplay option. After a player death, it schedules a delayed restart and checks that the setting remains enabled and the same PlayLayer is still active.
- **Auto Checkpoint** is an experimental gameplay option. It places a checkpoint every five seconds while Practice Mode is active, the player is alive, and the level is not paused.
- **Auto Practice Mode** is an experimental gameplay option. It enables Practice Mode immediately after the active PlayLayer is initialized.
- **StartPos Switcher** is an experimental gameplay option. With its toggle enabled in Practice Mode, Q/E cycles the level's StartPos objects sorted by X position and restarts from the selected position.
- **Practice Music Sync** is an experimental gameplay option. It temporarily enables the game's built-in Practice Mode music-sync flag and restores the previous flag when disabled or outside Practice Mode.
- **No Respawn Delay** is an experimental gameplay option. It routes the delayed reset call to an immediate level reset.
- **No Reverse** is an experimental gameplay option. It blocks reverse-direction trigger calls while enabled.
- **No Camera Rotation** is an experimental gameplay option. It blocks gameplay screen-rotation trigger calls while enabled.
- **No Dual Mode** is an experimental gameplay option. It blocks dual-mode activation while allowing the game to turn dual mode off.
- **No Orbs** is an experimental gameplay option. It blocks ring activation through the player's ring-contact handler.
- **No SFX Triggers** is an experimental TRIGGERS option. It blocks SFX trigger activation while leaving normal game audio APIs alone.
- **No Song Triggers** is an experimental TRIGGERS option. It blocks song trigger changes while enabled.
- **No Item Triggers** is an experimental TRIGGERS option. It blocks item compare, edit and persistent-item trigger handlers.
- **No Object Rotation** is an experimental TRIGGERS option. It blocks gameplay object-rotation handlers but does not alter player sprite rotation.
- **Auto Clicker** is an experimental BOT option. It sends jump-button down/up events at selectable 5, 10, 15, 20 or 30 CPS and releases the button on death, pause, freeze or disable.
- **Replay Record / Playback** records frame-indexed button-down/up events for both player slots and replays them for the same level. Macros are saved as plain text in the mod's `macros` save folder. Playback temporarily ignores physical input and releases held buttons on stop, pause, death or completion. It is an experimental first pass; frame timing, start-position alignment, Physics Bypass and platformer edge cases still need live testing.
- **Hold Jump** is an experimental BOT option. It suppresses the physical jump-release event after a jump press and releases the held state when disabled or when the active attempt pauses or ends.
- **Quick Restart** is an experimental MISC action. It closes the MyAI window and calls the active PlayLayer reset method.
- **Uncomplete Level** is an experimental MISC action. It uses `GameStatsManager::uncompleteLevel` to reset the local completion record for the active level; it does not change server records.
- **Hide Background**, **Hide Ground**, **Hide Ground 1**, **Hide Ground 2** and **Hide Middleground** are experimental MISC visual options. Each hides the corresponding level layer and restores the visibility it observed before hiding.
- **Icon Bypass** is an experimental MISC option. It locally makes the game report icons and colors as unlocked to selection UI; it does not modify server purchases, account data or online entitlements.
- **Show Hitboxes** and **Show Hitbox Trail** are experimental MISC visual options. They enable the game's built-in hitbox and hitbox-trail debug rendering callbacks.
- **Disable Triggers** is an experimental gameplay option in MISC. It blocks trigger activation caused by player contact and can make levels unplayable; it is off by default.
- **Hide Level Objects** is an experimental MISC visual option. It hides the regular and shader object layers while preserving and restoring their prior visibility.
- **Speedhack** is an experimental player option. It scales `GJBaseGameLayer::update` for the active PlayLayer, with persistent 0.5x, 0.75x, 1.0x, 1.25x, 1.5x, 2.0x and 3.0x settings. The multiplier is not applied to the editor or menus. Music pitch synchronization is not implemented yet.
- **Disable Shake** is an experimental gameplay option. Its toggle suppresses `GJBaseGameLayer::shakeCamera` calls.
- **No Mirror** is an experimental player option. It blocks `PlayLayer::toggleFlipped` calls while enabled; enable it before a level's mirror portal for predictable results.

## Feature count and verification

The catalogue now contains **120 entries**. System settings and profile/keybind services are separate from cheat catalogue entries. Experimental means that a code path and UI control exist; it does not mean that runtime behavior has been verified in Geometry Dash. The Windows CI confirms compilation and packaging only. Each feature still requires live-game testing before it can be marked stable.

## Build

Install the Geode CLI and a compatible Geode SDK, then run:

```bat
BUILD.bat
```

Or use the CLI directly:

```sh
geode build
```

For CI, push to GitHub or run **Actions → Build MyAI MegaHack → Run workflow**. The workflow uploads the generated `.geode` file as an artifact when the build succeeds.

## Install

Install the resulting `.geode` file through Geode's mod installation UI. Do not copy the source folder into the mods directory.

## Project layout

- `src/core` — module registry and core services
- `src/modules` — upcoming gameplay feature implementations
- `src/ui` — in-game menu components
- `src/hooks` — version-checked hooks (being expanded)
- `include` — shared public headers
- `resources` — UI assets
- `tests` — offline tests
- `.github/workflows` — CI build

## Trigger filters

The TRIGGERS category contains optional filters for SFX, song, item, object rotation, color, player-control, move, rotate, timer, event-link, keyframe, group, spawn-group, spawn-object, checkpoint, particle, gradient, shader, transform, area-effect, advanced-follow, audio-visualizer and background-art-follow handlers. These filters can disable required level mechanics and are off by default.

## Compatibility and status

A successful CI build confirms compilation and packaging, not runtime compatibility. The Experimental status will be raised only after checking the feature in Geometry Dash 2.2091. Hooks use Geode's supported APIs and version-specific bindings; no hard-coded game addresses, blind pointer dereferences, or external DLL injection are used.
