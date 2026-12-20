#pragma once

#include <filesystem>
#include <string>

// Checking a folder the player gives as their copy of Deus Ex, and remembering it
// (config::chooseGameRoot).
namespace dx::gamefolder {
    struct Check {
        // The Deus Ex folder, the one holding System/DeusEx.u, or empty when the game cannot be
        // played from what was given.
        std::filesystem::path root;
        // Why root is empty, for the player. Empty when nothing was given.
        std::string problem;
    };

    // Looks for the game in a folder, or a file's folder, and then in the folder above it, so
    // System, Maps or DeusEx.exe lead to the game too.
    Check check(const std::filesystem::path& chosen);

    // The folder an ini file names, as GameFolder under [Paths], or an empty path when it names
    // none or is not there. write sets it and keeps the file's other settings.
    std::filesystem::path read(const std::filesystem::path& file);
    bool write(const std::filesystem::path& file, const std::filesystem::path& root);
}
