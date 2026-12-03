#include "deusex/hud.h"

#include "core/vm.h"
#include "deusex/script.h"
#include "engine/props_engine.h"
#include "engine/props_extension.h"
#include "extension/extension.h"
#include "extension/windows.h"

#include <utility>

namespace dx::hud {
    namespace {
        UObject* hudWindow()
        {
            return script::object(extension::rootWindow(), "hud");
        }
    }

    UObject* viewer()
    {
        return script::object(extension::rootWindow(), "parentPawn");
    }

    bool shown()
    {
        auto* hud = cast<extension::UWindow>(hudWindow());
        return hud && hud->visible();
    }

    bool atTitleMap()
    {
        UObject* root = extension::rootWindow();
        return root && vm::Call(root, Name("AtIntroMap")).resultBool();
    }

    void layout(bool gamepadMode)
    {
        static bool hidden = false;
        UObject* hud = hudWindow();
        if (!hud) {
            return;
        }
        if (gamepadMode) {
            for (const char* field : { "belt", "activeItems" }) {
                auto* bar = cast<extension::UWindow>(script::object(hud, field));
                if (bar && bar->visible()) {
                    bar->show(false);
                }
            }
            hidden = true;
        } else if (hidden) {
            // Back to the player's own choices for which HUD parts show.
            hidden = false;
            if (UObject* player = viewer()) {
                vm::Call(hud, Name("UpdateSettings")).obj(player).run();
            }
        }
    }

    HeldItemView::HeldItemView(UObject* viewed)
    {
        // DeusExPlayer.DrugEffects gives the HUD a background for as long as it changes the view.
        auto* hud = cast<extension::UWindow>(hudWindow());
        if (!viewed || viewed != viewer() || !hud || !window::Background(hud)) {
            return;
        }
        if (script::flag(script::object(extension::rootWindow(), "scopeView"), "bViewVisible")) {
            return;
        }
        float* desired = script::field<float>(viewed, "DesiredFOV");
        float* normal = script::field<float>(viewed, "DefaultFOV");
        if (!desired || !normal) {
            return;
        }
        player = viewed;
        fovAngle = std::exchange(pawn::FovAngle(player), *normal);
        desiredFov = std::exchange(*desired, *normal);
    }

    HeldItemView::~HeldItemView()
    {
        if (float* desired = script::field<float>(player, "DesiredFOV")) {
            pawn::FovAngle(player) = fovAngle;
            *desired = desiredFov;
        }
    }

    std::optional<float> HeldItemView::fov() const
    {
        return player ? std::optional<float>(pawn::FovAngle(player)) : std::nullopt;
    }
}
