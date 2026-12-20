#include "deusex/conversation_font.h"
#include "deusex/startup.h"
#include "deusex/ui.h"
#include "engine/resources.h"
#include "fixtures.h"
#include "test_paths.h"

#include <catch_amalgamated.hpp>

TEST_CASE("conversation text is a step smaller than the text size chosen, and never under the UI scale", "[data]")
{
    dx::engine::initialize(dx::test::gameData());
    dx::test::atTestEnd([] { dx::conversationfont::setTextSize(0); });
    for (const char* path : { "DeusExUI.FontConversation", "DeusExUI.FontConversationBold" }) {
        INFO(path);
        dx::UObject* font = dx::ui::font(path);
        for (int steps : { 0, 1 }) {
            dx::conversationfont::setTextSize(steps);
            CHECK(dx::conversationfont::pixels(font, 2) == 2);
        }
        dx::conversationfont::setTextSize(3);
        CHECK(dx::conversationfont::pixels(font, 1) == 3);
        CHECK(dx::conversationfont::pixels(font, 4) == 6);
    }
    // The credits' font, and the HUD's outside its speech windows.
    for (const char* path : { "DeusExUI.FontConversationLarge", "DeusExUI.FontMenuSmall_DS" }) {
        INFO(path);
        CHECK(dx::conversationfont::pixels(dx::ui::font(path), 3) == 3);
    }
    CHECK(dx::conversationfont::pixels(nullptr, 3) == 3);
}

TEST_CASE("the sharp font keeps to the game's lines at each size, and is off unless chosen", "[data]")
{
    dx::engine::initialize(dx::test::gameData());
    dx::test::atTestEnd([] { dx::conversationfont::setSharp(false); });
    dx::UFont* speech = dx::ui::font("DeusExUI.FontConversation");
    REQUIRE(speech);
    CHECK_FALSE(dx::conversationfont::smoothGlyph(speech, 'H', 2));
    dx::conversationfont::setSharp(true);
    for (const char* path : { "DeusExUI.FontConversation", "DeusExUI.FontConversationBold" }) {
        dx::UFont* font = dx::ui::font(path);
        REQUIRE(font);
        for (int pixels : { 1, 2, 3, 4, 6 }) {
            INFO(path << " at " << pixels << " pixels");
            int cell = font->glyph('H', nullptr)->height * pixels;
            for (int character = 0x21; character < 0x7f; character++) {
                const dx::extension::SmoothGlyph* glyph = dx::conversationfont::smoothGlyph(font, static_cast<uint8_t>(character), pixels);
                INFO("character " << character);
                REQUIRE(glyph);
                CHECK(glyph->texture);
                CHECK(glyph->advance > 0);
                CHECK(glyph->width > 0);
                // Nothing reaches the next line, give or take the edge's antialiasing.
                CHECK(glyph->top >= -pixels);
                CHECK(glyph->top + glyph->height <= cell + pixels);
            }
            // A space moves the pen and draws nothing.
            const dx::extension::SmoothGlyph* space = dx::conversationfont::smoothGlyph(font, ' ', pixels);
            REQUIRE(space);
            CHECK(space->advance > 0);
            CHECK(space->width == 0);
        }
    }
    // The credits' font and the rest of the HUD's and menus' keep the game's.
    for (const char* path : { "DeusExUI.FontConversationLarge", "DeusExUI.FontMenuSmall_DS" }) {
        INFO(path);
        CHECK_FALSE(dx::conversationfont::smoothGlyph(dx::ui::font(path), 'H', 3));
    }
    CHECK_FALSE(dx::conversationfont::smoothGlyph(nullptr, 'H', 3));
}
