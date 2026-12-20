#pragma once

#include <SDL3/SDL.h>

// The screen shown at startup when the Deus Ex files are not found, where the player says where
// they are.
namespace dx::debugui {
    // Shows the screen in the window until the player gives a folder with the game in it
    // (config::chooseGameRoot), the files turn up where Ambrosia looks, or the player quits.
    // True when config::findGameRoot now finds the game. Needs the window's OpenGL context
    // current, and no ImGui started yet: it starts and stops its own. The window is left at the
    // size, and hidden or not, as it was.
    bool askForGameFolder(SDL_Window* window, SDL_GLContext context);
}
