# Fallout 1 Mobile

**A touch-oriented Android version based on Fallout 1 Community Edition.** The controls, camera, and main screens are designed for landscape play. The mobile interface uses Community Edition's existing dialogue, combat, and game rules. The build uses data from your own copy of Fallout 1.

**Source version:** 1.0.3-mobile.16 (Android versionCode 16), including the fix for loading the `bos` save.

**Build targets:** ARM64 for phones and x86_64 for emulators.

[Build the APK](#build-the-apk) · [Features](#features) · [Known issues and limitations](#known-issues-and-limitations) · [License](#license)

~~~mermaid
flowchart LR
    S["Project source code"] --> B["Local build"]
    G["Your Fallout 1 installation"] --> B
    B --> A["APK for a phone or emulator"]
~~~

## Build the APK

You need an installed English copy of Fallout 1, Git, Python 3.10+, JDK 17, and the Android SDK with Platform 36, Build-Tools 36.0.0, CMake 3.22.1, and NDK 29.0.14206865. Clone the repository and run this command in PowerShell from the repository root.

~~~powershell
.\build-apk.ps1 -GameDir 'C:\Games\Fallout'
~~~

The script uses pinned dependency versions. See the [build guide](docs/build.md) for game directory requirements, APK output paths, and signing instructions.

The repository contains source code and build tools. The original game archives, voices, videos, localization files, APKs, and signing keys stay on your machine. The standard build generates the mobile panels locally using resources from your Fallout installation. To use a local export of the previously approved UI, pass its directory with `-UiExportDir`.

An APK must use the same signing key to update an existing installation. Verify the signature and back up your saves before installing a new local build. [Signing and update instructions](docs/build.md#updating-an-existing-installation)

## Features

| Area | What's available |
| --- | --- |
| **Controls and camera** | Tap the world to move or interact, drag to pan, and pinch to zoom. The camera resumes following the character when they move. Touch and hold to open a semicircle of available actions. |
| **HUD and combat** | See hit points, armor class, action points, ammunition, status effects, and the game log. Tap the weapon button to cycle modes. Hold it to use the item or reload the weapon. LOOK sends its result to the game log. |
| **Character and progression** | Select a preset character or create your own. View the character sheet, allocate skill points, and choose perks. |
| **Inventory and looting** | Inspect items, scroll the inventory, and touch and hold to drag items. ACTIONS opens over the inventory. Open nested containers, collect loot, switch between bodies, and use items on targets. |
| **Dialogue and barter** | Scroll dialogue, choose replies, review conversation history, and enter topics with ASK ABOUT. Barter shows item values and lets you choose quantities and transfer items between offers. |
| **Pip-Boy and maps** | View quests, automaps, and archives, and use the rest function. Town and world maps have larger entry markers and touch controls. |
| **Saves and settings** | Save and load through ten slots with previews, change settings, and return to the main menu. Button, timer, and item sounds come from the local game data. |

Aimed shots use the classic body-part picker with a mobile CANCEL button. Elevators use the classic floor selector.

### Interface screenshots

Captured in-game on Android test builds using the previously approved UI. Select a screenshot to view it at full size.

| World HUD | Inventory and item actions |
| --- | --- |
| [![Landscape HUD at the Vault 13 entrance](docs/screenshots/world-hud.png)](docs/screenshots/world-hud.png) | [![Item actions open over the inventory and equipment slots](docs/screenshots/inventory-actions.png)](docs/screenshots/inventory-actions.png) |

| Character progression | Dialogue |
| --- | --- |
| [![Level-up screen with skill points and perk selection](docs/screenshots/level-up.png)](docs/screenshots/level-up.png) | [![Conversation in Shady Sands with large reply buttons and a dialogue history control](docs/screenshots/dialogue.png)](docs/screenshots/dialogue.png) |

| Pip-Boy | Town map |
| --- | --- |
| [![Pip-Boy video archives with status and automap tabs](docs/screenshots/pip-boy.png)](docs/screenshots/pip-boy.png) | [![Shady Sands map with a touch entry marker and location shortcuts](docs/screenshots/town-map.png)](docs/screenshots/town-map.png) |

## Known issues and limitations

| Area | Details |
| --- | --- |
| **Russian localization** | RUSSIAN / 1C is currently disabled. Enabling it requires integrating the Russian resources and adding Cyrillic support to the mobile screens. |
| **Nested containers in barter** | BARTER transfers a container as a whole. You can inspect its contents in the inventory and loot screens. |
| **Orientation and input** | The interface uses direct touch in landscape orientation. Portrait layout and a virtual touchpad are unavailable. |
| **Keyboard and accessibility** | On-screen typing was tested in selected scenarios. Compatibility with different Android keyboards, TalkBack, and Switch Access still needs testing. |
| **Test coverage** | Testing only partially covered late-game locations, random encounters, and variations in stealing, weapons, and dialogue. An earlier build reduced frame drops in Junktown on the emulator. The improvement has yet to be measured on phones. |

In earlier x86_64 emulator builds, tests verified entry into the Glow elevator and a return to the main menu after a single confirmation. The `bos` save loaded into the game world after the save preview fix. The ARM64 APK passed the build, signing, and resource checks. It did not receive a full playthrough on a phone.

## v16 verification

Built ARM64 and x86_64 APKs using an installed English copy of Fallout 1. On an Android API 36 emulator, the build with locally generated UI assets opened the main menu and loaded a test save into the game world. v16 has yet to be tested on a physical phone.

## Reporting bugs

Include the APK version, device, Android version, steps to reproduce, and expected result. For a crash tied to a location or save, include the location, save slot name, and what you were doing when the game crashed. You can attach a crash log with personal information removed. [Issues](https://github.com/GureevVO/Fallout1-Mobile/issues)

## License

Fallout 1 Mobile modifies Fallout 1 Community Edition. The code is provided under the [Sustainable Use License](LICENSE.md). You supply the game data from your own copy of Fallout 1.
