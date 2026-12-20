#include "core/config.h"
#include "test_paths.h"
#include "core/objects.h"
#include "core/vm.h"
#include "deusex/hud.h"
#include "deusex/gamepad_layout.h"
#include "deusex/glyphs.h"
#include "deusex/pad_bindings.h"
#include "deusex/script.h"
#include "deusex/startup.h"
#include "engine/console.h"
#include "engine/gamepad.h"
#include "engine/input.h"
#include "engine/resources.h"
#include "engine/props_engine.h"
#include "engine/world.h"
#include "extension/extension.h"
#include "game/gamepad_input.h"
#include "layout_row.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <utility>
#include <vector>

namespace {
    // The console command an action runs.
    std::string commandOf(dx::gamepad::Action action)
    {
        return dx::gamepad::mapping(action).command;
    }

    SDL_JoystickID attachPad(Uint16 vendor = 0, Uint16 product = 0)
    {
        SDL_VirtualJoystickDesc description {};
        description.version = sizeof(description);
        description.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        description.vendor_id = vendor;
        description.product_id = product;
        description.naxes = SDL_GAMEPAD_AXIS_COUNT;
        description.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        return SDL_AttachVirtualJoystick(&description);
    }

    void padEvent(dx::game::GamepadInput& pad, Uint32 type, SDL_JoystickID id, int which = 0, int16_t value = 0)
    {
        SDL_Event event {};
        event.type = type;
        if (type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
            event.gbutton.which = id;
            event.gbutton.button = static_cast<uint8_t>(which);
        } else if (type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
            event.gaxis.which = id;
            event.gaxis.axis = static_cast<uint8_t>(which);
            event.gaxis.value = value;
        } else {
            event.gdevice.which = id;
        }
        pad.handleEvent(event);
    }
}

TEST_CASE("sticks ignore the dead zone and rescale the rest of their travel", "[gamepad]")
{
    dx::gamepad::Stick inside = dx::gamepad::shapeStick(0.1f, 0.1f, 0.2f, 1.0f);
    CHECK(inside.x == 0.0f);
    CHECK(inside.y == 0.0f);
    dx::gamepad::Stick full = dx::gamepad::shapeStick(0.0f, -1.0f, 0.2f, 1.0f);
    CHECK(full.x == 0.0f);
    CHECK(full.y == Catch::Approx(-1.0f));
    dx::gamepad::Stick halfway = dx::gamepad::shapeStick(0.6f, 0.0f, 0.2f, 1.0f);
    CHECK(halfway.x == Catch::Approx(0.5f));
    dx::gamepad::Stick curved = dx::gamepad::shapeStick(0.6f, 0.0f, 0.2f, 2.0f);
    CHECK(curved.x == Catch::Approx(0.25f));
}

TEST_CASE("sticks keep their direction and clamp diagonals to unit length", "[gamepad]")
{
    dx::gamepad::Stick corner = dx::gamepad::shapeStick(1.0f, 1.0f, 0.15f, 2.0f);
    CHECK(std::sqrt(corner.x * corner.x + corner.y * corner.y) == Catch::Approx(1.0f));
    CHECK(corner.x == Catch::Approx(corner.y));
}

TEST_CASE("a stick counts as all the way out past its outer zone", "[gamepad]")
{
    dx::gamepad::Stick outer = dx::gamepad::shapeStick(0.9f, 0.0f, 0.1f, 1.0f, 0.9f);
    CHECK(outer.x == Catch::Approx(1.0f));
    dx::gamepad::Stick halfway = dx::gamepad::shapeStick(0.5f, 0.0f, 0.1f, 1.0f, 0.9f);
    CHECK(halfway.x == Catch::Approx(0.5f));
    // A dead zone reaching the outer zone leaves nothing.
    CHECK(dx::gamepad::shapeStick(0.95f, 0.0f, 0.9f, 1.0f, 0.9f).x == 0.0f);
}

TEST_CASE("flick stick turns to face the way the stick points, then follows it about the rim", "[gamepad]")
{
    constexpr float pi = 3.14159265f;
    dx::gamepad::FlickStick flick;
    // Below the rim it does nothing.
    CHECK(flick.update(0.5f, 0.0f, 0.01f) == 0.0f);
    // Pushed right, it turns a quarter turn right over flickSeconds, starting at once.
    float turned = flick.update(1.0f, 0.0f, 0.01f);
    CHECK(turned > 0.0f);
    for (int i = 0; i < 20; i++) {
        turned += flick.update(1.0f, 0.0f, 0.01f);
    }
    CHECK(turned == Catch::Approx(pi * 0.5f).margin(1e-4));
    // Turning the stick on to straight down turns as far again, paid out evenly, all of it
    // once the stick has stopped a moment.
    float rotated = 0;
    for (int i = 1; i <= 10; i++) {
        float angle = pi * 0.5f + pi * 0.5f * static_cast<float>(i) / 10.0f;
        rotated += flick.update(std::sin(angle), -std::cos(angle), 0.01f);
    }
    CHECK(rotated > pi * 0.4f);
    for (int i = 0; i < 20; i++) {
        rotated += flick.update(0.0f, 1.0f, 0.01f);
    }
    CHECK(rotated == Catch::Approx(pi * 0.5f).margin(1e-4));
    // Let go, then a push behind flicks round by half a turn, either way.
    flick.update(0.0f, 0.0f, 0.01f);
    float behind = 0;
    for (int i = 0; i < 20; i++) {
        behind += flick.update(0.0f, 1.0f, 0.01f);
    }
    CHECK(std::abs(behind) == Catch::Approx(pi).margin(1e-4));
}

TEST_CASE("a steady turn about the rim turns the view evenly however the stick's reports fall on frames", "[gamepad]")
{
    constexpr float pi = 3.14159265f;

    // A full turn a second, the stick reported at one rate and read at another: at 144 frames
    // a second and 125 reports some frames see no new report, at 60 frames and 250 reports
    // each frame sees several.
    struct Rates {
        float frames;
        float reports;
    };

    for (Rates rates : { Rates { 144, 125 }, Rates { 60, 250 }, Rates { 240, 66 }, Rates { 165, 1000 } }) {
        dx::gamepad::FlickStick flick;
        const float frame = 1.0f / rates.frames;
        const float report = 1.0f / rates.reports;
        // Settled at the top of the rim.
        for (int i = 0; i < 20; i++) {
            flick.update(0.0f, -1.0f, frame);
        }
        int frames = static_cast<int>(rates.frames) * 2;
        float clock = 0;
        float perFrame = 2.0f * pi * frame;
        for (int i = 0; i < frames; i++) {
            clock += frame;
            float angle = 2.0f * pi * std::floor(clock / report) * report;
            float step = flick.update(std::sin(angle), -std::cos(angle), frame);
            // Once it has settled, after a second, no frame turns much more or less than a
            // frame's worth: within a tenth of it, or where frames see several reports each,
            // within the one report a frame's reading may fall short or past.
            if (i >= frames / 2) {
                INFO(rates.frames << " frames and " << rates.reports << " reports a second, frame " << i);
                CHECK(std::abs(step - perFrame) <= std::max(perFrame * 0.1f, 2.0f * pi * report * 1.01f));
            }
        }
    }
}

TEST_CASE("crossing the back of the rim turns the short way", "[gamepad]")
{
    constexpr float pi = 3.14159265f;
    dx::gamepad::FlickStick flick;
    // Just left of straight down, settled.
    for (int i = 0; i < 20; i++) {
        flick.update(-0.05f, 1.0f, 0.01f);
    }
    // Just right of it: a small turn, not nearly a whole one.
    float step = flick.update(0.05f, 1.0f, 0.01f);
    CHECK(std::abs(step) < pi * 0.1f);
}

TEST_CASE("the Look stick's turn speeds up while it is held at the rim", "[gamepad]")
{
    dx::gamepad::TurnBoost boost;
    // Short of the rim there is none, however long it is held.
    for (int i = 0; i < 60; i++) {
        CHECK(boost.update(0.9f, 1.0f / 60.0f) == 0.0f);
    }
    // At the rim it eases in over rampSeconds, never backwards, and then stays.
    float last = 0;
    float halfway = 0;
    int frames = static_cast<int>(dx::gamepad::TurnBoost::rampSeconds * 60.0f) + 2;
    for (int i = 0; i < frames; i++) {
        float now = boost.update(1.0f, 1.0f / 60.0f);
        CHECK(now >= last);
        last = now;
        if (i == frames / 2 - 1) {
            halfway = now;
        }
    }
    CHECK(halfway > 0.2f);
    CHECK(halfway < 0.8f);
    CHECK(last == 1.0f);
    CHECK(boost.update(1.0f, 1.0f) == 1.0f);
    // A stick that wavers just inside the rim keeps it; one that comes off loses it at once,
    // and has to ramp again.
    CHECK(boost.update(0.92f, 1.0f / 60.0f) == 1.0f);
    CHECK(boost.update(0.85f, 1.0f / 60.0f) == 0.0f);
    CHECK(boost.update(0.92f, 1.0f / 60.0f) == 0.0f);
    float again = boost.update(1.0f, 1.0f / 60.0f);
    CHECK(again > 0.0f);
    CHECK(again < 0.1f);
    // A stalled frame's time counts for nothing going backwards.
    CHECK(boost.update(1.0f, -1.0f) == again);
    boost.reset();
    CHECK(boost.update(0.0f, 0.1f) == 0.0f);
}

TEST_CASE("the remapping layout reads the ini's button names", "[gamepad]")
{
    using namespace dx::gamepad;
    std::vector<std::string> values(ButtonCount);
    values[A] = "Y";
    values[Y] = "a";
    values[X] = "none";
    values[B] = "nonsense";
    values[RightPaddle1] = "lb";
    Layout layout = parseLayout(values);
    CHECK(layout[A] == Y);
    CHECK(layout[Y] == A);
    CHECK(layout[X] == ButtonCount);
    CHECK(layout[B] == B);
    CHECK(layout[RightPaddle1] == LeftShoulder);
    CHECK(layout[LeftPaddle1] == LeftPaddle1);
    CHECK(buttonName(RightPaddle2) == std::string("r5"));
    CHECK(buttonFromName("l5") == LeftPaddle2);
    CHECK(fromSdl(SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, false) == LeftPaddle1);
}

TEST_CASE("the back paddles hold gyro aiming off and nothing else", "[gamepad]")
{
    using namespace dx::gamepad;
    dx::actions::Router router;
    router.push(context(Set::Play), dx::actions::Grip::Binds);
    for (Button paddle : { RightPaddle1, LeftPaddle1, RightPaddle2, LeftPaddle2 }) {
        CHECK(triggers(Action::GyroOff, paddle));
        CHECK(glyphName(paddle) != nullptr);
        dx::actions::Press press = router.pressed(dx::actions::padButton(paddle));
        REQUIRE(press.hits.size() == 1);
        CHECK(performs(press, Action::GyroOff));
        CHECK(press.hits[0].binding.how == dx::actions::How::Hold);
        CHECK_FALSE(press.hits[0].binding.shown);
    }
}

TEST_CASE("an old layout's roles become the play actions' bindings, and menus keep their own", "[gamepad]")
{
    using namespace dx::gamepad;
    std::vector<std::string> values(ButtonCount);
    values[A] = "y";
    values[Y] = "a";
    values[RightPaddle1] = "x";
    values[X] = "none";
    std::vector<std::string> problems;
    applyLayout(parseLayout(values), problems);
    CHECK(problems.empty());
    // Jump was Y's role, now on A; Interact A's, now on Y.
    CHECK(shownControl(Action::Jump).button == A);
    CHECK(shownControl(Action::Interact).button == Y);
    CHECK(triggers(Action::Jump, A));
    CHECK_FALSE(triggers(Action::Jump, Y));
    // The radial's use went with A's role as well.
    CHECK(triggers(Action::RadialUse, Y));
    // Reload and its long press were X's role, now only on a paddle, which no longer holds the
    // gyro off.
    CHECK(shownControl(Action::Reload).button == RightPaddle1);
    CHECK(longPressOn(RightPaddle1) == Action::PutAway);
    CHECK_FALSE(longPressOn(X).has_value());
    CHECK_FALSE(triggers(Action::GyroOff, RightPaddle1));
    CHECK(triggers(Action::GyroOff, LeftPaddle1));
    CHECK(dx::actions::text(entry(Action::Reload).bindings()) == "pad:r4");
    CHECK(dx::actions::text(entry(Action::PutAway).bindings()) == "pad:r4 long 0.35");
    // Menus are not remapped.
    CHECK(shownControl(Action::MenuSelect).button == A);
    CHECK_FALSE(entry(Action::MenuSelect).rebound());

    // The d-pad's directions are bound together, so a role of theirs is left and named.
    values[DPadUp] = "lb";
    values[LeftPaddle2] = "down";
    applyLayout(parseLayout(values), problems);
    CHECK(problems.size() == 2);
    CHECK(triggers(Action::QuickSlots, DPadUp));
    CHECK_FALSE(triggers(Action::BeltRadial, DPadUp));

    problems.clear();
    applyLayout(defaultLayout(), problems);
    CHECK(problems.empty());
    CHECK(shownControl(Action::Jump).button == Y);
    for (dx::actions::Context* each : contexts()) {
        for (const dx::actions::Action& action : each->actions()) {
            INFO(action.id);
            CHECK_FALSE(action.rebound());
        }
    }
}

TEST_CASE("a button pressed for an action is taken from the action that had it", "[gamepad]")
{
    using namespace dx::gamepad;
    auto unbound = [] {
        for (dx::actions::Context* each : contexts()) {
            for (const dx::actions::Action& action : each->actions()) {
                INFO(action.id);
                CHECK_FALSE(action.rebound());
            }
        }
    };
    auto words = [](Action action) { return dx::actions::text(entry(action).bindings()); };
    resetBindings();
    CHECK(rebindable(Action::Jump));
    CHECK(rebindable(Action::GyroOff));
    CHECK(rebindable(Action::SwitchAmmo));
    CHECK_FALSE(rebindable(Action::Move));
    CHECK_FALSE(rebindable(Action::QuickSlots));
    CHECK_FALSE(rebindable(Action::MenuSelect));

    // Reload goes to Y and Jump, which had it, is left with no button. X's long press is
    // another action and stays, as does the radial's use of X, which is another context's.
    std::optional<Action> lost;
    CHECK(rebind(Action::Reload, Y, std::nullopt, &lost) == Rebound::Done);
    CHECK(lost == Action::Jump);
    CHECK(button(Action::Reload) == Y);
    CHECK(button(Action::Jump) == ButtonCount);
    CHECK(words(Action::Jump) == "none");
    CHECK(control(Action::PutAway).button == X);
    CHECK(control(Action::PutAway).input == Input::LongPress);
    CHECK(button(Action::SwitchAmmo) == X);
    CHECK_FALSE(entry(Action::SwitchAmmo).rebound());
    CHECK(rebind(Action::Reload, Y) == Rebound::Same);
    CHECK(rebind(Action::Reload, DPadUp) == Rebound::DPad);
    CHECK(rebind(Action::Move, A) == Rebound::NotRebindable);
    CHECK(button(Action::Reload) == Y);
    // Onto a button nothing has, nothing is lost.
    CHECK(rebind(Action::Jump, X, std::nullopt, &lost) == Rebound::Done);
    CHECK_FALSE(lost.has_value());
    CHECK(button(Action::Jump) == X);

    // A long press takes a long press, and leaves the button's tap where it is.
    CHECK(rebind(Action::PutAway, Menu, std::nullopt, &lost) == Rebound::Done);
    CHECK(lost == Action::QuickSave);
    CHECK(words(Action::PutAway) == "pad:menu long 0.35");
    CHECK(words(Action::QuickSave) == "none");
    CHECK(button(Action::MainMenu) == Menu);
    // Main menu cannot go without, so its button's tap is not taken.
    CHECK(rebind(Action::Jump, Menu, std::nullopt, &lost) == Rebound::Needed);
    CHECK_FALSE(lost.has_value());
    CHECK(button(Action::Jump) == X);
    CHECK(button(Action::MainMenu) == Menu);

    // A hold acts as the button goes down, so it cannot share one with a long press: refused
    // either way round, with nothing changed.
    CHECK(rebind(Action::BeltRadial, View) == Rebound::HoldWithLongPress);
    CHECK(button(Action::BeltRadial) == LeftShoulder);
    CHECK(button(Action::Inventory) == View);
    CHECK(rebind(Action::QuickLoad, LeftShoulder) == Rebound::HoldWithLongPress);
    CHECK(button(Action::QuickLoad) == View);

    // An action that runs once can be a tap or a long press; the rest keep their kind.
    CHECK(oneShot(Action::Reload));
    CHECK(oneShot(Action::QuickSave));
    CHECK_FALSE(oneShot(Action::Fire));
    CHECK_FALSE(oneShot(Action::Crouch));
    CHECK_FALSE(oneShot(Action::Lean));
    CHECK_FALSE(oneShot(Action::GyroOff));
    CHECK_FALSE(oneShot(Action::SwitchAmmo));
    resetBindings();
    // Onto a free long press nothing is lost, and its tap's button is left empty.
    CHECK(rebind(Action::Reload, Y, true, &lost) == Rebound::Done);
    CHECK_FALSE(lost.has_value());
    CHECK(words(Action::Reload) == "pad:y long 0.35");
    CHECK(button(Action::Jump) == Y);
    CHECK(control(Action::Jump).input == Input::Press);
    CHECK(rebind(Action::Reload, Y, true) == Rebound::Same);
    // And back, on its own button, to what it is by default.
    CHECK(rebind(Action::Reload, X, false) == Rebound::Done);
    CHECK_FALSE(entry(Action::Reload).rebound());
    // A tap made the long press of a button takes it from the long press there; each long
    // press keeps its own time.
    CHECK(rebind(Action::Jump, Menu, true, &lost) == Rebound::Done);
    CHECK(lost == Action::QuickSave);
    CHECK(words(Action::Jump) == "pad:menu long 0.35");
    CHECK(button(Action::MainMenu) == Menu);
    CHECK(rebind(Action::QuickSave, Menu, true, &lost) == Rebound::Done);
    CHECK(lost == Action::Jump);
    CHECK(words(Action::QuickSave) == "pad:menu long 0.8");
    CHECK_FALSE(entry(Action::QuickSave).rebound());
    CHECK(rebind(Action::Jump, Y, false) == Rebound::Done);
    unbound();
    // What lasts as long as the button is down stays so, whatever is asked, and takes no long
    // press beside it.
    CHECK(rebind(Action::Crouch, B, true) == Rebound::Same);
    CHECK(rebind(Action::Jump, B, true) == Rebound::HoldWithLongPress);
    CHECK(rebind(Action::Crouch, X) == Rebound::HoldWithLongPress);
    CHECK(button(Action::Crouch) == B);
    CHECK(button(Action::Reload) == X);
    unbound();
    // An action that loses its button loses its spare ways with it.
    CHECK(rebind(Action::Reload, RightStick, true, &lost) == Rebound::Done);
    CHECK(lost == Action::GyroOff);
    CHECK(words(Action::GyroOff) == "none");
    CHECK(button(Action::Laser) == RightStick);
    resetBindings();

    // Any but Main menu can be left with no button, and still be given one after.
    CHECK(unbindable(Action::Jump));
    CHECK_FALSE(unbindable(Action::MainMenu));
    CHECK_FALSE(unbindable(Action::Move));
    CHECK_FALSE(unbind(Action::MainMenu));
    CHECK(unbind(Action::Jump));
    CHECK_FALSE(unbind(Action::Jump));
    CHECK(button(Action::Jump) == ButtonCount);
    CHECK(rebindable(Action::Jump));
    CHECK(rebind(Action::Jump, LeftPaddle1) == Rebound::Done);
    CHECK(words(Action::Jump) == "pad:l4");
    CHECK(unbind(Action::Jump));
    CHECK(rebind(Action::Jump, Menu) == Rebound::Needed);
    CHECK(button(Action::Jump) == ButtonCount);
    CHECK(rebind(Action::Jump, X) == Rebound::Done);
    CHECK(button(Action::Jump) == X);
    CHECK(button(Action::Reload) == ButtonCount);
    CHECK(control(Action::PutAway).button == X);
    // Gyro off's paddles go with it.
    CHECK(unbind(Action::GyroOff));
    CHECK_FALSE(triggers(Action::GyroOff, LeftPaddle2));
    CHECK(rebind(Action::GyroOff, Y) == Rebound::Done);
    CHECK(words(Action::GyroOff) == "pad:y long 0.2");
    resetBindings();

    // A paddle's gyro off is a spare way, which gives the paddle up to whatever is put on it,
    // a long press included, and keeps the rest.
    CHECK(rebind(Action::Jump, LeftPaddle1, std::nullopt, &lost) == Rebound::Done);
    CHECK_FALSE(lost.has_value());
    CHECK(button(Action::Jump) == LeftPaddle1);
    CHECK_FALSE(triggers(Action::GyroOff, LeftPaddle1));
    CHECK(triggers(Action::GyroOff, RightPaddle1));
    CHECK(rebind(Action::QuickLoad, RightPaddle1) == Rebound::Done);
    CHECK_FALSE(triggers(Action::GyroOff, RightPaddle1));
    // Gyro off's own button onto a paddle it already held.
    CHECK(rebind(Action::GyroOff, LeftPaddle2) == Rebound::Done);
    CHECK(words(Action::GyroOff) == "pad:l5 long 0.2, pad:r5 hold hidden");
    CHECK(button(Action::Laser) == RightStick);

    resetBindings();
    unbound();
}

TEST_CASE("triggers press past half travel and release below a third", "[gamepad]")
{
    CHECK_FALSE(dx::gamepad::triggerHeld(0.4f, false));
    CHECK(dx::gamepad::triggerHeld(0.6f, false));
    CHECK(dx::gamepad::triggerHeld(0.4f, true));
    CHECK_FALSE(dx::gamepad::triggerHeld(0.2f, true));
}

TEST_CASE("digital triggers, which report only rest or full travel, press and release", "[gamepad]")
{
    CHECK(dx::gamepad::triggerHeld(1.0f, false));
    CHECK(dx::gamepad::triggerHeld(1.0f, true));
    CHECK_FALSE(dx::gamepad::triggerHeld(0.0f, true));
    CHECK_FALSE(dx::gamepad::triggerHeld(0.0f, false));
}

TEST_CASE("Nintendo's A and B put A's actions on the right face button and B's on the bottom one", "[gamepad]")
{
    using namespace dx::gamepad;
    CHECK(fromSdl(SDL_GAMEPAD_BUTTON_SOUTH, false) == A);
    CHECK(fromSdl(SDL_GAMEPAD_BUTTON_EAST, false) == B);
    CHECK(fromSdl(SDL_GAMEPAD_BUTTON_EAST, true) == A);
    CHECK(fromSdl(SDL_GAMEPAD_BUTTON_SOUTH, true) == B);
    // X and Y stay where they are.
    for (bool nintendo : { false, true }) {
        CHECK(fromSdl(SDL_GAMEPAD_BUTTON_WEST, nintendo) == X);
        CHECK(fromSdl(SDL_GAMEPAD_BUTTON_NORTH, nintendo) == Y);
        CHECK(placeOf(X, nintendo) == X);
        CHECK(placeOf(Y, nintendo) == Y);
    }
    // A prompt shows the place the player presses: the east button's glyph for A.
    CHECK(placeOf(A, true) == B);
    CHECK(placeOf(B, true) == A);
    CHECK(placeOf(A, false) == A);
}

TEST_CASE("the 1999 joystick's keys are known, for hiding them from the key screen", "[gamepad]")
{
    CHECK(dx::console::joystickKey(dx::IK_Joy1));
    CHECK(dx::console::joystickKey(dx::IK_Joy1 + 15));
    CHECK(dx::console::joystickKey(dx::IK_JoyX));
    CHECK(dx::console::joystickKey(dx::IK_JoyV));
    CHECK(dx::console::joystickKey(dx::IK_JoyPovRight));
    CHECK_FALSE(dx::console::joystickKey(dx::IK_Space));
    CHECK_FALSE(dx::console::joystickKey(dx::IK_LeftMouse));
}

TEST_CASE("every action is mapped to a button", "[gamepad]")
{
    for (int i = 0; i <= static_cast<int>(dx::gamepad::Action::Autologin); i++) {
        auto action = static_cast<dx::gamepad::Action>(i);
        INFO("action " << i);
        CHECK(dx::gamepad::mapping(action).action == action);
        CHECK(dx::gamepad::button(action) < dx::gamepad::ButtonCount);
    }
}

TEST_CASE("the actions' default bindings and commands come from the mapping", "[gamepad]")
{
    using namespace dx::gamepad;
    auto bound = [](Action action) { return dx::actions::text(entry(action).defaults()); };
    CHECK(bound(Action::Move) == "stick:left");
    CHECK(bound(Action::Look) == "stick:right");
    CHECK(bound(Action::Interact) == "pad:a");
    CHECK(bound(Action::Reload) == "pad:x");
    CHECK(bound(Action::PutAway) == "pad:x long 0.35");
    CHECK(bound(Action::QuickSave) == "pad:menu long 0.8");
    CHECK(bound(Action::Lean) == "pad:lt long 0.4");
    CHECK(bound(Action::BeltRadial) == "pad:lb hold");
    CHECK(bound(Action::QuickSlots) == "dpad");
    CHECK(bound(Action::GyroOff) == "pad:rs long 0.2, pad:r4 hold hidden, pad:l4 hold hidden, pad:r5 hold hidden, pad:l5 hold hidden");
    CHECK(bound(Action::RadialAssign) == "dpad");
    CHECK(bound(Action::MenuBack) == "pad:b, pad:view hidden, pad:menu hidden");
    CHECK(bound(Action::MenuNavigate) == "stick:left, dpad");
    CHECK(bound(Action::MenuScroll) == "stick:right vertical");
    CHECK(bound(Action::PlaceItem) == "pad:a, pad:x");
    CHECK(bound(Action::ZoomIn) == "pad:rt hold");

    // Each is kept by its context and name.
    CHECK(entry(Action::Jump).context().id == "Play");
    CHECK(entry(Action::Jump).id == "Jump");
    CHECK(entry(Action::RadialUse).context().id == "Radial");
    CHECK(entry(Action::MenuSelect).context().id == "Menu");
    CHECK(entry(Action::MoveItem).context().id == "Inventory");
    CHECK(entry(Action::UpgradeAug).context().id == "Persona");
    CHECK(entry(Action::PanCamera).context().id == "Camera");
    CHECK(entry(Action::Autologin).context().id == "Computer");
    CHECK(entry(Action::Look).reads == dx::actions::Reads::Look);
    CHECK(entry(Action::MenuNavigate).reads == dx::actions::Reads::Stick);
    for (int i = 0; i < actionCount; i++) {
        auto action = static_cast<Action>(i);
        CHECK(actionOf(&entry(action)) == action);
        CHECK(&context(setOf(action)) == &entry(action).context());
    }

    CHECK(commandOf(Action::Interact) == "ParseRightClick");
    CHECK(commandOf(Action::Crouch) == "Toggle bDuck");
    CHECK(commandOf(Action::Reload) == "ReloadWeapon");
    CHECK(commandOf(Action::Jump) == "Jump");
    CHECK(commandOf(Action::Inventory) == "ShowInventoryWindow");
    CHECK(commandOf(Action::MainMenu) == "ShowMainMenu");
    CHECK(commandOf(Action::Scope) == "ToggleScope");
    CHECK(commandOf(Action::Laser) == "ToggleLaser");
    CHECK(commandOf(Action::Fire) == "ParseLeftClick|Fire");
    CHECK(mapping(Action::BeltRadial).command == nullptr);
    // The sticks move the player's axes as the keys bound to them do.
    CHECK(std::string(moveX.variable) == "aStrafe");
    CHECK(moveY.rate == -300.0f);
    CHECK(std::string(lookY.variable) == "aLookUp");
    CHECK(std::string(leanX.variable) == "aExtra0");
    CHECK(std::string(walkCommand) == "Button bRun");
}

TEST_CASE("every mapped control and button has a glyph in every controller style", "[gamepad][data]")
{
    dx::engine::initialize(dx::test::gameData());
    for (dx::glyphs::Style style : { dx::glyphs::Style::Xbox, dx::glyphs::Style::PlayStation, dx::glyphs::Style::Switch }) {
        dx::glyphs::setStyle(style);
        for (const dx::gamepad::Mapping& mapping : dx::gamepad::mappings()) {
            INFO("action " << static_cast<int>(mapping.action));
            CHECK(dx::glyphs::image(mapping.control) != nullptr);
        }
        for (int i = 0; i < dx::gamepad::ButtonCount; i++) {
            CHECK(dx::glyphs::image(static_cast<dx::gamepad::Button>(i)) != nullptr);
        }
    }
    dx::glyphs::setStyle(dx::glyphs::Style::Xbox);
}

TEST_CASE("stick buttons use click glyphs distinct from stick movement for every controller style", "[gamepad][data]")
{
    dx::engine::initialize(dx::test::gameData());
    for (dx::glyphs::Style style : { dx::glyphs::Style::Xbox, dx::glyphs::Style::PlayStation, dx::glyphs::Style::Switch }) {
        dx::glyphs::setStyle(style);
        REQUIRE(dx::glyphs::image("pad_ls_click") != nullptr);
        REQUIRE(dx::glyphs::image("pad_rs_click") != nullptr);
        CHECK(dx::glyphs::image(dx::gamepad::LeftStick) == dx::glyphs::image("pad_ls_click"));
        CHECK(dx::glyphs::image(dx::gamepad::RightStick) == dx::glyphs::image("pad_rs_click"));
        CHECK(dx::glyphs::image(dx::gamepad::LeftStick) != dx::glyphs::image("pad_ls"));
        CHECK(dx::glyphs::image(dx::gamepad::RightStick) != dx::glyphs::image("pad_rs"));
    }
    dx::glyphs::setStyle(dx::glyphs::Style::Xbox);
}

TEST_CASE("PlayStation inventory shows the touchpad click, not Create/Share", "[gamepad][data]")
{
    dx::engine::initialize(dx::test::gameData());
    dx::glyphs::setStyle(dx::glyphs::Style::PlayStation);
    CHECK(dx::glyphs::image("pad_view") == dx::glyphs::image("ps_touchpad"));
    CHECK(dx::glyphs::image("pad_view") != dx::glyphs::image("ps_view"));
    dx::glyphs::setStyle(dx::glyphs::Style::Xbox);
}

TEST_CASE("in menus A activates, B backs out and the d-pad steps like arrow keys", "[gamepad]")
{
    CHECK(dx::gamepad::menuKey(dx::gamepad::A) == dx::IK_Enter);
    CHECK(dx::gamepad::menuKey(dx::gamepad::B) == dx::IK_Escape);
    CHECK(dx::gamepad::menuKey(dx::gamepad::View) == dx::IK_Escape);
    CHECK(dx::gamepad::menuKey(dx::gamepad::Menu) == dx::IK_Escape);
    CHECK(dx::gamepad::menuKey(dx::gamepad::DPadUp) == dx::IK_Up);
    CHECK(dx::gamepad::menuKey(dx::gamepad::X) == dx::IK_None);
    CHECK(dx::gamepad::menuKey(dx::gamepad::DPadLeft) == dx::IK_Left);
    CHECK(dx::gamepad::menuKey(dx::gamepad::RightTrigger) == dx::IK_None);
}

TEST_CASE("the gameplay diagram has distinct embedded art for each controller style", "[gamepad][data]")
{
    dx::engine::initialize(dx::test::gameData());
    std::vector<dx::UTexture*> images;
    for (dx::glyphs::Style style : { dx::glyphs::Style::Xbox, dx::glyphs::Style::PlayStation, dx::glyphs::Style::Switch }) {
        dx::glyphs::setStyle(style);
        dx::UTexture* image = dx::glyphs::image("pad_layout");
        REQUIRE(image != nullptr);
        CHECK(image->width() == 768);
        CHECK(image->height() == 768);
        CHECK(std::find(images.begin(), images.end(), image) == images.end());
        images.push_back(image);
    }
    dx::glyphs::setStyle(dx::glyphs::Style::Xbox);
}

TEST_CASE("Controls opens the read-only gameplay diagram and Back returns to Controls", "[gamepad][data]")
{
    class LayoutCanvas : public dx::Canvas2D {
    public:
        struct Segment {
            float x1, y1, x2, y2;
        };

        std::vector<Segment> pendingLines;
        std::vector<Segment> lookLines;
        std::vector<Segment> laserLines;
        std::vector<Segment> moveLines;
        std::vector<Segment> scopeLines;
        dx::UTexture* expected = nullptr;
        int illustrations = 0;
        int leaders = 0;
        int buttonGlyphs = 0;
        int lookGlyphs = 0;
        int laserGlyphs = 0;
        dx::UTexture* look = nullptr;
        dx::UTexture* laser = nullptr;
        dx::UTexture* move = nullptr;
        dx::UTexture* scope = nullptr;
        dx::LinearColor artColor;
        std::vector<dx::UTexture*> buttons;
        bool checkingLayout = false;
        float canvasWidth = 1280;
        float canvasHeight = 720;

        float width() const override
        {
            return canvasWidth;
        }

        float height() const override
        {
            return canvasHeight;
        }

        void setClip(float, float, float, float) override
        {
        }

        void clearClip() override
        {
        }

        void drawTile(dx::UTexture* texture, float x, float y, float w, float h, float, float, float, float, dx::LinearColor color, dx::BlendStyle, bool) override
        {
            if (expected && texture == expected) {
                illustrations++;
                CHECK(x >= 0);
                CHECK(y >= 0);
                CHECK(x + w <= width());
                CHECK(y + h <= height());
                artColor = color;
            }
            if (checkingLayout && std::find(buttons.begin(), buttons.end(), texture) != buttons.end()) {
                buttonGlyphs++;
                lookGlyphs += texture == look ? 1 : 0;
                laserGlyphs += texture == laser ? 1 : 0;
                CHECK(color.r == artColor.r);
                CHECK(color.g == artColor.g);
                CHECK(color.b == artColor.b);
                if (texture == look) {
                    lookLines = pendingLines;
                } else if (texture == laser) {
                    laserLines = pendingLines;
                } else if (texture == move) {
                    moveLines = pendingLines;
                } else if (texture == scope) {
                    scopeLines = pendingLines;
                }
                pendingLines.clear();
            }
        }

        void drawRect(float, float, float, float, dx::LinearColor, dx::BlendStyle) override
        {
        }

        void drawLine(float x1, float y1, float x2, float y2, dx::LinearColor) override
        {
            if (checkingLayout) {
                leaders++;
                pendingLines.push_back({ x1, y1, x2, y2 });
                CHECK(x1 >= 0);
                CHECK(y1 >= 0);
                CHECK(x2 >= 0);
                CHECK(y2 >= 0);
                CHECK(x1 <= width());
                CHECK(y1 <= height());
                CHECK(x2 <= width());
                CHECK(y2 <= height());
            }
        }
    };

    dx::engine::initialize(dx::test::gameData());
    dx::config::system().set("Engine.Engine", "Root", "DeusEx.DeusExRootWindow");
    dx::padlayout::install();
    auto size = GENERATE(std::pair { 640.0f, 480.0f }, std::pair { 1280.0f, 720.0f }, std::pair { 1920.0f, 1080.0f });
    {
        dx::World world;
        REQUIRE(world.loadMap("01_NYC_UNATCOIsland"));
        dx::UObject* root = dx::extension::rootWindow();
        REQUIRE(root != nullptr);
        LayoutCanvas canvas;
        canvas.canvasWidth = size.first;
        canvas.canvasHeight = size.second;
        dx::extension::render(canvas);
        dx::UObject* button = dx::test::openLayoutRow();
        REQUIRE(button != nullptr);
        dx::UObject* controls = dx::extension::topModal();
        CHECK_FALSE(dx::padlayout::buttonPressed(dx::script::object(controls, "winClient")));
        for (dx::glyphs::Style style : { dx::glyphs::Style::Xbox, dx::glyphs::Style::PlayStation, dx::glyphs::Style::Switch }) {
            dx::glyphs::setStyle(style);
            canvas.illustrations = 0;
            canvas.leaders = 0;
            canvas.buttonGlyphs = 0;
            canvas.lookGlyphs = 0;
            canvas.laserGlyphs = 0;
            canvas.pendingLines.clear();
            canvas.lookLines.clear();
            canvas.laserLines.clear();
            canvas.moveLines.clear();
            canvas.scopeLines.clear();
            canvas.buttons.clear();
            for (const char* name : { "pad_view", "pad_lt", "pad_lb", "pad_ls", "pad_ls_click", "pad_dpad", "pad_menu", "pad_rt", "pad_rb", "pad_y", "pad_b", "pad_a", "pad_x", "pad_rs", "pad_rs_click" }) {
                canvas.buttons.push_back(dx::glyphs::image(name));
            }
            canvas.look = dx::glyphs::image("pad_rs");
            canvas.laser = dx::glyphs::image("pad_rs_click");
            canvas.move = dx::glyphs::image("pad_ls");
            canvas.scope = dx::glyphs::image("pad_ls_click");
            canvas.checkingLayout = false;
            canvas.expected = dx::glyphs::image("pad_layout");
            REQUIRE(dx::padlayout::buttonPressed(button));
            dx::UObject* layout = dx::extension::topModal();
            REQUIRE(dx::script::isA(layout, "MenuScreenControllerLayout"));
            CHECK(dx::script::integer(layout, "choiceCount") == 0);
            CHECK_FALSE(dx::script::flag(layout, "bUsesHelpWindow"));
            CHECK(dx::script::integer(layout, "ClientWidth") >= 580);
            CHECK(dx::script::integer(layout, "ClientWidth") <= 1000);
            CHECK(static_cast<float>(dx::script::integer(layout, "ClientHeight")) <= size.second);
            dx::extension::render(canvas);
            // The diagram can preview a different style without changing the global setting.
            dx::glyphs::setStyle(dx::glyphs::Style::Xbox);
            canvas.checkingLayout = true;
            REQUIRE(dx::padlayout::draw(canvas));
            CHECK(canvas.illustrations == 1);
            CHECK(canvas.leaders >= 30);
            CHECK(canvas.buttonGlyphs == 15);
            CHECK(canvas.lookGlyphs == 1);
            CHECK(canvas.laserGlyphs == 1);
            // Each stick gets one shared stem into a bracket beside the guide, which then
            // branches horizontally to the movement and click icons. The click row must not
            // redraw the stem or introduce a second controller anchor.
            auto checkFork = [](const std::vector<LayoutCanvas::Segment>& movement, const std::vector<LayoutCanvas::Segment>& click) {
                REQUIRE(movement.size() == 4);
                REQUIRE(click.size() == 1);
                // The shared stem joins the middle of the bracket, whose vertical spans both rows.
                CHECK(movement[1].x2 == movement[2].x1);
                CHECK(movement[2].x1 == movement[2].x2);
                CHECK(movement[2].y1 != movement[2].y2);
                // Screen coordinates are rounded, so allow the stem join half a pixel either side.
                CHECK(std::abs(movement[1].y2 - (movement[2].y1 + movement[2].y2) * 0.5f) <= 1.0f);
                // Movement and click leave the bracket as horizontal branches on their own row.
                CHECK(movement[3].y1 == movement[3].y2);
                CHECK(click[0].y1 == click[0].y2);
                CHECK(movement[3].x1 == movement[2].x1);
                CHECK(click[0].x1 == movement[2].x1);
                CHECK(movement[3].y1 == movement[2].y1);
                CHECK(click[0].y1 == movement[2].y2);
            };
            checkFork(canvas.moveLines, canvas.scopeLines);
            checkFork(canvas.lookLines, canvas.laserLines);
            canvas.checkingLayout = false;
            CHECK(dx::glyphs::style() == dx::glyphs::Style::Xbox);
            dx::extension::keyEvent(dx::gamepad::menuKey(dx::gamepad::B), dx::IST_Press, 0);
            dx::extension::keyEvent(dx::IK_Escape, dx::IST_Release, 0);
            CHECK(dx::extension::topModal() == controls);
            CHECK_FALSE(dx::padlayout::draw(canvas));
        }
    }
}

TEST_CASE("the Controller Bindings screen puts a row's action on the button pressed for it", "[gamepad][data]")
{
    class NullCanvas : public dx::Canvas2D {
    public:
        float width() const override
        {
            return 1280;
        }

        float height() const override
        {
            return 720;
        }

        void setClip(float, float, float, float) override
        {
        }

        void clearClip() override
        {
        }

        void drawTile(dx::UTexture*, float, float, float, float, float, float, float, float, dx::LinearColor, dx::BlendStyle, bool) override
        {
        }

        void drawRect(float, float, float, float, dx::LinearColor, dx::BlendStyle) override
        {
        }

        void drawLine(float, float, float, float, dx::LinearColor) override
        {
        }
    };

    using namespace dx::gamepad;
    namespace padbindings = dx::padbindings;
    dx::engine::initialize(dx::test::gameData());
    dx::config::system().set("Engine.Engine", "Root", "DeusEx.DeusExRootWindow");
    padbindings::install();
    resetBindings();
    REQUIRE(saveBindings());
    auto kept = [](const char* key) { return dx::config::system().get("Ambrosia.Bindings", key).value_or(""); };
    dx::World world;
    REQUIRE(world.loadMap("01_NYC_UNATCOIsland"));
    NullCanvas canvas;
    dx::extension::render(canvas);
    // Off the screen the pad's buttons and arrows are not its.
    CHECK_FALSE(padbindings::press(A));
    CHECK_FALSE(padbindings::navigate(dx::IK_Up));
    dx::UClass* screen = dx::objects::findClass("DeusEx.MenuScreenControllerBindings");
    REQUIRE(screen != nullptr);
    dx::vm::Call(dx::extension::rootWindow(), dx::Name("InvokeMenuScreen")).obj(screen).run();
    dx::extension::render(canvas);
    dx::extension::useGamepad();
    REQUIRE(padbindings::draw(canvas));
    // The first row with a button to change: the sticks above it have none.
    CHECK(padbindings::selectedAction() == Action::Interact);
    CHECK(padbindings::navigate(dx::IK_Up));
    CHECK(padbindings::selectedAction() == Action::Interact);
    CHECK(padbindings::navigate(dx::IK_Down));
    CHECK(padbindings::selectedAction() == Action::Crouch);
    CHECK(padbindings::navigate(dx::IK_Down));
    CHECK(padbindings::selectedAction() == Action::Reload);
    // Across to the row level with it, and back.
    CHECK(padbindings::navigate(dx::IK_Right));
    CHECK(padbindings::selectedAction() == Action::AugRadial);
    CHECK(padbindings::navigate(dx::IK_Right));
    CHECK(padbindings::selectedAction() == Action::AugRadial);
    // Down the second column the d-pad's row is passed over.
    CHECK(padbindings::navigate(dx::IK_Down));
    CHECK(padbindings::selectedAction() == Action::GyroOff);
    CHECK(padbindings::navigate(dx::IK_Up));
    CHECK(padbindings::navigate(dx::IK_Left));
    CHECK(padbindings::selectedAction() == Action::Reload);

    // Select awaits a button. The d-pad is not one, and arrows wait too.
    CHECK(padbindings::press(A));
    CHECK(padbindings::awaitingButton());
    CHECK(padbindings::press(DPadUp));
    CHECK(padbindings::navigate(dx::IK_Up));
    CHECK(padbindings::awaitingButton());
    CHECK(padbindings::selectedAction() == Action::Reload);
    // A button for an action that runs once is settled as it is let go: a tap.
    CHECK(padbindings::press(Y));
    CHECK(padbindings::awaitingButton());
    CHECK(button(Action::Reload) == X);
    // The wait does not run out with it down.
    padbindings::passTime(padbindings::holdToBind * 0.5f);
    REQUIRE(padbindings::draw(canvas));
    CHECK(padbindings::awaitingButton());
    padbindings::release(Y);
    CHECK_FALSE(padbindings::awaitingButton());
    CHECK(button(Action::Reload) == Y);
    CHECK(button(Action::Jump) == ButtonCount);
    CHECK(kept("Play.Reload") == "pad:y");
    CHECK(kept("Play.Jump") == "none");
    // Its own button keeps it there.
    REQUIRE(padbindings::draw(canvas));
    CHECK(padbindings::press(A));
    padbindings::release(A);
    CHECK(padbindings::press(Y));
    padbindings::release(Y);
    CHECK_FALSE(padbindings::awaitingButton());
    CHECK(button(Action::Reload) == Y);
    // Held long enough it is a long press, without being let go, and letting go then is
    // nothing more.
    CHECK(padbindings::press(A));
    padbindings::release(A);
    CHECK(padbindings::press(Y));
    padbindings::passTime(padbindings::holdToBind + 0.1f);
    REQUIRE(padbindings::draw(canvas));
    CHECK_FALSE(padbindings::awaitingButton());
    padbindings::release(Y);
    CHECK(kept("Play.Reload") == "pad:y long 0.35");
    CHECK(control(Action::Reload).input == Input::LongPress);
    CHECK(button(Action::Jump) == ButtonCount);
    // And tapped again, a tap.
    CHECK(padbindings::press(A));
    padbindings::release(A);
    CHECK(padbindings::press(Y));
    padbindings::release(Y);
    CHECK(kept("Play.Reload") == "pad:y");

    // Escape stops the wait, and is the game's otherwise; so is Back.
    CHECK(padbindings::press(A));
    CHECK(padbindings::keyPressed(dx::IK_Escape));
    CHECK_FALSE(padbindings::awaitingButton());
    CHECK_FALSE(padbindings::keyPressed(dx::IK_Escape));
    CHECK_FALSE(padbindings::press(B));

    // A button that cannot be taken changes nothing and the row still waits.
    CHECK(padbindings::navigate(dx::IK_Right));
    CHECK(padbindings::navigate(dx::IK_Up));
    CHECK(padbindings::selectedAction() == Action::BeltRadial);
    CHECK(padbindings::press(A));
    CHECK(padbindings::press(View));
    CHECK(padbindings::awaitingButton());
    CHECK(button(Action::BeltRadial) == LeftShoulder);
    CHECK(padbindings::keyPressed(dx::IK_Escape));

    // Clear leaves the row's action with no button, kept as none; Main menu's stays.
    CHECK(padbindings::navigate(dx::IK_Left));
    CHECK(padbindings::selectedAction() == Action::Crouch);
    CHECK(padbindings::press(dx::gamepad::button(Action::ClearBinding)));
    CHECK(button(Action::Crouch) == ButtonCount);
    CHECK(kept("Play.Crouch") == "none");
    for (int i = 0; i < 6; i++) {
        CHECK(padbindings::navigate(dx::IK_Down));
    }
    CHECK(padbindings::selectedAction() == Action::MainMenu);
    CHECK(padbindings::press(dx::gamepad::button(Action::ClearBinding)));
    CHECK(button(Action::MainMenu) == Menu);
    for (int i = 0; i < 6; i++) {
        CHECK(padbindings::navigate(dx::IK_Up));
    }
    CHECK(padbindings::navigate(dx::IK_Right));

    // Off the foot of the left column is the screen's Restore Defaults, where every button is
    // the game's own; up goes back into the list.
    CHECK(padbindings::navigate(dx::IK_Left));
    CHECK(padbindings::selectedAction() == Action::Crouch);
    for (int i = 0; i < 7; i++) {
        CHECK(padbindings::navigate(dx::IK_Down));
    }
    CHECK(padbindings::selectedAction() == Action::QuickLoad);
    CHECK_FALSE(padbindings::onActionBar());
    CHECK(padbindings::navigate(dx::IK_Down));
    CHECK(padbindings::onActionBar());
    dx::UObject* reset = dx::extension::focusWindow();
    REQUIRE(reset != nullptr);
    CHECK_FALSE(padbindings::press(A));
    CHECK_FALSE(padbindings::press(X));
    CHECK_FALSE(padbindings::awaitingButton());
    CHECK_FALSE(padbindings::navigate(dx::IK_Right));
    CHECK(button(Action::Reload) == Y);
    CHECK(padbindings::navigate(dx::IK_Up));
    CHECK_FALSE(padbindings::onActionBar());
    CHECK(padbindings::selectedAction() == Action::QuickLoad);
    CHECK(button(Action::Reload) == Y);
    CHECK(padbindings::navigate(dx::IK_Down));
    CHECK(padbindings::buttonPressed(reset));
    CHECK(padbindings::onActionBar());
    CHECK(button(Action::Reload) == X);
    CHECK(button(Action::Jump) == Y);
    CHECK(kept("Play.Reload").empty());
    dx::extension::keyEvent(dx::IK_Escape, dx::IST_Press, 0);
    dx::extension::keyEvent(dx::IK_Escape, dx::IST_Release, 0);
    CHECK_FALSE(padbindings::draw(canvas));
}

TEST_CASE("the joystick key codes match the names in the engine's input enum", "[data]")
{
    dx::engine::initialize(dx::test::gameData());
    CHECK(dx::console::keyName(dx::IK_Joy1) == "Joy1");
    CHECK(dx::console::keyName(dx::IK_JoyX) == "JoyX");
    CHECK(dx::console::keyName(dx::IK_JoyR) == "JoyR");
    CHECK(dx::console::keyName(dx::IK_JoyU) == "JoyU");
    CHECK(dx::console::keyName(dx::IK_JoyV) == "JoyV");
    CHECK(dx::console::keyName(dx::IK_JoyPovUp) == "JoyPovUp");
    CHECK(dx::console::keyName(dx::IK_JoyPovRight) == "JoyPovRight");
}

TEST_CASE("the key screen is not told of the 1999 joystick's keys", "[data]")
{
    dx::engine::initialize(dx::test::gameData());
    dx::console::loadBindings();
    CHECK(dx::console::execute(nullptr, "keyname " + std::to_string(dx::IK_Joy1)).empty());
    CHECK(dx::console::execute(nullptr, "keyname " + std::to_string(dx::IK_JoyPovUp)).empty());
    CHECK(dx::console::execute(nullptr, "keyname " + std::to_string(dx::IK_Space)) == "Space");
}

TEST_CASE("the controller's bindings are kept in the ini and read back", "[gamepad][data]")
{
    using namespace dx::gamepad;
    dx::engine::initialize(dx::test::gameData());
    dx::Ini& ini = dx::config::system();
    auto kept = [&](const char* key) { return ini.get("Ambrosia.Bindings", key).value_or(""); };
    std::vector<std::string> problems;
    applyLayout(defaultLayout(), problems);
    REQUIRE(saveBindings());
    CHECK(kept("Play.Jump").empty());

    REQUIRE(entry(Action::Jump).bind(std::vector<dx::actions::Binding> { { dx::actions::padButton(A) }, { dx::actions::padButton(LeftPaddle1) } }));
    REQUIRE(entry(Action::Interact).bind(std::vector<dx::actions::Binding> { { dx::actions::padButton(Y) } }));
    REQUIRE(saveBindings());
    CHECK(kept("Play.Jump") == "pad:a, pad:l4");
    CHECK(kept("Play.Interact") == "pad:y");
    dx::Ini saved;
    REQUIRE(saved.load(ini.path));
    CHECK(saved.get("Ambrosia.Bindings", "Play.Jump") == "pad:a, pad:l4");

    // Read back over whatever is bound now; what the ini does not name is at its defaults.
    REQUIRE(entry(Action::Jump).bind(std::nullopt));
    REQUIRE(entry(Action::Reload).bind(std::vector<dx::actions::Binding> {}));
    CHECK(loadBindings().empty());
    CHECK(triggers(Action::Jump, A));
    CHECK(triggers(Action::Jump, LeftPaddle1));
    CHECK_FALSE(triggers(Action::Jump, Y));
    CHECK(shownControl(Action::Interact).button == Y);
    CHECK_FALSE(entry(Action::Reload).rebound());

    // What does not fit is left out and said.
    ini.set("Ambrosia.Bindings", "Play.Move", "pad:a");
    ini.set("Ambrosia.Bindings", "Play.Fly", "pad:b");
    CHECK(loadBindings().size() == 2);
    CHECK_FALSE(entry(Action::Move).rebound());
    ini.set("Ambrosia.Bindings", "Play.Move", "");
    ini.set("Ambrosia.Bindings", "Play.Fly", "");

    // Back at the defaults, the ini's keys are emptied.
    applyLayout(defaultLayout(), problems);
    REQUIRE(saveBindings());
    CHECK(kept("Play.Jump").empty());
    CHECK(kept("Play.Interact").empty());

    // An ini from before, with roles and no bindings, is carried over once.
    ini.set("Ambrosia.Gamepad", "A", "y");
    ini.set("Ambrosia.Gamepad", "Y", "a");
    CHECK(loadBindings().empty());
    CHECK(shownControl(Action::Jump).button == A);
    CHECK(shownControl(Action::Interact).button == Y);
    CHECK(kept("Play.Jump") == "pad:a");
    CHECK(ini.get("Ambrosia.Gamepad", "A").value_or("") == "");
    CHECK(loadBindings().empty());
    CHECK(shownControl(Action::Jump).button == A);

    applyLayout(defaultLayout(), problems);
    REQUIRE(saveBindings());
    CHECK(problems.empty());
}

namespace {
    std::string playerProperty(dx::UObject* player, const char* name)
    {
        dx::UProperty* property = player->cls->findProperty(dx::Name(name));
        return property ? property->toText(player->data + property->offset) : std::string();
    }
}

TEST_CASE("the lean axis leans a player standing still", "[data]")
{
    dx::engine::initialize(dx::test::gameData());
    dx::console::loadBindings();
    dx::objects::unloadPackage(dx::Name("01_NYC_UNATCOIsland"));
    {
        dx::World world;
        world.inputHook = [](dx::UObject* player, float delta) {
            dx::console::readInput(player, delta);
        };
        REQUIRE(world.loadMap("01_NYC_UNATCOIsland"));
        dx::UObject* player = world.player();
        for (int i = 0; i < 10; i++) {
            world.tick(1.0f / 30.0f);
        }
        dx::console::axisRate(dx::gamepad::leanX.variable, dx::gamepad::leanX.rate);
        for (int i = 0; i < 30; i++) {
            world.tick(1.0f / 30.0f);
        }
        dx::console::axisRate(dx::gamepad::leanX.variable, 0.0f);
        CHECK(std::stof(playerProperty(player, "curLeanDist")) > 10.0f);
        dx::console::resetInput(player);
    }
    dx::objects::unloadPackage(dx::Name("01_NYC_UNATCOIsland"));
}

TEST_CASE("the crouch command toggles crouching on and off", "[data]")
{
    dx::engine::initialize(dx::test::gameData());
    dx::console::loadBindings();
    dx::objects::unloadPackage(dx::Name("01_NYC_UNATCOIsland"));
    {
        dx::World world;
        world.inputHook = [](dx::UObject* player, float delta) {
            dx::console::readInput(player, delta);
        };
        REQUIRE(world.loadMap("01_NYC_UNATCOIsland"));
        dx::UObject* player = world.player();
        auto tap = [&] {
            dx::console::command(commandOf(dx::gamepad::Action::Crouch), dx::IST_Press);
            world.tick(1.0f / 30.0f);
            dx::console::command(commandOf(dx::gamepad::Action::Crouch), dx::IST_Release);
            for (int i = 0; i < 15; i++) {
                world.tick(1.0f / 30.0f);
            }
        };
        tap();
        CHECK(playerProperty(player, "bIsCrouching") == "True");
        tap();
        CHECK(playerProperty(player, "bIsCrouching") == "False");
        dx::console::resetInput(player);
    }
    dx::objects::unloadPackage(dx::Name("01_NYC_UNATCOIsland"));
}

TEST_CASE("a fully pushed stick moves the player as fast as holding the forward key", "[data]")
{
    dx::engine::initialize(dx::test::gameData());
    dx::objects::unloadPackage(dx::Name("01_NYC_UNATCOIsland"));
    {
        dx::World world;
        REQUIRE(world.loadMap("01_NYC_UNATCOIsland"));
        dx::UObject* player = world.player();
        uint8_t forward = dx::console::keyFromName("W");
        REQUIRE(dx::console::binding(forward) == "MoveForward");

        dx::console::resetInput(player);
        dx::console::key(forward, dx::IST_Press, 0);
        dx::console::readInput(player, 0.1f);
        float keyboard = dx::playerpawn::aBaseY(player);
        dx::console::key(forward, dx::IST_Release, 0);

        dx::console::resetInput(player);
        dx::console::axisRate(dx::gamepad::moveY.variable, -1.0f * dx::gamepad::moveY.rate);
        dx::console::readInput(player, 0.1f);
        float stick = dx::playerpawn::aBaseY(player);

        dx::console::resetInput(player);
        dx::console::axisRate(dx::gamepad::moveY.variable, -0.5f * dx::gamepad::moveY.rate);
        dx::console::readInput(player, 0.1f);
        float half = dx::playerpawn::aBaseY(player);
        dx::console::resetInput(player);

        CHECK(keyboard > 0.0f);
        CHECK(stick == Catch::Approx(keyboard));
        CHECK(half == Catch::Approx(keyboard * 0.5f));
    }
    dx::objects::unloadPackage(dx::Name("01_NYC_UNATCOIsland"));
}

TEST_CASE("A and LB act immediately while X reloads, puts away or switches ammo", "[gamepad][data]")
{
    dx::engine::initialize(dx::test::gameData());
    dx::config::system().set("Engine.Engine", "Root", "DeusEx.DeusExRootWindow");
    dx::objects::unloadPackage(dx::Name("01_NYC_UNATCOIsland"));
    {
        dx::World world;
        REQUIRE(world.loadMap("01_NYC_UNATCOIsland"));
        dx::UObject* player = world.player();
        for (int i = 0; i < 10; i++) {
            world.tick(1.0f / 30.0f);
        }
        REQUIRE(dx::hud::shown());
        REQUIRE_FALSE(dx::extension::menuOpen());
        dx::console::execute(player, "giveitem DeusEx.Medkit");
        dx::UObject* item = nullptr;
        for (dx::UObject* entry : dx::script::inventory(player)) {
            if (dx::script::isA(entry, "MedKit")) {
                item = entry;
            }
        }
        REQUIRE(item != nullptr);
        dx::vm::Call(player, dx::Name("PutInHand")).obj(item).run();
        auto settle = [&] {
            for (int i = 0; i < 15; i++) {
                world.tick(1.0f / 30.0f);
            }
        };
        settle();
        REQUIRE(dx::script::object(player, "inHand") == item);

        REQUIRE(SDL_InitSubSystem(SDL_INIT_GAMEPAD));
        SDL_VirtualJoystickDesc description {};
        description.version = sizeof(description);
        description.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        description.naxes = SDL_GAMEPAD_AXIS_COUNT;
        description.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        SDL_JoystickID id = SDL_AttachVirtualJoystick(&description);
        REQUIRE(id != 0);
        {
            std::vector<std::pair<std::string, bool>> keys;
            dx::game::GamepadInput pad({ .player = [&] { return player; }, .sendKey = [](uint8_t, bool) {}, .command = [&](const std::string& commands, bool down) { keys.emplace_back(commands, down); }, .editText = nullptr });
            SDL_Event event {};
            event.type = SDL_EVENT_GAMEPAD_ADDED;
            event.gdevice.which = id;
            pad.handleEvent(event);
            auto button = [&](SDL_GamepadButton which, bool down) {
                event = {};
                event.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
                event.gbutton.which = id;
                event.gbutton.button = static_cast<uint8_t>(which);
                pad.handleEvent(event);
            };

            SECTION("A runs its command before release and never puts the item away")
            {
                button(SDL_GAMEPAD_BUTTON_SOUTH, true);
                REQUIRE(keys.size() == 1);
                CHECK(keys.front() == std::make_pair(commandOf(dx::gamepad::Action::Interact), true));
                pad.update(&world, 0.5f);
                button(SDL_GAMEPAD_BUTTON_SOUTH, false);
                REQUIRE(keys.size() == 2);
                CHECK(keys.back() == std::make_pair(commandOf(dx::gamepad::Action::Interact), false));
                CHECK(dx::script::object(player, "inHand") == item);
            }
            SECTION("a short X press reloads without putting away")
            {
                button(SDL_GAMEPAD_BUTTON_WEST, true);
                pad.update(&world, 0.1f);
                CHECK(pad.timeScale() == 1.0f);
                CHECK(dx::script::object(player, "inHand") == item);
                CHECK(keys.empty());
                button(SDL_GAMEPAD_BUTTON_WEST, false);
                REQUIRE(keys.size() == 2);
                CHECK(keys.front() == std::make_pair(commandOf(dx::gamepad::Action::Reload), true));
                CHECK(keys.back() == std::make_pair(commandOf(dx::gamepad::Action::Reload), false));
                settle();
                CHECK(dx::script::object(player, "inHand") == item);
            }
            SECTION("both radials ease into a full pause and smoothly resume")
            {
                for (SDL_GamepadButton bumper : { SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER }) {
                    button(bumper, true);
                    CHECK(pad.timeScale() == 1.0f);
                    pad.update(&world, 0.1f);
                    CHECK(pad.timeScale() == Catch::Approx(0.5f));
                    pad.update(&world, 0.1f);
                    CHECK(pad.timeScale() == 0.0f);
                    pad.update(&world, 0.5f);
                    CHECK(pad.timeScale() == 0.0f);
                    button(bumper, false);
                    CHECK(pad.timeScale() == 0.0f);
                    pad.update(&world, 0.1f);
                    CHECK(pad.timeScale() == Catch::Approx(0.5f));
                    pad.update(&world, 0.1f);
                    CHECK(pad.timeScale() == 1.0f);
                    CHECK(dx::script::object(player, "inHand") == item);
                }
            }
            auto hold = [&](float seconds) {
                for (; seconds > 0; seconds -= 0.1f) {
                    pad.update(&world, 0.1f);
                }
            };
            SECTION("holding X puts away once without reloading")
            {
                button(SDL_GAMEPAD_BUTTON_WEST, true);
                hold(0.4f);
                settle();
                CHECK(dx::script::object(player, "inHand") == nullptr);
                hold(0.4f);
                button(SDL_GAMEPAD_BUTTON_WEST, false);
                CHECK(keys.empty());
                // Tapping with empty hands restores that exact item, without a reload.
                button(SDL_GAMEPAD_BUTTON_WEST, true);
                button(SDL_GAMEPAD_BUTTON_WEST, false);
                CHECK(dx::script::object(player, "inHandPending") == item);
                settle();
                CHECK(dx::script::object(player, "inHand") == item);
                CHECK(keys.empty());
            }
            SECTION("closing a radial mid-ramp reverses smoothly")
            {
                button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
                pad.update(&world, 0.05f);
                float slowed = pad.timeScale();
                CHECK(slowed > 0.0f);
                CHECK(slowed < 1.0f);
                button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, false);
                CHECK(pad.timeScale() == slowed);
                pad.update(&world, 0.025f);
                CHECK(pad.timeScale() > slowed);
                CHECK(pad.timeScale() < 1.0f);
                pad.update(&world, 0.025f);
                CHECK(pad.timeScale() == 1.0f);
            }
            SECTION("X does not redraw an item that has left the inventory")
            {
                button(SDL_GAMEPAD_BUTTON_WEST, true);
                hold(0.4f);
                button(SDL_GAMEPAD_BUTTON_WEST, false);
                settle();
                REQUIRE(dx::script::object(player, "inHand") == nullptr);
                dx::vm::Call(player, dx::Name("DeleteInventory")).obj(item).run();
                button(SDL_GAMEPAD_BUTTON_WEST, true);
                button(SDL_GAMEPAD_BUTTON_WEST, false);
                settle();
                CHECK(dx::script::object(player, "inHandPending") == nullptr);
                CHECK(dx::script::object(player, "inHand") == nullptr);
            }
            SECTION("LB plus X switches ammo without a selected radial slice")
            {
                dx::console::execute(player, "giveitem DeusEx.WeaponSawedOffShotgun");
                dx::console::execute(player, "giveitem DeusEx.AmmoShell");
                dx::console::execute(player, "giveitem DeusEx.AmmoSabot");
                dx::UObject* weapon = nullptr;
                for (dx::UObject* entry : dx::script::inventory(player)) {
                    if (dx::script::isA(entry, "WeaponSawedOffShotgun")) {
                        weapon = entry;
                    }
                }
                REQUIRE(weapon != nullptr);
                dx::vm::Call(player, dx::Name("PutInHand")).obj(weapon).run();
                settle();
                REQUIRE(dx::script::object(player, "inHand") == weapon);
                dx::UObject* ammo = dx::script::object(weapon, "AmmoName");
                button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
                pad.update(&world, 0.1f);
                button(SDL_GAMEPAD_BUTTON_WEST, true);
                CHECK(dx::script::object(weapon, "AmmoName") != ammo);
                CHECK(pad.timeScale() < 1.0f);
                // Release LB first: X must not turn into a reload or holster afterward.
                button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, false);
                pad.update(&world, 0.5f);
                button(SDL_GAMEPAD_BUTTON_WEST, false);
                settle();
                CHECK(dx::script::object(player, "inHand") == weapon);
                CHECK(std::none_of(keys.begin(), keys.end(), [](const auto& key) { return key.first == commandOf(dx::gamepad::Action::Reload) && key.second; }));
            }
            SECTION("a menu opening while X is held does not put away")
            {
                button(SDL_GAMEPAD_BUTTON_WEST, true);
                dx::vm::Call(player, dx::Name("ShowInventoryWindow")).run();
                REQUIRE(dx::extension::menuOpen());
                pad.update(&world, 0.5f);
                button(SDL_GAMEPAD_BUTTON_WEST, false);
                CHECK(dx::script::object(player, "inHand") == item);
            }
            SECTION("a stalled frame does not turn an X tap into a put away")
            {
                button(SDL_GAMEPAD_BUTTON_WEST, true);
                pad.update(&world, 2.0f);
                button(SDL_GAMEPAD_BUTTON_WEST, false);
                REQUIRE(keys.size() == 2);
                CHECK(keys.front() == std::make_pair(commandOf(dx::gamepad::Action::Reload), true));
                settle();
                CHECK(dx::script::object(player, "inHand") == item);
            }
            SECTION("a button let go while a radial is open lets go of its command")
            {
                std::string jump = commandOf(dx::gamepad::Action::Interact);
                button(SDL_GAMEPAD_BUTTON_SOUTH, true);
                button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
                button(SDL_GAMEPAD_BUTTON_SOUTH, false);
                REQUIRE(keys.size() == 2);
                CHECK(keys.back() == std::make_pair(jump, false));
                button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, false);
                button(SDL_GAMEPAD_BUTTON_SOUTH, true);
                REQUIRE(keys.size() == 3);
                CHECK(keys.back() == std::make_pair(jump, true));
                button(SDL_GAMEPAD_BUTTON_SOUTH, false);
            }
            SECTION("unplugging with a radial open lets go of the held commands")
            {
                std::string jump = commandOf(dx::gamepad::Action::Interact);
                button(SDL_GAMEPAD_BUTTON_SOUTH, true);
                button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
                pad.unplugged();
                CHECK(std::count(keys.begin(), keys.end(), std::make_pair(jump, false)) == 1);
                CHECK(std::none_of(keys.begin(), keys.end(), [](const auto& key) { return key.first.empty(); }));
                dx::vm::Call(dx::extension::rootWindow(), dx::Name("PopWindow")).run();
            }
            SECTION("another pad takes over a radial and an unplug without the main menu")
            {
                SDL_JoystickID other = attachPad();
                REQUIRE(other != 0);
                padEvent(pad, SDL_EVENT_GAMEPAD_ADDED, other);
                std::string jump = commandOf(dx::gamepad::Action::Interact);
                button(SDL_GAMEPAD_BUTTON_SOUTH, true);
                button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
                pad.update(&world, 0.1f);
                REQUIRE(pad.timeScale() < 1.0f);
                // The other pad's first press closes the wheel and lets go of the held jump.
                padEvent(pad, SDL_EVENT_GAMEPAD_BUTTON_DOWN, other, SDL_GAMEPAD_BUTTON_DPAD_UP);
                CHECK(pad.activeController() == other);
                CHECK(std::count(keys.begin(), keys.end(), std::make_pair(jump, false)) == 1);
                pad.update(&world, 0.2f);
                CHECK(pad.timeScale() == 1.0f);
                padEvent(pad, SDL_EVENT_GAMEPAD_BUTTON_UP, other, SDL_GAMEPAD_BUTTON_DPAD_UP);
                // Unplugging the pad in play falls back to the first one and stays in play.
                padEvent(pad, SDL_EVENT_GAMEPAD_REMOVED, other);
                CHECK(pad.activeController() == id);
                CHECK_FALSE(dx::extension::menuOpen());
                padEvent(pad, SDL_EVENT_GAMEPAD_REMOVED, id);
                CHECK(pad.activeController() == 0);
                CHECK(dx::extension::menuOpen());
                dx::vm::Call(dx::extension::rootWindow(), dx::Name("PopWindow")).run();
                SDL_DetachVirtualJoystick(other);
            }
            SECTION("a d-pad held into play stops repeating in later menus")
            {
                dx::console::execute(player, "ShowMainMenu");
                REQUIRE(dx::extension::menuOpen());
                button(SDL_GAMEPAD_BUTTON_DPAD_DOWN, true);
                dx::vm::Call(dx::extension::rootWindow(), dx::Name("PopWindow")).run();
                REQUIRE_FALSE(dx::extension::menuOpen());
                button(SDL_GAMEPAD_BUTTON_DPAD_DOWN, false);
                dx::console::execute(player, "ShowMainMenu");
                REQUIRE(dx::extension::menuOpen());
                dx::UObject* focus = dx::extension::focusWindow();
                hold(1.0f);
                CHECK(dx::extension::focusWindow() == focus);
                dx::vm::Call(dx::extension::rootWindow(), dx::Name("PopWindow")).run();
            }
            SECTION("crouch held into a radial stands up when let go there")
            {
                dx::UProperty* toggle = player->cls->findProperty(dx::Name("bToggleCrouch"));
                REQUIRE(toggle != nullptr);
                toggle->fromText(player->data + toggle->offset, "True");
                button(SDL_GAMEPAD_BUTTON_EAST, true);
                CHECK(dx::pawn::bDuck(player) == 1);
                button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
                REQUIRE(pad.timeScale() == 1.0f);
                pad.update(&world, 0.1f);
                REQUIRE(pad.timeScale() < 1.0f);
                button(SDL_GAMEPAD_BUTTON_EAST, false);
                CHECK(dx::pawn::bDuck(player) == 0);
                button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, false);
                toggle->fromText(player->data + toggle->offset, "False");
            }
            SECTION("a tap begun before a radial opened does not go off after it closes")
            {
                std::string view = commandOf(dx::gamepad::Action::Inventory);
                button(SDL_GAMEPAD_BUTTON_BACK, true);
                button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
                pad.update(&world, 0.1f);
                button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, false);
                button(SDL_GAMEPAD_BUTTON_BACK, false);
                CHECK(std::none_of(keys.begin(), keys.end(), [&view](const auto& key) { return key.first == view; }));
                CHECK_FALSE(dx::extension::menuOpen());
            }
        }
        SDL_DetachVirtualJoystick(id);
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
        dx::console::resetInput(player);
    }
    dx::objects::unloadPackage(dx::Name("01_NYC_UNATCOIsland"));
}

TEST_CASE("the last pad used is the one in play and the other lets go of its commands", "[gamepad]")
{
    REQUIRE(SDL_InitSubSystem(SDL_INIT_GAMEPAD));
    SDL_JoystickID first = attachPad();
    SDL_JoystickID second = attachPad();
    REQUIRE(first != 0);
    REQUIRE(second != 0);
    // Earlier tests can leave a menu up, which would turn the buttons into menu keys.
    dx::extension::reset();
    REQUIRE_FALSE(dx::extension::menuOpen());
    {
        std::vector<std::pair<std::string, bool>> keys;
        dx::game::GamepadInput pad({ .player = [] { return nullptr; }, .sendKey = [](uint8_t, bool) {}, .command = [&](const std::string& commands, bool down) { keys.emplace_back(commands, down); }, .editText = nullptr });
        padEvent(pad, SDL_EVENT_GAMEPAD_ADDED, first);
        padEvent(pad, SDL_EVENT_GAMEPAD_ADDED, second);
        CHECK(pad.activeController() == first);
        std::string jump = commandOf(dx::gamepad::Action::Interact);
        std::string y = commandOf(dx::gamepad::Action::Jump);
        padEvent(pad, SDL_EVENT_GAMEPAD_BUTTON_DOWN, first, SDL_GAMEPAD_BUTTON_SOUTH);
        REQUIRE(keys == std::vector<std::pair<std::string, bool>> { { jump, true } });

        SECTION("a button press switches pads and releases what the old one held")
        {
            padEvent(pad, SDL_EVENT_GAMEPAD_BUTTON_DOWN, second, SDL_GAMEPAD_BUTTON_NORTH);
            CHECK(pad.activeController() == second);
            CHECK(keys == std::vector<std::pair<std::string, bool>> { { jump, true }, { jump, false }, { y, true } });
            // The old pad's buttons no longer reach the game.
            padEvent(pad, SDL_EVENT_GAMEPAD_BUTTON_UP, first, SDL_GAMEPAD_BUTTON_SOUTH);
            padEvent(pad, SDL_EVENT_GAMEPAD_BUTTON_DOWN, second, SDL_GAMEPAD_BUTTON_NORTH);
            CHECK(keys.size() == 3);
            padEvent(pad, SDL_EVENT_GAMEPAD_BUTTON_UP, second, SDL_GAMEPAD_BUTTON_NORTH);
            CHECK(keys.back() == std::make_pair(y, false));
            // Holding the same button on both pads across a switch back still pairs up.
            padEvent(pad, SDL_EVENT_GAMEPAD_BUTTON_DOWN, second, SDL_GAMEPAD_BUTTON_SOUTH);
            padEvent(pad, SDL_EVENT_GAMEPAD_BUTTON_DOWN, first, SDL_GAMEPAD_BUTTON_SOUTH);
            CHECK(pad.activeController() == first);
            padEvent(pad, SDL_EVENT_GAMEPAD_BUTTON_UP, first, SDL_GAMEPAD_BUTTON_SOUTH);
            CHECK(std::count(keys.begin(), keys.end(), std::make_pair(jump, true)) == std::count(keys.begin(), keys.end(), std::make_pair(jump, false)));
        }
        SECTION("an axis pushed past the used threshold switches pads")
        {
            padEvent(pad, SDL_EVENT_GAMEPAD_AXIS_MOTION, second, SDL_GAMEPAD_AXIS_LEFTX, 8000);
            CHECK(pad.activeController() == first);
            CHECK(keys.size() == 1);
            padEvent(pad, SDL_EVENT_GAMEPAD_AXIS_MOTION, second, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 30000);
            CHECK(pad.activeController() == second);
            CHECK(keys.back() == std::make_pair(jump, false));
            padEvent(pad, SDL_EVENT_GAMEPAD_BUTTON_UP, first, SDL_GAMEPAD_BUTTON_SOUTH);
            CHECK(keys.size() == 2);
        }
        SECTION("removing the pad in play hands over to the other one")
        {
            padEvent(pad, SDL_EVENT_GAMEPAD_REMOVED, first);
            CHECK(pad.activeController() == second);
            CHECK(keys.back() == std::make_pair(jump, false));
            padEvent(pad, SDL_EVENT_GAMEPAD_BUTTON_DOWN, second, SDL_GAMEPAD_BUTTON_NORTH);
            CHECK(keys.back() == std::make_pair(y, true));
            CHECK(keys.size() == 3);
            padEvent(pad, SDL_EVENT_GAMEPAD_REMOVED, second);
            CHECK(pad.activeController() == 0);
            CHECK(keys.back() == std::make_pair(y, false));
        }
        SECTION("removing the other pad leaves the one in play alone")
        {
            padEvent(pad, SDL_EVENT_GAMEPAD_REMOVED, second);
            CHECK(pad.activeController() == first);
            CHECK(keys.size() == 1);
            padEvent(pad, SDL_EVENT_GAMEPAD_BUTTON_UP, first, SDL_GAMEPAD_BUTTON_SOUTH);
            CHECK(keys.back() == std::make_pair(jump, false));
        }
    }
    SDL_DetachVirtualJoystick(second);
    SDL_DetachVirtualJoystick(first);
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
}

TEST_CASE("the pad used last picks the prompts the Auto setting shows", "[gamepad]")
{
    REQUIRE(SDL_InitSubSystem(SDL_INIT_GAMEPAD));
    // Virtual pads with the vendor and product of a DualSense and a Switch Pro Controller,
    // which SDL takes for those pads.
    SDL_JoystickID xbox = attachPad();
    SDL_JoystickID sony = attachPad(0x054c, 0x0ce6);
    SDL_JoystickID nintendo = attachPad(0x057e, 0x2009);
    REQUIRE(xbox != 0);
    REQUIRE(sony != 0);
    REQUIRE(nintendo != 0);
    CHECK(SDL_GetGamepadTypeForID(sony) == SDL_GAMEPAD_TYPE_PS5);
    CHECK(SDL_GetGamepadTypeForID(nintendo) == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO);
    dx::extension::reset();
    dx::glyphs::Style before = dx::glyphs::padStyle();
    {
        dx::game::GamepadInput pad({ .player = [] { return nullptr; }, .sendKey = [](uint8_t, bool) {}, .editText = nullptr });
        padEvent(pad, SDL_EVENT_GAMEPAD_ADDED, xbox);
        CHECK(dx::glyphs::padStyle() == dx::glyphs::Style::Xbox);
        // A pad just connected is taken to be the one picked up.
        padEvent(pad, SDL_EVENT_GAMEPAD_ADDED, sony);
        CHECK(dx::glyphs::padStyle() == dx::glyphs::Style::PlayStation);
        padEvent(pad, SDL_EVENT_GAMEPAD_ADDED, nintendo);
        CHECK(dx::glyphs::padStyle() == dx::glyphs::Style::Switch);
        // A press, or a push past the used threshold, moves them; a light push does not.
        padEvent(pad, SDL_EVENT_GAMEPAD_BUTTON_DOWN, xbox, SDL_GAMEPAD_BUTTON_SOUTH);
        CHECK(dx::glyphs::padStyle() == dx::glyphs::Style::Xbox);
        padEvent(pad, SDL_EVENT_GAMEPAD_AXIS_MOTION, sony, SDL_GAMEPAD_AXIS_LEFTX, 8000);
        CHECK(dx::glyphs::padStyle() == dx::glyphs::Style::Xbox);
        padEvent(pad, SDL_EVENT_GAMEPAD_AXIS_MOTION, sony, SDL_GAMEPAD_AXIS_LEFTX, -30000);
        CHECK(dx::glyphs::padStyle() == dx::glyphs::Style::PlayStation);
        // A release is not a use.
        padEvent(pad, SDL_EVENT_GAMEPAD_BUTTON_UP, xbox, SDL_GAMEPAD_BUTTON_SOUTH);
        CHECK(dx::glyphs::padStyle() == dx::glyphs::Style::PlayStation);
        // Unplugging the pad in use goes back to the one used before it.
        padEvent(pad, SDL_EVENT_GAMEPAD_REMOVED, sony);
        CHECK(dx::glyphs::padStyle() == dx::glyphs::Style::Xbox);
        padEvent(pad, SDL_EVENT_GAMEPAD_BUTTON_DOWN, nintendo, SDL_GAMEPAD_BUTTON_EAST);
        CHECK(dx::glyphs::padStyle() == dx::glyphs::Style::Switch);
    }
    dx::glyphs::setPadStyle(before);
    SDL_DetachVirtualJoystick(nintendo);
    SDL_DetachVirtualJoystick(sony);
    SDL_DetachVirtualJoystick(xbox);
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
}