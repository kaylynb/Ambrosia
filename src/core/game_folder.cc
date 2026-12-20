#include "core/game_folder.h"

#include "core/config.h"
#include "core/files.h"

#include <exception>
#include <system_error>
#include <vector>

namespace dx::gamefolder {
    namespace {
        bool isFile(const std::filesystem::path& path)
        {
            std::error_code error;
            return std::filesystem::is_regular_file(path, error);
        }

        bool isFolder(const std::filesystem::path& path)
        {
            std::error_code error;
            return std::filesystem::is_directory(path, error);
        }

        // What a copy of the game lacks, as "Maps, Textures and Sounds"; empty when complete.
        std::string missingFrom(const std::filesystem::path& root)
        {
            std::vector<std::string> missing;
            for (const char* file : { "Core.u", "Engine.u" }) {
                if (!isFile(root / "System" / file)) {
                    missing.push_back(std::string("System/") + file);
                }
            }
            for (const char* folder : { "Maps", "Textures", "Sounds" }) {
                if (!isFolder(root / folder)) {
                    missing.emplace_back(folder);
                }
            }
            std::string text;
            for (size_t i = 0; i < missing.size(); i++) {
                text += (i == 0 ? "" : (i + 1 == missing.size() ? " and " : ", ")) + missing[i];
            }
            return text;
        }

        // Whether path::string(), which the package reader names its files with, can give the
        // path: on Windows it throws for a name outside the system's code page.
        bool nameReadable(const std::filesystem::path& path)
        {
            try {
                return !path.string().empty();
            } catch (const std::exception&) {
                return false;
            }
        }
    }

    Check check(const std::filesystem::path& chosen)
    {
        if (chosen.empty()) {
            return {};
        }
        std::error_code error;
        std::filesystem::path folder = std::filesystem::absolute(chosen, error).lexically_normal();
        if (error) {
            return { {}, "This folder doesn't exist." };
        }
        if (!folder.has_filename() && folder.has_relative_path()) {
            // A trailing slash, which would make parent_path the same folder again.
            folder = folder.parent_path();
        }
        if (isFile(folder)) {
            folder = folder.parent_path();
        }
        if (!isFolder(folder)) {
            return { {}, "This folder doesn't exist." };
        }
        for (const std::filesystem::path& root : { folder, folder.parent_path() }) {
            if (!isFile(root / "System" / "DeusEx.u")) {
                continue;
            }
            if (std::string missing = missingFrom(root); !missing.empty()) {
                return { {}, "This copy of Deus Ex is incomplete. It has no " + missing + "." };
            }
            if (!nameReadable(root)) {
                return { {}, "Deus Ex is here, but the folder's name has characters Ambrosia can't read. Rename or move the folder." };
            }
            return { root, {} };
        }
        if (isFolder(folder / "System")) {
            return { {}, "The System folder here has no DeusEx.u. This may be another game, or an incomplete copy." };
        }
        return { {}, "Deus Ex isn't in this folder. Choose the one that holds System, Maps and Textures." };
    }

    std::filesystem::path read(const std::filesystem::path& file)
    {
        Ini ini;
        ini.load(file);
        return files::utf8Path(ini.get("Paths", "GameFolder").value_or(""));
    }

    bool write(const std::filesystem::path& file, const std::filesystem::path& root)
    {
        Ini ini;
        ini.load(file);
        ini.set("Paths", "GameFolder", files::utf8String(root));
        return ini.save();
    }
}
