#pragma once

#include "core/platform.h"
#include "engine/actions.h"
#include "engine/gyro.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dx {
    namespace gamepad {
        // The controller's actions. Everything that asks which button does what, or which glyph
        // stands for an action, asks here: the commands sent to the game, the native shortcuts
        // (radials, quick slots, holds), the menus' shortcuts, the prompts and the layout
        // diagram. No other code names a button for an action. Each is an action of the input
        // system (engine/actions.h), bound by default as the table in gamepad.cc says and after
        // that as the player has it.

        // Physical buttons, named by the Xbox layout and positional on every pad: A is the
        // bottom face button. The triggers count as buttons once pulled. The back paddles of
        // pads that have them (Xbox Elite, DualSense Edge, Steam Deck) come last, in SDL's order
        // and named as the Steam Deck's: R4 and L4 the upper pair (Elite P1 and P3), R5 and L5
        // the lower (P2 and P4).
        enum Button : uint8_t {
            A,
            B,
            X,
            Y,
            LeftShoulder,
            RightShoulder,
            View,
            Menu,
            LeftStick,
            RightStick,
            LeftTrigger,
            RightTrigger,
            DPadUp,
            DPadDown,
            DPadLeft,
            DPadRight,
            RightPaddle1,
            LeftPaddle1,
            RightPaddle2,
            LeftPaddle2,
            ButtonCount,
        };

        // Remapping as it was before the actions had bindings of their own, in [Ambrosia.Gamepad]
        // of DeusEx.ini: the button whose role each button takes in play, or ButtonCount for
        // none. Read only to carry an old ini over (loadBindings).
        using Layout = std::array<Button, ButtonCount>;
        Layout defaultLayout();
        // The layout from each button's ini value, in button order: a button's name (any
        // case), "none", or empty, or a name it does not know, for itself.
        Layout parseLayout(std::span<const std::string> values);

        // Everything the pad does, in play, in the radials and in menus.
        enum class Action : uint8_t {
            // Play.
            Move,
            Look,
            Interact,
            Crouch,
            Reload,
            PutAway,
            Jump,
            Inventory,
            QuickSave,
            MainMenu,
            QuickLoad,
            Scope,
            Laser,
            Lean,
            Fire,
            BeltRadial,
            AugRadial,
            QuickSlots,
            // Held, gyro aiming stops at once, so the controller can be moved back to a
            // comfortable place without turning the view, as a mouse is lifted off its pad.
            // The back paddles do it too, on pads that have them.
            GyroOff,
            // While a radial is open.
            RadialUse,
            RadialAssign,
            SwitchAmmo,
            // Every menu.
            MenuSelect,
            MenuBack,
            MenuNavigate,
            MenuScroll,
            PreviousTab,
            NextTab,
            // The inventory screen.
            ChangeAmmo,
            Equip,
            Drop,
            MoveItem,
            PlaceItem,
            ClearSlot,
            Sort,
            // The other persona screens.
            ActivateAug,
            UpgradeAug,
            UseCell,
            UpgradeSkill,
            // The new game screen's skills.
            DowngradeSkill,
            HealAll,
            DeleteNote,
            // A security computer's cameras.
            PanCamera,
            ZoomIn,
            ZoomOut,
            // Computers and keypads.
            Hack,
            Autologin,
            // The Controller Bindings screen: leaves the chosen row's action without a button.
            ClearBinding,
        };

        inline constexpr int actionCount = static_cast<int>(Action::ClearBinding) + 1;

        // What actions are live together, each a context of the input system.
        enum class Set : uint8_t {
            Play,
            // While a radial is open.
            Radial,
            // Every menu, and then the screens that have shortcuts of their own.
            Menu,
            Inventory,
            Persona,
            Camera,
            Computer,
        };

        inline constexpr int setCount = static_cast<int>(Set::Computer) + 1;

        // How an action is performed with its button.
        enum class Input : uint8_t {
            // A press. A button with a LongPress as well does this on a tap.
            Press,
            // Held past holdSeconds; letting go sooner is a tap, the button's Press.
            LongPress,
            // Held for as long as the action lasts, such as a radial staying open.
            Hold,
            // Moving the stick, rather than clicking it.
            Stick,
            // Moving the stick up and down.
            StickVertical,
            // Any d-pad direction, each doing the action its own way.
            DPad,
        };

        struct Control {
            Button button = ButtonCount;
            Input input = Input::Press;
        };

        // One way to perform an action, as it is by default. An action may have several; the
        // first is its button, the second, if shown, is drawn beside it as an alternative
        // ("A / X").
        struct Mapping {
            Action action;
            Control control {};
            // The console command the action runs: pressed and let go as a key bound to it
            // would be for a Press, once for a LongPress.
            const char* command = nullptr;
            float holdSeconds = 0;
            // The action's name on the controller layout diagram, and a note under it.
            const char* label = nullptr;
            const char* hint = nullptr;
            // False for a way that works but is not drawn, as View and Menu also back out of menus.
            bool shown = true;
        };

        // The defaults, and an action's first row of them: its name, note and command.
        std::span<const Mapping> mappings();
        const Mapping& mapping(Action action);

        // The actions as the input system has them.
        Set setOf(Action action);
        actions::Context& context(Set set);
        // Every context, for saving and loading bindings.
        std::vector<actions::Context*> contexts();
        actions::Action& entry(Action action);
        // The Action an input action is, or none when it is not one of these.
        std::optional<Action> actionOf(const actions::Action* entry);
        // The actions of a press's bindings.
        bool performs(const actions::Press& press, Action action);
        // Gives every action the bindings [Ambrosia.Bindings] in DeusEx.ini has for it (a key
        // for each action rebound, as "Play.Jump=pad:a, pad:l4": see actions::text), and its
        // defaults otherwise. An ini from before, with roles in [Ambrosia.Gamepad] and no
        // bindings, is carried over and saved. Returns what was left out and why.
        std::vector<std::string> loadBindings();
        // Writes the bindings that differ from the defaults there, and clears the rest. False
        // when the ini could not be saved.
        bool saveBindings();
        // An old layout as the bindings it stood for: each play action's presses on the buttons
        // that had its buttons' roles. What cannot be said that way (a d-pad direction with
        // another's role, or its role on another button) is left as it was by default and
        // named in `problems`.
        void applyLayout(const Layout& layout, std::vector<std::string>& problems);

        // Changing a button, as the Controller Bindings screen does. An action has a button to
        // change when it is one of play's or the radials' and its first way is a button pressed
        // or held, not a stick or the d-pad.
        bool rebindable(Action action);

        // Whether an action runs once, so that it can be a tap or a long press alike: one of
        // play's with a command. The rest last as long as the button is down (firing,
        // crouching, leaning, a radial) or are not a button's, and keep the kind of press they
        // have.
        bool oneShot(Action action);
        // How long an action is held for when it is a long press: its own time where it has
        // one by default, as Quick save's, which is long so as not to go off by mistake.
        float holdTime(Action action);

        enum class Rebound : uint8_t {
            Done,
            // It is on that button, pressed that way, already.
            Same,
            NotRebindable,
            // The d-pad's directions are bound together.
            DPad,
            // The button would have a long press together with a hold or an action that lasts
            // as long as it is down: those act as the button goes down, before a long press can
            // be told from a tap.
            HoldWithLongPress,
            // The action that has `target` cannot go without a button (unbindable).
            Needed,
        };
        // Whether an action can be left with no button: any whose button changes but Main
        // menu, without which a pad alone could not get back to the screen that binds it.
        bool unbindable(Action action);
        // Leaves an action with no way to perform it, spare ways included. Returns whether it
        // had any and may go without.
        bool unbind(Action action);

        // Puts an action's button (its first way) on `target`. `held` says whether as a long
        // press or a tap, for an action that can be either (oneShot); with none, or for the
        // rest, it stays pressed as it was. Another action of the same context that had `target`
        // for that kind of press (a tap or hold, or a long press) loses it and is left with no
        // button, and is named in `displaced` when that is given; a way on `target` that is not
        // drawn, as a paddle's gyro off, is only given up. Refused, changing nothing, as Rebound
        // says.
        Rebound rebind(Action action, Button target, std::optional<bool> held = std::nullopt, std::optional<Action>* displaced = nullptr);
        // Puts play's and the radials' actions back on their default buttons.
        void resetBindings();

        // What follows answers from the bindings in effect.
        // An action's first, primary way, with button ButtonCount when it has none.
        Control control(Action action);
        Button button(Action action);
        // Its second shown way, if any, with button ButtonCount otherwise.
        Control alternative(Action action);
        // Whether an action is one of play's, the radials' included.
        bool playAction(Action action);
        // The control the prompts and the layout diagram draw for an action.
        Control shownControl(Action action);
        // Whether pressing this button performs the action: Press, LongPress, Hold, or any
        // d-pad direction for DPad. Moving a stick is not a press.
        bool triggers(Action action, Button button);
        // The play action that is this button's long press, sharing it with a tap, or none.
        std::optional<Action> longPressOn(Button button);
        // The stick that performs an action by being moved in this way, or ButtonCount.
        Button stickFor(Action action, Input input);

        // Nintendo's convention for the two main face buttons: the one labelled A, on the right,
        // does what A does here (interact, menu select) and the one labelled B, at the bottom,
        // what B does (crouch, menu back). X and Y keep their positions either way. The Switch
        // build follows it (platform::nintendoFaceButtons); elsewhere A and B sit where an Xbox
        // pad has them.
        // Where a button is on the pad, as the Xbox button in that place: itself, or A and B
        // swapped under Nintendo's convention. Prompts and the layout diagram draw that place's
        // glyph.
        Button placeOf(Button button, bool nintendo = platform::nintendoFaceButtons());
        // SDL's gamepad button, which SDL names by place, to ours, or ButtonCount.
        Button fromSdl(uint8_t sdlButton, bool nintendo = platform::nintendoFaceButtons());
        // The short names test scripts and the remapping use: "a", "lb", "ls", "up", "r4" and so on.
        const char* buttonName(Button button);
        Button buttonFromName(std::string_view name);
        // The Xbox glyph names: a button's own ("pad_x", "pad_ls_click", "pad_dpad_up"), or a
        // control's ("pad_ls" for moving the left stick, "pad_dpad" for the whole d-pad).
        const char* glyphName(Button button);
        const char* glyphName(Control control);
        // The d-pad clockwise from up, as the quick slots and radial slices go: 0 up, 1 right,
        // 2 down, 3 left. Returns -1 for any other button.
        int clockwise(Button button);
        Button dpadClockwise(int index);

        // What a button sends while a menu is open: MenuSelect is Enter, MenuBack Escape and
        // MenuNavigate's d-pad the arrow keys. Returns IK_None for buttons with no UI role.
        uint8_t menuKey(Button button);

        // What the sticks move of the player's input, in its units a second at full travel
        // (console::axisRate): the Move stick, the Look stick, and the Move stick as a lean
        // while Lean is held. The walk input is held while the Move stick is only partly pushed.
        struct AxisRate {
            const char* variable;
            float rate;
        };

        inline constexpr AxisRate moveX { "aStrafe", 300.0f };
        inline constexpr AxisRate moveY { "aBaseY", -300.0f };
        inline constexpr AxisRate lookX { "aBaseX", 250.0f };
        inline constexpr AxisRate lookY { "aLookUp", -150.0f };
        inline constexpr AxisRate leanX { "aExtra0", 0.05f };
        inline constexpr const char* walkCommand = "Button bRun";

        struct Stick {
            float x = 0;
            float y = 0;
        };

        // Applies a radial dead zone, rescales the travel between it and the outer zone to 0..1
        // and raises the magnitude to `exponent`, keeping the direction.
        Stick shapeStick(float x, float y, float deadZone, float exponent, float outerZone = 1.0f);

        // Flick stick (gyrowiki.jibbsmart.com, "Flick Stick"): pushing the stick all the way turns
        // the view to face the way it points, ahead being up, over flickSeconds; turning it about
        // the rim meanwhile turns the view as far. Below the rim it does nothing, leaving
        // fine aim and looking up and down to the gyro.
        //
        // The stick is read once a frame, but the controller reports at its own rate, so a
        // steady turn about the rim shows as no change some frames and two reports' worth on
        // others. Each change is taken as a rate over the time since the last one and paid out
        // evenly (gyro::Pacer), as the gyro's samples are, so the turn does not stutter.
        class FlickStick {
        public:
            static constexpr float flickSeconds = 0.1f;
            // How far out the stick must go to flick, and how far back it may come before it
            // lets go.
            static constexpr float rim = 0.9f;
            static constexpr float release = 0.8f;

            // The stick as SDL gives it (y down), for a tick of `seconds`. Returns the turn for
            // this tick in radians, right positive.
            float update(float x, float y, float seconds);
            void reset();

            // The longest gap between two changes of the stick's angle that still counts as one
            // turn: a change after a longer one is a turn starting, spread over its own frame.
            static constexpr float turnGap = 0.1f;

        private:
            bool held = false;
            float lastAngle = 0;
            // The flick being paid out: its whole angle and how far through it is.
            float flick = 0;
            float elapsed = flickSeconds;
            // The turn about the rim, the time since the stick's angle last changed, and the
            // usual time between changes, averaged: the controller's report interval while the
            // stick turns steadily.
            gyro::Pacer rotation;
            float sinceChange = turnGap;
            float changeInterval = 0;
        };

        // Extra turn speed at the rim, as console shooters have it: the Look stick turns at its
        // own speed across its travel, and once it is held all the way over the turn left and
        // right speeds up over rampSeconds. That leaves a speed slow enough to aim with and
        // still turns the player round quickly. Coming back off the rim drops it at once, so a
        // turn stops where the stick says.
        class TurnBoost {
        public:
            // How far out the stick's travel (0 to 1, past its dead zone) must be, and how far
            // back it may come before the boost lets go.
            static constexpr float rim = 0.95f;
            static constexpr float release = 0.9f;
            static constexpr float rampSeconds = 0.35f;

            // The stick's travel for a tick of `seconds`. Returns how much of the boost is in,
            // 0 to 1.
            float update(float travel, float seconds);
            void reset();

        private:
            bool held = false;
            float ramp = 0;
        };

        // Trigger to button with hysteresis so a half-held trigger does not chatter.
        bool triggerHeld(float value, bool wasHeld);
    }
}
