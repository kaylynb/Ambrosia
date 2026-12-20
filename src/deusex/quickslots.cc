#include "deusex/quickslots.h"

#include "core/objects.h"
#include "core/vm.h"
#include "deusex/game_state.h"
#include "deusex/glyphs.h"
#include "deusex/hud.h"
#include "deusex/references.h"
#include "deusex/script.h"
#include "deusex/ui.h"
#include "engine/console.h"
#include "core/package.h"
#include "engine/props_engine.h"
#include "engine/resources.h"
#include "extension/extension.h"
#include "extension/windows.h"
#include <optional>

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
        // The cross is one panel of four cells about a middle one, each the size of the icon
        // box of a cell of the game's own belt, so all sizes here are in the belt art's pixels,
        // drawn at the UI's scale like the rest of the HUD. Neighbours share the line between
        // them.
        constexpr int cellWidth = 44;
        constexpr int cellHeight = 40;
        constexpr int crossWidth = cellWidth * 3 - 2;
        constexpr int crossHeight = cellHeight * 3 - 2;
        constexpr float margin = 8;

        // The top left of each slot's cell in the cross, and of the middle one.
        constexpr std::array<std::pair<int, int>, Count> cells { { { cellWidth - 1, 0 }, { cellWidth * 2 - 2, cellHeight - 1 }, { cellWidth - 1, cellHeight * 2 - 2 }, { 0, cellHeight - 1 } } };
        constexpr std::pair<int, int> middle { cellWidth - 1, cellHeight - 1 };

        // The top left of the cross: in the bottom right corner of the HUD, which on a display
        // wider than 16:9 stops short of the screen's sides, as the belt it stands in for is.
        std::pair<float, float> corner(const Canvas2D& canvas, float scale)
        {
            float right = std::round(canvas.width());
            float bottom = std::round(canvas.height());
            auto* belt = cast<extension::UWindow>(hud::belt());
            if (std::optional<extension::Area> area = belt ? extension::windowArea(belt->parent()) : std::nullopt; area && area->width > 0) {
                right = std::min(right, std::round((area->x + area->width) * scale));
            }
            return { right - (crossWidth + margin) * scale, bottom - (crossHeight + margin) * scale };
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

        // The cross's panel, in the belt's own greys: its cells filled as the belt's are, with a
        // lighter line about each; the middle, which holds no item, is left bare for the d-pad's
        // glyph. `lines` is the border drawn over that: the cells' lines again.
        UTexture* panel(bool lines)
        {
            static deusex::CachedObjects<std::map<bool, UTexture*>> cache;
            UTexture*& made = cache.entries[lines];
            if (made) {
                return made;
            }
            // The belt's panel grey, from the middle of one of its cells.
            uint8_t plain = 96;
            if (UTexture* slot = texture(defaults("DeusEx.HUDObjectSlot"), "texBackground")) {
                std::vector<uint8_t> source = slot->rgba(0);
                size_t at = (static_cast<size_t>(slot->height() / 2) * slot->width() + slot->width() / 2) * 4;
                if (at < source.size() && source[at]) {
                    plain = source[at];
                }
            }
            uint8_t light = static_cast<uint8_t>(std::min(255, plain * 4 / 3));
            // The grey of the lines of the HUD's frames.
            constexpr uint8_t lineGrey = 120;
            std::vector<uint8_t> pixels(static_cast<size_t>(crossWidth * crossHeight) * 4, 0);
            auto set = [&](int x, int y, uint8_t grey) {
                uint8_t* to = &pixels[static_cast<size_t>(y * crossWidth + x) * 4];
                to[0] = to[1] = to[2] = grey;
                to[3] = 255;
            };
            auto cell = [&](std::pair<int, int> at) {
                for (int row = 0; row < cellHeight; row++) {
                    for (int column = 0; column < cellWidth; column++) {
                        bool edge = row == 0 || column == 0 || row == cellHeight - 1 || column == cellWidth - 1;
                        // The four corners of a cell are left out, which rounds the cross's own.
                        bool corner = (row == 0 || row == cellHeight - 1) && (column == 0 || column == cellWidth - 1);
                        if (!corner && (edge || !lines)) {
                            set(at.first + column, at.second + row, lines ? lineGrey : (edge ? light : plain));
                        }
                    }
                }
            };
            for (std::pair<int, int> each : cells) {
                cell(each);
            }
            made = ui::newTexture(crossWidth, crossHeight, std::move(pixels));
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

        // What a slot holds, in its cell: as HUDObjectSlot.DrawWindow, without the name under
        // the icon.
        void drawSlot(const Painter& paint, const Shown& slot)
        {
            if (slot.active) {
                paint.canvas.drawRect(paint.originX + 1 * paint.scale, paint.originY + 1 * paint.scale, 42 * paint.scale, 38 * paint.scale, ui::scaled(paint.color("colBackground"), 0.5f), BlendStyle::Translucent);
            }
            if (slot.style == BlendStyle::Translucent) {
                paint.tile(slot.icon, 6, 4, 32, 32, 0, 0, ui::augmentationColor(slot.active), slot.style);
            } else {
                paint.tile(slot.icon, 1, 1, 42, 37, 0, 0, {}, slot.style);
            }
            paint.text(slot.badge, 1, 30, 42, 8);
        }
    }

    float top(const Canvas2D& canvas)
    {
        return corner(canvas, extension::uiScale()).second;
    }

    void draw(Canvas2D& canvas, UObject* player)
    {
        Painter paint { canvas, hud::belt(), extension::uiScale() };
        if (!paint.belt) {
            return;
        }
        float scale = paint.scale;
        auto [left, upper] = corner(canvas, scale);
        paint.originX = left;
        paint.originY = upper;
        paint.background(panel(false), 0, 0, crossWidth, crossHeight);
        paint.border(panel(true), 0, 0, crossWidth, crossHeight, 0, 0);
        for (int i = 0; i < Count; i++) {
            paint.originX = left + static_cast<float>(cells[static_cast<size_t>(i)].first) * scale;
            paint.originY = upper + static_cast<float>(cells[static_cast<size_t>(i)].second) * scale;
            drawSlot(paint, shown(player, slotId(i)));
        }
        // One d-pad in the middle of the cross says what the four slots answer to, dimmer than
        // what they hold.
        float glyphSize = glyphs::size(24 * scale);
        float middleX = left + (static_cast<float>(middle.first) + cellWidth * 0.5f) * scale;
        float middleY = upper + (static_cast<float>(middle.second) + cellHeight * 0.5f) * scale;
        glyphs::draw(canvas, glyphs::image(gamepad::Action::QuickSlots), middleX - glyphSize * 0.5f, middleY - glyphSize * 0.5f, glyphSize, ui::scaled(paint.color("colText"), 0.55f));
    }
}
