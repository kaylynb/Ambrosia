#include "engine/gamepad.h"

#include "core/config.h"
#include "core/log.h"
#include "core/settings.h"
#include "engine/input.h"

#include <SDL3/SDL_gamepad.h>

#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <cmath>
#include <deque>
#include <vector>

namespace dx {
    namespace gamepad {
        namespace {
            // The whole mapping, as it is by default. Each action's first row is its button;
            // see Mapping.
            constexpr Mapping table[] = {
                // Play. A Press with a command runs it; the rest act natively.
                { .action = Action::Move, .control = { LeftStick, Input::Stick }, .label = "Move" },
                { .action = Action::Look, .control = { RightStick, Input::Stick }, .label = "Look" },
                // Using things is the most common action, so it gets the main button; jumping
                // is rare enough to sit on Y.
                { .action = Action::Interact, .control = { A }, .command = "ParseRightClick", .label = "Interact" },
                // Crouch stays on until B is pressed again. GamepadInput::crouch does it rather
                // than this command, whose Toggle can leave the player stuck crouched.
                { .action = Action::Crouch, .control = { B }, .command = "Toggle bDuck", .label = "Toggle crouch" },
                // With empty hands, a tap draws again what was last put away.
                { .action = Action::Reload, .control = { X }, .command = "ReloadWeapon", .label = "Reload / redraw" },
                { .action = Action::PutAway, .control = { X, Input::LongPress }, .command = "PutInHand", .holdSeconds = 0.35f, .label = "Put away" },
                { .action = Action::Jump, .control = { Y }, .command = "Jump", .label = "Jump" },
                { .action = Action::Inventory, .control = { View }, .command = "ShowInventoryWindow", .label = "Inventory" },
                // Saving and loading ask for a longer hold; loading asks first.
                { .action = Action::QuickSave, .control = { Menu, Input::LongPress }, .command = "QuickSave", .holdSeconds = 0.8f, .label = "Quick save" },
                { .action = Action::MainMenu, .control = { Menu }, .command = "ShowMainMenu", .label = "Main menu" },
                { .action = Action::QuickLoad, .control = { View, Input::LongPress }, .command = "QuickLoad", .holdSeconds = 0.8f, .label = "Quick load" },
                // Walking is a light push of the Move stick rather than a toggle, which leaves
                // its click free for the scope.
                { .action = Action::Scope, .control = { LeftStick }, .command = "ToggleScope", .label = "Scope / zoom" },
                // The laser toggles on a quick tap; held, the right stick turns gyro aiming off
                // from the moment it is pressed, so a hold to move the controller back leaves
                // the laser as it was.
                { .action = Action::Laser, .control = { RightStick }, .command = "ToggleLaser", .label = "Laser sight" },
                { .action = Action::GyroOff, .control = { RightStick, Input::LongPress }, .holdSeconds = 0.2f, .label = "Gyro off", .hint = "Hold" },
                // The back paddles do it too, as long as they are held.
                { .action = Action::GyroOff, .control = { RightPaddle1, Input::Hold }, .shown = false },
                { .action = Action::GyroOff, .control = { LeftPaddle1, Input::Hold }, .shown = false },
                { .action = Action::GyroOff, .control = { RightPaddle2, Input::Hold }, .shown = false },
                { .action = Action::GyroOff, .control = { LeftPaddle2, Input::Hold }, .shown = false },
                // Held, the Move stick leans instead, as far as it is pushed; see leanX.
                { .action = Action::Lean, .control = { LeftTrigger, Input::LongPress }, .holdSeconds = 0.4f, .label = "Lean", .hint = "Hold + left stick" },
                { .action = Action::Fire, .control = { RightTrigger }, .command = "ParseLeftClick|Fire", .label = "Fire / use item" },
                { .action = Action::BeltRadial, .control = { LeftShoulder, Input::Hold }, .label = "Belt Items", .hint = "Hold" },
                { .action = Action::AugRadial, .control = { RightShoulder, Input::Hold }, .label = "Augmentations", .hint = "Hold" },
                { .action = Action::QuickSlots, .control = { DPadUp, Input::DPad }, .label = "Quick slots" },

                // While a radial is open: either stick picks a slice and letting go of the
                // opening bumper closes it.
                { .action = Action::RadialUse, .control = { A }, .label = "Use slice" },
                // A d-pad direction puts the slice on that quick slot.
                { .action = Action::RadialAssign, .control = { DPadUp, Input::DPad }, .label = "Assign to quick slot" },
                // In the belt radial, for the equipped weapon whatever slice is highlighted.
                { .action = Action::SwitchAmmo, .control = { X }, .label = "Switch ammo" },

                // Every menu. The buttons that open menus also back out of them.
                { .action = Action::MenuSelect, .control = { A } },
                { .action = Action::MenuBack, .control = { B } },
                { .action = Action::MenuBack, .control = { View }, .shown = false },
                { .action = Action::MenuBack, .control = { Menu }, .shown = false },
                { .action = Action::MenuNavigate, .control = { LeftStick, Input::Stick } },
                { .action = Action::MenuNavigate, .control = { DPadUp, Input::DPad } },
                { .action = Action::MenuScroll, .control = { RightStick, Input::StickVertical } },
                { .action = Action::PreviousTab, .control = { LeftShoulder } },
                { .action = Action::NextTab, .control = { RightShoulder } },

                { .action = Action::ChangeAmmo, .control = { RightTrigger } },
                { .action = Action::Equip, .control = { Y } },
                { .action = Action::Drop, .control = { LeftTrigger } },
                { .action = Action::MoveItem, .control = { X } },
                { .action = Action::PlaceItem, .control = { A } },
                { .action = Action::PlaceItem, .control = { X } },
                { .action = Action::ClearSlot, .control = { X } },
                { .action = Action::Sort, .control = { RightStick } },

                { .action = Action::ActivateAug, .control = { X } },
                { .action = Action::UpgradeAug, .control = { Y } },
                { .action = Action::UseCell, .control = { LeftTrigger } },
                { .action = Action::UpgradeSkill, .control = { Y } },
                { .action = Action::DowngradeSkill, .control = { X } },
                { .action = Action::HealAll, .control = { X } },
                { .action = Action::DeleteNote, .control = { LeftTrigger } },

                // The selected camera, the triggers zooming as far as they are pulled.
                { .action = Action::PanCamera, .control = { RightStick, Input::Stick } },
                { .action = Action::ZoomIn, .control = { RightTrigger, Input::Hold } },
                { .action = Action::ZoomOut, .control = { LeftTrigger, Input::Hold } },

                // Once the Ice Breaker is through, Hack's button goes into the computer.
                { .action = Action::Hack, .control = { Y } },
                { .action = Action::Autologin, .control = { X } },

                { .action = Action::ClearBinding, .control = { X } },
            };

            struct ButtonInfo {
                const char* name;
                const char* glyph;
                // The glyphs for moving a stick, rather than clicking it.
                const char* stickGlyph = nullptr;
                const char* verticalGlyph = nullptr;
            };

            constexpr std::array<ButtonInfo, ButtonCount> buttons { {
                { "a", "pad_a" },
                { "b", "pad_b" },
                { "x", "pad_x" },
                { "y", "pad_y" },
                { "lb", "pad_lb" },
                { "rb", "pad_rb" },
                { "view", "pad_view" },
                { "menu", "pad_menu" },
                { "ls", "pad_ls_click", "pad_ls" },
                { "rs", "pad_rs_click", "pad_rs", "pad_rs_updown" },
                { "lt", "pad_lt" },
                { "rt", "pad_rt" },
                { "up", "pad_dpad_up" },
                { "down", "pad_dpad_down" },
                { "left", "pad_dpad_left" },
                { "right", "pad_dpad_right" },
                { "r4", "pad_r4" },
                { "l4", "pad_l4" },
                { "r5", "pad_r5" },
                { "l5", "pad_l5" },
            } };

            constexpr std::array<Button, 4> clockwiseDPad { DPadUp, DPadRight, DPadDown, DPadLeft };

            bool isDPad(Button button)
            {
                return clockwise(button) >= 0;
            }

            // Each action's name outside the code, which its bindings are kept by, and the set
            // it is live in. In Action's order.
            struct Info {
                Action action;
                const char* id;
                Set set;
            };

            constexpr std::array<Info, actionCount> infos { {
                { Action::Move, "Move", Set::Play },
                { Action::Look, "Look", Set::Play },
                { Action::Interact, "Interact", Set::Play },
                { Action::Crouch, "Crouch", Set::Play },
                { Action::Reload, "Reload", Set::Play },
                { Action::PutAway, "PutAway", Set::Play },
                { Action::Jump, "Jump", Set::Play },
                { Action::Inventory, "Inventory", Set::Play },
                { Action::QuickSave, "QuickSave", Set::Play },
                { Action::MainMenu, "MainMenu", Set::Play },
                { Action::QuickLoad, "QuickLoad", Set::Play },
                { Action::Scope, "Scope", Set::Play },
                { Action::Laser, "Laser", Set::Play },
                { Action::Lean, "Lean", Set::Play },
                { Action::Fire, "Fire", Set::Play },
                { Action::BeltRadial, "BeltRadial", Set::Play },
                { Action::AugRadial, "AugRadial", Set::Play },
                { Action::QuickSlots, "QuickSlots", Set::Play },
                { Action::GyroOff, "GyroOff", Set::Play },
                { Action::RadialUse, "Use", Set::Radial },
                { Action::RadialAssign, "Assign", Set::Radial },
                { Action::SwitchAmmo, "SwitchAmmo", Set::Radial },
                { Action::MenuSelect, "Select", Set::Menu },
                { Action::MenuBack, "Back", Set::Menu },
                { Action::MenuNavigate, "Navigate", Set::Menu },
                { Action::MenuScroll, "Scroll", Set::Menu },
                { Action::PreviousTab, "PreviousTab", Set::Menu },
                { Action::NextTab, "NextTab", Set::Menu },
                { Action::ChangeAmmo, "ChangeAmmo", Set::Inventory },
                { Action::Equip, "Equip", Set::Inventory },
                { Action::Drop, "Drop", Set::Inventory },
                { Action::MoveItem, "MoveItem", Set::Inventory },
                { Action::PlaceItem, "PlaceItem", Set::Inventory },
                { Action::ClearSlot, "ClearSlot", Set::Inventory },
                { Action::Sort, "Sort", Set::Inventory },
                { Action::ActivateAug, "ActivateAug", Set::Persona },
                { Action::UpgradeAug, "UpgradeAug", Set::Persona },
                { Action::UseCell, "UseCell", Set::Persona },
                { Action::UpgradeSkill, "UpgradeSkill", Set::Persona },
                { Action::DowngradeSkill, "DowngradeSkill", Set::Persona },
                { Action::HealAll, "HealAll", Set::Persona },
                { Action::DeleteNote, "DeleteNote", Set::Persona },
                { Action::PanCamera, "Pan", Set::Camera },
                { Action::ZoomIn, "ZoomIn", Set::Camera },
                { Action::ZoomOut, "ZoomOut", Set::Camera },
                { Action::Hack, "Hack", Set::Computer },
                { Action::Autologin, "Autologin", Set::Computer },
                { Action::ClearBinding, "ClearBinding", Set::Menu },
            } };

            struct SetInfo {
                const char* id;
                const char* label;
            };

            constexpr std::array<SetInfo, setCount> sets { {
                { "Play", "Gameplay" },
                { "Radial", "Radial menus" },
                { "Menu", "Menus" },
                { "Inventory", "Inventory" },
                { "Persona", "Augmentations, skills and notes" },
                { "Camera", "Security cameras" },
                { "Computer", "Computers and keypads" },
            } };

            // A row of the table as a binding.
            actions::Binding bindingOf(const Mapping& row)
            {
                actions::Binding binding;
                binding.shown = row.shown;
                uint8_t stick = row.control.button == RightStick ? actions::rightStick : actions::leftStick;
                switch (row.control.input) {
                case Input::Press:
                    binding.control = actions::padButton(row.control.button);
                    break;
                case Input::LongPress:
                    binding.control = actions::padButton(row.control.button);
                    binding.how = actions::How::LongPress;
                    binding.holdSeconds = row.holdSeconds;
                    break;
                case Input::Hold:
                    binding.control = actions::padButton(row.control.button);
                    binding.how = actions::How::Hold;
                    break;
                case Input::Stick:
                    binding.control = actions::padStick(stick);
                    binding.how = actions::How::Move;
                    break;
                case Input::StickVertical:
                    binding.control = actions::padStick(stick);
                    binding.how = actions::How::MoveVertical;
                    break;
                case Input::DPad:
                    binding.control = actions::padDPad();
                    break;
                }
                return binding;
            }

            // A binding as the pad's control, with button ButtonCount for one that is not the
            // pad's.
            Control controlOf(const actions::Binding& binding)
            {
                switch (binding.control.kind) {
                case actions::ControlKind::PadButton: {
                    Input input = binding.how == actions::How::LongPress ? Input::LongPress : (binding.how == actions::How::Hold ? Input::Hold : Input::Press);
                    return { static_cast<Button>(binding.control.code), input };
                }
                case actions::ControlKind::PadDPad:
                    return { DPadUp, Input::DPad };
                case actions::ControlKind::PadStick:
                    return { binding.control.code == actions::rightStick ? RightStick : LeftStick, binding.how == actions::How::MoveVertical ? Input::StickVertical : Input::Stick };
                default:
                    return {};
                }
            }

            // The contexts and their actions, made from the table the first time they are asked
            // for.
            struct Registry {
                std::deque<actions::Context> contexts;
                std::array<actions::Action*, actionCount> entries {};

                Registry()
                {
                    for (const SetInfo& set : sets) {
                        contexts.emplace_back(set.id, set.label);
                    }
                    for (size_t i = 0; i < infos.size(); i++) {
                        const Info& info = infos[i];
                        assert(static_cast<size_t>(info.action) == i);
                        std::vector<actions::Binding> defaults;
                        const Mapping* first = nullptr;
                        for (const Mapping& row : table) {
                            if (row.action == info.action) {
                                first = first ? first : &row;
                                defaults.push_back(bindingOf(row));
                            }
                        }
                        assert(first);
                        bool moved = first->control.input == Input::Stick || first->control.input == Input::StickVertical;
                        actions::Reads reads = info.action == Action::Look ? actions::Reads::Look : (moved ? actions::Reads::Stick : actions::Reads::Button);
                        entries[i] = &contexts[static_cast<size_t>(info.set)].add(info.id, first->label ? first->label : info.id, reads, std::move(defaults));
                    }
                }
            };

            Registry& registry()
            {
                static Registry instance;
                return instance;
            }

            constexpr const char* bindingsSection = "Ambrosia.Bindings";
        }

        std::span<const Mapping> mappings()
        {
            return table;
        }

        const Mapping& mapping(Action action)
        {
            for (const Mapping& entry : table) {
                if (entry.action == action) {
                    return entry;
                }
            }
            static constexpr Mapping none = [] {
                Mapping mapping {};
                mapping.action = Action::Move;
                return mapping;
            }();
            return none;
        }

        Set setOf(Action action)
        {
            return infos[static_cast<size_t>(action)].set;
        }

        actions::Context& context(Set set)
        {
            return registry().contexts[static_cast<size_t>(set)];
        }

        std::vector<actions::Context*> contexts()
        {
            std::vector<actions::Context*> out;
            for (actions::Context& each : registry().contexts) {
                out.push_back(&each);
            }
            return out;
        }

        actions::Action& entry(Action action)
        {
            return *registry().entries[static_cast<size_t>(action)];
        }

        std::optional<Action> actionOf(const actions::Action* which)
        {
            const std::array<actions::Action*, actionCount>& entries = registry().entries;
            auto found = std::find(entries.begin(), entries.end(), which);
            return found == entries.end() ? std::nullopt : std::optional(static_cast<Action>(found - entries.begin()));
        }

        bool performs(const actions::Press& press, Action action)
        {
            const actions::Action* which = &entry(action);
            return std::any_of(press.hits.begin(), press.hits.end(), [which](const actions::Hit& hit) { return hit.action == which; });
        }

        Control control(Action action)
        {
            for (const actions::Binding& binding : entry(action).bindings()) {
                if (Control found = controlOf(binding); found.button != ButtonCount) {
                    return found;
                }
            }
            return {};
        }

        Button button(Action action)
        {
            return control(action).button;
        }

        Control alternative(Action action)
        {
            bool first = true;
            for (const actions::Binding& binding : entry(action).bindings()) {
                Control found = controlOf(binding);
                if (found.button == ButtonCount) {
                    continue;
                }
                if (!first && binding.shown) {
                    return found;
                }
                first = false;
            }
            return {};
        }

        bool triggers(Action action, Button button)
        {
            const std::vector<actions::Binding>& bindings = entry(action).bindings();
            return std::any_of(bindings.begin(), bindings.end(), [button](const actions::Binding& binding) {
                return binding.pressed() && actions::covers(binding.control, actions::padButton(button));
            });
        }

        std::optional<Action> longPressOn(Button button)
        {
            for (const actions::Action& each : context(Set::Play).actions()) {
                for (const actions::Binding& binding : each.bindings()) {
                    if (binding.how == actions::How::LongPress && binding.control == actions::padButton(button)) {
                        return actionOf(&each);
                    }
                }
            }
            return std::nullopt;
        }

        Button stickFor(Action action, Input input)
        {
            for (const actions::Binding& binding : entry(action).bindings()) {
                if (Control found = controlOf(binding); found.input == input && found.button != ButtonCount) {
                    return found.button;
                }
            }
            return ButtonCount;
        }

        Button placeOf(Button button, bool nintendo)
        {
            if (nintendo && button == A) {
                return B;
            }
            if (nintendo && button == B) {
                return A;
            }
            return button;
        }

        Button fromSdl(uint8_t sdlButton, bool nintendo)
        {
            switch (sdlButton) {
            case SDL_GAMEPAD_BUTTON_SOUTH:
                return placeOf(A, nintendo);
            case SDL_GAMEPAD_BUTTON_EAST:
                return placeOf(B, nintendo);
            case SDL_GAMEPAD_BUTTON_WEST:
                return X;
            case SDL_GAMEPAD_BUTTON_NORTH:
                return Y;
            case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
                return LeftShoulder;
            case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
                return RightShoulder;
            case SDL_GAMEPAD_BUTTON_BACK:
            // A PlayStation pad's touchpad click does the same as its Create or Share button,
            // and its prompts show the touchpad (see glyphs::image).
            case SDL_GAMEPAD_BUTTON_TOUCHPAD:
                return View;
            case SDL_GAMEPAD_BUTTON_START:
                return Menu;
            case SDL_GAMEPAD_BUTTON_LEFT_STICK:
                return LeftStick;
            case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
                return RightStick;
            case SDL_GAMEPAD_BUTTON_DPAD_UP:
                return DPadUp;
            case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
                return DPadDown;
            case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
                return DPadLeft;
            case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
                return DPadRight;
            case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1:
                return RightPaddle1;
            case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1:
                return LeftPaddle1;
            case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2:
                return RightPaddle2;
            case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2:
                return LeftPaddle2;
            default:
                return ButtonCount;
            }
        }

        Layout defaultLayout()
        {
            Layout layout {};
            for (int i = 0; i < ButtonCount; i++) {
                layout[static_cast<size_t>(i)] = static_cast<Button>(i);
            }
            return layout;
        }

        Layout parseLayout(std::span<const std::string> values)
        {
            Layout layout = defaultLayout();
            for (size_t i = 0; i < values.size() && i < layout.size(); i++) {
                std::string name = values[i];
                std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (name == "none") {
                    layout[i] = ButtonCount;
                } else if (Button button = buttonFromName(name); button != ButtonCount) {
                    layout[i] = button;
                }
            }
            return layout;
        }

        void applyLayout(const Layout& layout, std::vector<std::string>& problems)
        {
            for (int i = DPadUp; i <= DPadRight; i++) {
                if (layout[static_cast<size_t>(i)] != i) {
                    problems.push_back(std::string("the d-pad's ") + buttonName(static_cast<Button>(i)) + " keeps the quick slots: its directions are bound together");
                }
            }
            for (int i = 0; i < ButtonCount; i++) {
                Button role = layout[static_cast<size_t>(i)];
                if (role != i && role != ButtonCount && isDPad(role)) {
                    problems.push_back(std::string(buttonName(static_cast<Button>(i))) + " cannot take a d-pad direction's role: its directions are bound together");
                }
            }
            for (Set set : { Set::Play, Set::Radial }) {
                for (actions::Action& each : context(set).actions()) {
                    std::vector<actions::Binding> bound;
                    for (const actions::Binding& binding : each.defaults()) {
                        if (binding.control.kind != actions::ControlKind::PadButton || isDPad(static_cast<Button>(binding.control.code))) {
                            bound.push_back(binding);
                            continue;
                        }
                        // The role's own button first where it keeps it, then the others with it.
                        uint8_t role = binding.control.code;
                        std::vector<uint8_t> takers;
                        if (layout[role] == role) {
                            takers.push_back(role);
                        }
                        for (uint8_t which = 0; which < ButtonCount; which++) {
                            if (which != role && layout[which] == role && !isDPad(static_cast<Button>(which))) {
                                takers.push_back(which);
                            }
                        }
                        for (uint8_t which : takers) {
                            actions::Binding moved = binding;
                            moved.control = actions::padButton(which);
                            bound.push_back(moved);
                        }
                    }
                    each.bind(bound == each.defaults() ? std::nullopt : std::optional(std::move(bound)));
                }
            }
        }

        std::vector<std::string> loadBindings()
        {
            Ini& ini = config::system();
            actions::Saved entries;
            for (const auto& [key, value] : ini.section(bindingsSection)) {
                if (!value.empty()) {
                    entries.emplace_back(key, value);
                }
            }
            std::vector<std::string> problems = actions::apply(contexts(), entries);
            if (entries.empty()) {
                std::vector<std::string> roles;
                bool any = false;
                for (const settings::String& input : settings::gamepadInputs) {
                    roles.push_back(settings::get(input));
                    any = any || !roles.back().empty();
                }
                if (any) {
                    applyLayout(parseLayout(roles), problems);
                    for (const settings::String& input : settings::gamepadInputs) {
                        ini.set(settings::section(input.setting.section), input.setting.key, "");
                    }
                    saveBindings();
                    log::info("DevInput", "carried the controller remapping in [Ambrosia.Gamepad] over to [{}]", bindingsSection);
                }
            }
            for (const std::string& problem : problems) {
                log::warn("DevInput", "controller bindings: {}", problem);
            }
            return problems;
        }

        bool saveBindings()
        {
            Ini& ini = config::system();
            actions::Saved kept = actions::saved(contexts());
            std::vector<settings::Entry> entries;
            // A key the ini has for an action now back at its defaults is emptied.
            for (const auto& [key, value] : ini.section(bindingsSection)) {
                bool still = std::any_of(kept.begin(), kept.end(), [&](const auto& each) { return each.first == key; });
                if (!still && !value.empty()) {
                    entries.push_back({ bindingsSection, key, "" });
                }
            }
            for (const auto& [key, value] : kept) {
                entries.push_back({ bindingsSection, key, value });
            }
            return settings::write(ini, entries);
        }

        bool playAction(Action action)
        {
            return action <= Action::SwitchAmmo;
        }

        bool rebindable(Action action)
        {
            // One left without a button is what it is by default.
            const actions::Action& which = entry(action);
            const std::vector<actions::Binding>& bindings = which.bindings().empty() ? which.defaults() : which.bindings();
            return playAction(action) && !bindings.empty() && bindings.front().control.kind == actions::ControlKind::PadButton && !isDPad(static_cast<Button>(bindings.front().control.code));
        }

        bool unbindable(Action action)
        {
            return rebindable(action) && action != Action::MainMenu;
        }

        bool unbind(Action action)
        {
            if (!unbindable(action) || entry(action).bindings().empty()) {
                return false;
            }
            entry(action).bind(std::vector<actions::Binding> {});
            return true;
        }

        bool oneShot(Action action)
        {
            return setOf(action) == Set::Play && mapping(action).command && action != Action::Fire && action != Action::Crouch;
        }

        float holdTime(Action action)
        {
            for (const Mapping& row : table) {
                if (row.action == action && row.control.input == Input::LongPress) {
                    return row.holdSeconds;
                }
            }
            return 0.35f;
        }

        Rebound rebind(Action action, Button target, std::optional<bool> held, std::optional<Action>* displaced)
        {
            if (displaced) {
                displaced->reset();
            }
            if (!rebindable(action) || target >= ButtonCount) {
                return Rebound::NotRebindable;
            }
            if (isDPad(target)) {
                return Rebound::DPad;
            }
            actions::Action& mine = entry(action);
            auto longPress = [](const actions::Binding& binding) { return binding.how == actions::How::LongPress; };
            actions::Control to = actions::padButton(target);
            // With no button it starts from its default way.
            bool unbound = mine.bindings().empty();
            actions::Binding first = unbound ? mine.defaults().front() : mine.bindings().front();
            bool wasLong = longPress(first);
            bool nowLong = held && oneShot(action) ? *held : wasLong;
            if (!unbound && first.control == to && nowLong == wasLong) {
                return Rebound::Same;
            }
            // Worked out on copies, so a refusal changes nothing.
            std::vector<std::pair<actions::Action*, std::vector<actions::Binding>>> changed;
            std::optional<Action> lost;
            for (actions::Action& each : mine.context().actions()) {
                std::vector<actions::Binding> bound = each.bindings();
                if (&each == &mine) {
                    if (unbound) {
                        bound.push_back(first);
                    }
                    bound.front().control = to;
                    if (nowLong != wasLong) {
                        bound.front().how = nowLong ? actions::How::LongPress : actions::How::Press;
                        bound.front().holdSeconds = nowLong ? holdTime(action) : 0.0f;
                    }
                    // Another way of its own on that button gives way to this one.
                    for (size_t i = bound.size(); i-- > 1;) {
                        if (bound[i].control == to) {
                            bound.erase(bound.begin() + static_cast<std::ptrdiff_t>(i));
                        }
                    }
                } else {
                    for (size_t i = bound.size(); i-- > 0;) {
                        if (bound[i].control != to) {
                            continue;
                        }
                        if (!bound[i].shown) {
                            // A spare way, whatever kind of press it is.
                            bound.erase(bound.begin() + static_cast<std::ptrdiff_t>(i));
                        } else if (longPress(bound[i]) == nowLong) {
                            // It goes without a button, spare ways and all.
                            std::optional<Action> other = actionOf(&each);
                            if (!other || !unbindable(*other)) {
                                return Rebound::Needed;
                            }
                            lost = other;
                            bound.clear();
                            break;
                        }
                    }
                }
                changed.emplace_back(&each, std::move(bound));
            }
            bool lasting = false;
            bool longPressed = false;
            for (const auto& [each, bound] : changed) {
                std::optional<Action> whose = actionOf(each);
                for (const actions::Binding& binding : bound) {
                    if (binding.control != to) {
                        continue;
                    }
                    longPressed = longPressed || longPress(binding);
                    lasting = lasting || binding.how == actions::How::Hold || (binding.how == actions::How::Press && !(whose && oneShot(*whose)));
                }
            }
            if (lasting && longPressed) {
                return Rebound::HoldWithLongPress;
            }
            for (auto& [each, bound] : changed) {
                if (bound != each->bindings()) {
                    each->bind(bound == each->defaults() ? std::nullopt : std::optional(std::move(bound)));
                }
            }
            if (displaced) {
                *displaced = lost;
            }
            return Rebound::Done;
        }

        void resetBindings()
        {
            for (Set set : { Set::Play, Set::Radial }) {
                for (actions::Action& each : context(set).actions()) {
                    if (each.rebound()) {
                        each.bind(std::nullopt);
                    }
                }
            }
        }

        Control shownControl(Action action)
        {
            return control(action);
        }

        const char* buttonName(Button button)
        {
            return button < ButtonCount ? buttons[button].name : nullptr;
        }

        Button buttonFromName(std::string_view name)
        {
            for (size_t i = 0; i < buttons.size(); i++) {
                if (name == buttons[i].name) {
                    return static_cast<Button>(i);
                }
            }
            return ButtonCount;
        }

        const char* glyphName(Button button)
        {
            return button < ButtonCount ? buttons[placeOf(button)].glyph : nullptr;
        }

        const char* glyphName(Control control)
        {
            if (control.button >= ButtonCount) {
                return nullptr;
            }
            const ButtonInfo& info = buttons[placeOf(control.button)];
            switch (control.input) {
            case Input::Press:
            case Input::LongPress:
            case Input::Hold:
                return info.glyph;
            case Input::Stick:
                return info.stickGlyph;
            case Input::StickVertical:
                return info.verticalGlyph;
            case Input::DPad:
                return "pad_dpad";
            }
            return nullptr;
        }

        int clockwise(Button button)
        {
            auto found = std::find(clockwiseDPad.begin(), clockwiseDPad.end(), button);
            return found == clockwiseDPad.end() ? -1 : static_cast<int>(found - clockwiseDPad.begin());
        }

        Button dpadClockwise(int index)
        {
            return index >= 0 && index < static_cast<int>(clockwiseDPad.size()) ? clockwiseDPad[static_cast<size_t>(index)] : ButtonCount;
        }

        uint8_t menuKey(Button button)
        {
            if (triggers(Action::MenuSelect, button)) {
                return IK_Enter;
            }
            if (triggers(Action::MenuBack, button)) {
                return IK_Escape;
            }
            constexpr std::array<uint8_t, 4> arrows { IK_Up, IK_Right, IK_Down, IK_Left };
            if (triggers(Action::MenuNavigate, button) && clockwise(button) >= 0) {
                return arrows[static_cast<size_t>(clockwise(button))];
            }
            return IK_None;
        }

        Stick shapeStick(float x, float y, float deadZone, float exponent, float outerZone)
        {
            float magnitude = std::sqrt(x * x + y * y);
            if (magnitude <= deadZone || deadZone >= outerZone) {
                return {};
            }
            float travel = std::min((magnitude - deadZone) / (outerZone - deadZone), 1.0f);
            float scale = std::pow(travel, exponent) / magnitude;
            return { x * scale, y * scale };
        }

        namespace {
            constexpr float flickPi = 3.14159265f;

            // An angle brought into -pi..pi.
            float wrapAngle(float angle)
            {
                return std::remainder(angle, 2.0f * flickPi);
            }

            // How far through a flick is turned at a part `t` of its time: easing out, so it
            // starts at once and settles.
            float flickEase(float t)
            {
                t = std::clamp(t, 0.0f, 1.0f);
                float rest = 1.0f - t;
                return 1.0f - rest * rest;
            }
        }

        float FlickStick::update(float x, float y, float seconds)
        {
            float turn = 0;
            float magnitude = std::sqrt(x * x + y * y);
            // Up is ahead, and right turns right.
            float angle = std::atan2(x, -y);
            sinceChange += std::max(seconds, 0.0f);
            if (!held && magnitude >= rim) {
                held = true;
                lastAngle = angle;
                flick = angle;
                elapsed = 0;
                sinceChange = turnGap;
            } else if (held && magnitude >= release) {
                float change = wrapAngle(angle - lastAngle);
                if (change != 0) {
                    // Spread over the usual time between changes, not this one's: a change seen
                    // a frame after the last stands for one report however long the frame, and
                    // one seen after a frame with none for one report too.
                    if (sinceChange < turnGap) {
                        changeInterval = changeInterval > 0 ? changeInterval + (sinceChange - changeInterval) * 0.1f : sinceChange;
                    }
                    float span = changeInterval > 0 ? changeInterval : seconds;
                    if (span > 0) {
                        rotation.add({ 0, change / span, 0 }, span, 0);
                    } else {
                        turn += change;
                    }
                    lastAngle = angle;
                    sinceChange = 0;
                }
            } else if (held) {
                held = false;
            }
            // What is still queued of a turn comes out after the stick lets go too: all of it.
            turn += rotation.take(seconds).yaw;
            if (elapsed < flickSeconds && seconds > 0) {
                float before = flickEase(elapsed / flickSeconds);
                elapsed += seconds;
                turn += flick * (flickEase(elapsed / flickSeconds) - before);
            }
            return turn;
        }

        void FlickStick::reset()
        {
            *this = {};
        }

        float TurnBoost::update(float travel, float seconds)
        {
            held = travel >= (held ? release : rim);
            ramp = held ? std::min(1.0f, ramp + std::max(seconds, 0.0f) / rampSeconds) : 0.0f;
            // Eased in, so the turn gathers speed rather than jumping to it.
            return ramp * ramp * (3.0f - 2.0f * ramp);
        }

        void TurnBoost::reset()
        {
            *this = {};
        }

        bool triggerHeld(float value, bool wasHeld)
        {
            return wasHeld ? value > 0.3f : value > 0.5f;
        }
    }
}
