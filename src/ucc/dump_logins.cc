// Dumps the game data that the assets/deusex/known_logins.tsv login table is made from: the machines and their
// credentials, the readable sources and conversation triggers placed in maps, the maps' text
// objects and the conversations' events. The regenerating script reads what this writes.

#include "core/config.h"
#include "core/files.h"
#include "core/log.h"
#include "core/object.h"
#include "core/objects.h"
#include "core/text.h"
#include "deusex/script.h"
#include "deusex/startup.h"
#include "engine/actor.h"
#include "engine/world.h"
#include "ucc/dump_logins.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {
    std::string escape(const std::string& text)
    {
        std::string out;
        out.reserve(text.size());
        for (char c : text) {
            switch (c) {
            case '\\':
                out += "\\\\";
                break;
            case '\t':
                out += "\\t";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            default:
                out += c;
                break;
            }
        }
        return out;
    }

    // A member of a struct stored in an array property, read through the struct's layout.
    template <typename T>
    T* structMember(dx::UObject* object, const char* propertyName, int32_t index, const char* memberName)
    {
        dx::UProperty* property = object && object->cls ? object->cls->findProperty(dx::Name(propertyName)) : nullptr;
        if (!property || !property->structType || index < 0 || index >= property->arrayDim) {
            return nullptr;
        }
        dx::UProperty* member = property->structType->findProperty(dx::Name(memberName));
        if (!member || !object->data) {
            return nullptr;
        }
        uint8_t* base = object->data + property->offset + static_cast<size_t>(index) * property->elementSize();
        return reinterpret_cast<T*>(base + member->offset);
    }

    std::string structString(dx::UObject* object, const char* propertyName, int32_t index, const char* memberName)
    {
        std::string* value = structMember<std::string>(object, propertyName, index, memberName);
        return value ? *value : std::string();
    }

    std::string className(dx::UObject* object)
    {
        return object && object->cls ? object->cls->name.str() : std::string();
    }

    bool mapSkipped(const std::string& name)
    {
        std::string lower = dx::lowered(name);
        return lower == "dx" || lower == "dxonly" || lower == "entry" || lower.rfind("dxmp_", 0) == 0;
    }

    std::string uppercase(std::string text)
    {
        for (char& c : text) {
            if (c >= 'a' && c <= 'z') {
                c = static_cast<char>(c - 'a' + 'A');
            }
        }
        return text;
    }

    int dump(const std::filesystem::path& root, const std::filesystem::path& out)
    {
        const std::filesystem::path textDirectory = out / "texts";
        std::filesystem::create_directories(textDirectory);
        std::ofstream maps(out / "maps.tsv", std::ios::binary);
        std::ofstream machines(out / "machines.tsv", std::ios::binary);
        std::ofstream computers(out / "computers.tsv", std::ios::binary);
        std::ofstream readables(out / "readables.tsv", std::ios::binary);
        std::ofstream triggers(out / "triggers.tsv", std::ios::binary);
        std::ofstream bindings(out / "bindings.tsv", std::ios::binary);
        std::ofstream texts(out / "texts.tsv", std::ios::binary);
        std::ofstream conversations(out / "conversations.tsv", std::ios::binary);
        maps << "map\tmission\tmap_name\tmission_location\tconversation_package\n";
        machines << "map\tactor\tkind\taccount\tsecret\tclass\tx\ty\tz\n";
        computers << "map\tactor\tclass\ttext_package\tbulletin_tag\tx\ty\tz\n";
        readables << "map\tactor\tkind\tsource\ttext_package\tclass\tx\ty\tz\n";
        triggers << "map\tactor\tkind\tsource\tclass\tx\ty\tz\n";
        bindings << "map\tactor\tclass\tbind_name\ttag\n";
        texts << "package\tname\tfile\n";
        conversations << "conversation\towner\tdatalink\tevent\tkind\tspeaker\ttext\n";

        // The text packages the maps point at, to dump after the maps are read.
        std::map<std::string, std::string> textPackages;
        textPackages[dx::lowered("DeusExText")] = "DeusExText";

        for (const auto& entry : std::filesystem::directory_iterator(root / "Maps")) {
            if (!entry.is_regular_file() || dx::lowered(dx::files::utf8String(entry.path().extension())) != ".dx") {
                continue;
            }
            std::string map = dx::files::utf8String(entry.path().stem());
            if (mapSkipped(map)) {
                continue;
            }
            dx::objects::unloadPackage(dx::Name(map));
            {
                dx::World world;
                if (!world.loadMap(map)) {
                    dx::log::warn("DumpLogins", "could not load map {}", map);
                    continue;
                }
                dx::UObject* levelInfo = nullptr;
                for (dx::UObject* actor : world.actors) {
                    if (actor && !actor->destroyed && dx::script::isA(actor, "DeusExLevelInfo")) {
                        levelInfo = actor;
                        break;
                    }
                }
                if (!levelInfo) {
                    levelInfo = world.levelInfo;
                }
                if (levelInfo) {
                    int32_t mission = dx::script::integer(levelInfo, "missionNumber");
                    std::string mapName = dx::script::string(levelInfo, "MapName");
                    std::string missionLocation = dx::script::string(levelInfo, "MissionLocation");
                    std::string conversationPackage = dx::script::string(levelInfo, "ConversationPackage");
                    maps << map << '\t' << mission << '\t' << escape(mapName) << '\t' << escape(missionLocation) << '\t' << escape(conversationPackage) << '\n';
                }
                for (dx::UObject* actor : world.actors) {
                    if (!actor || actor->destroyed || !actor->data || !actor->cls) {
                        continue;
                    }
                    dx::Vector location = dx::actor::Location(actor);
                    std::string cls = className(actor);
                    std::string bindName = dx::script::string(actor, "BindName");
                    if (!bindName.empty()) {
                        std::string tag = dx::script::text(actor, "Tag");
                        bindings << map << '\t' << actor->name.str() << '\t' << cls << '\t' << escape(bindName) << '\t' << escape(tag) << '\n';
                    }
                    if (dx::script::isA(actor, "Computers")) {
                        std::string package = dx::script::string(actor, "TextPackage");
                        if (package.empty()) {
                            package = "DeusExText";
                        }
                        std::string bulletin = dx::script::text(actor, "bulletinTag");
                        if (bulletin == "None") {
                            bulletin.clear();
                        }
                        computers << map << '\t' << actor->name.str() << '\t' << cls << '\t' << escape(package) << '\t' << escape(bulletin) << '\t' << location.x << '\t' << location.y << '\t' << location.z << '\n';
                        int32_t users = 0;
                        if (dx::UProperty* list = actor->cls->findProperty(dx::Name("userList"))) {
                            users = list->arrayDim;
                        }
                        for (int32_t i = 0; i < users; i++) {
                            std::string account = structString(actor, "userList", i, "userName");
                            if (account.empty()) {
                                continue;
                            }
                            std::string secret = structString(actor, "userList", i, "password");
                            machines << map << '\t' << actor->name.str() << "\tComputer\t" << escape(account) << '\t' << escape(secret) << '\t' << cls << '\t' << location.x << '\t' << location.y << '\t' << location.z << '\n';
                        }
                        textPackages[dx::lowered(package)] = package;
                    } else if (dx::script::isA(actor, "ATM")) {
                        int32_t users = 0;
                        if (dx::UProperty* list = actor->cls->findProperty(dx::Name("userList"))) {
                            users = list->arrayDim;
                        }
                        for (int32_t i = 0; i < users; i++) {
                            std::string account = structString(actor, "userList", i, "accountNumber");
                            if (account.empty()) {
                                continue;
                            }
                            std::string secret = structString(actor, "userList", i, "PIN");
                            machines << map << '\t' << actor->name.str() << "\tATM\t" << escape(uppercase(account)) << '\t' << escape(uppercase(secret)) << '\t' << cls << '\t' << location.x << '\t' << location.y << '\t' << location.z << '\n';
                        }
                    } else if (dx::script::isA(actor, "Keypad")) {
                        std::string code = dx::script::string(actor, "validCode");
                        machines << map << '\t' << actor->name.str() << "\tKeypad\t\t" << escape(code) << '\t' << cls << '\t' << location.x << '\t' << location.y << '\t' << location.z << '\n';
                    } else if (dx::script::isA(actor, "InformationDevices")) {
                        std::string tag = dx::script::text(actor, "textTag");
                        if (tag.empty() || tag == "None") {
                            continue;
                        }
                        std::string kind = "Datacube";
                        if (dx::script::isA(actor, "BookOpen") || dx::script::isA(actor, "BookClosed")) {
                            kind = "Book";
                        } else if (dx::script::isA(actor, "NewspaperOpen") || dx::script::isA(actor, "Newspaper")) {
                            kind = "Newspaper";
                        }
                        std::string package = dx::script::string(actor, "TextPackage");
                        if (package.empty()) {
                            package = "DeusExText";
                        }
                        textPackages[dx::lowered(package)] = package;
                        readables << map << '\t' << actor->name.str() << '\t' << kind << '\t' << escape(tag) << '\t' << escape(package) << '\t' << cls << '\t' << location.x << '\t' << location.y << '\t' << location.z << '\n';
                    } else if (dx::script::isA(actor, "ConversationTrigger")) {
                        std::string tag = dx::script::text(actor, "conversationTag");
                        if (!tag.empty() && tag != "None") {
                            triggers << map << '\t' << actor->name.str() << "\tConversation\t" << escape(tag) << '\t' << cls << '\t' << location.x << '\t' << location.y << '\t' << location.z << '\n';
                        }
                    } else if (dx::script::isA(actor, "DataLinkTrigger")) {
                        std::string tag = dx::script::text(actor, "datalinkTag");
                        if (!tag.empty() && tag != "None") {
                            triggers << map << '\t' << actor->name.str() << "\tDataLink\t" << escape(tag) << '\t' << cls << '\t' << location.x << '\t' << location.y << '\t' << location.z << '\n';
                        }
                    }
                }
            }
            dx::objects::unloadPackage(dx::Name(map));
        }

        for (const auto& [key, packageName] : textPackages) {
            dx::Linker* package = dx::objects::loadPackage(dx::Name(packageName));
            if (!package) {
                dx::log::warn("DumpLogins", "could not load text package {}", packageName);
                continue;
            }
            dx::objects::loadAllExports(package);
            for (dx::UObject* object : dx::objects::all()) {
                if (!object || object->destroyed || !object->cls || !dx::iequals(object->cls->name.str(), "ExtString") || object->outermost() != package->packageObject) {
                    continue;
                }
                std::string name = object->name.str();
                std::string text = dx::script::string(object, "Text");
                std::filesystem::path file = textDirectory / dx::files::utf8Path(name + ".txt");
                dx::files::writeFile(file, text);
                texts << escape(packageName) << '\t' << escape(name) << '\t' << escape(name + ".txt") << '\n';
            }
            dx::objects::unloadPackage(dx::Name(packageName));
        }

        // Conversations live in DeusExConText.u, imported from the conversation package's .Con
        // files by its scripts.
        dx::Linker* conPackage = dx::objects::loadPackage(dx::Name("DeusExConText"));
        if (!conPackage) {
            dx::log::warn("DumpLogins", "could not load DeusExConText");
        } else {
            dx::objects::loadAllExports(conPackage);
            dx::UClass* conversationClass = dx::objects::findClass("ConSys.Conversation");
            std::vector<dx::UObject*> list;
            for (dx::UObject* object : dx::objects::all()) {
                if (object && !object->destroyed && object->cls && conversationClass && object->isA(conversationClass) && object->outermost() == conPackage->packageObject) {
                    list.push_back(object);
                }
            }
            for (dx::UObject* conversation : list) {
                std::string name = dx::script::text(conversation, "conName");
                std::string owner = dx::script::string(conversation, "conOwnerName");
                bool datalink = dx::script::flag(conversation, "bDataLinkCon");
                std::set<dx::UObject*> seen;
                for (dx::UObject* event = dx::script::object(conversation, "eventList"); event && !event->destroyed && seen.insert(event).second && seen.size() < 2000; event = dx::script::object(event, "nextEvent")) {
                    std::string label = dx::script::string(event, "Label");
                    auto write = [&](const char* kind, const std::string& speaker, const std::string& text) {
                        if (text.empty()) {
                            return;
                        }
                        conversations << escape(name) << '\t' << escape(owner) << '\t' << (datalink ? "1" : "0") << '\t' << escape(label) << '\t' << kind << '\t' << escape(speaker) << '\t' << escape(text) << '\n';
                    };
                    if (dx::script::isA(event, "ConEventSpeech")) {
                        std::string speaker = dx::script::string(event, "speakerName");
                        std::string speech = dx::script::string(dx::script::object(event, "conSpeech"), "speech");
                        write("Speech", speaker, speech);
                    } else if (dx::script::isA(event, "ConEventChoice")) {
                        std::set<dx::UObject*> choices;
                        for (dx::UObject* choice = dx::script::object(event, "ChoiceList"); choice && !choice->destroyed && choices.insert(choice).second && choices.size() < 100; choice = dx::script::object(choice, "nextChoice")) {
                            write("Choice", "", dx::script::string(choice, "choiceText"));
                        }
                    } else if (dx::script::isA(event, "ConEventAddNote")) {
                        write("Note", "", dx::script::string(event, "noteText"));
                    } else if (dx::script::isA(event, "ConEventComment")) {
                        write("Comment", "", dx::script::string(event, "commentText"));
                    } else if (dx::script::isA(event, "ConEventAddGoal")) {
                        write("Goal", "", dx::script::string(event, "goalText"));
                    }
                }
            }
            dx::objects::unloadPackage(dx::Name("DeusExConText"));
        }
        dx::log::info("DumpLogins", "wrote login data to {}", dx::files::utf8String(out));
        return 0;
    }
}

int dumpLoginData(const std::filesystem::path& root, const std::filesystem::path& out)
{
    dx::engine::initialize(root);
    dx::config::system().set("Engine.Engine", "Root", "DeusEx.DeusExRootWindow");
    std::filesystem::create_directories(out);
    if (!dx::objects::loadPackage(dx::Name("DeusEx"))) {
        std::fprintf(stderr, "ucc dumplogindata: cannot find DeusEx.u\n");
        return 1;
    }
    return dump(root, out);
}
