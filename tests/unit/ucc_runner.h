#pragma once

#include "core/files.h"
#include "test_paths.h"

#include <filesystem>
#include <string>

// Runs the ucc built alongside the tests, from any test file, on Windows and POSIX alike.
namespace ucctest {
    // Runs ucc with the current user directory, its output going to the file named or nowhere.
    // The arguments are UTF-8.
    inline int runUcc(const std::string& arguments, const std::filesystem::path& output = {})
    {
#ifdef _WIN32
        std::string sink = output.empty() ? std::string("NUL") : "\"" + dx::files::utf8String(output) + "\"";
#else
        std::string sink = output.empty() ? std::string("/dev/null") : "\"" + dx::files::utf8String(output) + "\"";
#endif
        std::string command = "\"" + dx::files::utf8String(dx::test::uccPath()) + "\" " + arguments + " > " + sink + " 2>&1";
#ifdef _WIN32
        // cmd.exe drops the first and last quote of a command that starts with one.
        command = "\"" + command + "\"";
#endif
        return dx::test::runCommand(command);
    }

    // Runs ucc with its user directory under home. The variable is set here for ucc to inherit,
    // rather than with a "VAR=value command" prefix that only a POSIX shell understands.
    inline int runUcc(const std::filesystem::path& home, const std::string& arguments, const std::filesystem::path& output = {})
    {
        std::filesystem::path saved = dx::test::userDataHome();
        dx::test::setUserDataHome(home);
        int result = runUcc(arguments, output);
        dx::test::setUserDataHome(saved);
        return result;
    }
}