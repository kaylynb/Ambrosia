#include "deusex/game_state.h"
#include "deusex/known_logins.h"

#include <catch_amalgamated.hpp>

TEST_CASE("reading the datacube that gives away a door code makes that keypad's code known", "[gamepad]")
{
    dx::gamestate::restore({});
    CHECK(dx::knownlogins::knownAccounts("01_NYC_UNATCOIsland", "Keypad0").empty());
    dx::knownlogins::markRead("text:01_Datacube03");
    CHECK(dx::knownlogins::knownAccounts("01_NYC_UNATCOIsland", "Keypad0") == std::vector<std::string> { "" });
    // Map and machine names are matched whatever their case.
    CHECK_FALSE(dx::knownlogins::knownAccounts("01_nyc_unatcoisland", "keypad0").empty());
    dx::gamestate::restore({});
    CHECK(dx::knownlogins::knownAccounts("01_NYC_UNATCOIsland", "Keypad0").empty());
}

TEST_CASE("a conversation can give away a computer account", "[gamepad]")
{
    dx::gamestate::restore({});
    // Alex Jacobson's infolink about JC's office: "Login: JCD, password: bionicman."
    dx::knownlogins::markRead("con:DL_Office");
    CHECK(dx::knownlogins::knownAccounts("01_NYC_UNATCOHQ", "ComputerPersonal1") == std::vector<std::string> { "JCD" });
    dx::gamestate::restore({});
}

TEST_CASE("deduced computer logins autofill but deduced keypad codes do not", "[gamepad]")
{
    dx::gamestate::restore({});
    // Maggie's book recommendation deduces MCHOW/INSURGENT: text logins cannot be typed
    // with a controller, so this is autofilled.
    dx::knownlogins::markRead("text:06_Datacube21");
    auto credentials = dx::knownlogins::knownCredentials("06_HongKong_WanChai_Street", "ComputerSecurity0");
    REQUIRE(credentials.size() == 1);
    CHECK(credentials[0].account == "MCHOW");
    CHECK(credentials[0].expected == "INSURGENT");

    // Paul's note deduces the 4321 keypad code; keypad codes can be entered with a
    // controller, so it stays table-only for now.
    dx::knownlogins::markRead("text:02_Datacube07");
    CHECK_FALSE(dx::knownlogins::keypadKnown("02_NYC_Hotel", "Keypad0", "4321"));
    dx::gamestate::restore({});
}

TEST_CASE("keypad rows only count when their expected code matches the map", "[gamepad]")
{
    dx::gamestate::restore({});
    // The coolant datacube gives 2242: it matches the mapfix keypad, not the GOTY 9248 bug.
    dx::knownlogins::markRead("text:15_Datacube09");
    CHECK_FALSE(dx::knownlogins::keypadKnown("15_Area51_Page", "Keypad4", "9248"));
    CHECK(dx::knownlogins::keypadKnown("15_Area51_Page", "Keypad4", "2242"));
    dx::gamestate::restore({});

    // M07Briefing gives 55655: GOTY's Keypad0 has 55655; mapfix's Keypad0 has 45623 and its
    // new Keypad1 has 55655.
    dx::knownlogins::markRead("con:M07Briefing");
    CHECK(dx::knownlogins::keypadKnown("06_HongKong_MJ12lab", "Keypad0", "55655"));
    CHECK_FALSE(dx::knownlogins::keypadKnown("06_HongKong_MJ12lab", "Keypad0", "45623"));
    CHECK(dx::knownlogins::keypadKnown("06_HongKong_MJ12lab", "Keypad1", "55655"));
    dx::gamestate::restore({});
}

TEST_CASE("the game state comes back from its saved text", "[gamepad]")
{
    dx::gamestate::restore({});
    dx::gamestate::set("QuickSlots", "Up", "item:WeaponPistol");
    CHECK(dx::gamestate::add("Read", "text:01_datacube03"));
    CHECK_FALSE(dx::gamestate::add("Read", "text:01_datacube03"));
    std::string saved = dx::gamestate::save();
    dx::gamestate::restore({});
    CHECK_FALSE(dx::gamestate::has("Read", "text:01_datacube03"));
    dx::gamestate::restore(saved);
    CHECK(dx::gamestate::get("QuickSlots", "Up") == "item:WeaponPistol");
    CHECK(dx::gamestate::has("Read", "text:01_datacube03"));
    dx::gamestate::set("QuickSlots", "Up", "");
    CHECK_FALSE(dx::gamestate::has("QuickSlots", "Up"));
    dx::gamestate::restore({});
}
