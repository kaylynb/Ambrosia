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
