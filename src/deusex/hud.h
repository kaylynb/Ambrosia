#pragma once

#include "core/object.h"

#include <optional>

namespace dx::hud {
    // The player the root window belongs to, whose color theme overlays use.
    UObject* viewer();
    // The game's object belt, or null. It keeps the HUD's colors and styles while hidden.
    UObject* belt();
    // Whether the game's HUD is up. It is hidden on the title map, in the intro and in
    // cutscenes, where the pad's own overlays and play controls keep away too.
    bool shown();
    // Whether this is the title map behind the main menu, where saving makes no sense.
    bool atTitleMap();
    // With a pad, hides the HUD's object belt, whose job the radials and the d-pad quick slots
    // take over, and shows only the active augmentations, without their keys; without one,
    // restores the player's settings.
    void layout(bool gamepadMode);

    // While it lives, the player has their normal field of view if poison, drink or drugs are
    // narrowing it, for drawing the item in hand: Weapon.RenderOverlays takes any other for a
    // scope's and draws nothing. Does nothing while a scope or the binoculars are in use.
    class HeldItemView {
    public:
        explicit HeldItemView(UObject* player);
        ~HeldItemView();
        HeldItemView(const HeldItemView&) = delete;
        HeldItemView& operator=(const HeldItemView&) = delete;

        // The field of view to draw the item with, or nothing to draw it with the scene's.
        std::optional<float> fov() const;

    private:
        UObject* player = nullptr;
        float fovAngle = 0;
        float desiredFov = 0;
    };
}
