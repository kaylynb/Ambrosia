#include "core/files.h"

#include <catch_amalgamated.hpp>

#include <filesystem>
#include <string>

TEST_CASE("UTF-8 text and paths convert both ways without loss")
{
    // Latin, Cyrillic, Japanese and a character outside the basic plane.
    std::string text = "caf\xc3\xa9/\xd0\x98\xd0\xb3\xd1\x80\xd0\xb0/\xe6\x97\xa5\xe6\x9c\xac/\xf0\x9f\x8e\xae.dx";
    std::filesystem::path path = dx::files::utf8Path(text);
    CHECK(dx::files::utf8String(path) == text);
    CHECK(dx::files::utf8String(path.filename()) == "\xf0\x9f\x8e\xae.dx");
#ifdef _WIN32
    CHECK(path.native() == L"caf\u00e9/\u0418\u0433\u0440\u0430/\u65e5\u672c/\U0001f3ae.dx");
#endif
    CHECK(dx::files::utf8Path("").empty());
    CHECK(dx::files::utf8String(std::filesystem::path()).empty());
}

TEST_CASE("text that is not UTF-8 still names a file instead of throwing")
{
    // "café" as Latin-1, a lead byte with nothing after it, an overlong slash and a surrogate.
    for (const char* text : { "caf\351.txt", "name\303", "a\300\257b", "a\355\240\200b" }) {
        std::filesystem::path path;
        REQUIRE_NOTHROW(path = dx::files::utf8Path(text));
        CHECK_FALSE(path.empty());
#ifdef _WIN32
        // Read byte for byte as Latin-1, so no byte is dropped.
        CHECK(path.native().size() == std::string(text).size());
#else
        // File names are bytes, and come back as they went in.
        CHECK(dx::files::utf8String(path) == text);
#endif
    }
#ifdef _WIN32
    CHECK(dx::files::utf8Path("caf\xe9.txt").native() == L"caf\u00e9.txt");
#endif
}

#ifdef _WIN32
TEST_CASE("a Windows file name that is not valid Unicode is still shown")
{
    std::wstring name = L"a";
    name.push_back(static_cast<wchar_t>(0xd800));
    name += L"b";
    std::string text;
    std::filesystem::path broken = name;
    REQUIRE_NOTHROW(text = dx::files::utf8String(broken));
    CHECK(text == "a\357\277\275b");
}
#endif
