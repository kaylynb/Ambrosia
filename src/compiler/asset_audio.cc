#include "compiler/assets.h"

#include "compiler/exec_parse.h"
#include "core/files.h"
#include "core/objects.h"
#include "core/package.h"
#include "engine/resources.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>

namespace dx::compiler {
    namespace {
        std::string upper(std::string text)
        {
            for (char& c : text) {
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            }
            return text;
        }

        std::filesystem::path sourcePath(const std::filesystem::path& directory, std::string file)
        {
            std::replace(file.begin(), file.end(), '\\', '/');
            std::filesystem::path result = directory;
            for (const std::filesystem::path& part : files::utf8Path(file)) {
                std::filesystem::path exact = result / part;
                if (!std::filesystem::exists(exact) && std::filesystem::is_directory(result)) {
                    for (const auto& item : std::filesystem::directory_iterator(result)) {
                        if (iequals(files::utf8String(item.path().filename()), files::utf8String(part))) {
                            exact = item.path();
                            break;
                        }
                    }
                }
                result = exact;
            }
            return result;
        }

        struct SoundTarget {
            std::string file;
            UObject* outer = nullptr;
            Name name;
        };

        bool parseAudioImport(ExecContext& context, const std::string& command, SoundTarget& target, bool createGroups)
        {
            std::string_view text = command;
            if (!parseCommand(text, "AUDIO") || !parseCommand(text, "IMPORT")) {
                return false;
            }
            if (!parseString(text, "FILE=", target.file)) {
                context.log("Warning: Bad AUDIO IMPORT, missing FILE=");
                return true;
            }
            target.outer = context.package;
            std::string packageName;
            if (parseString(text, "PACKAGE=", packageName)) {
                target.outer = objects::packageObject(Name(packageName));
            }
            std::string group;
            if (parseString(text, "GROUP=", group) && !iequals(group, "None")) {
                UClass* packageClass = objects::intrinsicClass(Name("Package"));
                UObject* groupObject = findChild(target.outer, Name(group), packageClass);
                if (!groupObject && createGroups) {
                    groupObject = objects::newObject(packageClass, target.outer, Name(group), RF_Public);
                }
                target.outer = groupObject;
            }
            std::string name;
            if (!parseString(text, "NAME=", name)) {
                std::string file = target.file;
                std::replace(file.begin(), file.end(), '\\', '/');
                name = files::utf8String(files::utf8Path(file).stem());
            }
            target.name = Name(name);
            return true;
        }

        bool importAudio(ExecContext& context, const std::string& command)
        {
            SoundTarget target;
            if (!parseAudioImport(context, command, target, true)) {
                return false;
            }
            if (target.file.empty()) {
                return true;
            }
            std::filesystem::path path = sourcePath(context.directory, target.file);
            std::string extension = upper(files::utf8String(path.extension()));
            if (!extension.empty()) {
                extension.erase(0, 1);
            }
            if (extension == "UFX") {
                context.log("Warning: Invalid old-format sound " + target.name.str());
                return true;
            }
            if (extension != "WAV" && extension != "MP3") {
                context.log("Warning: Unrecognized sound format '" + extension + "' in " + target.name.str());
                return true;
            }
            std::optional<std::string> bytes = files::readFile(path);
            if (!bytes) {
                context.log("Warning: Can't find file '" + target.file + "' for import");
                return true;
            }
            UClass* soundClass = objects::intrinsicClass(Name("Sound"));
            UObject* object = findChild(target.outer, target.name, soundClass);
            if (!object) {
                object = objects::newObject(soundClass, target.outer, target.name, RF_Public | RF_Standalone);
            }
            USound* sound = cast<USound>(object);
            sound->format = Name(extension);
            sound->bytes.assign(bytes->begin(), bytes->end());
            return true;
        }

        bool exportAudioSource(ExecContext& context, const std::string& command)
        {
            SoundTarget target;
            if (!parseAudioImport(context, command, target, false)) {
                return false;
            }
            USound* sound = target.outer ? cast<USound>(findChild(target.outer, target.name, objects::intrinsicClass(Name("Sound")))) : nullptr;
            if (!sound) {
                context.log("Warning: AUDIO IMPORT source: no sound " + target.name.str());
                return false;
            }
            objects::ensureLoaded(sound);
            std::filesystem::path path;
            return exportPath(context, context.directory, target.file, path) && files::writeFile(path, sound->bytes);
        }

        bool exportAudioObject(UObject* object, const std::string& extension, const std::filesystem::path& file)
        {
            objects::ensureLoaded(object);
            if (USound* sound = cast<USound>(object)) {
                if (!iequals(extension, "wav")) {
                    return false;
                }
                return files::writeFile(file, sound->bytes);
            }
            if (UMusic* music = cast<UMusic>(object)) {
                if (!iequals(extension, music->format.str())) {
                    return false;
                }
                return files::writeFile(file, music->bytes);
            }
            return false;
        }

        void writeLazyBytes(PackageWriter& package, Writer& out, const std::vector<uint8_t>& bytes)
        {
            size_t skip = package.beginLazyArray(out);
            out.index(static_cast<int32_t>(bytes.size()));
            out.bytes(bytes.data(), bytes.size());
            package.endLazyArray(out, skip);
        }

        bool serializeAudio(PackageWriter& package, UObject* object, Writer& out)
        {
            if (USound* sound = cast<USound>(object)) {
                package.writeName(out, sound->format);
                writeLazyBytes(package, out, sound->bytes);
                return true;
            }
            if (UMusic* music = cast<UMusic>(object)) {
                package.writeName(out, music->format);
                writeLazyBytes(package, out, music->bytes);
                return true;
            }
            return false;
        }
    }

    AssetHandler audioAssets()
    {
        AssetHandler handler;
        handler.import = importAudio;
        handler.exportSource = exportAudioSource;
        handler.exportObject = exportAudioObject;
        handler.serialize = serializeAudio;
        return handler;
    }
}
