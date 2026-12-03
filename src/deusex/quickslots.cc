#include "deusex/quickslots.h"

#include "core/objects.h"
#include "core/vm.h"
#include "deusex/game_state.h"
#include "deusex/glyphs.h"
#include "deusex/hud.h"
#include "deusex/menu_backdrop.h"
#include "deusex/references.h"
#include "deusex/script.h"
#include "deusex/ui.h"
#include "engine/console.h"
#include "core/package.h"
#include "engine/props_engine.h"
#include "engine/resources.h"
#include "extension/extension.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace dx::quickslots {
    namespace {
        // The slots belong to the game being played: they are kept in its state, as
        // "Up=item:WeaponPistol" lines, and saved and loaded with it.
        constexpr const char* section = "QuickSlots";
        constexpr std::array<const char*, Count> keys { "Up", "Right", "Down", "Left" };

        std::string slotId(int slot)
        {
            return gamestate::get(section, keys[static_cast<size_t>(slot)]);
        }

        // Splits "item:WeaponPistol" into its kind and class name.
        bool parse(const std::string& id, std::string& kind, std::string& className)
        {
            size_t colon = id.find(':');
            if (colon == std::string::npos) {
                return false;
            }
            kind = id.substr(0, colon);
            className = id.substr(colon + 1);
            return (kind == "item" || kind == "aug") && !className.empty();
        }

        // The player's item or installed aug that an id names, or null.
        UObject* find(UObject* player, const std::string& id)
        {
            std::string kind;
            std::string className;
            if (!parse(id, kind, className)) {
                return nullptr;
            }
            for (UObject* object : kind == "aug" ? script::augmentations(player) : script::inventory(player)) {
                if (iequals(object->cls->name.str(), className)) {
                    return object;
                }
            }
            return nullptr;
        }

        struct Shown {
            UTexture* icon = nullptr;
            std::string badge;
            // The line under the icon: an item's short name on the belt, or an aug's state.
            std::string name;
            // Whether the item is in hand or the aug is on.
            bool active = false;
            BlendStyle style = BlendStyle::Masked;
        };

        Shown shown(UObject* player, const std::string& id)
        {
            Shown out;
            UObject* source = find(player, id);
            if (!source) {
                return out;
            }
            out.badge = itemBadge(source);
            bool aug = id.starts_with("aug:");
            out.style = aug ? BlendStyle::Translucent : BlendStyle::Masked;
            out.active = aug ? script::flag(source, "bIsActive") : source == script::object(player, "inHand");
            out.name = aug ? (out.active ? "ACTIVE" : "INACTIVE") : script::string(source, "beltDescription");
            UObject* icon = script::object(source, aug ? "smallIcon" : "Icon");
            objects::ensureLoaded(icon);
            out.icon = cast<UTexture>(icon);
            return out;
        }
    }

    std::string itemBadge(UObject* item)
    {
        if (script::isGrenade(item)) {
            return std::to_string(script::integer(script::object(item, "AmmoType"), "AmmoAmount"));
        }
        if (script::isA(item, "DeusExWeapon") && script::integer(item, "ReloadCount") > 0 && !script::flag(item, "bHandToHand")) {
            if (vm::stateName(item) == Name("Reload")) {
                auto* hud = objects::findClass("DeusEx.HUDAmmoDisplay");
                return script::string(hud ? hud->defaultObject : nullptr, "msgReloading");
            }
            if (script::integer(item, "ReloadCount") > 1) {
                int rounds = vm::Call(item, Name("AmmoLeftInClip")).result<int32_t>();
                int spares = vm::Call(item, Name("NumClips")).result<int32_t>();
                return std::to_string(rounds) + "/" + std::to_string(spares);
            }
            return std::to_string(script::integer(script::object(item, "AmmoType"), "AmmoAmount"));
        }
        if (script::isA(item, "Ammo")) {
            return std::to_string(script::integer(item, "AmmoAmount"));
        }
        if (script::flag(item, "bCanHaveMultipleCopies") && !script::isA(item, "NanoKeyRing")) {
            return std::to_string(script::integer(item, "NumCopies"));
        }
        return {};
    }

    void drawBadge(Canvas2D& canvas, const std::string& badge, float right, float bottom, float width, float height, LinearColor color)
    {
        if (!badge.empty()) {
            if (UFont* font = ui::font("DeusExUI.FontMenuSmall")) {
                float scale = std::min(height / std::max(1.0f, textHeight(font)), width / std::max(1.0f, textWidth(font, badge, 0)));
                drawText(canvas, font, badge, right - textWidth(font, badge, 0, scale), bottom - textHeight(font, scale), color, BlendStyle::Masked, 0, scale);
            }
        }
    }

    std::array<std::string, Count> assigned()
    {
        std::array<std::string, Count> ids;
        for (int i = 0; i < Count; i++) {
            ids[static_cast<size_t>(i)] = slotId(i);
        }
        return ids;
    }

    void assign(Slot slot, const std::string& id)
    {
        for (int i = 0; i < Count; i++) {
            if (i == slot || (!id.empty() && slotId(i) == id)) {
                gamestate::set(section, keys[static_cast<size_t>(i)], i == slot ? id : std::string());
            }
        }
    }

    void prune(UObject* player)
    {
        for (int i = 0; player && i < Count; i++) {
            std::string id = slotId(i);
            if (!id.empty() && !find(player, id)) {
                gamestate::set(section, keys[static_cast<size_t>(i)], {});
            }
        }
    }

    void use(UObject* player, Slot slot)
    {
        std::string id = slotId(slot);
        UObject* object = find(player, id);
        if (!object) {
            return;
        }
        if (id.starts_with("aug:")) {
            console::execute(player, "ActivateAugmentation " + std::to_string(script::integer(object, "HotKeyNum") - 3));
            return;
        }
        // As DeusExRootWindow.ActivateObjectInBelt: ammo loads into the gun in hand, anything
        // else goes in hand.
        UObject* weapon = pawn::Weapon(player);
        if (script::isA(object, "Ammo") && weapon) {
            vm::Call(weapon, Name("LoadAmmoType")).obj(object).run();
        } else {
            vm::Call(player, Name("PutInHand")).obj(object).run();
        }
    }

    namespace {
        // A slot is one cell of the game's own belt between the belt's two rounded ends, so all
        // sizes here are in the belt art's pixels, drawn at the UI's scale like the rest of the HUD.
        constexpr float slotWidth = 66;
        constexpr float slotHeight = 58;
        constexpr float slotGap = 2;
        constexpr float margin = 8;

        // The top left of the slot that would be in the middle of the cross.
        std::pair<float, float> center(const Canvas2D& canvas, float scale)
        {
            return { std::round(canvas.width()) - (slotWidth * 2 + slotGap + margin) * scale, std::round(canvas.height()) - (slotHeight * 2 + slotGap + margin) * scale };
        }

        UTexture* texture(UObject* object, const char* name, int index = 0)
        {
            UObject* value = script::object(object, name, index);
            objects::ensureLoaded(value);
            return cast<UTexture>(value);
        }

        UObject* defaults(const char* path)
        {
            UClass* cls = objects::findClass(path);
            return cls ? cls->defaultObject : nullptr;
        }

        // Seeds for each slot's traces, picked by looking.
        constexpr std::array<uint64_t, Count> traceSeeds { 3, 18, 15, 36 };

        // A slot's panel: the belt's two ends and a cell between them, with traces of its own in
        // place of the ones on the belt's left end.
        UTexture* panel(UObject* belt, int slot)
        {
            static deusex::CachedObjects<std::map<int, UTexture*>> cache;
            UTexture*& made = cache.entries[slot];
            if (made) {
                return made;
            }
            constexpr int width = 61;
            constexpr int height = 54;
            constexpr int cellX = 9;
            constexpr int cellWidth = 44;
            std::vector<uint8_t> pixels(static_cast<size_t>(width * height) * 4, 0);
            auto copy = [&](UTexture* from, int x, int w) {
                std::vector<uint8_t> source = from ? from->rgba(0) : std::vector<uint8_t>();
                int stride = from ? static_cast<int>(from->width()) : 0;
                if (stride < w || source.size() < static_cast<size_t>(stride * height) * 4) {
                    return;
                }
                for (int row = 0; row < height; row++) {
                    for (int column = 0; column < w; column++) {
                        uint8_t grey = source[static_cast<size_t>(row * stride + column) * 4];
                        uint8_t* to = &pixels[static_cast<size_t>(row * width + x + column) * 4];
                        to[0] = to[1] = to[2] = grey;
                        to[3] = grey ? 255 : 0;
                    }
                }
            };
            copy(texture(belt, "texBackgroundLeft"), 0, cellX);
            copy(texture(defaults("DeusEx.HUDObjectSlot"), "texBackground"), cellX, cellWidth);
            copy(texture(belt, "texBackgroundRight"), cellX + cellWidth, width - cellX - cellWidth);
            // The belt's own greys: its panel, and a third lighter for its traces.
            uint8_t plain = pixels[static_cast<size_t>(cellX + cellWidth) * 4];
            std::vector<uint8_t> traces = deusex::generateTraces(width, height, { deusex::MenuSlot::Kind::Button, cellX, 2, cellWidth, 50 }, traceSeeds[static_cast<size_t>(slot)]);
            for (size_t i = 0; i < traces.size(); i++) {
                uint8_t* to = &pixels[i * 4];
                if (to[3] && (traces[i] || i % width < cellX)) {
                    to[0] = to[1] = to[2] = traces[i] ? static_cast<uint8_t>(std::min(255, plain * 4 / 3)) : plain;
                }
            }
            made = ui::newTexture(width, height, std::move(pixels));
            return made;
        }

        // Draws with the colors and styles the player chose for the HUD, which the hidden belt
        // keeps up to date. Places are in the HUD's pixels from an origin.
        struct Painter {
            Canvas2D& canvas;
            UObject* belt;
            float scale;
            float originX = 0;
            float originY = 0;

            LinearColor color(const char* name) const
            {
                Color* value = script::field<Color>(belt, name);
                return value ? LinearColor { value->r / 255.0f, value->g / 255.0f, value->b / 255.0f, 1 } : LinearColor {};
            }

            BlendStyle style(const char* name) const
            {
                uint8_t* value = script::field<uint8_t>(belt, name);
                return value ? static_cast<BlendStyle>(*value) : BlendStyle::Translucent;
            }

            void tile(UTexture* image, float x, float y, float w, float h, float u, float v, LinearColor tint, BlendStyle blend) const
            {
                if (image) {
                    canvas.drawTile(image, originX + x * scale, originY + y * scale, w * scale, h * scale, u, v, w, h, tint, blend, false);
                }
            }

            void background(UTexture* image, float x, float y, float w, float h) const
            {
                tile(image, x, y, w, h, 0, 0, color("colBackground"), style("backgroundDrawStyle"));
            }

            void border(UTexture* image, float x, float y, float w, float h, float u, float v) const
            {
                if (script::flag(belt, "bDrawBorder")) {
                    tile(image, x, y, w, h, u, v, color("colBorder"), style("borderDrawStyle"));
                }
            }

            // A line of the belt's small text, centered in a cell's width.
            void text(const std::string& line, float x, float y, float w, float h) const
            {
                UFont* font = ui::font("DeusExUI.FontTiny");
                if (font && !line.empty()) {
                    float left = originX + (x + std::floor((w - textWidth(font, line, 0)) * 0.5f)) * scale;
                    float top = originY + (y + std::floor((h - textHeight(font)) * 0.5f)) * scale;
                    drawText(canvas, font, line, left, top, color("colText"), BlendStyle::Masked, 0, scale);
                }
            }
        };

        void drawSlot(const Painter& paint, const Shown& slot, int index)
        {
            paint.background(panel(paint.belt, index), 2, 2, 61, 54);
            // The belt's outline without the trim around it.
            paint.border(texture(paint.belt, "texBorder", 0), 0, 0, 55, 58, 0, 4);
            paint.border(texture(paint.belt, "texBorder", 2), 55, 0, 8, 3, 2, 4);
            paint.border(texture(paint.belt, "texBorder", 2), 55, 3, 11, 55, 2, 7);
            // From here as HUDObjectSlot.DrawWindow.
            if (slot.active) {
                paint.canvas.drawRect(paint.originX + 12 * paint.scale, paint.originY + 5 * paint.scale, 42 * paint.scale, 37 * paint.scale, ui::scaled(paint.color("colBackground"), 0.5f), BlendStyle::Translucent);
            }
            if (slot.style == BlendStyle::Translucent) {
                paint.tile(slot.icon, 17, 7, 32, 32, 0, 0, ui::augmentationColor(slot.active), slot.style);
            } else {
                paint.tile(slot.icon, 12, 5, 42, 37, 0, 0, {}, slot.style);
            }
            paint.text(slot.badge, 12, 34, 42, 8);
            paint.text(slot.name, 12, 44, 42, 7);
        }
    }

    float top(const Canvas2D& canvas)
    {
        float scale = extension::uiScale();
        return center(canvas, scale).second - (slotHeight + slotGap) * scale;
    }

    void draw(Canvas2D& canvas, UObject* player)
    {
        Painter paint { canvas, hud::belt(), extension::uiScale() };
        if (!paint.belt) {
            return;
        }
        float scale = paint.scale;
        auto [centerX, centerY] = center(canvas, scale);
        constexpr std::array<std::pair<float, float>, Count> offsets { { { 0.0f, -1.0f }, { 1.0f, 0.0f }, { 0.0f, 1.0f }, { -1.0f, 0.0f } } };
        for (int i = 0; i < Count; i++) {
            paint.originX = centerX + offsets[static_cast<size_t>(i)].first * (slotWidth + slotGap) * scale;
            paint.originY = centerY + offsets[static_cast<size_t>(i)].second * (slotHeight + slotGap) * scale;
            drawSlot(paint, shown(player, slotId(i)), i);
        }
        // One d-pad in the middle of the cross says what the four slots answer to.
        float glyphSize = glyphs::size(32 * scale);
        glyphs::draw(canvas, glyphs::image(gamepad::Action::QuickSlots), centerX + (slotWidth * scale - glyphSize) * 0.5f, centerY + (slotHeight * scale - glyphSize) * 0.5f, glyphSize, paint.color("colText"));
    }
}
