#pragma once

#include "core/object.h"

namespace dx::conversationfont {
    // Steps over the UI scale (settings::textSize).
    void setTextSize(int steps);

    // Gives conversations the game's small font whatever the resolution, and sets the hooks
    // below. Once DeusEx's classes are loaded.
    void install();

    // For extension::setFontPixels: the size chosen for the fonts of conversations and of the
    // HUD's speech windows and selection label, and the UI scale for any other.
    int pixels(UObject* font, int uiScale);

    // For extension::setWindowFont: those parts of the HUD share their fonts with the rest of
    // it, so they get copies of them, which pixels can tell apart.
    UObject* windowFont(UObject* window, UObject* font);
}
