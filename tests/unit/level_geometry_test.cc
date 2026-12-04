#include "test_paths.h"
#include "audio/acoustic_scene.h"
#include "core/objects.h"
#include "deusex/startup.h"
#include "engine/bsp.h"
#include "engine/level_geometry.h"
#include "engine/resources.h"
#include "engine/world.h"

#include <catch_amalgamated.hpp>

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using dx::audio::acoustics::Geometry;

TEST_CASE("a shape's polygons fan into triangles and a mover's transform places its brush", "[level]")
{
    dx::levelgeometry::Shape shape;
    shape.surfaces.resize(2);
    shape.points = { { 0, 0, 0 }, { 1, 0, 0 }, { 1, 1, 0 }, { 0, 1, 0 }, { 5, 5, 5 }, { 6, 5, 5 }, { 6, 6, 5 } };
    shape.polygons.push_back({ 0, 3, false, { 0, 0, 1 }, 0, 4 });
    shape.polygons.push_back({ 1, 7, true, { 0, 0, 1 }, 4, 3 });
    // A node whose vertices were out of range has no points and no triangles.
    shape.polygons.push_back({ 1, 8, false, { 0, 0, 1 }, 7, 0 });
    std::vector<dx::levelgeometry::Triangle> triangles = shape.triangles();
    REQUIRE(triangles.size() == 3);
    CHECK(triangles[0].polygon == 0);
    CHECK(triangles[1].points[2].y == 1.0f);
    CHECK(triangles[1].points[1].x == 1.0f);
    CHECK(triangles[2].surface == 1);
    CHECK(triangles[2].points[0].x == 5.0f);

    dx::levelgeometry::MoverTransform transform;
    transform.location = { 100, 0, 0 };
    transform.scale = { 2, 2, 2 };
    transform.prePivot = { 1, 0, 0 };
    dx::Vector placed = transform.place({ 2, 0, 0 });
    CHECK(placed.x == Catch::Approx(102.0f));
    dx::levelgeometry::Surface surface;
    surface.flags = dx::bsp::PF_FakeBackdrop | dx::bsp::PF_Invisible;
    CHECK(surface.backdrop());
    CHECK(surface.invisible());
    CHECK_FALSE(surface.portal());
}

TEST_CASE("the raytraced mode's export agrees with the engine's level geometry", "[data]")
{
    dx::engine::initialize(dx::test::gameData());
    for (const char* map : { "01_NYC_UNATCOHQ", "06_HongKong_WanChai_Garage", "11_Paris_Cathedral", "15_Area51_Page", "00_Intro" }) {
        CAPTURE(map);
        dx::objects::unloadPackage(dx::Name(map));
        {
            dx::World world;
            REQUIRE(world.loadMap(map));
            Geometry geometry = dx::audio::acoustics::levelGeometry(world.level);
            REQUIRE_FALSE(geometry.triangles.empty());
            CHECK(geometry.triangleSurface.size() == geometry.triangles.size());
            CHECK(geometry.triangleMaterial.size() == geometry.triangles.size());
            CHECK(geometry.resolutions.size() == geometry.surfaces.size());

            // The engine's description holds every fan the export counts, kept or left out, and
            // says which surfaces are sky, portals and invisible.
            dx::levelgeometry::Level described = dx::levelgeometry::describe(world.level);
            size_t counted = 0;
            for (size_t count : geometry.triangleCounts) {
                counted += count;
            }
            CHECK(described.model.triangles().size() == counted);
            CHECK(described.modelSurfaces == geometry.modelSurfaces);
            size_t backdrops = 0;
            for (const dx::levelgeometry::Surface& surface : described.model.surfaces) {
                REQUIRE(surface.source >= 0);
                CHECK((surface.backdrop() == ((surface.flags & dx::bsp::PF_FakeBackdrop) != 0)));
                if (surface.backdrop()) {
                    backdrops++;
                }
            }
            for (size_t i = 0; i < geometry.surfaces.size(); i++) {
                if (geometry.surfaces[i].flags & dx::bsp::PF_FakeBackdrop) {
                    CHECK(geometry.resolutions[i].material < 0);
                }
            }
            CHECK(described.movers.size() == dx::levelgeometry::moverTransforms(world.level).size());
            std::printf("%s: %zu triangles kept of %zu, %zu of %zu surfaces backdrop\n", map, geometry.triangles.size(), counted, backdrops, described.model.surfaces.size());
        }
        dx::objects::unloadPackage(dx::Name(map));
    }
}