#include "engine/actions.h"
#include "engine/gamepad.h"
#include "engine/input.h"
#include "deusex/startup.h"
#include "test_paths.h"

#include <catch_amalgamated.hpp>

using namespace dx::actions;

namespace {
    constexpr Control padA = padButton(dx::gamepad::A);
    constexpr Control padX = padButton(dx::gamepad::X);
    constexpr Control padLT = padButton(dx::gamepad::LeftTrigger);
    constexpr Control padUp = padButton(dx::gamepad::DPadUp);
    constexpr Control keyS = key('S');
    constexpr Control keySpace = key(dx::IK_Space);
}

TEST_CASE("an action takes only the bindings that fit what it reads", "[actions]")
{
    Context play("Play", "Play");
    Action& jump = play.add("Jump", "Jump", Reads::Button, { { padA }, { keySpace } });
    Action& move = play.add("Move", "Move", Reads::Stick, { { padStick(leftStick), How::Move } });
    Action& look = play.add("Look", "Look", Reads::Look, { { padStick(rightStick), How::Move }, { mouseMotion(), How::Move }, { gyro(), How::Move } });
    CHECK(play.find("Jump") == &jump);
    CHECK(play.find("Fly") == nullptr);
    CHECK_FALSE(jump.rebound());
    CHECK(jump.bindings() == jump.defaults());

    int version = play.version();
    CHECK(jump.bind(std::vector<Binding> { { padX }, { padDPad() }, { key(dx::IK_LeftMouse) } }));
    CHECK(jump.rebound());
    CHECK(play.version() != version);
    CHECK(jump.bindings().front().control == padX);
    // A stick moved is not a press, and a button is not a turn.
    CHECK_FALSE(jump.bind(std::vector<Binding> { { padStick(leftStick), How::Move } }));
    CHECK(jump.bindings().front().control == padX);
    CHECK_FALSE(move.bind(std::vector<Binding> { { padA } }));
    CHECK_FALSE(move.bind(std::vector<Binding> { { mouseMotion(), How::Move } }));
    CHECK(move.bind(std::vector<Binding> { { padStick(rightStick), How::Move } }));
    CHECK_FALSE(look.bind(std::vector<Binding> { { padA } }));

    CHECK(jump.bind(std::nullopt));
    CHECK_FALSE(jump.rebound());
    CHECK(jump.shown(Device::Gamepad)->control == padA);
    CHECK(jump.shown(Device::Keyboard)->control == keySpace);
    CHECK_FALSE(move.shown(Device::Keyboard).has_value());
}

TEST_CASE("a press goes to the topmost layer that binds it and stays its until let go", "[actions]")
{
    Context play("Play", "Play");
    Action& jump = play.add("Jump", "Jump", Reads::Button, { { padA } });
    Action& reload = play.add("Reload", "Reload", Reads::Button, { { padX } });
    Context wheel("Radial", "Radial");
    Action& use = wheel.add("Use", "Use", Reads::Button, { { padA } });

    Router router;
    router.begin();
    router.push(play, Grip::Binds);
    Press press = router.pressed(padA);
    CHECK(press.context == &play);
    REQUIRE(press.hits.size() == 1);
    CHECK(press.hits[0].action == &jump);
    CHECK(router.held(padA));
    CHECK(router.owner(padA) == &play);
    // Down already: a second press is nothing.
    CHECK(router.pressed(padA).context == nullptr);

    // The wheel opens over play while A is held. A is still play's; X, which the wheel does not
    // bind, still reaches play under it.
    router.begin();
    router.push(wheel, Grip::Binds);
    router.push(play, Grip::Binds);
    CHECK(router.orphaned().empty());
    CHECK(router.owner(padA) == &play);
    CHECK(router.pressed(padX).hits[0].action == &reload);
    CHECK(router.released(padX).hits[0].action == &reload);
    Press up = router.released(padA);
    CHECK(up.context == &play);
    CHECK(up.hits[0].action == &jump);
    CHECK_FALSE(router.held(padA));
    CHECK(router.released(padA).context == nullptr);

    // Pressed now, A is the wheel's.
    CHECK(router.pressed(padA).hits[0].action == &use);
    // The wheel closes with A down: A is given up once, and is nobody's until it goes up.
    router.begin();
    router.push(play, Grip::Binds);
    std::vector<std::pair<Control, Press>> lost = router.orphaned();
    REQUIRE(lost.size() == 1);
    CHECK(lost[0].first == padA);
    CHECK(lost[0].second.hits[0].action == &use);
    CHECK(router.orphaned().empty());
    CHECK(router.held(padA));
    CHECK(router.owner(padA) == nullptr);
    CHECK(router.pressed(padA).context == nullptr);
    CHECK(router.released(padA).context == nullptr);
    CHECK(router.pressed(padA).hits[0].action == &jump);

    // The device goes: what was held is handed back and nothing is.
    std::vector<std::pair<Control, Press>> held = router.forget();
    REQUIRE(held.size() == 1);
    CHECK(held[0].second.hits[0].action == &jump);
    CHECK_FALSE(router.held(padA));
}

TEST_CASE("a layer's grip decides what the layers under it see", "[actions]")
{
    Context play("Play", "Play");
    Action& jump = play.add("Jump", "Jump", Reads::Button, { { padA } });
    play.add("Reload", "Reload", Reads::Button, { { padX } });
    Context menu("Menu", "Menu");
    Action& select = menu.add("Select", "Select", Reads::Button, { { padA } });
    Context watch("Watch", "Watch");
    Action& seen = watch.add("Seen", "Seen", Reads::Button, { { padA } });

    Router router;
    // A menu takes every press, bound or not.
    router.push(menu, Grip::Takes);
    router.push(play, Grip::Binds);
    Press press = router.pressed(padX);
    CHECK(press.context == &menu);
    CHECK(press.hits.empty());
    CHECK(router.owner(padX) == &menu);
    router.released(padX);
    press = router.pressed(padA);
    REQUIRE(press.hits.size() == 1);
    CHECK(press.hits[0].action == &select);
    router.released(padA);

    // A layer that shares lets the one under it have the press as well.
    router.begin();
    router.push(watch, Grip::Shares);
    router.push(play, Grip::Binds);
    press = router.pressed(padA);
    CHECK(press.context == &watch);
    REQUIRE(press.hits.size() == 2);
    CHECK(press.hits[0].action == &seen);
    CHECK(press.hits[1].action == &jump);
    router.released(padA);

    // Nothing binds it: the press is nobody's, but still held.
    router.begin();
    router.push(play, Grip::Binds);
    press = router.pressed(padLT);
    CHECK(press.context == nullptr);
    CHECK(router.held(padLT));
    CHECK(router.owner(padLT) == nullptr);
    CHECK(router.orphaned().empty());
}

TEST_CASE("a control's tap and long press are found together, and a chord wins over the plain press", "[actions]")
{
    Context play("Play", "Play");
    Action& reload = play.add("Reload", "Reload", Reads::Button, { { padX } });
    Action& putAway = play.add("PutAway", "Put away", Reads::Button, { { padX, How::LongPress, 0.35f } });
    Action& slots = play.add("QuickSlots", "Quick slots", Reads::Button, { { padDPad() } });
    Action& lean = play.add("Lean", "Lean", Reads::Button, { { padLT, How::LongPress, 0.4f } });
    Action& flashlight = play.add("Flashlight", "Flashlight", Reads::Button, { { .control = padUp, .with = padLT } });

    Router router;
    router.push(play, Grip::Binds);
    Press press = router.pressed(padX);
    REQUIRE(press.hits.size() == 2);
    REQUIRE(press.find(How::Press) != nullptr);
    CHECK(press.find(How::Press)->action == &reload);
    REQUIRE(press.find(How::LongPress) != nullptr);
    CHECK(press.find(How::LongPress)->action == &putAway);
    CHECK(press.find(How::LongPress)->binding.holdSeconds == 0.35f);
    CHECK(press.find(How::Hold) == nullptr);
    router.released(padX);

    // A direction on its own is the whole d-pad's action.
    press = router.pressed(padUp);
    REQUIRE(press.hits.size() == 1);
    CHECK(press.hits[0].action == &slots);
    CHECK(router.held(padDPad()));
    router.released(padUp);
    CHECK_FALSE(router.held(padDPad()));

    // With the trigger held, the chord's action alone.
    CHECK(router.pressed(padLT).hits[0].action == &lean);
    press = router.pressed(padUp);
    REQUIRE(press.hits.size() == 1);
    CHECK(press.hits[0].action == &flashlight);
    router.released(padUp);
    router.released(padLT);
}

TEST_CASE("keys fit their modifiers by the context's rule", "[actions]")
{
    Context play("Play", "Play", ModifierRule::AtLeast);
    Action& jump = play.add("Jump", "Jump", Reads::Button, { { keySpace } });
    Action& run = play.add("Run", "Run", Reads::Button, { { key(dx::IK_Shift) } });
    Action& fire = play.add("Fire", "Fire", Reads::Button, { { key(dx::IK_LeftMouse) } });
    Context editor("Editor", "Editor", ModifierRule::Exact);
    Action& save = editor.add("Save", "Save", Reads::Button, { { .control = keyS, .modifiers = ctrl } });
    Action& scale = editor.add("Scale", "Scale", Reads::Button, { { keyS } });

    Router router;
    router.push(play, Grip::Binds);
    // Space still jumps while Shift is held to run, and Shift is not its own modifier.
    CHECK(router.pressed(key(dx::IK_Shift), shift).hits[0].action == &run);
    CHECK(router.pressed(keySpace, shift).hits[0].action == &jump);
    CHECK(router.pressed(key(dx::IK_LeftMouse), shift).hits[0].action == &fire);
    router.forget();

    router.begin();
    router.push(editor, Grip::Binds);
    Press press = router.pressed(keyS, ctrl);
    REQUIRE(press.hits.size() == 1);
    CHECK(press.hits[0].action == &save);
    router.released(keyS);
    press = router.pressed(keyS);
    REQUIRE(press.hits.size() == 1);
    CHECK(press.hits[0].action == &scale);
    router.released(keyS);
    CHECK(router.pressed(keyS, ctrl | shift).hits.empty());
}

TEST_CASE("what moves is read by the topmost layer that binds it", "[actions]")
{
    Context play("Play", "Play");
    Action& move = play.add("Move", "Move", Reads::Stick, { { padStick(leftStick), How::Move } });
    Action& look = play.add("Look", "Look", Reads::Look, { { padStick(rightStick), How::Move }, { mouseMotion(), How::Move } });
    Action& lean = play.add("LeanStick", "Lean", Reads::Stick, { { .control = padStick(leftStick), .how = How::Move, .with = padLT } });
    Context menu("Menu", "Menu");
    Action& navigate = menu.add("Navigate", "Navigate", Reads::Stick, { { padStick(leftStick), How::Move } });
    Action& scroll = menu.add("Scroll", "Scroll", Reads::Stick, { { padStick(rightStick), How::MoveVertical } });

    Router router;
    router.push(play, Grip::Binds);
    CHECK(router.reading(padStick(leftStick))->action == &move);
    CHECK(router.reading(padStick(rightStick))->action == &look);
    CHECK(router.reading(mouseMotion())->action == &look);
    CHECK_FALSE(router.reading(gyro()).has_value());
    // The first that fits: with the trigger held, still Move, which comes before the chord.
    router.pressed(padLT);
    CHECK(router.reading(padStick(leftStick))->action == &move);
    CHECK(lean.bindings()[0].with == padLT);
    router.released(padLT);

    router.begin();
    router.push(menu, Grip::Takes);
    router.push(play, Grip::Binds);
    CHECK(router.reading(padStick(leftStick))->action == &navigate);
    CHECK(router.reading(padStick(rightStick))->action == &scroll);
    CHECK(router.reading(padStick(rightStick))->binding.how == How::MoveVertical);
    // The menu does not bind the mouse's motion, so play under it still reads it.
    CHECK(router.reading(mouseMotion())->action == &look);
}

TEST_CASE("controller bindings read back from their text", "[actions]")
{
    std::vector<Binding> bindings {
        { padX },
        { padX, How::LongPress, 0.35f },
        { padButton(dx::gamepad::LeftShoulder), How::Hold },
        { .control = padUp, .with = padLT },
        { padDPad() },
        { padStick(leftStick), How::Move },
        { padStick(rightStick), How::MoveVertical },
        { gyro(), How::Move },
        { mouseMotion(), How::Move },
        { .control = padButton(dx::gamepad::RightPaddle1), .how = How::Hold, .shown = false },
    };
    CHECK(text(bindings[0]) == "pad:x");
    CHECK(text(bindings[1]) == "pad:x long 0.35");
    CHECK(text(bindings[2]) == "pad:lb hold");
    CHECK(text(bindings[3]) == "pad:lt+pad:up");
    CHECK(text(bindings[4]) == "dpad");
    CHECK(text(bindings[5]) == "stick:left");
    CHECK(text(bindings[6]) == "stick:right vertical");
    CHECK(text(bindings[9]) == "pad:r4 hold hidden");
    for (const Binding& binding : bindings) {
        INFO(text(binding));
        CHECK(parse(text(binding)) == binding);
    }
    CHECK(parseList(text(bindings)) == bindings);
    CHECK(text(std::vector<Binding> {}) == "none");
    CHECK(parseList("none")->empty());
    CHECK(parse("  Pad:LB   Hold ") == Binding { padButton(dx::gamepad::LeftShoulder), How::Hold });

    for (const char* wrong : { "", "pad:", "pad:nothing", "x", "pad:x long", "pad:x long soon", "pad:x long -1", "stick:left hold", "pad:x vertical", "ctrl+pad:x", "stick:left+pad:x", "pad:x sideways" }) {
        INFO(wrong);
        CHECK_FALSE(parse(wrong).has_value());
    }
    CHECK_FALSE(parseList("pad:x, nonsense").has_value());
}

TEST_CASE("key bindings read back from their text", "[actions][data]")
{
    dx::engine::initialize(dx::test::gameData());
    Binding save { .control = keyS, .modifiers = ctrl | shift };
    CHECK(text(save) == "ctrl+shift+key:S");
    CHECK(parse("ctrl+shift+key:S") == save);
    CHECK(parse("key:space") == Binding { keySpace });
    CHECK(text(Binding { key(dx::IK_LeftMouse) }) == "key:LeftMouse");
    CHECK(parse("key:LeftMouse hold") == Binding { key(dx::IK_LeftMouse), How::Hold });
    CHECK_FALSE(parse("key:NoSuchKey").has_value());
}

TEST_CASE("only what the player changed is saved, and what does not fit is left out", "[actions]")
{
    Context play("Play", "Play");
    Action& jump = play.add("Jump", "Jump", Reads::Button, { { padA } });
    Action& reload = play.add("Reload", "Reload", Reads::Button, { { padX } });
    Action& move = play.add("Move", "Move", Reads::Stick, { { padStick(leftStick), How::Move } });
    Context menu("Menu", "Menu");
    Action& select = menu.add("Select", "Select", Reads::Button, { { padA } });
    std::vector<Context*> contexts { &play, &menu };

    CHECK(saved(contexts).empty());
    REQUIRE(jump.bind(std::vector<Binding> { { padX }, { padButton(dx::gamepad::LeftPaddle1) } }));
    REQUIRE(reload.bind(std::vector<Binding> {}));
    Saved kept = saved(contexts);
    REQUIRE(kept.size() == 2);
    CHECK(kept[0] == std::pair<std::string, std::string> { "Play.Jump", "pad:x, pad:l4" });
    CHECK(kept[1] == std::pair<std::string, std::string> { "Play.Reload", "none" });

    // Applying puts back what is not named, by context and action in any case.
    REQUIRE(select.bind(std::vector<Binding> { { padX } }));
    std::vector<std::string> problems = apply(contexts, { { "play.jump", "pad:y" }, { "Play.Move", "pad:a" }, { "Play.Fly", "pad:b" }, { "Jump", "pad:b" }, { "Play.Reload", "pad:b sideways" } });
    CHECK(problems.size() == 4);
    CHECK(jump.bindings() == std::vector<Binding> { { padButton(dx::gamepad::Y) } });
    CHECK_FALSE(move.rebound());
    CHECK_FALSE(reload.rebound());
    CHECK_FALSE(select.rebound());
}
