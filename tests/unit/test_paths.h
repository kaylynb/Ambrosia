#pragma once

#include <filesystem>
#include <string>

// Where the tests find the game data, the checkout and ucc, all worked out at run time so a build
// keeps working when the checkout is somewhere else, such as a container that mounts it elsewhere.
namespace dx::test {
    // The game data, found as the programs find it (config::findGameRoot): $DEUSEX_GAME_DATA, then
    // game-data beside unit-tests or in any folder above it. Throws, naming the places it looked,
    // when there is none, so every [data] test fails saying the data is missing before touching
    // the engine.
    const std::filesystem::path& gameData();

    // The checkout: the first folder above unit-tests that holds CMakePresets.json and src.
    // Throws when there is none.
    const std::filesystem::path& sourceDir();

    // The ucc built beside unit-tests.
    const std::filesystem::path& uccPath();

    // $XDG_DATA_HOME, which the user directory is under (config::userDirectory), read and set
    // without going through the system's code page on Windows; an empty path clears it. Programs
    // the test runs inherit it.
    std::filesystem::path userDataHome();
    void setUserDataHome(const std::filesystem::path& home);

    // std::system for a command line in UTF-8, which on Windows std::system would read in the
    // system's code page.
    int runCommand(const std::string& command);
}
