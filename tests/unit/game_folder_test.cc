#include "core/files.h"
#include "core/game_folder.h"

#include <catch_amalgamated.hpp>

#include <filesystem>
#include <string>

namespace {
    // A folder of its own in the system's temporary one, removed at the end.
    struct Folder {
        Folder()
        {
            std::filesystem::remove_all(path);
            std::filesystem::create_directories(path);
        }

        ~Folder()
        {
            std::error_code ignored;
            std::filesystem::remove_all(path, ignored);
        }

        std::filesystem::path path = std::filesystem::weakly_canonical(std::filesystem::temp_directory_path()) / "ambrosia-game-folder-test";
    };

    void addGame(const std::filesystem::path& root)
    {
        for (const char* file : { "DeusEx.u", "Core.u", "Engine.u", "DeusEx.exe" }) {
            REQUIRE(dx::files::writeFile(root / "System" / file, std::string_view("x")));
        }
        for (const char* folder : { "Maps", "Textures", "Sounds" }) {
            std::filesystem::create_directories(root / folder);
        }
    }
}

TEST_CASE("a Deus Ex folder is found from itself, a folder in it or its program", "[gamefolder]")
{
    Folder folder;
    std::filesystem::path root = folder.path / "Deus Ex";
    addGame(root);
    CHECK(dx::gamefolder::check(root).root == root);
    CHECK(dx::gamefolder::check(root / "").root == root);
    CHECK(dx::gamefolder::check(root / "System").root == root);
    CHECK(dx::gamefolder::check(root / "Maps" / "").root == root);
    CHECK(dx::gamefolder::check(root / "System" / "DeusEx.exe").root == root);
    CHECK(dx::gamefolder::check(root).problem.empty());
}

TEST_CASE("a folder without the whole game says what is wrong", "[gamefolder]")
{
    using Catch::Matchers::ContainsSubstring;
    Folder folder;
    std::filesystem::path root = folder.path / "Deus Ex";

    CHECK(dx::gamefolder::check({}).root.empty());
    CHECK(dx::gamefolder::check({}).problem.empty());
    CHECK_THAT(dx::gamefolder::check(root).problem, ContainsSubstring("doesn't exist"));

    std::filesystem::create_directories(root);
    CHECK_THAT(dx::gamefolder::check(root).problem, ContainsSubstring("isn't in this folder"));

    std::filesystem::create_directories(root / "System");
    CHECK_THAT(dx::gamefolder::check(root).problem, ContainsSubstring("no DeusEx.u"));

    addGame(root);
    std::filesystem::remove(root / "Maps");
    std::filesystem::remove(root / "Sounds");
    dx::gamefolder::Check partial = dx::gamefolder::check(root);
    CHECK(partial.root.empty());
    CHECK_THAT(partial.problem, ContainsSubstring("It has no Maps and Sounds."));
}

TEST_CASE("the remembered game folder reads back as it was written", "[gamefolder]")
{
    Folder folder;
    std::filesystem::path file = folder.path / "Ambrosia.ini";
    CHECK(dx::gamefolder::read(file).empty());
    std::filesystem::path root = folder.path / std::filesystem::path(u8"Spiele \u00fc \u65e5\u672c") / "Deus Ex";
    REQUIRE(dx::gamefolder::write(file, root));
    CHECK(dx::gamefolder::read(file) == root);
    // Another folder replaces it, and the file's other settings stay.
    REQUIRE(dx::files::writeFile(file, std::string_view("[Paths]\r\nGameFolder=/old\r\nOther=1\r\n[More]\r\nKept=yes\r\n")));
    CHECK(dx::gamefolder::read(file) == std::filesystem::path("/old"));
    REQUIRE(dx::gamefolder::write(file, "/games/Deus Ex"));
    CHECK(dx::gamefolder::read(file) == std::filesystem::path("/games/Deus Ex"));
    std::string text = dx::files::readFile(file).value_or("");
    CHECK(text.find("Other=1") != std::string::npos);
    CHECK(text.find("Kept=yes") != std::string::npos);
}
