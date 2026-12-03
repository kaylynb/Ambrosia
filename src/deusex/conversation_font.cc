#include "deusex/conversation_font.h"

#include "deusex/references.h"
#include "deusex/text_input.h"
#include "deusex/ui.h"
#include "engine/resources.h"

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
        struct Face {
            int scale = 0;
            deusex::HeldObject<UTexture> atlas;
            std::array<extension::SmoothGlyph, 256> glyphs {};
            std::array<bool, 256> present {};
        };

        // The rows a capital letter covers in the game's font, from the top of its cell.
        struct Capitals {
            int top = 0;
            int baseline = 0;
        };

        Capitals capitals(const UFont& font)
        {
            UTexture* texture = nullptr;
            const FontCharacter* cell = font.glyph('H', &texture);
            if (!cell) {
                return {};
            }
            Capitals rows { cell->height, 0 };
            if (texture && texture->format() == 0 && texture->decodable()) {
                const TextureMip& mip = texture->mips[0];
                int right = std::min(cell->u + cell->width, static_cast<int>(mip.width));
                int bottom = std::min(cell->v + cell->height, static_cast<int>(mip.height));
                for (int y = cell->v; y < bottom; y++) {
                    for (int x = cell->u; x < right; x++) {
                        // Palette entry 0 is the transparent one.
                        if (mip.data[static_cast<size_t>(y) * mip.width + static_cast<size_t>(x)] != 0) {
                            rows.top = std::min(rows.top, y - cell->v);
                            rows.baseline = y - cell->v + 1;
                        }
                    }
                }
            }
            if (rows.baseline <= rows.top) {
                rows = { cell->height / 5, cell->height * 4 / 5 };
            }
            return rows;
        }

        std::span<const unsigned char> fontFile(std::string_view name)
        {
            for (const auto& [stem, data] : assets::fonts()) {
                if (stem == name) {
                    return data;
                }
            }
            return {};
        }

        void build(Face& face, const UFont& font, std::string_view file, int scale)
        {
            face.scale = scale;
            face.atlas.object = nullptr;
            face.present.fill(false);
            std::span<const unsigned char> data = fontFile(file);
            stbtt_fontinfo info;
            if (data.empty() || !stbtt_InitFont(&info, data.data(), 0)) {
                return;
            }
            int left = 0;
            int bottom = 0;
            int right = 0;
            int top = 0;
            // Capitals as tall as the game's, on the same baseline, so lines keep their height.
            Capitals rows = capitals(font);
            if (!stbtt_GetCodepointBox(&info, 'H', &left, &bottom, &right, &top) || top <= 0) {
                return;
            }
            float size = static_cast<float>((rows.baseline - rows.top) * scale) / static_cast<float>(top);

            constexpr int atlasWidth = 1024;
            int x = 1;
            int y = 1;
            int rowHeight = 0;
            for (int character = 0x20; character < 256; character++) {
                int index = stbtt_FindGlyphIndex(&info, static_cast<int>(textinput::codePoint(static_cast<uint8_t>(character))));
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
                glyph = {};
                glyph.width = x1 - x0;
                glyph.height = y1 - y0;
                glyph.left = x0;
                glyph.top = rows.baseline * scale + y0;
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

            int atlasHeight = y + rowHeight + 1;
            std::vector<uint8_t> coverage(static_cast<size_t>(atlasWidth) * static_cast<size_t>(atlasHeight));
            for (int character = 0x20; character < 256; character++) {
                const extension::SmoothGlyph& glyph = face.glyphs[static_cast<size_t>(character)];
                if (face.present[static_cast<size_t>(character)] && glyph.width > 0 && glyph.height > 0) {
                    int index = stbtt_FindGlyphIndex(&info, static_cast<int>(textinput::codePoint(static_cast<uint8_t>(character))));
                    stbtt_MakeGlyphBitmap(&info, coverage.data() + static_cast<size_t>(glyph.v) * atlasWidth + static_cast<size_t>(glyph.u), glyph.width, glyph.height, atlasWidth, size, size, index);
                }
            }
            // White, to be tinted, with the coverage as alpha.
            std::vector<uint8_t> pixels(coverage.size() * 4, 255);
            for (size_t i = 0; i < coverage.size(); i++) {
                pixels[i * 4 + 3] = coverage[i];
            }
            face.atlas.object = ui::newTexture(static_cast<uint32_t>(atlasWidth), static_cast<uint32_t>(atlasHeight), std::move(pixels));
            for (extension::SmoothGlyph& glyph : face.glyphs) {
                glyph.texture = face.atlas.object;
            }
        }
    }

    const extension::SmoothGlyph* glyph(UObject* font, uint8_t character, int scale)
    {
        struct Replacement {
            const char* font;
            const char* file;
            Face face;
        };

        static std::array<Replacement, 4> replacements { {
            { "DeusExUI.FontConversation", "NimbusSansNarrow-Regular", {} },
            { "DeusExUI.FontConversationBold", "NimbusSansNarrow-Bold", {} },
            { "DeusExUI.FontConversationLarge", "NimbusSansNarrow-Regular", {} },
            { "DeusExUI.FontConversationLargeBold", "NimbusSansNarrow-Bold", {} },
        } };
        // Every character drawn comes here, so other fonts are told apart by name first.
        if (!font || !font->name.str().starts_with("FontConversation")) {
            return nullptr;
        }
        for (Replacement& replacement : replacements) {
            UFont* original = ui::font(replacement.font);
            if (!original || original != font) {
                continue;
            }
            Face& face = replacement.face;
            if (face.scale != scale || !face.atlas.object) {
                build(face, *original, replacement.file, scale);
            }
            return face.atlas.object && face.present[character] ? &face.glyphs[character] : nullptr;
        }
        return nullptr;
    }
}
