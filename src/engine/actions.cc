#include "engine/actions.h"

#include "engine/console.h"
#include "engine/gamepad.h"
#include "engine/input.h"

#include <algorithm>
#include <cassert>
#include <cctype>
#include <charconv>
#include <cstdio>

namespace dx {
    namespace actions {
        static_assert(dpadFirst == gamepad::DPadUp && dpadLast == gamepad::DPadRight);

        uint8_t modifierOf(Control control)
        {
            if (control.kind != ControlKind::Key) {
                return 0;
            }
            switch (control.code) {
            case IK_Ctrl:
                return ctrl;
            case IK_Shift:
                return shift;
            case IK_Alt:
                return alt;
            default:
                return 0;
            }
        }

        bool takes(Reads reads, const Binding& binding)
        {
            switch (reads) {
            case Reads::Button:
                return binding.pressed() && (binding.control.pressable() || binding.control.kind == ControlKind::PadDPad);
            case Reads::Stick:
                // The d-pad gives a direction too, a step at a time.
                return (binding.control.kind == ControlKind::PadStick && !binding.pressed()) || (binding.control.kind == ControlKind::PadDPad && binding.how == How::Press);
            case Reads::Look:
                return !binding.pressed() && (binding.control.kind == ControlKind::PadStick || binding.control.kind == ControlKind::MouseMotion || binding.control.kind == ControlKind::Gyro);
            }
            return false;
        }

        Action::Action(Context& context, std::string actionId, std::string actionLabel, Reads actionReads, std::vector<Binding> defaults)
            : id(std::move(actionId))
            , label(std::move(actionLabel))
            , reads(actionReads)
            , owner(context)
            , defaultBindings(std::move(defaults))
        {
        }

        bool Action::bind(std::optional<std::vector<Binding>> bindings)
        {
            if (bindings) {
                for (const Binding& binding : *bindings) {
                    if (!takes(reads, binding)) {
                        return false;
                    }
                }
            }
            bound = std::move(bindings);
            owner.changes++;
            return true;
        }

        std::optional<Binding> Action::shown(Device device) const
        {
            for (const Binding& binding : bindings()) {
                if (binding.shown && binding.control.device() == device) {
                    return binding;
                }
            }
            return std::nullopt;
        }

        Context::Context(std::string contextId, std::string contextLabel, ModifierRule modifierRule)
            : id(std::move(contextId))
            , label(std::move(contextLabel))
            , rule(modifierRule)
        {
        }

        Action& Context::add(std::string actionId, std::string actionLabel, Reads reads, std::vector<Binding> defaults)
        {
            assert(!find(actionId));
            for ([[maybe_unused]] const Binding& binding : defaults) {
                assert(takes(reads, binding));
            }
            changes++;
            return all.emplace_back(*this, std::move(actionId), std::move(actionLabel), reads, std::move(defaults));
        }

        Action* Context::find(std::string_view actionId)
        {
            for (Action& action : all) {
                if (action.id == actionId) {
                    return &action;
                }
            }
            return nullptr;
        }

        const Hit* Press::find(How how) const
        {
            for (const Hit& hit : hits) {
                if (hit.binding.how == how) {
                    return &hit;
                }
            }
            return nullptr;
        }

        void Router::begin()
        {
            layers.clear();
        }

        void Router::push(Context& context, Grip grip)
        {
            assert(!live(context));
            layers.push_back({ &context, grip });
        }

        bool Router::live(const Context& context) const
        {
            return std::any_of(layers.begin(), layers.end(), [&](const Layer& layer) { return layer.context == &context; });
        }

        const Router::Claim* Router::claim(Control control) const
        {
            for (const Claim& each : claims) {
                if (each.control == control) {
                    return &each;
                }
            }
            return nullptr;
        }

        Press Router::pressed(Control control, uint8_t modifiers)
        {
            if (!control.pressable() || claim(control)) {
                return {};
            }
            // A modifier key's own modifier is not counted against it.
            modifiers &= static_cast<uint8_t>(~modifierOf(control));
            Press press;
            for (const Layer& layer : layers) {
                std::vector<Hit> plain;
                std::vector<Hit> chords;
                for (Action& action : layer.context->actions()) {
                    for (const Binding& binding : action.bindings()) {
                        if (!binding.pressed() || !covers(binding.control, control)) {
                            continue;
                        }
                        if (control.kind == ControlKind::Key) {
                            bool fits = layer.context->rule == ModifierRule::Exact ? modifiers == binding.modifiers : (modifiers & binding.modifiers) == binding.modifiers;
                            if (!fits) {
                                continue;
                            }
                        }
                        if (!binding.with) {
                            plain.push_back({ &action, binding });
                        } else if (held(binding.with)) {
                            chords.push_back({ &action, binding });
                        }
                    }
                }
                std::vector<Hit>& found = chords.empty() ? plain : chords;
                if (found.empty() && layer.grip != Grip::Takes) {
                    continue;
                }
                if (!press.context) {
                    press.context = layer.context;
                }
                press.hits.insert(press.hits.end(), found.begin(), found.end());
                if (layer.grip != Grip::Shares) {
                    break;
                }
            }
            claims.push_back({ control, press, press.context == nullptr });
            return press;
        }

        Press Router::released(Control control)
        {
            auto found = std::find_if(claims.begin(), claims.end(), [&](const Claim& each) { return each.control == control; });
            if (found == claims.end()) {
                return {};
            }
            Press press = found->dead ? Press {} : std::move(found->press);
            claims.erase(found);
            return press;
        }

        bool Router::held(Control control) const
        {
            if (control.kind == ControlKind::PadDPad) {
                return std::any_of(claims.begin(), claims.end(), [&](const Claim& each) { return covers(control, each.control); });
            }
            return claim(control) != nullptr;
        }

        Context* Router::owner(Control control) const
        {
            const Claim* found = claim(control);
            return found && !found->dead ? found->press.context : nullptr;
        }

        std::vector<std::pair<Control, Press>> Router::orphaned()
        {
            std::vector<std::pair<Control, Press>> out;
            for (Claim& each : claims) {
                if (!each.dead && !live(*each.press.context)) {
                    each.dead = true;
                    out.emplace_back(each.control, std::move(each.press));
                    each.press = {};
                }
            }
            return out;
        }

        std::vector<std::pair<Control, Press>> Router::forget()
        {
            std::vector<std::pair<Control, Press>> out;
            for (Claim& each : claims) {
                if (!each.dead) {
                    out.emplace_back(each.control, std::move(each.press));
                }
            }
            claims.clear();
            return out;
        }

        std::optional<Hit> Router::reading(Control control) const
        {
            for (const Layer& layer : layers) {
                for (Action& action : layer.context->actions()) {
                    for (const Binding& binding : action.bindings()) {
                        if (!binding.pressed() && binding.control == control && (!binding.with || held(binding.with))) {
                            return Hit { &action, binding };
                        }
                    }
                }
            }
            return std::nullopt;
        }

        namespace {
            std::string lowered(std::string_view text)
            {
                std::string out(text);
                std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                return out;
            }

            std::string_view trimmed(std::string_view text)
            {
                while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
                    text.remove_prefix(1);
                }
                while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
                    text.remove_suffix(1);
                }
                return text;
            }

            std::vector<std::string_view> split(std::string_view text, char separator)
            {
                std::vector<std::string_view> parts;
                while (true) {
                    size_t at = text.find(separator);
                    parts.push_back(trimmed(text.substr(0, at)));
                    if (at == std::string_view::npos) {
                        return parts;
                    }
                    text.remove_prefix(at + 1);
                }
            }

            std::string controlText(Control control)
            {
                switch (control.kind) {
                case ControlKind::Key:
                    return "key:" + console::keyName(control.code);
                case ControlKind::MouseMotion:
                    return "mouse";
                case ControlKind::PadButton:
                    if (const char* name = gamepad::buttonName(static_cast<gamepad::Button>(control.code))) {
                        return std::string("pad:") + name;
                    }
                    return {};
                case ControlKind::PadDPad:
                    return "dpad";
                case ControlKind::PadStick:
                    return control.code == leftStick ? "stick:left" : "stick:right";
                case ControlKind::Gyro:
                    return "gyro";
                case ControlKind::None:
                    break;
                }
                return {};
            }

            Control parseControl(std::string_view text)
            {
                std::string word = lowered(text);
                if (word == "mouse") {
                    return mouseMotion();
                }
                if (word == "dpad") {
                    return padDPad();
                }
                if (word == "gyro") {
                    return gyro();
                }
                if (word == "stick:left") {
                    return padStick(leftStick);
                }
                if (word == "stick:right") {
                    return padStick(rightStick);
                }
                if (word.starts_with("pad:")) {
                    gamepad::Button button = gamepad::buttonFromName(std::string_view(word).substr(4));
                    return button == gamepad::ButtonCount ? Control {} : padButton(button);
                }
                if (word.starts_with("key:")) {
                    uint8_t code = console::keyFromName(std::string(text.substr(4)));
                    return code ? key(code) : Control {};
                }
                return {};
            }
        }

        std::string text(const Binding& binding)
        {
            std::string out;
            if (binding.modifiers & ctrl) {
                out += "ctrl+";
            }
            if (binding.modifiers & shift) {
                out += "shift+";
            }
            if (binding.modifiers & alt) {
                out += "alt+";
            }
            if (binding.with) {
                out += controlText(binding.with) + "+";
            }
            out += controlText(binding.control);
            switch (binding.how) {
            case How::Press:
            case How::Move:
                break;
            case How::LongPress: {
                char seconds[32];
                std::snprintf(seconds, sizeof(seconds), " long %g", static_cast<double>(binding.holdSeconds));
                out += seconds;
                break;
            }
            case How::Hold:
                out += " hold";
                break;
            case How::MoveVertical:
                out += " vertical";
                break;
            }
            if (!binding.shown) {
                out += " hidden";
            }
            return out;
        }

        std::optional<Binding> parse(std::string_view source)
        {
            std::vector<std::string_view> words = split(trimmed(source), ' ');
            words.erase(std::remove_if(words.begin(), words.end(), [](std::string_view word) { return word.empty(); }), words.end());
            if (words.empty()) {
                return std::nullopt;
            }
            Binding binding;
            // The controls, the last the one bound: modifiers and a control held with it before.
            std::vector<std::string_view> parts = split(words[0], '+');
            for (size_t i = 0; i + 1 < parts.size(); i++) {
                std::string word = lowered(parts[i]);
                if (word == "ctrl") {
                    binding.modifiers |= ctrl;
                } else if (word == "shift") {
                    binding.modifiers |= shift;
                } else if (word == "alt") {
                    binding.modifiers |= alt;
                } else if (Control with = parseControl(parts[i]); with && with.pressable() && !binding.with) {
                    binding.with = with;
                } else {
                    return std::nullopt;
                }
            }
            binding.control = parseControl(parts.back());
            if (!binding.control || (binding.modifiers && binding.control.kind != ControlKind::Key)) {
                return std::nullopt;
            }
            bool moves = !binding.control.pressable() && binding.control.kind != ControlKind::PadDPad;
            binding.how = moves ? How::Move : How::Press;
            for (size_t i = 1; i < words.size(); i++) {
                std::string word = lowered(words[i]);
                if (word == "hidden") {
                    binding.shown = false;
                } else if (word == "hold" && !moves) {
                    binding.how = How::Hold;
                } else if (word == "vertical" && binding.control.kind == ControlKind::PadStick) {
                    binding.how = How::MoveVertical;
                } else if (word == "long" && !moves && i + 1 < words.size()) {
                    std::string_view number = words[++i];
                    float seconds = 0;
                    auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), seconds);
                    if (error != std::errc {} || end != number.data() + number.size() || seconds <= 0) {
                        return std::nullopt;
                    }
                    binding.how = How::LongPress;
                    binding.holdSeconds = seconds;
                } else {
                    return std::nullopt;
                }
            }
            return binding;
        }

        std::string text(const std::vector<Binding>& bindings)
        {
            if (bindings.empty()) {
                return "none";
            }
            std::string out;
            for (const Binding& binding : bindings) {
                out += (out.empty() ? "" : ", ") + text(binding);
            }
            return out;
        }

        std::optional<std::vector<Binding>> parseList(std::string_view source)
        {
            std::vector<Binding> bindings;
            if (lowered(trimmed(source)) == "none") {
                return bindings;
            }
            for (std::string_view part : split(source, ',')) {
                std::optional<Binding> binding = parse(part);
                if (!binding) {
                    return std::nullopt;
                }
                bindings.push_back(*binding);
            }
            return bindings;
        }

        Saved saved(const std::vector<Context*>& contexts)
        {
            Saved out;
            for (Context* context : contexts) {
                for (const Action& action : context->actions()) {
                    if (action.rebound()) {
                        out.emplace_back(context->id + "." + action.id, text(action.bindings()));
                    }
                }
            }
            return out;
        }

        std::vector<std::string> apply(const std::vector<Context*>& contexts, const Saved& entries)
        {
            for (Context* context : contexts) {
                for (Action& action : context->actions()) {
                    if (action.rebound()) {
                        action.bind(std::nullopt);
                    }
                }
            }
            std::vector<std::string> problems;
            for (const auto& [name, value] : entries) {
                Action* action = nullptr;
                size_t dot = name.find('.');
                for (Context* context : contexts) {
                    if (dot != std::string::npos && lowered(context->id) == lowered(std::string_view(name).substr(0, dot))) {
                        for (Action& each : context->actions()) {
                            if (lowered(each.id) == lowered(std::string_view(name).substr(dot + 1))) {
                                action = &each;
                            }
                        }
                    }
                }
                if (!action) {
                    problems.push_back(name + ": no such action");
                    continue;
                }
                std::optional<std::vector<Binding>> bindings = parseList(value);
                if (!bindings) {
                    problems.push_back(name + ": '" + value + "' is not a list of bindings");
                } else if (!action->bind(std::move(*bindings))) {
                    problems.push_back(name + ": '" + value + "' has a binding the action does not take");
                }
            }
            return problems;
        }
    }
}
