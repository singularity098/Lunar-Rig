// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "state/Paths.hpp"

#include <cstdlib>
#include <fstream>
#include <random>
#include <sstream>
#include <system_error>

namespace lunarrig {

namespace fs = std::filesystem;

namespace {

std::optional<fs::path> envPath(const char* name)
{
    const char* value = std::getenv(name);
    if (value == nullptr || value[0] == '\0')
        return std::nullopt;
    return pathFromUtf8(value);
}

fs::path homeDir()
{
    if (auto home = envPath("HOME"))
        return *home;
    if (auto profile = envPath("USERPROFILE"))
        return *profile;
    return fs::current_path();
}

bool isSeparator(char c)
{
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

// The home folder as UTF-8 without trailing separators ("" when there's none worth shortening, like "/")
std::string homeText(const std::string& home)
{
    std::string text = home.empty() ? pathToUtf8(homeDir()) : home;
    while (!text.empty() && isSeparator(text.back()))
        text.pop_back();
    return text;
}

bool samePrefix(const std::string& path, const std::string& prefix)
{
    if (path.size() < prefix.size())
        return false;
#ifdef _WIN32
    // Windows paths ignore case
    for (size_t i = 0; i < prefix.size(); ++i)
    {
        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
        if (lower(path[i]) != lower(prefix[i]) && !(isSeparator(path[i]) && isSeparator(prefix[i])))
            return false;
    }
    return true;
#else
    return path.compare(0, prefix.size(), prefix) == 0;
#endif
}

} // namespace

std::string shortenHomePath(const std::string& utf8, const std::string& home)
{
    const std::string prefix = homeText(home);
    if (prefix.empty() || !samePrefix(utf8, prefix))
        return utf8;
    if (utf8.size() == prefix.size())
        return "~";
    if (!isSeparator(utf8[prefix.size()]))
        return utf8; // "/home/me2" isn't inside "/home/me"
    return "~" + utf8.substr(prefix.size());
}

std::string expandHomePath(const std::string& utf8, const std::string& home)
{
    if (utf8.empty() || utf8[0] != '~' || (utf8.size() > 1 && !isSeparator(utf8[1])))
        return utf8; // "~other" (another user's home) stays as typed
    const std::string prefix = homeText(home);
    if (prefix.empty())
        return utf8;
    return prefix + utf8.substr(1);
}

fs::path configDir()
{
    if (auto dir = envPath("LUNAR_RIG_CONFIG_DIR"))
        return *dir;
#ifdef _WIN32
    if (auto appData = envPath("APPDATA"))
        return *appData / "Lunar Rig";
    return homeDir() / "AppData" / "Roaming" / "Lunar Rig";
#elif defined(__APPLE__)
    return homeDir() / "Library" / "Application Support" / "Lunar Rig";
#else
    if (auto xdg = envPath("XDG_CONFIG_HOME"))
        return *xdg / "lunar-rig";
    return homeDir() / ".config" / "lunar-rig";
#endif
}

fs::path cacheDir()
{
    if (auto dir = envPath("LUNAR_RIG_CACHE_DIR"))
        return *dir;
#ifdef _WIN32
    if (auto local = envPath("LOCALAPPDATA"))
        return *local / "Lunar Rig" / "Cache";
    return homeDir() / "AppData" / "Local" / "Lunar Rig" / "Cache";
#elif defined(__APPLE__)
    return homeDir() / "Library" / "Caches" / "Lunar Rig";
#else
    if (auto xdg = envPath("XDG_CACHE_HOME"))
        return *xdg / "lunar-rig";
    return homeDir() / ".cache" / "lunar-rig";
#endif
}

fs::path pathFromUtf8(const std::string& utf8)
{
    return fs::path(std::u8string(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

std::string pathToUtf8(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

bool isValidUtf8(std::string_view text)
{
    for (size_t i = 0; i < text.size();)
    {
        const auto c = static_cast<unsigned char>(text[i]);
        const size_t length = c < 0x80 ? 1 : c >= 0xc2 && c <= 0xdf ? 2 : c >= 0xe0 && c <= 0xef ? 3 : c >= 0xf0 && c <= 0xf4 ? 4 : 0;
        if (length == 0 || i + length > text.size())
            return false;
        for (size_t k = 1; k < length; ++k)
        {
            const auto next = static_cast<unsigned char>(text[i + k]);
            // the second byte's range rules out longer forms than needed, surrogates and what's past U+10FFFF
            const unsigned char low = k > 1 ? 0x80 : c == 0xe0 ? 0xa0 : c == 0xf0 ? 0x90 : 0x80;
            const unsigned char high = k > 1 ? 0xbf : c == 0xed ? 0x9f : c == 0xf4 ? 0x8f : 0xbf;
            if (next < low || next > high)
                return false;
        }
        i += length;
    }
    return true;
}

std::string utf8FromCp437(std::string_view text)
{
    // the upper half of the code page
    static constexpr char16_t kUpper[128] = {
        u'Ç', u'ü', u'é', u'â', u'ä', u'à', u'å', u'ç', u'ê', u'ë', u'è', u'ï', u'î', u'ì', u'Ä', u'Å',
        u'É', u'æ', u'Æ', u'ô', u'ö', u'ò', u'û', u'ù', u'ÿ', u'Ö', u'Ü', u'¢', u'£', u'¥', u'₧', u'ƒ',
        u'á', u'í', u'ó', u'ú', u'ñ', u'Ñ', u'ª', u'º', u'¿', u'⌐', u'¬', u'½', u'¼', u'¡', u'«', u'»',
        u'░', u'▒', u'▓', u'│', u'┤', u'╡', u'╢', u'╖', u'╕', u'╣', u'║', u'╗', u'╝', u'╜', u'╛', u'┐',
        u'└', u'┴', u'┬', u'├', u'─', u'┼', u'╞', u'╟', u'╚', u'╔', u'╩', u'╦', u'╠', u'═', u'╬', u'╧',
        u'╨', u'╤', u'╥', u'╙', u'╘', u'╒', u'╓', u'╫', u'╪', u'┘', u'┌', u'█', u'▄', u'▌', u'▐', u'▀',
        u'α', u'ß', u'Γ', u'π', u'Σ', u'σ', u'µ', u'τ', u'Φ', u'Θ', u'Ω', u'δ', u'∞', u'φ', u'ε', u'∩',
        u'≡', u'±', u'≥', u'≤', u'⌠', u'⌡', u'÷', u'≈', u'°', u'∙', u'·', u'√', u'ⁿ', u'²', u'■', u'\u00a0',
    };
    std::string out;
    for (const char c : text)
    {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < 0x80)
        {
            out += c;
            continue;
        }
        const auto code = static_cast<uint32_t>(kUpper[byte - 0x80]);
        if (code >= 0x800)
        {
            out += static_cast<char>(0xe0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
        }
        else
            out += static_cast<char>(0xc0 | (code >> 6));
        out += static_cast<char>(0x80 | (code & 0x3f));
    }
    return out;
}

bool isWindowsDeviceName(std::string_view name)
{
    name = name.substr(0, name.find_first_of(".:"));
    while (!name.empty() && name.back() == ' ')
        name.remove_suffix(1); // ("CON .txt" is the console too)
    std::string base(name);
    for (char& c : base)
        if (c >= 'a' && c <= 'z')
            c = static_cast<char>(c - 'a' + 'A');
    for (const std::string_view device : { "CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$" })
        if (base == device)
            return true;
    if (!base.starts_with("COM") && !base.starts_with("LPT"))
        return false;
    const std::string_view port = std::string_view(base).substr(3);
    // (the superscript digits count as well)
    return (port.size() == 1 && port[0] >= '1' && port[0] <= '9') || port == "\xc2\xb9" || port == "\xc2\xb2"
        || port == "\xc2\xb3";
}

std::string withoutDeviceName(std::string name)
{
    return isWindowsDeviceName(name) ? "_" + name : name;
}

bool writeFileAtomic(const fs::path& path, const std::string& contents)
{
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);

    // a unique temporary name, so two instances saving at once don't write into the same file
    std::random_device random;
    fs::path temp = path;
    temp += ".tmp" + std::to_string(random());
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out)
            return false;
        out << contents;
        out.close(); // writes what's still buffered: on a full disk it only fails here, and the file must stay as it was
        if (!out)
        {
            fs::remove(temp, ec);
            return false;
        }
    }
    fs::rename(temp, path, ec);
    if (ec)
    {
        fs::remove(temp, ec);
        return false;
    }
    return true;
}

std::optional<std::string> readFile(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return std::nullopt;
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

} // namespace lunarrig
