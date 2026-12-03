#pragma once

#include "extension/extension.h"

#include <cstdint>

namespace dx::conversationfont {
    // The game's conversation fonts drawn from Nimbus Sans Narrow at the framebuffer's own
    // resolution, for extension::setSmoothGlyphs. Null for any other font and for characters
    // Nimbus lacks, which keep the game's pixels.
    const extension::SmoothGlyph* glyph(UObject* font, uint8_t character, int scale);
}
