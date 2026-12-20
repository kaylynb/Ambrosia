#pragma once

#include "engine/canvas.h"
#include "engine/gamepad.h"

#include <cstdint>
#include <optional>

namespace dx {
    class UObject;
}

namespace dx::padbindings {
    // The Controller Bindings screen: play's and the radials' actions in a list, each with the
    // button it is on, where a button is changed. A row is chosen with the pad or the mouse;
    // MenuSelect or a click then awaits a button, and the next one pressed becomes the row's
    // (gamepad::rebind), saved to [Ambrosia.Bindings]; the action that had the button is left
    // without one, which the screen says. An action that runs once is bound the
    // way the button is pressed for it: let go at once as a tap, held past holdToBind as a long
    // press. The row's own button, pressed as it is now, keeps it as it is, as do Escape and a
    // few seconds without a press. ClearBinding, or a right click, leaves the row's action
    // with no button, which all but Main menu may be. Rows that are not a button's (the sticks,
    // the d-pad) are listed but not changed. Down off the foot of the list the pad is on the
    // screen's own buttons, Restore Defaults and Previous, as on the game's other screens, so
    // putting every button back takes going there and choosing it.

    // The Gamepad screen's row that opens it: a choice whose button does nothing of its own.
    inline constexpr const char* bindingsChoice = "MenuChoice_ControllerBindings";

    // Makes the screen and that row.
    void install();
    // Opens the screen, for the row's button, and on it puts every button back, for its Reset
    // to Defaults.
    bool buttonPressed(UObject* button);
    // Draws the list when the screen is on top, as the extension's overlay, and says whether it
    // is.
    bool draw(Canvas2D& canvas);
    bool shown();
    // A pad button on the screen. Returns whether it used it; MenuBack is left to back out, and
    // on the screen's own buttons every button is the game's.
    bool press(gamepad::Button button);
    // A button press took is let go.
    void release(gamepad::Button button);
    // How long a button is held for to bind a long press, in seconds.
    inline constexpr float holdToBind = 0.5f;
    // Moves the screen's clock on, for tests of what takes time.
    void passTime(float seconds);
    // An arrow from the pad, which moves the choice of row. Returns whether it used it: on the
    // screen's own buttons only up, back into the list, is its.
    bool navigate(uint8_t arrowKey);
    // Whether the pad is on the screen's own buttons, which then show its focus themselves.
    bool onActionBar();
    // A key from the keyboard: Escape stops awaiting a button. Returns whether it used it.
    bool keyPressed(uint8_t key);
    // The extension's mouse release hook: a click on a row awaits its button.
    bool mouseReleased(UObject* window, uint8_t button);
    // Whether a button is awaited, and the action of the row chosen.
    bool awaitingButton();
    std::optional<gamepad::Action> selectedAction();
}
