#define SDL_MAIN_HANDLED

#include "core/objects.h"
#include "offscreen_gl.h"
#include "test_paths.h"
#include "deusex/startup.h"
#include "engine/props_engine.h"
#include "engine/world.h"
#include "render/render_device.h"
#include "render/scene_renderer.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <catch_amalgamated.hpp>
#include <glad/gl.h>

#include <algorithm>
#include <vector>

namespace {
    constexpr int frameWidth = 640;
    constexpr int frameHeight = 480;

    std::vector<uint8_t> render(dx::SceneRenderer& renderer, dx::World& world, const dx::Vector& eye, const dx::Rotator& rotation, bool modernFlashlight = false)
    {
        dx::RenderOptions options;
        options.modernFlashlight = modernFlashlight;
        renderer.setOptions(options);
        renderer.setTime(1.0);
        renderer.beginFrame(frameWidth, frameHeight);
        renderer.drawScene(&world, world.level, world.actors, eye, rotation, 90.0f, world.player());
        renderer.endFrame();
        std::vector<uint8_t> rgba;
        int width = 0;
        int height = 0;
        renderer.readPixels(rgba, width, height);
        CHECK(glGetError() == GL_NO_ERROR);
        return rgba;
    }

    dx::UObject* findActor(dx::World& world, const char* name)
    {
        for (dx::UObject* a : world.actors) {
            if (a && !a->destroyed && a->name == dx::Name(name)) {
                return a;
            }
        }
        return nullptr;
    }

    // How far the light's sphere lies from the eye, as the scene ranks its dynamic lights.
    float reach(dx::UObject* light, const dx::Vector& eye)
    {
        return (dx::actor::Location(light) - eye).size() - (static_cast<float>(dx::actor::LightRadius(light)) + 1.0f) * 25.0f;
    }
}

TEST_CASE("a burning barrel lights the far wall of the Smuggler's basement while more dynamic lights are nearer the view than a draw holds", "[data]")
{
    // The original lights each surface with every dynamic light reaching it
    // (FDynamicLight::Filter, FLightManager::SetupForSurf), not the ones nearest the view.
    dx::test::OffscreenContext gl("dynamic lights", frameWidth, frameHeight);
    if (!gl.context) {
        SKIP("no OpenGL 3.3 context");
    }
    dx::engine::initialize(dx::test::gameData());
    dx::objects::unloadPackage(dx::Name("02_NYC_Smug"));
    dx::World world;
    REQUIRE(world.loadMap("02_NYC_Smug"));
    dx::UObject* barrel = findActor(world, "BarrelFire10");
    REQUIRE(barrel != nullptr);
    dx::Vector eye { -53, 14, 70 };
    dx::Rotator rotation { 0, 21400, 0 };

    // The barrel is not among the eight dynamic lights nearest the view the scene used to keep.
    int nearer = 0;
    for (dx::UObject* a : world.actors) {
        if (!a || a == barrel || a->destroyed || !a->data || !a->isA(dx::Name("Actor"))) {
            continue;
        }
        bool dynamic = dx::actor::bDynamicLight(a) || !(dx::actor::bStatic(a) || dx::actor::bNoDelete(a));
        if (dynamic && dx::actor::LightType(a) != 0 && dx::actor::LightBrightness(a) != 0 && dx::actor::LightRadius(a) != 0 && reach(a, eye) < reach(barrel, eye)) {
            nearer++;
        }
    }
    REQUIRE(nearer >= 8);

    dx::SceneRenderer renderer;
    render(renderer, world, eye, rotation);
    std::vector<uint8_t> lit = render(renderer, world, eye, rotation);
    dx::actor::LightType(barrel) = 0;
    std::vector<uint8_t> dark = render(renderer, world, eye, rotation);
    REQUIRE(lit.size() == dark.size());

    int brighter = 0;
    for (size_t pixel = 0; pixel < lit.size() / 4; pixel++) {
        int difference = (lit[pixel * 4] + lit[pixel * 4 + 1] + lit[pixel * 4 + 2]) - (dark[pixel * 4] + dark[pixel * 4 + 1] + dark[pixel * 4 + 2]);
        if (difference > 15) {
            brighter++;
        }
    }
    INFO("nearer barrels " << nearer << ", pixels the barrel brightens " << brighter);
    CHECK(brighter > 1000);
    dx::objects::unloadPackage(dx::Name("02_NYC_Smug"));
}

TEST_CASE("the modern flashlight lights more of the player's view and leaves other views as they were", "[data]")
{
    dx::test::OffscreenContext gl("modern flashlight", frameWidth, frameHeight);
    if (!gl.context) {
        SKIP("no OpenGL 3.3 context");
    }
    dx::engine::initialize(dx::test::gameData());
    dx::objects::unloadPackage(dx::Name("10_Paris_Catacombs"));
    dx::World world;
    REQUIRE(world.loadMap("10_Paris_Catacombs"));
    dx::UObject* player = world.player();
    REQUIRE(player != nullptr);
    dx::UClass* beamClass = dx::objects::findClass("DeusEx.Beam");
    dx::objects::flushLoads();
    REQUIRE(beamClass != nullptr);
    dx::pawn::EyeHeight(player) = 40;
    dx::Vector eye = dx::actor::Location(player) + dx::Vector { 0, 0, 40 };
    dx::Rotator rotation { 0, dx::actor::Rotation(player).yaw, 0 };
    dx::Vector forward = dx::rotationAxes(rotation).xAxis;
    dx::SceneRenderer renderer;
    render(renderer, world, eye, rotation);
    std::vector<uint8_t> dark = render(renderer, world, eye, rotation);

    // As AugLight's script sets them, aiming at something near.
    auto spawnBeam = [&](const dx::Vector& location, uint8_t brightness) {
        dx::UObject* beam = world.spawn(beamClass, player, dx::Name(), location, dx::Rotator {}, nullptr, true);
        REQUIRE(beam != nullptr);
        dx::actor::LightType(beam) = 1;
        dx::actor::LightHue(beam) = 32;
        dx::actor::LightSaturation(beam) = 140;
        dx::actor::LightRadius(beam) = 4;
        dx::actor::LightBrightness(beam) = brightness;
    };
    spawnBeam(eye + forward * 100.0f, 192);
    spawnBeam(eye + forward * 30.0f, 220);

    auto brighter = [&](const std::vector<uint8_t>& lit) {
        int count = 0;
        for (size_t pixel = 0; pixel < lit.size() / 4; pixel++) {
            int difference = (lit[pixel * 4] + lit[pixel * 4 + 1] + lit[pixel * 4 + 2]) - (dark[pixel * 4] + dark[pixel * 4 + 1] + dark[pixel * 4 + 2]);
            count += difference > 15 ? 1 : 0;
        }
        return count;
    };
    int original = brighter(render(renderer, world, eye, rotation));
    int modern = brighter(render(renderer, world, eye, rotation, true));
    INFO("pixels brightened by the original " << original << ", by the modern flashlight " << modern);
    CHECK(modern > original * 10);

    dx::Vector elsewhere = eye - forward * 60.0f;
    render(renderer, world, elsewhere, rotation);
    std::vector<uint8_t> before = render(renderer, world, elsewhere, rotation);
    std::vector<uint8_t> after = render(renderer, world, elsewhere, rotation, true);
    CHECK(before == after);
    dx::objects::unloadPackage(dx::Name("10_Paris_Catacombs"));
}

TEST_CASE("a conversation's light on a speaker stays on when brighter lights outrank it", "[data]")
{
    dx::test::OffscreenContext gl("conversation light", frameWidth, frameHeight);
    if (!gl.context) {
        SKIP("no OpenGL 3.3 context");
    }
    dx::engine::initialize(dx::test::gameData());
    dx::objects::unloadPackage(dx::Name("01_NYC_UNATCOHQ"));
    dx::World world;
    REQUIRE(world.loadMap("01_NYC_UNATCOHQ"));
    dx::UObject* player = world.player();
    REQUIRE(player != nullptr);
    dx::UClass* crateClass = dx::objects::findClass("DeusEx.CrateUnbreakableSmall");
    dx::UClass* lightClass = dx::objects::findClass("ConSys.ConLight");
    dx::objects::flushLoads();
    REQUIRE(crateClass != nullptr);
    REQUIRE(lightClass != nullptr);

    // The crate stands in for the speaker.
    dx::Vector forward = dx::rotationAxes(dx::actor::Rotation(player)).xAxis;
    dx::Vector front = dx::actor::Location(player) + forward * 60.0f;
    dx::UObject* speaker = world.spawn(crateClass, nullptr, dx::Name(), front, dx::Rotator {}, nullptr, true);
    dx::UObject* light = world.spawn(lightClass, nullptr, dx::Name(), front - forward * 30.0f, dx::Rotator {}, nullptr, true);
    REQUIRE(speaker != nullptr);
    REQUIRE(light != nullptr);
    dx::actor::LightType(light) = 1;
    dx::actor::LightBrightness(light) = 1;

    dx::Vector eye = dx::actor::Location(player) + dx::Vector { 0, 0, 30 };
    dx::Rotator rotation { 0, dx::actor::Rotation(player).yaw, 0 };
    dx::SceneRenderer renderer;
    int lowest = 255;
    for (int frame = 0; frame < 40; frame++) {
        renderer.setOptions(dx::RenderOptions {});
        renderer.setTime(1.0 + frame / 30.0);
        renderer.beginFrame(frameWidth, frameHeight);
        renderer.drawScene(&world, world.level, world.actors, eye, rotation, 90.0f, player);
        renderer.endFrame();
        // Lit by it at all, then how far it has faded, out of 255.
        REQUIRE(dx::actor::LightingTag(light) > 0);
        lowest = std::min(lowest, static_cast<int>(dx::actor::SpecialTag(light)));
    }
    CHECK(lowest == 255);
    dx::objects::unloadPackage(dx::Name("01_NYC_UNATCOHQ"));
}
