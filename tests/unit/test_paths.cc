#include "test_paths.h"

#include "core/config.h"
#include "core/files.h"
#include "core/platform.h"

#include <SDL3/SDL_filesystem.h>

#include <cstdlib>
#include <stdexcept>
#include <system_error>

namespace dx::test {
    namespace {
        std::filesystem::path programDirectory()
        {
            const char* base = SDL_GetBasePath();
            if (!base) {
                throw std::runtime_error("cannot find the folder unit-tests is in");
            }
            return files::utf8Path(base);
        }

        std::string missingGameData()
        {
            std::string message = "game data not found: the tests tagged [data] need the original Deus Ex files. Set DEUSEX_GAME_DATA to the "
                                  "Deus Ex folder (the one holding System/DeusEx.u), or copy its contents to game-data in the checkout. Looked in:";
            for (const std::filesystem::path& candidate : platform::gameDataCandidates()) {
                message += "\n  " + files::utf8String(candidate);
            }
            return message;
        }
    }

    const std::filesystem::path& gameData()
    {
        static const std::filesystem::path root = config::findGameRoot();
        if (root.empty()) {
            throw std::runtime_error(missingGameData());
        }
        return root;
    }

    const std::filesystem::path& sourceDir()
    {
        static const std::filesystem::path root = [] {
            std::filesystem::path start = programDirectory().lexically_normal();
            for (std::filesystem::path directory = start;; directory = directory.parent_path()) {
                std::error_code error;
                if (std::filesystem::is_regular_file(directory / "CMakePresets.json", error) && std::filesystem::is_directory(directory / "src", error)) {
                    return directory;
                }
                if (directory.parent_path() == directory || directory.empty()) {
                    return std::filesystem::path();
                }
            }
        }();
        if (root.empty()) {
            throw std::runtime_error("source checkout not found: no folder above " + files::utf8String(programDirectory()) + " holds CMakePresets.json and src");
        }
        return root;
    }

    const std::filesystem::path& uccPath()
    {
#ifdef _WIN32
        static const std::filesystem::path path = programDirectory() / "ucc.exe";
#else
        static const std::filesystem::path path = programDirectory() / "ucc";
#endif
        return path;
    }

    std::filesystem::path userDataHome()
    {
        return platform::environmentPath("XDG_DATA_HOME");
    }

    void setUserDataHome(const std::filesystem::path& home)
    {
#ifdef _WIN32
        _wputenv_s(L"XDG_DATA_HOME", home.c_str());
#else
        if (home.empty()) {
            unsetenv("XDG_DATA_HOME");
        } else {
            setenv("XDG_DATA_HOME", home.c_str(), 1);
        }
#endif
    }

    int runCommand(const std::string& command)
    {
#ifdef _WIN32
        // utf8Path is the UTF-8 to UTF-16 conversion; the command is not a path.
        return _wsystem(files::utf8Path(command).c_str());
#else
        return std::system(command.c_str());
#endif
    }
}