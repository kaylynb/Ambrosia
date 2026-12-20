#include "deusex/pad_bindings.h"

#include "core/objects.h"
#include "core/vm.h"
#include "deusex/deusex.h"
#include "deusex/glyphs.h"
#include "deusex/hud.h"
#include "deusex/references.h"
#include "deusex/script.h"
#include "deusex/ui.h"
#include "engine/input.h"
#include "extension/extension.h"
#include "extension/windows.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dx::padbindings {
    namespace {
        constexpr const char* screenName = "MenuScreenControllerBindings";
        // The list's own units, scaled to the screen's client area.
        constexpr float listWidth = 620;
        constexpr float listHeight = 378;
        constexpr float titleY = 12;
        constexpr float listTop = 36;
        constexpr float rowHeight = 22;
        constexpr float columnWidth = 280;
        constexpr std::array<float, 2> columnX { 24, 316 };
        constexpr float glyphX = 168;
        constexpr float detailX = 190;
        constexpr float hintY = 354;

        // The screen class install makes. Script names it nowhere, so without this the first
        // level change would delete it.
        deusex::HeldObject<UClass>& bindingsScreen()
        {
            static deusex::HeldObject<UClass> held;
            return held;
        }

        // A member of one of a screen's action buttons, or null when the screen has none.
        uint8_t* actionField(UObject* screen, int index, const char* member)
        {
            UProperty* buttons = screen && screen->cls ? screen->cls->findProperty(Name("actionButtons")) : nullptr;
            UProperty* part = buttons && buttons->structType ? buttons->structType->findProperty(Name(member)) : nullptr;
            uint8_t* entry = part ? screen->propertyAddress(Name("actionButtons"), index) : nullptr;
            return entry ? entry + part->offset : nullptr;
        }

        uint8_t* actionField(deusex::MenuPatch& patch, UObject* screen, int index, const char* member)
        {
            uint8_t* address = actionField(screen, index, member);
            if (!address) {
                patch.miss("actionButtons[" + std::to_string(index) + "]." + member);
            }
            return address;
        }

        constexpr uint8_t resetEvent = 3; // AB_Reset
        constexpr uint8_t backEvent = 4;  // AB_Previous

        // The screen's button for an action button event, or null.
        UObject* barButton(UObject* screen, uint8_t event)
        {
            UProperty* buttons = screen && screen->cls ? screen->cls->findProperty(Name("actionButtons")) : nullptr;
            for (int i = 0; buttons && i < buttons->arrayDim; i++) {
                uint8_t* action = actionField(screen, i, "action");
                uint8_t* window = actionField(screen, i, "btn");
                if (action && window && *action == event) {
                    return *reinterpret_cast<UObject**>(window);
                }
            }
            return nullptr;
        }

        // Whether a button is the screen's Reset to Defaults.
        bool isResetButton(UObject* screen, UObject* button)
        {
            return button && barButton(screen, resetEvent) == button;
        }

        // A line of the list as last drawn: an action's row, in a column, where it is in the
        // list's units, and whether its button can change.
        struct Row {
            gamepad::Action action;
            int column;
            float x0;
            float y0;
            float x1;
            float y1;
            bool changes;
        };

        std::vector<Row> shownRows;

        // Where the list was last drawn on the canvas, for finding the row under the cursor.
        struct {
            float x = 0;
            float y = 0;
            float scale = 1;
        } placed;

        // The row chosen, by its action, and whether the next button pressed becomes its
        // button, which stops being so at awaitingEnds. Or the pad is on the screen's own
        // buttons, having left the list by the foot of barColumn.
        std::optional<gamepad::Action> selected;
        bool onBar = false;
        int barColumn = 0;
        bool awaiting = false;
        std::chrono::steady_clock::time_point awaitingEnds;
        constexpr std::chrono::seconds awaitingTime { 5 };
        // The button pressed for the row and still down, and since when: let go it is a tap,
        // and held past holdToBind a long press.
        std::optional<gamepad::Button> candidate;
        std::chrono::steady_clock::time_point candidateSince;
        // What passTime has moved the clock on by.
        std::chrono::steady_clock::duration skipped {};

        std::chrono::steady_clock::time_point clock()
        {
            return std::chrono::steady_clock::now() + skipped;
        }

        // Why the last button was not taken, shown until noteEnds.
        std::string note;
        std::chrono::steady_clock::time_point noteEnds;
        constexpr std::chrono::seconds noteTime { 4 };

        const Row* rowOf(std::optional<gamepad::Action> action)
        {
            auto found = std::find_if(shownRows.begin(), shownRows.end(), [action](const Row& row) { return action && row.action == *action; });
            return found == shownRows.end() ? nullptr : &*found;
        }

        // The row whose button can change at a point of the canvas, or null.
        const Row* rowAt(float canvasX, float canvasY)
        {
            float px = (canvasX - placed.x) / placed.scale;
            float py = (canvasY - placed.y) / placed.scale;
            for (const Row& row : shownRows) {
                if (row.changes && px >= row.x0 && px <= row.x1 && py >= row.y0 && py <= row.y1) {
                    return &row;
                }
            }
            return nullptr;
        }

        // The pad, not the mouse, is choosing rows.
        bool padInUse()
        {
            auto* root = cast<extension::URootWindow>(extension::rootWindow());
            return root && root->gamepadFocus;
        }

        void await()
        {
            awaiting = true;
            awaitingEnds = clock() + awaitingTime;
            candidate.reset();
            note.clear();
        }

        void say(std::string words)
        {
            note = std::move(words);
            noteEnds = clock() + noteTime;
        }

        const char* labelOf(gamepad::Action action)
        {
            const char* label = gamepad::mapping(action).label;
            return label ? label : gamepad::entry(action).label.c_str();
        }

        // Tries a button for the row chosen, pressed as `held` says: done with, saying which
        // action lost the button, or said why not, with the row still waiting.
        void settle(gamepad::Button button, std::optional<bool> held)
        {
            std::optional<gamepad::Action> lost;
            gamepad::Rebound result = gamepad::rebind(*selected, button, held, &lost);
            candidate.reset();
            switch (result) {
            case gamepad::Rebound::Done:
                awaiting = false;
                gamepad::saveBindings();
                if (lost) {
                    say(std::format("{} now has no button.", labelOf(*lost)));
                }
                break;
            case gamepad::Rebound::Same:
            case gamepad::Rebound::NotRebindable:
                awaiting = false;
                break;
            case gamepad::Rebound::DPad:
                await();
                say("The d-pad's directions stay together.");
                break;
            case gamepad::Rebound::HoldWithLongPress:
                await();
                say("A hold can't share a button with an action that acts as it's pressed.");
                break;
            case gamepad::Rebound::Needed:
                await();
                say("Main menu needs a button: give it another first.");
                break;
            }
        }

        // Leaves a row's action without a button, or says why not.
        void clear(gamepad::Action action)
        {
            awaiting = false;
            candidate.reset();
            if (gamepad::unbind(action)) {
                note.clear();
                gamepad::saveBindings();
            } else if (!gamepad::unbindable(action)) {
                say("Main menu needs a button.");
            }
        }

        // The first row whose button can change.
        void chooseFirst()
        {
            auto first = std::find_if(shownRows.begin(), shownRows.end(), [](const Row& row) { return row.changes; });
            selected = first == shownRows.end() ? std::nullopt : std::optional(first->action);
        }

        // A row of the Gamepad screen that only has a button: held, since script names it nowhere.
        void makeActionChoice(deusex::MenuPatch& patch, deusex::HeldObject<UClass>& held, const char* name, const char* text, const char* help)
        {
            UClass* choice = objects::findClass(std::string("DeusEx.") + name);
            if (!choice) {
                UClass* parent = patch.findClass("DeusEx.MenuUIChoiceAction");
                if (!patch.ready()) {
                    return;
                }
                choice = objects::createSubclass(parent, Name(name));
            }
            held.object = choice;
            UObject* defaults = patch.defaults(choice);
            auto* actionText = patch.field<std::string>(defaults, "actionText");
            auto* helpText = patch.field<std::string>(defaults, "helpText");
            auto* action = patch.field<uint8_t>(defaults, "action");
            if (!patch.ready()) {
                return;
            }
            *actionText = text;
            *helpText = help;
            *action = 4; // MA_Custom: ProcessMenuAction does nothing with it.
        }
    }

    void install()
    {
        deusex::MenuPatch patch("the Controller Bindings screen");
        UClass* screen = objects::findClass(std::string("DeusEx.") + screenName);
        if (!screen) {
            UClass* parent = patch.findClass("DeusEx.MenuUIScreenWindow");
            if (!patch.ready()) {
                return;
            }
            screen = objects::createSubclass(parent, Name(screenName));
        }
        bindingsScreen().object = screen;
        UObject* defaults = patch.defaults(screen);
        auto* title = patch.field<std::string>(defaults, "Title");
        auto* width = patch.field<int32_t>(defaults, "ClientWidth");
        auto* height = patch.field<int32_t>(defaults, "ClientHeight");
        uint8_t* backAction = actionField(patch, defaults, 0, "action");
        uint8_t* backAlign = actionField(patch, defaults, 0, "align");
        uint8_t* resetAction = actionField(patch, defaults, 1, "action");
        uint8_t* resetAlign = actionField(patch, defaults, 1, "align");
        if (!patch.ready()) {
            return;
        }
        *title = "Controller Bindings";
        *width = static_cast<int32_t>(listWidth);
        *height = static_cast<int32_t>(listHeight);
        script::setFlag(defaults, "bUsesHelpWindow", false);
        script::setFlag(defaults, "bActionButtonBarActive", true);
        *backAction = backEvent;   // Mouse, Enter and Escape use the game's own navigation.
        *backAlign = 2;            // HALIGN_Right
        *resetAction = resetEvent; // Which buttonPressed takes.
        *resetAlign = 0;           // HALIGN_Left

        static deusex::HeldObject<UClass> row;
        deusex::MenuPatch rowPatch("the Controller Bindings row");
        makeActionChoice(rowPatch, row, bindingsChoice, "Controller B|&indings...", "Change which of the controller's buttons does what in play.");
    }

    bool buttonPressed(UObject* button)
    {
        UObject* top = extension::topModal();
        UClass* screen = bindingsScreen().object;
        if (script::isA(top, screenName)) {
            if (!isResetButton(top, button)) {
                return false;
            }
            awaiting = false;
            gamepad::resetBindings();
            gamepad::saveBindings();
            return true;
        }
        auto* window = cast<extension::UWindow>(button);
        if (!screen || !window || !script::isA(window->parent(), bindingsChoice)) {
            return false;
        }
        awaiting = false;
        onBar = false;
        note.clear();
        selected.reset();
        if (auto area = extension::windowArea(extension::rootWindow())) {
            // Sized to the screen: 32 pixels narrower, kept between 580 and 1000 wide, and no
            // taller than the list's shape needs, so it is not tiny at large UI scales.
            float width = std::clamp(area->width - 32, 580.0f, 1000.0f);
            float height = std::min(area->height - 80, width * listHeight / listWidth);
            auto* clientWidth = script::field<int32_t>(screen->defaultObject, "ClientWidth");
            auto* clientHeight = script::field<int32_t>(screen->defaultObject, "ClientHeight");
            if (clientWidth && clientHeight) {
                *clientWidth = static_cast<int32_t>(width);
                *clientHeight = static_cast<int32_t>(height);
            }
        }
        vm::Call(extension::rootWindow(), Name("InvokeMenuScreen")).obj(screen).run();
        return true;
    }

    bool shown()
    {
        return script::isA(extension::topModal(), screenName);
    }

    bool draw(Canvas2D& canvas)
    {
        UObject* top = extension::topModal();
        if (!script::isA(top, screenName)) {
            awaiting = false;
            onBar = false;
            return false;
        }
        auto area = extension::windowArea(script::object(top, "winClient"));
        if (!area) {
            return true;
        }
        auto now = clock();
        // A button held long enough is the row's long press; the wait runs out only with none
        // down.
        if (awaiting && selected && candidate && now - candidateSince >= std::chrono::duration<float>(holdToBind)) {
            settle(*candidate, true);
        }
        if (awaiting && !candidate && now >= awaitingEnds) {
            awaiting = false;
        }
        if (!note.empty() && now >= noteEnds) {
            note.clear();
        }
        float uiScale = extension::uiScale();
        float scale = uiScale * std::min(area->width / listWidth, area->height / listHeight);
        float x = area->x * uiScale + (area->width * uiScale - listWidth * scale) * 0.5f;
        float y = area->y * uiScale + (area->height * uiScale - listHeight * scale) * 0.5f;
        ui::Theme theme = ui::theme(hud::viewer(), true);
        LinearColor panel = ui::scaled(theme.panel, 0.1f);
        panel.a = 1;
        LinearColor accent { 0.35f, 0.9f, 0.95f, 1 };
        LinearColor faint = ui::scaled(theme.text, 0.55f);
        LinearColor detail = ui::scaled(theme.text, 0.75f);
        UFont* font = ui::font("DeusExUI.FontMenuSmall");
        UFont* labelFont = ui::font("DeusExUI.FontMenuHeaders");
        canvas.drawRect(area->x * uiScale, area->y * uiScale, area->width * uiScale, area->height * uiScale, panel, BlendStyle::Normal);

        // The cursor is tried against the rows as last drawn, before they are laid out again.
        bool pad = padInUse();
        std::optional<gamepad::Action> hovered;
        float cursorX = 0;
        float cursorY = 0;
        if (!pad && extension::cursorPosition(cursorX, cursorY)) {
            const Row* under = rowAt(cursorX, cursorY);
            hovered = under ? std::optional(under->action) : std::nullopt;
        }
        placed = { x, y, scale };
        // The mouse takes the pad off the screen's buttons.
        onBar = onBar && pad;

        // The lines: each context's name, then its actions.
        struct Line {
            const char* header;
            std::optional<gamepad::Action> action;
        };

        std::vector<Line> lines;
        for (gamepad::Set set : { gamepad::Set::Play, gamepad::Set::Radial }) {
            actions::Context& context = gamepad::context(set);
            lines.push_back({ context.label.c_str(), std::nullopt });
            for (const actions::Action& each : context.actions()) {
                lines.push_back({ nullptr, gamepad::actionOf(&each) });
            }
        }
        size_t perColumn = (lines.size() + 1) / 2;
        shownRows.clear();
        for (size_t i = 0; i < lines.size(); i++) {
            if (!lines[i].action) {
                continue;
            }
            int column = i < perColumn ? 0 : 1;
            float lineTop = listTop + static_cast<float>(i < perColumn ? i : i - perColumn) * rowHeight;
            float left = columnX[static_cast<size_t>(column)];
            shownRows.push_back({ *lines[i].action, column, left, lineTop, left + columnWidth, lineTop + rowHeight - 2, gamepad::rebindable(*lines[i].action) });
        }
        if (!rowOf(selected) || !rowOf(selected)->changes) {
            chooseFirst();
        }

        auto centered = [&](UFont* with, std::string_view words, float py, LinearColor color) {
            float width = textWidth(with, words, 0, scale);
            drawText(canvas, with, words, std::round(x + (listWidth * scale - width) * 0.5f), std::round(y + py * scale), color, BlendStyle::Masked, 0, scale);
        };
        auto outline = [&](const Row& row, LinearColor color) {
            float thick = std::max(1.0f, std::round(scale));
            float x0 = std::round(x + row.x0 * scale);
            float y0 = std::round(y + row.y0 * scale);
            float x1 = std::round(x + row.x1 * scale);
            float y1 = std::round(y + row.y1 * scale);
            canvas.drawRect(x0, y0, x1 - x0, thick, color, BlendStyle::Normal);
            canvas.drawRect(x0, y1 - thick, x1 - x0, thick, color, BlendStyle::Normal);
            canvas.drawRect(x0, y0, thick, y1 - y0, color, BlendStyle::Normal);
            canvas.drawRect(x1 - thick, y0, thick, y1 - y0, color, BlendStyle::Normal);
        };
        // Text set on a row's middle, on whole pixels.
        auto rowText = [&](UFont* with, std::string_view words, float px, const Row& row, LinearColor color) {
            float middle = y + (row.y0 + row.y1) * 0.5f * scale;
            drawText(canvas, with, words, std::round(x + px * scale), std::round(middle - textHeight(with, scale) * 0.5f), color, BlendStyle::Masked, 0, scale);
        };

        centered(font, "GAMEPLAY BUTTONS", titleY, accent);
        for (size_t i = 0; i < lines.size(); i++) {
            if (!lines[i].header) {
                continue;
            }
            float left = columnX[i < perColumn ? 0 : 1];
            float lineTop = listTop + static_cast<float>(i < perColumn ? i : i - perColumn) * rowHeight;
            float textY = y + (lineTop + (rowHeight - 2) * 0.5f) * scale - textHeight(font, scale) * 0.5f;
            drawText(canvas, font, lines[i].header, std::round(x + (left + 8) * scale), std::round(textY), accent, BlendStyle::Masked, 0, scale);
        }
        for (const Row& row : shownRows) {
            bool chosen = row.changes && selected && row.action == *selected && ((pad && !onBar) || awaiting);
            if (chosen || (row.changes && hovered && row.action == *hovered)) {
                outline(row, chosen ? accent : ui::scaled(accent, 0.6f));
            }
            LinearColor color = row.changes ? theme.text : faint;
            rowText(labelFont, labelOf(row.action), row.x0 + 8, row, color);
            if (chosen && awaiting) {
                rowText(font, candidate ? "Keep holding for a hold" : "Press a button", row.x0 + glyphX, row, accent);
                if (candidate) {
                    // How far through the hold it is, along the foot of the row.
                    float held = std::chrono::duration<float>(now - candidateSince).count() / holdToBind;
                    float left = row.x0 + glyphX;
                    float wide = (row.x1 - 6 - left) * std::clamp(held, 0.0f, 1.0f);
                    canvas.drawRect(std::round(x + left * scale), std::round(y + (row.y1 - 3) * scale), std::round(wide * scale), std::max(1.0f, std::round(scale)), accent, BlendStyle::Normal);
                }
                continue;
            }
            gamepad::Control control = gamepad::shownControl(row.action);
            if (control.button == gamepad::ButtonCount) {
                rowText(font, "None", row.x0 + glyphX, row, faint);
                continue;
            }
            float glyphY = y + ((row.y0 + row.y1) * 0.5f - 8) * scale;
            glyphs::draw(canvas, glyphs::image(control), x + (row.x0 + glyphX) * scale, glyphY, 16 * scale, color);
            // How it is pressed, where that is not a plain press.
            const char* hint = gamepad::mapping(row.action).hint;
            std::string how = hint ? hint : (control.input == gamepad::Input::LongPress ? "Hold" : "");
            if (!how.empty()) {
                rowText(font, how, row.x0 + detailX, row, row.changes ? detail : faint);
            }
        }

        // What to do, along the bottom: why the last button was not taken, what is awaited, or
        // the pad's own buttons while it is choosing.
        struct Part {
            UTexture* glyph;
            std::string text;
        };

        std::vector<Part> parts;
        if (!note.empty()) {
            parts.push_back({ nullptr, note });
        } else if (awaiting && selected) {
            if (gamepad::oneShot(*selected)) {
                parts.push_back({ nullptr, std::format("Tap a button for {}, or hold it to make it a hold", labelOf(*selected)) });
            } else {
                parts.push_back({ nullptr, std::format("Press a button for {}", labelOf(*selected)) });
            }
            gamepad::Control own = gamepad::shownControl(*selected);
            if (own.button != gamepad::ButtonCount) {
                parts.push_back({ glyphs::image(own.button), "Keep" });
            }
        } else if (pad) {
            parts.push_back({ glyphs::image(gamepad::Action::MenuSelect), onBar ? "Select" : "Change" });
            if (!onBar && selected && gamepad::unbindable(*selected) && gamepad::shownControl(*selected).button != gamepad::ButtonCount) {
                parts.push_back({ glyphs::image(gamepad::Action::ClearBinding), "Clear" });
            }
            parts.push_back({ glyphs::image(gamepad::Action::MenuBack), "Back" });
        } else {
            parts.push_back({ nullptr, "Click an action, then press its new button on the controller. Right-click clears it." });
        }
        constexpr float hintGlyph = 16;
        constexpr float hintGlyphGap = 4;
        constexpr float hintPartGap = 14;
        float total = -hintPartGap;
        for (const Part& part : parts) {
            total += (part.glyph ? hintGlyph + hintGlyphGap : 0) + textWidth(font, part.text, 0, 1) + hintPartGap;
        }
        float hintX = (listWidth - total) * 0.5f;
        float hintTextY = std::round(y + (hintY + hintGlyph * 0.5f) * scale - textHeight(font, scale) * 0.5f);
        for (const Part& part : parts) {
            if (part.glyph) {
                glyphs::draw(canvas, part.glyph, x + hintX * scale, y + hintY * scale, hintGlyph * scale, theme.text);
                hintX += hintGlyph + hintGlyphGap;
            }
            drawText(canvas, font, part.text, std::round(x + hintX * scale), hintTextY, awaiting || !note.empty() ? accent : detail, BlendStyle::Masked, 0, scale);
            hintX += textWidth(font, part.text, 0, 1) + hintPartGap;
        }
        return true;
    }

    bool navigate(uint8_t arrowKey)
    {
        if (!shown()) {
            return false;
        }
        if (awaiting || shownRows.empty()) {
            return true;
        }
        if (onBar) {
            // Up is back to the foot of the column it left by; along the buttons is the game's.
            if (arrowKey != IK_Up) {
                return arrowKey == IK_Down;
            }
            onBar = false;
            const Row* foot = nullptr;
            for (const Row& row : shownRows) {
                if (row.changes && row.column == barColumn) {
                    foot = &row;
                }
            }
            if (foot) {
                selected = foot->action;
            }
            return true;
        }
        const Row* from = rowOf(selected);
        if (!from) {
            chooseFirst();
            return true;
        }
        // The row of a column with the least distance, of those it is not negative for.
        auto nearest = [&](int column, auto distance) {
            const Row* best = nullptr;
            float least = 0;
            for (const Row& row : shownRows) {
                float d = row.changes && row.column == column && &row != from ? distance(row) : -1.0f;
                if (d >= 0 && (!best || d < least)) {
                    best = &row;
                    least = d;
                }
            }
            return best;
        };
        const Row* to = nullptr;
        if (arrowKey == IK_Up || arrowKey == IK_Down) {
            float sign = arrowKey == IK_Down ? 1.0f : -1.0f;
            to = nearest(from->column, [&](const Row& row) { return (row.y0 - from->y0) * sign > 0 ? (row.y0 - from->y0) * sign : -1.0f; });
            // Off the foot of a column are the screen's own buttons: Restore Defaults under the
            // left one, Previous under the right.
            UObject* screen = extension::topModal();
            UObject* button = !to && arrowKey == IK_Down ? barButton(screen, from->column == 0 ? resetEvent : backEvent) : nullptr;
            if (button) {
                onBar = true;
                barColumn = from->column;
                extension::setFocusWindow(button);
            }
        } else if ((arrowKey == IK_Right) == (from->column == 0)) {
            to = nearest(1 - from->column, [&](const Row& row) { return std::abs(row.y0 - from->y0); });
        }
        if (to) {
            selected = to->action;
        }
        return true;
    }

    bool press(gamepad::Button button)
    {
        if (!shown() || onBar) {
            return false;
        }
        if (awaiting && selected) {
            if (gamepad::clockwise(button) >= 0 || !gamepad::oneShot(*selected)) {
                // Refused, or an action with one kind of press: settled as it goes down.
                settle(button, std::nullopt);
            } else {
                // A tap or a hold: settled as it is let go, or held long enough.
                candidate = button;
                candidateSince = clock();
            }
            return true;
        }
        if (gamepad::triggers(gamepad::Action::MenuSelect, button)) {
            if (const Row* row = rowOf(selected); row && row->changes) {
                await();
            } else {
                chooseFirst();
            }
            return true;
        }
        if (gamepad::triggers(gamepad::Action::ClearBinding, button)) {
            if (const Row* row = rowOf(selected); row && row->changes) {
                clear(row->action);
            }
            return true;
        }
        return false;
    }

    void release(gamepad::Button button)
    {
        if (awaiting && selected && candidate == button) {
            settle(button, false);
        }
    }

    void passTime(float seconds)
    {
        skipped += std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<float>(seconds));
    }

    bool keyPressed(uint8_t key)
    {
        if (!awaiting || key != IK_Escape || !shown()) {
            return false;
        }
        awaiting = false;
        return true;
    }

    bool mouseReleased(UObject*, uint8_t button)
    {
        if (!shown() || (button != IK_LeftMouse && button != IK_RightMouse)) {
            return false;
        }
        float cursorX = 0;
        float cursorY = 0;
        const Row* row = extension::cursorPosition(cursorX, cursorY) ? rowAt(cursorX, cursorY) : nullptr;
        if (!row) {
            awaiting = false;
            return false;
        }
        selected = row->action;
        onBar = false;
        if (button == IK_RightMouse) {
            clear(row->action);
            return true;
        }
        await();
        return true;
    }

    bool onActionBar()
    {
        return onBar;
    }

    bool awaitingButton()
    {
        return awaiting;
    }

    std::optional<gamepad::Action> selectedAction()
    {
        return selected;
    }
}
