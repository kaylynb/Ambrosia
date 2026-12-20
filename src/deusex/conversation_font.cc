#include "deusex/conversation_font.h"

#include "core/objects.h"
#include "deusex/references.h"
#include "deusex/script.h"
#include "deusex/ui.h"
#include "engine/resources.h"
#include "extension/windows.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace dx::conversationfont {
    namespace {
        int textSize = 0;

        // A font of the HUD's speech windows and selection label, and their copy of it.
        struct OverlayFont {
            const char* path;
            deusex::HeldObject<UFont> copy;
        };

        std::array<OverlayFont, 2>& overlayFonts()
        {
            static std::array<OverlayFont, 2> fonts { { { "DeusExUI.FontMenuHeaders_DS", {} }, { "DeusExUI.FontMenuSmall_DS", {} } } };
            return fonts;
        }

        // The bars for a lock's strength, beside the label, have a width of their own and hold
        // text, so they grow with it.
        void sizeBars(UObject* label)
        {
            auto* width = script::field<float>(label, "barLength");
            auto* usual = script::field<float>(label->cls->defaultObject, "barLength");
            if (width && usual) {
                auto uiScale = static_cast<int>(extension::uiScale());
                *width = std::round(*usual * static_cast<float>(uiScale + textSize) / static_cast<float>(uiScale));
            }
        }
    }

    void setTextSize(int steps)
    {
        textSize = steps;
    }

    int pixels(UObject* font, int uiScale)
    {
        static const Name speech("FontConversation");
        static const Name speaker("FontConversationBold");
        if (font && (font->name == speech || font->name == speaker)) {
            return uiScale + std::max(textSize - 1, 0);
        }
        bool overlay = font && std::ranges::any_of(overlayFonts(), [&](const OverlayFont& entry) { return entry.copy.object == font; });
        return overlay ? uiScale + textSize : uiScale;
    }

    UObject* windowFont(UObject* window, UObject* font)
    {
        for (OverlayFont& overlay : overlayFonts()) {
            UFont* original = ui::font(overlay.path);
            if (!font || original != font) {
                continue;
            }
            for (auto* above = cast<extension::UWindow>(window); above; above = above->parent()) {
                bool label = script::isA(above, "FrobDisplayWindow");
                if (label) {
                    sizeBars(above);
                } else if (!script::isA(above, "HUDConWindowFirst") && !script::isA(above, "HUDBarkDisplay")) {
                    continue;
                }
                if (!overlay.copy.object) {
                    auto* copy = cast<UFont>(objects::newObject(objects::intrinsicClass(Name("Font")), objects::packageObject(Name("Transient")), Name(), RF_Public | RF_Transient));
                    copy->pages = original->pages;
                    copy->charactersPerPage = original->charactersPerPage;
                    overlay.copy.object = copy;
                }
                return overlay.copy.object;
            }
            break;
        }
        return font;
    }

    void install()
    {
        extension::setFontPixels(pixels);
        extension::setWindowFont(windowFont);
        // ConPlay is spawned for each conversation, and picks between two fonts by resolution:
        // both are the small one, which is drawn at the size the player chose.
        UClass* cls = objects::findClass("DeusEx.ConPlay");
        for (int i = 0; cls && i < 2; i++) {
            if (auto* speech = script::field<UObject*>(cls->defaultObject, "ConversationSpeechFonts", i)) {
                *speech = ui::font("DeusExUI.FontConversation");
            }
            if (auto* name = script::field<UObject*>(cls->defaultObject, "ConversationNameFonts", i)) {
                *name = ui::font("DeusExUI.FontConversationBold");
            }
        }
    }
}
