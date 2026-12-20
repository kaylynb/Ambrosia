#include "core/files.h"

#include "core/platform.h"

#include <fstream>
#include <iterator>
#include <vector>

namespace dx::files {
    void replace(const std::filesystem::path& from, const std::filesystem::path& to, std::error_code& error)
    {
        platform::replaceFile(from, to, error);
    }

    bool copy(const std::filesystem::path& from, const std::filesystem::path& to)
    {
        std::ifstream in(from, std::ios::binary);
        if (!in) {
            return false;
        }
        std::ofstream out(to, std::ios::binary | std::ios::trunc);
        if (!out) {
            return false;
        }
        std::vector<char> chunk(1 << 16);
        while (in) {
            in.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
            out.write(chunk.data(), in.gcount());
        }
        out.close();
        return !in.bad() && !out.fail();
    }

    std::optional<std::string> readFile(const std::filesystem::path& path)
    {
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            return std::nullopt;
        }
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }

    bool writeFile(const std::filesystem::path& path, std::string_view bytes)
    {
        if (path.has_parent_path()) {
            std::error_code error;
            std::filesystem::create_directories(path.parent_path(), error);
        }
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out) {
            return false;
        }
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        return static_cast<bool>(out);
    }

    bool writeFile(const std::filesystem::path& path, std::span<const uint8_t> bytes)
    {
        return writeFile(path, std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    }

#ifdef _WIN32
    namespace {
        // The code point that starts at text[at], moving at past it, or nothing when the bytes
        // there are not well-formed UTF-8 (overlong forms and surrogates included).
        std::optional<char32_t> decode(std::string_view text, size_t& at)
        {
            auto byte = [&](size_t i) {
                return static_cast<uint8_t>(text[i]);
            };
            uint8_t lead = byte(at);
            int more = lead < 0x80 ? 0 : (lead >> 5) == 0x6 ? 1
                : (lead >> 4) == 0xe                        ? 2
                : (lead >> 3) == 0x1e                       ? 3
                                                            : -1;
            if (more < 0 || at + static_cast<size_t>(more) >= text.size()) {
                return std::nullopt;
            }
            static constexpr char32_t smallest[] = { 0, 0x80, 0x800, 0x10000 };
            static constexpr uint8_t leadBits[] = { 0x7f, 0x1f, 0x0f, 0x07 };
            char32_t value = lead & leadBits[more];
            for (int i = 1; i <= more; i++) {
                uint8_t next = byte(at + static_cast<size_t>(i));
                if ((next >> 6) != 0x2) {
                    return std::nullopt;
                }
                value = (value << 6) | (next & 0x3f);
            }
            if (value < smallest[more] || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) {
                return std::nullopt;
            }
            at += static_cast<size_t>(more) + 1;
            return value;
        }

        void appendWide(std::wstring& out, char32_t value)
        {
            if (value < 0x10000) {
                out.push_back(static_cast<wchar_t>(value));
            } else {
                value -= 0x10000;
                out.push_back(static_cast<wchar_t>(0xd800 + (value >> 10)));
                out.push_back(static_cast<wchar_t>(0xdc00 + (value & 0x3ff)));
            }
        }

        void appendUtf8(std::string& out, char32_t value)
        {
            if (value < 0x80) {
                out.push_back(static_cast<char>(value));
            } else if (value < 0x800) {
                out.push_back(static_cast<char>(0xc0 | (value >> 6)));
                out.push_back(static_cast<char>(0x80 | (value & 0x3f)));
            } else if (value < 0x10000) {
                out.push_back(static_cast<char>(0xe0 | (value >> 12)));
                out.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3f)));
                out.push_back(static_cast<char>(0x80 | (value & 0x3f)));
            } else {
                out.push_back(static_cast<char>(0xf0 | (value >> 18)));
                out.push_back(static_cast<char>(0x80 | ((value >> 12) & 0x3f)));
                out.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3f)));
                out.push_back(static_cast<char>(0x80 | (value & 0x3f)));
            }
        }
    }

    std::filesystem::path utf8Path(std::string_view text)
    {
        std::wstring wide;
        wide.reserve(text.size());
        size_t at = 0;
        while (at < text.size()) {
            std::optional<char32_t> value = decode(text, at);
            if (!value) {
                break;
            }
            appendWide(wide, *value);
        }
        if (at < text.size()) {
            wide.clear();
            for (char c : text) {
                wide.push_back(static_cast<wchar_t>(static_cast<uint8_t>(c)));
            }
        }
        return std::filesystem::path(std::move(wide));
    }

    std::string utf8String(const std::filesystem::path& path)
    {
        const std::wstring& wide = path.native();
        std::string out;
        out.reserve(wide.size());
        for (size_t i = 0; i < wide.size(); i++) {
            char32_t value = static_cast<char32_t>(wide[i]);
            if (value >= 0xd800 && value <= 0xdbff && i + 1 < wide.size() && wide[i + 1] >= 0xdc00 && wide[i + 1] <= 0xdfff) {
                value = 0x10000 + ((value - 0xd800) << 10) + (static_cast<char32_t>(wide[i + 1]) - 0xdc00);
                i++;
            } else if (value >= 0xd800 && value <= 0xdfff) {
                value = 0xfffd;
            }
            appendUtf8(out, value);
        }
        return out;
    }
#else
    // File names are bytes here, so they pass through as they are and any file stays reachable.
    std::filesystem::path utf8Path(std::string_view text)
    {
        return std::filesystem::path(std::string(text));
    }

    std::string utf8String(const std::filesystem::path& path)
    {
        return path.native();
    }
#endif
}
