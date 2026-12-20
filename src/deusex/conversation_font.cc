#include "deusex/conversation_font.h"

#include "core/objects.h"
#include "deusex/references.h"
#include "deusex/script.h"
#include "deusex/text_input.h"
#include "deusex/ui.h"
#include "engine/resources.h"
#include "extension/windows.h"

#include <imstb_truetype.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace dx::assets {
    std::span<const std::pair<std::string_view, std::span<const unsigned char>>> fonts();
}

namespace dx::conversationfont {
    namespace {
        int textSize = 0;
        bool sharp = false;

        // A font of the HUD's speech windows and selection label, and their copy of it.
        struct OverlayFont {
            const char* path;
            deusex::HeldObject<UFont> copy;
        };

        std::array<OverlayFont, 2>& overlayFonts()
        {
            static std::array<OverlayFont, 2> fonts { { { "DeusExUI.FontMenuHeaders_DS", {} }, { "DeusExUI.FontMenuSmall_DS", {} } } };
            return fonts;
        }

        // The bars for a lock's strength, beside the label, have a width of their own and hold
        // text, so they grow with it.
        void sizeBars(UObject* label)
        {
            auto* width = script::field<float>(label, "barLength");
            auto* usual = script::field<float>(label->cls->defaultObject, "barLength");
            if (width && usual) {
                auto uiScale = static_cast<int>(extension::uiScale());
                *width = std::round(*usual * static_cast<float>(uiScale + textSize) / static_cast<float>(uiScale));
            }
        }
    }

    namespace {
        // Roboto in the place of one of the game's fonts, at the size it was last drawn.
        struct Face {
            const UFont* font = nullptr;
            int pixels = 0;
            deusex::HeldObject<UTexture> atlas;
            std::array<extension::SmoothGlyph, 256> glyphs {};
            std::array<bool, 256> present {};
        };

        // The rows a capital letter covers in the game's font, from the top of its cell, and
        // whether it has a shadow, a pixel down and right.
        struct Capitals {
            int top = 0;
            int baseline = 0;
            bool shadow = false;
        };

        Capitals capitals(const UFont& font)
        {
            UTexture* texture = nullptr;
            const FontCharacter* cell = font.glyph('H', &texture);
            if (!cell) {
                return {};
            }
            Capitals rows { cell->height, 0, false };
            if (texture && texture->format() == 0 && texture->decodable()) {
                const TextureMip& mip = texture->mips[0];
                std::vector<uint8_t> colors = texture->rgba(0);
                int right = std::min(cell->u + cell->width, static_cast<int>(mip.width));
                int bottom = std::min(cell->v + cell->height, static_cast<int>(mip.height));
                for (int y = cell->v; y < bottom; y++) {
                    for (int x = cell->u; x < right; x++) {
                        size_t texel = static_cast<size_t>(y) * mip.width + static_cast<size_t>(x);
                        // Palette entry 0 is the transparent one.
                        if (mip.data[texel] == 0) {
                            continue;
                        }
                        if (std::max({ colors[texel * 4], colors[texel * 4 + 1], colors[texel * 4 + 2] }) < 64) {
                            rows.shadow = true;
                            continue;
                        }
                        rows.top = std::min(rows.top, y - cell->v);
                        rows.baseline = y - cell->v + 1;
                    }
                }
            }
            if (rows.baseline <= rows.top) {
                rows = { cell->height / 5, cell->height * 4 / 5, false };
            }
            return rows;
        }

        std::span<const unsigned char> fontFile(std::string_view name)
        {
            auto files = assets::fonts();
            auto found = std::ranges::find(files, name, [](const auto& file) { return file.first; });
            return found == files.end() ? std::span<const unsigned char> {} : found->second;
        }

        void build(Face& face, const UFont& font, std::string_view file, int pixels)
        {
            face.font = &font;
            face.pixels = pixels;
            face.atlas.object = nullptr;
            face.glyphs.fill({});
            face.present.fill(false);
            std::span<const unsigned char> data = fontFile(file);
            stbtt_fontinfo info;
            int left = 0;
            int bottom = 0;
            int right = 0;
            int top = 0;
            if (data.empty() || !stbtt_InitFont(&info, data.data(), 0) || !stbtt_GetCodepointBox(&info, 'H', &left, &bottom, &right, &top) || top <= 0) {
                return;
            }
            Capitals rows = capitals(font);
            float size = static_cast<float>((rows.baseline - rows.top) * pixels) / static_cast<float>(top);
            int shadow = rows.shadow ? pixels : 0;
            auto indexOf = [&](int character) { return stbtt_FindGlyphIndex(&info, static_cast<int>(textinput::codePoint(static_cast<uint8_t>(character)))); };

            constexpr int atlasWidth = 1024;
            int x = 1;
            int y = 1;
            int rowHeight = 0;
            for (int character = 0x20; character < 256; character++) {
                int index = indexOf(character);
                if (index == 0) {
                    continue;
                }
                int advance = 0;
                int bearing = 0;
                stbtt_GetGlyphHMetrics(&info, index, &advance, &bearing);
                int x0 = 0;
                int y0 = 0;
                int x1 = 0;
                int y1 = 0;
                stbtt_GetGlyphBitmapBox(&info, index, size, size, &x0, &y0, &x1, &y1);
                extension::SmoothGlyph& glyph = face.glyphs[static_cast<size_t>(character)];
                bool drawn = x1 > x0 && y1 > y0;
                glyph.width = drawn ? x1 - x0 + shadow : 0;
                glyph.height = drawn ? y1 - y0 + shadow : 0;
                glyph.left = x0;
                glyph.top = rows.baseline * pixels + y0;
                glyph.advance = static_cast<int>(std::lround(static_cast<float>(advance) * size));
                if (x + glyph.width + 1 > atlasWidth) {
                    x = 1;
                    y += rowHeight + 1;
                    rowHeight = 0;
                }
                glyph.u = x;
                glyph.v = y;
                x += glyph.width + 1;
                rowHeight = std::max(rowHeight, glyph.height);
                face.present[static_cast<size_t>(character)] = true;
            }

            auto atlasHeight = static_cast<size_t>(y + rowHeight + 1);
            std::vector<uint8_t> coverage(atlasWidth * atlasHeight);
            for (int character = 0x20; character < 256; character++) {
                const extension::SmoothGlyph& glyph = face.glyphs[static_cast<size_t>(character)];
                if (glyph.width > 0) {
                    stbtt_MakeGlyphBitmap(&info, coverage.data() + static_cast<size_t>(glyph.v) * atlasWidth + static_cast<size_t>(glyph.u), glyph.width - shadow, glyph.height - shadow, atlasWidth, size, size, indexOf(character));
                }
            }
            // The letters white, to be tinted, over their shadows in black.
            std::vector<uint8_t> texels(coverage.size() * 4, 255);
            size_t behind = static_cast<size_t>(shadow) * (atlasWidth + 1);
            for (size_t i = 0; i < coverage.size(); i++) {
                int letter = coverage[i];
                int under = shadow > 0 && i >= behind ? coverage[i - behind] : 0;
                int alpha = letter + under * (255 - letter) / 255;
                auto shade = static_cast<uint8_t>(alpha > 0 ? letter * 255 / alpha : 255);
                texels[i * 4] = shade;
                texels[i * 4 + 1] = shade;
                texels[i * 4 + 2] = shade;
                texels[i * 4 + 3] = static_cast<uint8_t>(alpha);
            }
            face.atlas.object = ui::newTexture(static_cast<uint32_t>(atlasWidth), static_cast<uint32_t>(atlasHeight), std::move(texels));
            for (extension::SmoothGlyph& glyph : face.glyphs) {
                glyph.texture = face.atlas.object;
            }
        }
    }

    void setSharp(bool on)
    {
        sharp = on;
    }

    const extension::SmoothGlyph* smoothGlyph(UObject* font, uint8_t character, int pixels)
    {
        static std::array<Face, 4> faces;
        if (!sharp || !font) {
            return nullptr;
        }
        std::array<UObject*, 4> replaced { ui::font("DeusExUI.FontConversation"), ui::font("DeusExUI.FontConversationBold"), overlayFonts()[0].copy.object, overlayFonts()[1].copy.object };
        // The speakers' names, in conversations and over the game.
        constexpr std::array<bool, 4> bold { false, true, true, false };
        auto found = std::ranges::find(replaced, font);
        auto* original = cast<UFont>(font);
        if (found == replaced.end() || !original) {
            return nullptr;
        }
        auto index = static_cast<size_t>(found - replaced.begin());
        Face& face = faces[index];
        if (face.font != original || face.pixels != pixels || !face.atlas.object) {
            build(face, *original, bold[index] ? "Roboto-Bold" : "Roboto-Medium", pixels);
        }
        return face.atlas.object && face.present[character] ? &face.glyphs[character] : nullptr;
    }

    void setTextSize(int steps)
    {
        textSize = steps;
    }

    int pixels(UObject* font, int uiScale)
    {
        static const Name speech("FontConversation");
        static const Name speaker("FontConversationBold");
        if (font && (font->name == speech || font->name == speaker)) {
            return uiScale + std::max(textSize - 1, 0);
        }
        bool overlay = font && std::ranges::any_of(overlayFonts(), [&](const OverlayFont& entry) { return entry.copy.object == font; });
        return overlay ? uiScale + textSize : uiScale;
    }

    UObject* windowFont(UObject* window, UObject* font)
    {
        for (OverlayFont& overlay : overlayFonts()) {
            UFont* original = ui::font(overlay.path);
            if (!font || original != font) {
                continue;
            }
            for (auto* above = cast<extension::UWindow>(window); above; above = above->parent()) {
                bool label = script::isA(above, "FrobDisplayWindow");
                if (label) {
                    sizeBars(above);
                } else if (!script::isA(above, "HUDConWindowFirst") && !script::isA(above, "HUDBarkDisplay")) {
                    continue;
                }
                if (!overlay.copy.object) {
                    auto* copy = cast<UFont>(objects::newObject(objects::intrinsicClass(Name("Font")), objects::packageObject(Name("Transient")), Name(), RF_Public | RF_Transient));
                    copy->pages = original->pages;
                    copy->charactersPerPage = original->charactersPerPage;
                    overlay.copy.object = copy;
                }
                return overlay.copy.object;
            }
            break;
        }
        return font;
    }

    void install()
    {
        extension::setFontPixels(pixels);
        extension::setSmoothGlyphs(smoothGlyph);
        extension::setWindowFont(windowFont);
        // ConPlay is spawned for each conversation, and picks between two fonts by resolution:
        // both are the small one, which is drawn at the size the player chose.
        UClass* cls = objects::findClass("DeusEx.ConPlay");
        for (int i = 0; cls && i < 2; i++) {
            if (auto* speech = script::field<UObject*>(cls->defaultObject, "ConversationSpeechFonts", i)) {
                *speech = ui::font("DeusExUI.FontConversation");
            }
            if (auto* name = script::field<UObject*>(cls->defaultObject, "ConversationNameFonts", i)) {
                *name = ui::font("DeusExUI.FontConversationBold");
            }
        }
    }
}
