#pragma once

#include "core/math.h"
#include "core/object.h"
#include "core/vm.h"
#include "engine/canvas.h"
#include "engine/props_extension.h"
#include "extension/extension.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace dx {
    class UTexture;
    class UFont;
    struct FontCharacter;
}

namespace dx::extension {
    class UWindow;
    class URootWindow;
    class UGC;

    constexpr uint8_t HALIGN_Left = 0;
    constexpr uint8_t HALIGN_Center = 1;
    constexpr uint8_t HALIGN_Right = 2;
    constexpr uint8_t HALIGN_Full = 3;
    constexpr uint8_t VALIGN_Top = 0;
    constexpr uint8_t VALIGN_Center = 1;
    constexpr uint8_t VALIGN_Bottom = 2;
    constexpr uint8_t VALIGN_Full = 3;

    constexpr uint8_t DSTY_None = 0;
    constexpr uint8_t DSTY_Normal = 1;
    constexpr uint8_t DSTY_Masked = 2;
    constexpr uint8_t DSTY_Translucent = 3;
    constexpr uint8_t DSTY_Modulated = 4;

    struct State {
        float viewportWidth = 800;
        float viewportHeight = 600;
        int uiScale = 0;
        URootWindow* root = nullptr;
        UGC* gc = nullptr;
        UGC* windowGc = nullptr;
        Canvas2D* canvas = nullptr;
        Canvas2D* frameCanvas = nullptr;
        std::array<bool, 256> keys {};
        int32_t keyboardGrabs = 0;
        // Windows destroyed since the last reset, which hands them to the collector.
        std::vector<UObject*> destroyedWindows;
        // Extension.TechMedium and Extension.Solid, loaded the first time they are needed.
        UObject* font = nullptr;
        UObject* solid = nullptr;
        double time = 0;
        FrameReader frameReader;
        ViewportDrawer viewportDrawer;
        ActorDrawer actorDrawer;
        Projector projector;
        SoundPlayer soundPlayer;
        NavigationSkip navigationSkip;
        NavigationSkip ownFocusLook;
        NavigationWrap navigationWrap;
        WindowBackdrop windowBackdrop;
        FontPixels fontPixels;
        SmoothGlyphs smoothGlyphs;
        WindowFont windowFont;
        OverlayDrawer overlayDrawer;
        ButtonHook buttonHook;
        MouseReleaseHook mouseReleaseHook;
    };

    State& state();

    float virtualScale();
    float virtualHeight();
    float virtualWidth();
    float extendedVirtualWidth();
    bool spansSafeArea(UWindow* window, float absoluteX);

    UGC* sharedGC();
    UObject* defaultFont();
    UClass* extensionClass(const char* path);

    template <typename T>
    bool optional(Frame& stack, T& out)
    {
        if (*stack.code == vm::EX_EndFunctionParms) {
            return false;
        }
        if (*stack.code == vm::EX_Nothing) {
            stack.code++;
            return false;
        }
        stack.step(stack.object, &out);
        return true;
    }

    bool optionalBool(Frame& stack, bool& out);
    bool optionalBoolDefault(Frame& stack, bool fallback);

    LinearColor toLinear(const Color& color);
    float textureWidth(UObject* texture);
    float textureHeight(UObject* texture);
    // Framebuffer pixels to a pixel of the font.
    int fontPixels(UFont* font);
    // A character's height at the font's size, in whole root window units so that lines stay on
    // the pixel grid.
    float characterHeight(UFont* font, const FontCharacter& character);
    float fontHeight(UObject* font);
    float lineFontHeight(UObject* normalFont, UObject* boldFont);
    void playSound(UWindow* window, UObject* sound, float volume, float pitch);
    std::string formatNumber(const std::string& format, double value);

    void registerWindowNatives();
    void registerGCNatives();
    void registerTextWindowNatives();
    void registerContainerNatives();
    void registerListNatives();
    void registerScaleNatives();
    void registerComputerNatives();
    void registerFlagNatives();
    void registerConSysNatives();
    void registerTextParserNatives();
    void registerFactories();
    void registerConSysFactories();
    // Registers the library's C++ state with the collector and names every object class it
    // defines as reporting its references.
    void registerReferences();
    void registerFlagReferences();
    void registerConSysReferences();
}
