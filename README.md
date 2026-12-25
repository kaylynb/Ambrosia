# Ambrosia

<img src="assets/icon/ambrosia/64.png" alt="">

An open-source reimplementation of the Deus Ex engine and UnrealEd. It runs
the original game's UnrealScript bytecode from the shipped `.u` packages on a
new C++ engine built on SDL3 and OpenGL 3.3.

Ambrosia is a fork of [OpenDE](https://github.com/jarmitage99/OpenDE) by
jarmitage99.

The original game data is required and is not included.

[BUILD.md](BUILD.md) describes building and testing on Windows and Linux.

## Features

- Modern resolution support with UI scaling and borderless fullscreen.
- Ultrawide support with Hor+ field of view.
- [Extensive gamepad support](#gamepads). Gamepad UI, remappable controls, gyro support.
- [Conversation UI improvements](#conversation-text). Adjustable text size and font, centered, and overflow scrolling.
- 3D headphone audio (HRTF) on 64-bit Windows and Linux.
- Many effects are no longer tied to framerate ([texture animations, flickering lights, electrical arcs, etc.](#frame-timing)).
- [Tasteful graphics improvements](#graphics-enhancements). Easy to revert all to original look.
- [A bunch of fixes](#other-fixes).

## Game Data

You will need a copy of Deus Ex as this project does not contain any original game data.

Game data is searched for in this order:
- `DEUSEX_GAME_DATA` environment variable.
- The folder you chose when Ambrosia last asked for it (see below).
- `game-data` directory next to executable.
- Windows: `%LOCALAPPDATA%\Ambrosia\game-data`, then `%PROGRAMDATA%\Ambrosia\game-data`
- Linux: `$XDG_DATA_HOME/ambrosia/game-data` (`~/.local/share/ambrosia/game-data` when
  unset), then `ambrosia/game-data` in each folder of `$XDG_DATA_DIRS`.
  (`/usr/local/share` and `/usr/share` when unset).
- Deus Ex in each Steam library (`steamapps/common/Deus Ex`).

If it isn't in any of these, Ambrosia asks for your Deus Ex folder when it starts and remembers
it in `Ambrosia.ini`, next to your other settings.

The game data directory is never modified by Ambrosia.

### Deus Ex Versions & Mods

I have only tested on the GOTY Steam release.
Only partial and spot checks; not an entire playthrough.

I've also tested with the following mods:

- [DXM's Deus Ex Maps Patch](https://www.dxm.be/navigator.php?lang=en&content=202)
- [Confix/LDDP](https://www.moddb.com/mods/confix)

Mods that are purely data and UnrealScript should work without any modifications.

I have not tried Revision or GMDX, and they probably don't work due to some dll changes they ship that inject additional behavior into the original native code. I plan on adding compatibility.

## Settings and saves

Controls, settings and saves live in `$XDG_DATA_HOME/ambrosia` when that is set, and otherwise in
`%LOCALAPPDATA%\Ambrosia` on Windows and `~/.local/share/ambrosia` on Linux.

## Gamepads

Gamepad options are in **Settings -> Gamepad**:
- Button prompts (Xbox, PlayStation, Switch). Defaults to auto detect.
- Auto pause on disconnect.
- Aim Assist.
- Remapping on the Controller Bindings screen.
- Quickslots mapped to d-pad.
- Radial menus to select items and augs, change ammo, and configure quickslots.
- Full UI support, including menus, inventory, cameras, notes, etc.
- Added autosort and weapon mod installation confirmation to inventory.
- Gyro controls: player or local gyro space & flick stick configurable.

<img src="docs/images/radial-menu.webp" alt="The belt's radial menu, with the d-pad quickslots in the corner">

<img src="docs/images/controller-layout.webp" alt="The Controller Layout screen, showing what each button does">

## Computers and keypads

Known logins and codes are tracked and can be autofilled at login screens or keypads.

> [!NOTE]
> This is not completely finished yet. The game doesn't track *where* each login/code is learned and so requires manual work to match datacubes/conversations/etc to known logins/codes. This is the only remaining area that prevents 100% controller support. This also means that mods cannot be automatically supported with this feature.

<img src="docs/images/autologin.webp" alt="A login screen with an Autologin button"> <img src="docs/images/keypad.webp" alt="A keypad with a button that enters the known code">

## Conversation text

Conversation text scales with UI and can also be adjusted independently. The original bitmap font can also be replaced with a sharper font for readability. It also stays centered for shorter lines and scrolls text and response selection if it doesn't fit on-screen.

<img src="docs/images/conversation-text.webp" alt="The same conversation at its original size, at X-Large, and at X-Large with the sharp font">

## Graphics Enhancements

**Settings -> Graphics**.

Enabled by default:
- Anisotropic filtering.
- Trilinear filtering.
- Increased detail texture distance.
- Smoothed lightmap shadow edges.
- Ambient Occlusion on dynamic objects and characters.
- Beam flashlight

MSAA and FXAA are also available.

### Flashlight

The original flashlight only lights around you and a spot in the distance where you are aiming. The updated "beam" look lights *roughly* the same area but also the area in-between. AI only reacts to the original light locations.

<img src="docs/images/flashlight.webp" alt="The same dark room lit by the original flashlight, then by the beam">

## Frame timing

In the original, many effects run faster the higher the framerate is. Ambrosia
runs them at a steady rate. This also "restores" a number of effects that aren't even visible at high framerates, and should help reduce the number of irritating strobing effects.

<img src="docs/images/frame-timing-water.webp" alt="Liberty Island's water at 144 fps, moving faster in the original than in Ambrosia">

## Enhancement Goals

The goal is to *not* do significant graphical or gameplay changes, but to
create a stable modern version of Deus Ex with full gamepad support and
optional enhancements where they make sense.

For example, the automatic login and keypad entry is done to support
playing with a controller and reduce the need to use a keyboard. The HRTF audio
enhances the audio and improves directionality/awareness without changing the
style of the original mixer.

Anisotropic filtering, smoother lightmap sampling, & ambient occlusion are subtle
improvements that don't change the artistic style.

Bug fixes are mostly around stability and comfort. Bugs aren't kept just
because they are used in speedruns, but they also aren't being fixed merely
because they are exploits. Some probably do still work like super jump & grenade
climbing. Some like save/load exploits probably don't work due to bugfixes
around level transition memory leaks.

Some fixes require deviation from the original in ways that possibly change the
"artistic intent". For example: texture animation speed, and the rate at which
lights flicker, which don't have a "canonical" look due to being dependent on framerate.
In these cases, for example, I based the timing on a combination of ~30FPS and 
photosensitivity guidelines.

## Other Fixes

- Work towards eliminating memory leaks. Both from upstream OpenDE and Deus Ex.
- A bunch of stability fixes and work on safer resource lifetime management.
- Character controller fixes: swimming and climbing ladders should behave
  identically to Deus Ex.
- Upgrade to SDL3, mostly to allow modern controller support.

### Experimental Stuff
- Switch build. Very low performance. Very wip. To be playable at 60fps will
  need some challenging multithreading changes in the engine.
- Raytraced audio. Needs a lot of work. Deus Ex actually carries material type
  with each of its surfaces so mapping to Steam Audio materials is actually
  pretty straightforward. Unlike HRTF it does *significantly* change the
  artistic direction of the audio. Most notably makes cameras much harder to
  hear. Still has quite a few issues I haven't had the time to work on.

## DentEd
<img src="assets/icon/dented/64.png" alt=""> 

DentEd is Ambrosia's level editor. It opens a game map by name or a `.dx` file
and edits it with the engine's own renderer.

<img src="docs/images/dented.webp" alt="DentEd with a Hong Kong street open">

## License

Ambrosia is licensed under the [GNU Affero General Public License](LICENSE).

Original code from fork base is licensed under the original [MIT License](#LICENSE-MIT)

## Credits

The controller button prompts are Input Prompts (version 1.5) by
[Kenney](https://www.kenney.nl), released under
[CC0](http://creativecommons.org/publicdomain/zero/1.0/): the Xbox Series,
PlayStation Series and Nintendo Switch sets, with the Steam Deck L4/L5/R4/R5
glyphs for the back paddles. See `assets/gamepad/prompts/LICENSE-kenney.txt`.

The editor uses the fonts embedded in Dear ImGui:
[ProggyClean](https://github.com/bluescan/proggyfonts) by Tristan Grimmer and
[ProggyForever](https://github.com/ocornut/proggyforever) by Disco Hello and
Tristan Grimmer, both under the MIT License. The game's own text uses the
fonts in the Deus Ex data.

Vendored libraries, each under its own license in `vendor/`:
[SDL](https://www.libsdl.org) (zlib),
[Dear ImGui](https://github.com/ocornut/imgui) (MIT),
[ImPlot](https://github.com/epezent/implot) (MIT),
[ImGuizmo](https://github.com/CedricGuillemet/ImGuizmo) (MIT),
[stb_image](https://github.com/nothings/stb) (MIT or public domain),
a subset of [Tabler Icons](https://tabler.io/icons) (MIT),
[miniaudio](https://miniaud.io) (public domain or MIT-0),
[glad](https://github.com/Dav1dde/glad) (generated loader, CC0 or WTFPL, with
Khronos headers under Apache 2.0) and
[Catch2](https://github.com/catchorg/Catch2) (Boost Software License, tests only).
[Steam Audio](https://valvesoftware.github.io/steam-audio/) (Apache 2.0) is
downloaded at configure time for the HRTF mode.
