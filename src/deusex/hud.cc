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

        // Shows the icons the HUD's augmentation display should have. With a pad those are the
        // active ones without their keys, as if its option were set to "Active"; otherwise the
        // player's option decides. The option itself is saved with the settings, so it is only read.
        void layoutAugs(UObject* hud, bool gamepadMode)
        {
            UObject* display = script::object(hud, "activeItems");
            UObject* border = script::object(display, "winAugsContainer");
            int32_t* iconCount = script::field<int32_t>(border, "iconCount");
            if (!iconCount) {
                return;
            }
            bool all = !gamepadMode && script::flag(viewer(), "bHUDShowAllAugs");
            int32_t count = 0;
            bool changed = false;
            for (UObject* icon = script::object(script::object(border, "winIcons"), "firstChild"); icon; icon = script::object(icon, "nextSibling")) {
                auto* window = cast<extension::UWindow>(icon);
                auto* key = script::field<std::string>(icon, "hotKeyString");
                if (!window || !key) {
                    continue;
                }
                if (gamepadMode) {
                    key->clear();
                } else {
                    vm::Call(icon, Name("SetKeyNum")).i(script::integer(icon, "hotKeyNum")).run();
                }
                UObject* aug = script::object(icon, "clientObject");
                bool show = script::flag(aug, "bHasIt") && (all || script::flag(aug, "bIsActive"));
                if (window->visible() != show) {
                    // Hidden icons miss the script's own updates of their color.
                    vm::Call(icon, Name("UpdateAugIconStatus")).run();
                    window->show(show);
                    changed = true;
                }
                count += show ? 1 : 0;
            }
            if (changed || *iconCount != count) {
                *iconCount = count;
                if (auto* frame = cast<extension::UWindow>(border)) {
                    frame->show(count > 0);
                }
                vm::Call(display, Name("AskParentForReconfigure")).run();
            }
        }
    }

    UObject* viewer()
    {
        return script::object(extension::rootWindow(), "parentPawn");
    }

    UObject* belt()
    {
        return script::object(hudWindow(), "belt");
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
            auto* bar = cast<extension::UWindow>(belt());
            if (bar && bar->visible()) {
                bar->show(false);
            }
            layoutAugs(hud, true);
            hidden = true;
        } else if (hidden) {
            // Back to the player's own choices for which HUD parts show.
            hidden = false;
            layoutAugs(hud, false);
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
