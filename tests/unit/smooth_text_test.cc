#include "deusex/smooth_text.h"
#include "deusex/startup.h"
#include "deusex/ui.h"
#include "engine/resources.h"
#include "test_paths.h"

#include <catch_amalgamated.hpp>

#include <cstdint>

TEST_CASE("smooth conversation text keeps to the game's lines at each UI scale", "[data]")
{
    dx::engine::initialize(dx::test::gameData());
    for (const char* path : { "DeusExUI.FontConversationLarge", "DeusExUI.FontConversationLargeBold" }) {
        dx::UFont* font = dx::ui::font(path);
        REQUIRE(font);
        for (int scale : { 1, 2, 3, 4 }) {
            INFO(path << " at " << scale << "x");
            int cell = font->glyph('H', nullptr)->height * scale;
            const dx::extension::SmoothGlyph* capital = dx::smoothtext::glyph(font, 'H', scale);
            REQUIRE(capital);
            CHECK(capital->texture);
            CHECK(capital->top >= 0);
            for (int character = 0x21; character < 0x7f; character++) {
                const dx::extension::SmoothGlyph* glyph = dx::smoothtext::glyph(font, static_cast<uint8_t>(character), scale);
                INFO("character " << character);
                REQUIRE(glyph);
                CHECK(glyph->advance > 0);
                CHECK(glyph->width > 0);
                // Nothing reaches the next line, give or take the edge's antialiasing.
                CHECK(glyph->top >= -1);
                CHECK(glyph->top + glyph->height <= cell + scale);
            }
            // A space moves the pen and draws nothing.
            const dx::extension::SmoothGlyph* space = dx::smoothtext::glyph(font, ' ', scale);
            REQUIRE(space);
            CHECK(space->advance > 0);
            CHECK(space->width == 0);
        }
    }
    CHECK_FALSE(dx::smoothtext::glyph(dx::ui::font("DeusExUI.FontMenuSmall"), 'H', 3));
    CHECK_FALSE(dx::smoothtext::glyph(nullptr, 'H', 3));
}
