#pragma once

#include "core/object.h"
#include "extension/extension.h"

#include <cstdint>

namespace dx::conversationfont {
    // Steps over the UI scale (settings::textSize).
    void setTextSize(int steps);

    // Whether that text is in Roboto instead of the game's fonts (settings::sharpFont).
    void setSharp(bool on);

    // Gives conversations the game's small font whatever the resolution, and sets the hooks
    // below. Once DeusEx's classes are loaded.
    void install();

    // For extension::setFontPixels: the size chosen for the fonts of conversations and of the
    // HUD's speech windows and selection label, and the UI scale for any other.
    int pixels(UObject* font, int uiScale);

    // For extension::setSmoothGlyphs: a character of those same fonts from Roboto, bold for the
    // names of speakers, with capitals as tall as the game's and on its baseline, so lines keep
    // their height. Null for any other font, for a character Roboto lacks and while sharp is off.
    const extension::SmoothGlyph* smoothGlyph(UObject* font, uint8_t character, int pixels);

    // For extension::setWindowFont: those parts of the HUD share their fonts with the rest of
    // it, so they get copies of them, which pixels can tell apart.
    UObject* windowFont(UObject* window, UObject* font);
}
