#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dx {
    namespace actions {
        // Input as actions. An action is something the game reads from its input, named and
        // bound: its bindings say which controls perform it and how. Actions that are live
        // together make a context, and contexts are pushed on a router as layers, topmost first:
        // a press goes to the topmost layer that wants it and is that layer's until it is let go,
        // whatever opens or closes meanwhile. The keyboard, the mouse and the controller are all
        // controls here, so one model takes any of them; which of them are wired to it is up to
        // the game.

        // What a player binds apart: the keyboard with the mouse, and the controller.
        enum class Device : uint8_t {
            Keyboard,
            Gamepad,
        };

        enum class ControlKind : uint8_t {
            None,
            // A key or a mouse button, by its input key (IK_Space, IK_LeftMouse).
            Key,
            // The mouse as it moves.
            MouseMotion,
            // A controller button, by gamepad::Button.
            PadButton,
            // The whole d-pad, each direction pressed doing the action its own way.
            PadDPad,
            // A stick as it is pushed: 0 the left, 1 the right.
            PadStick,
            // The controller as it turns.
            Gyro,
        };

        struct Control {
            ControlKind kind = ControlKind::None;
            uint8_t code = 0;

            friend bool operator==(const Control&, const Control&) = default;

            explicit operator bool() const
            {
                return kind != ControlKind::None;
            }

            Device device() const
            {
                return kind == ControlKind::Key || kind == ControlKind::MouseMotion ? Device::Keyboard : Device::Gamepad;
            }

            // Whether it goes down and up, and so is owned from one to the other. The rest are
            // read frame by frame by the topmost layer that binds them.
            bool pressable() const
            {
                return kind == ControlKind::Key || kind == ControlKind::PadButton;
            }
        };

        constexpr Control key(uint8_t inputKey)
        {
            return { ControlKind::Key, inputKey };
        }

        constexpr Control padButton(uint8_t button)
        {
            return { ControlKind::PadButton, button };
        }

        constexpr Control padDPad()
        {
            return { ControlKind::PadDPad, 0 };
        }

        inline constexpr uint8_t leftStick = 0;
        inline constexpr uint8_t rightStick = 1;

        constexpr Control padStick(uint8_t stick)
        {
            return { ControlKind::PadStick, stick };
        }

        constexpr Control mouseMotion()
        {
            return { ControlKind::MouseMotion, 0 };
        }

        constexpr Control gyro()
        {
            return { ControlKind::Gyro, 0 };
        }

        // The d-pad's buttons, gamepad::DPadUp to DPadRight.
        inline constexpr uint8_t dpadFirst = 12;
        inline constexpr uint8_t dpadLast = 15;

        // Whether a binding's control takes a control that was pressed or moved: the same one, or
        // for the whole d-pad any of its directions.
        constexpr bool covers(Control bound, Control used)
        {
            if (bound.kind == ControlKind::PadDPad) {
                return used == bound || (used.kind == ControlKind::PadButton && used.code >= dpadFirst && used.code <= dpadLast);
            }
            return bound == used;
        }

        // How a control performs an action.
        enum class How : uint8_t {
            // A press. On a control that also has a LongPress in the same context, a tap.
            Press,
            // Held past the binding's holdSeconds; letting go sooner is the control's Press.
            LongPress,
            // Held for as long as the action lasts.
            Hold,
            // Moved: a stick pushed, the mouse or the controller turned.
            Move,
            // A stick pushed up and down only.
            MoveVertical,
        };

        // The keyboard's modifiers, as a mask.
        inline constexpr uint8_t ctrl = 1;
        inline constexpr uint8_t shift = 2;
        inline constexpr uint8_t alt = 4;
        // The modifier a key is itself (Shift held is the press of Shift), or 0.
        uint8_t modifierOf(Control control);

        struct Binding {
            Control control;
            How how = How::Press;
            float holdSeconds = 0;
            // Another control that has to be held for this one to count: a chord, such as a
            // trigger held with a d-pad direction. None for a control on its own.
            Control with {};
            // The keyboard modifiers a key needs, by its context's ModifierRule.
            uint8_t modifiers = 0;
            // False for a way that works but is not drawn in prompts.
            bool shown = true;

            friend bool operator==(const Binding&, const Binding&) = default;

            // Whether a press can perform it, as against moving a stick.
            bool pressed() const
            {
                return how == How::Press || how == How::LongPress || how == How::Hold;
            }
        };

        // A binding as the ini keeps it, and back: "pad:x", "pad:x long 0.35", "pad:lb hold",
        // "pad:lt+pad:y", "dpad", "stick:left", "stick:right vertical", "key:Space",
        // "ctrl+shift+key:S", "mouse", "gyro", with " hidden" last for one not drawn. Pad
        // buttons go by gamepad::buttonName and keys by the engine's input key names. None for
        // text that is not a binding.
        std::string text(const Binding& binding);
        std::optional<Binding> parse(std::string_view text);
        // A list of them, separated by commas; "none" for an empty one. None when any is not a
        // binding.
        std::string text(const std::vector<Binding>& bindings);
        std::optional<std::vector<Binding>> parseList(std::string_view text);

        // How a context reads a key binding's modifiers.
        enum class ModifierRule : uint8_t {
            // Ctrl+S is not S, and S is not Ctrl+S.
            Exact,
            // Space still jumps while Shift is held to run.
            AtLeast,
        };

        // What an action reads, which decides the bindings it takes.
        enum class Reads : uint8_t {
            // Down or up: a key, a mouse button, a controller button or the d-pad.
            Button,
            // A direction: a stick, as far as it is pushed, or the d-pad, a step at a time.
            Stick,
            // A turn: a stick, the mouse or the gyro.
            Look,
        };

        bool takes(Reads reads, const Binding& binding);

        class Context;

        class Action {
        public:
            Action(Context& context, std::string id, std::string label, Reads reads, std::vector<Binding> defaults);
            Action(const Action&) = delete;
            Action& operator=(const Action&) = delete;

            // Its name outside the code, which a player's bindings are kept by.
            const std::string id;
            const std::string label;
            const Reads reads;

            Context& context() const
            {
                return owner;
            }

            const std::vector<Binding>& defaults() const
            {
                return defaultBindings;
            }

            // The player's bindings, or the defaults.
            const std::vector<Binding>& bindings() const
            {
                return bound ? *bound : defaultBindings;
            }

            bool rebound() const
            {
                return bound.has_value();
            }

            // Gives it the player's bindings, or with none its defaults back. False, changing
            // nothing, when it does not take one of them.
            bool bind(std::optional<std::vector<Binding>> bindings);

            // Its first binding on a device that is drawn, or none.
            std::optional<Binding> shown(Device device) const;

        private:
            Context& owner;
            std::vector<Binding> defaultBindings;
            std::optional<std::vector<Binding>> bound;
        };

        // A set of actions live together.
        class Context {
        public:
            Context(std::string id, std::string label, ModifierRule rule = ModifierRule::AtLeast);
            Context(const Context&) = delete;
            Context& operator=(const Context&) = delete;

            const std::string id;
            const std::string label;
            const ModifierRule rule;

            // An action's defaults must be ones it takes, and its id new to the context.
            Action& add(std::string actionId, std::string actionLabel, Reads reads, std::vector<Binding> defaults);
            Action* find(std::string_view actionId);

            std::deque<Action>& actions()
            {
                return all;
            }

            const std::deque<Action>& actions() const
            {
                return all;
            }

            // Changes whenever an action's bindings do.
            int version() const
            {
                return changes;
            }

        private:
            friend class Action;
            std::deque<Action> all;
            int changes = 0;
        };

        // How a layer holds the controls it is given.
        enum class Grip : uint8_t {
            // The layers below do not see the controls its actions bind.
            Binds,
            // The layers below see them as well.
            Shares,
            // Every control that is pressed is its, bound or not.
            Takes,
        };

        struct Hit {
            Action* action = nullptr;
            Binding binding;
        };

        // Where a press went: the topmost layer that wanted it, or none, and the bindings of
        // that layer (and of those below a layer that Shares) it performs.
        struct Press {
            Context* context = nullptr;
            std::vector<Hit> hits;

            // The first of its bindings that is `how`, or null.
            const Hit* find(How how) const;
        };

        class Router {
        public:
            // The layers are pushed afresh each frame: begin, then push from the topmost down.
            void begin();
            void push(Context& context, Grip grip);
            bool live(const Context& context) const;

            // A pressable control went down, with the keyboard modifiers held then. It goes to
            // the topmost layer that binds or takes it. Of a layer's bindings on it, those held
            // with another control (a chord) count alone when one fits, else the plain ones.
            // Nothing when it is already down.
            Press pressed(Control control, uint8_t modifiers = 0);
            // It went up: where its press went, for undoing it.
            Press released(Control control);
            bool held(Control control) const;
            // The layer a held control went to, or null: not held, nobody's, or dead.
            Context* owner(Control control) const;
            // The held controls whose layer is no longer pushed. Each is given once and is then
            // dead: held, but nobody's, until it goes up.
            std::vector<std::pair<Control, Press>> orphaned();
            // Everything held is let go of, as when the device goes: what each went to.
            std::vector<std::pair<Control, Press>> forget();

            // The topmost layer's binding that reads a control which moves (a stick, the mouse,
            // the gyro), or none.
            std::optional<Hit> reading(Control control) const;

        private:
            struct Layer {
                Context* context;
                Grip grip;
            };

            struct Claim {
                Control control;
                Press press;
                bool dead = false;
            };

            const Claim* claim(Control control) const;

            std::vector<Layer> layers;
            std::vector<Claim> claims;
        };

        // The player's changes, as the ini keeps them: a key for each action rebound,
        // "<context>.<action>", with its bindings (text). Only what differs from the defaults.
        using Saved = std::vector<std::pair<std::string, std::string>>;
        Saved saved(const std::vector<Context*>& contexts);
        // Puts every action back to its defaults, then gives each key's action its bindings.
        // Returns what was left out and why: a key that names no action, or bindings its action
        // does not take; that action keeps its defaults.
        std::vector<std::string> apply(const std::vector<Context*>& contexts, const Saved& entries);
    }
}
