// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "state/UserImages.hpp"

#include "state/Library.hpp"
#include "state/Paths.hpp"

#include <algorithm>
#include <cctype>
#include <system_error>

namespace lunarrig {

namespace fs = std::filesystem;

namespace {

std::string lowered(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
    return text;
}

bool imageExtension(const fs::path& path)
{
    const std::string ext = lowered(pathToUtf8(path.extension()));
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp";
}

// An id names a file directly in its library: no folders, no "..", and an image extension
bool validId(const std::string& id)
{
    if (id.empty() || id == "." || id == ".." || id.find_first_of("/\\:") != std::string::npos)
        return false;
    return imageExtension(pathFromUtf8(id));
}

bool fail(std::string* error, std::string message)
{
    if (error)
        *error = std::move(message);
    return false;
}

} // namespace

ImageKind imageKindFor(const std::string& typeId)
{
    // the NAM and IR blocks' typeIds (NamBlock.cpp, IrBlock.cpp)
    if (typeId == "nam")
        return ImageKind::Amp;
    if (typeId == "ir")
        return ImageKind::Cab;
    return ImageKind::Pedal;
}

const char* imageKindName(ImageKind kind)
{
    switch (kind)
    {
    case ImageKind::Amp:
        return "Amp";
    case ImageKind::Cab:
        return "Cab";
    case ImageKind::Pedal:
        break;
    }
    return "Pedal";
}

fs::path userImagesDir(ImageKind kind)
{
    const char* folder = kind == ImageKind::Amp ? "amps" : kind == ImageKind::Cab ? "cabs" : "pedals";
    return configDir() / "images" / folder;
}

std::vector<UserImage> listUserImages(ImageKind kind)
{
    std::vector<UserImage> images;
    std::error_code ec;
    for (fs::directory_iterator it(userImagesDir(kind), ec); !ec && it != fs::directory_iterator(); it.increment(ec))
    {
        std::error_code fileEc;
        const std::string id = pathToUtf8(it->path().filename());
        if (!it->is_regular_file(fileEc) || !validId(id) || !isValidUtf8(id))
            continue;
        images.push_back({ id, pathToUtf8(it->path().stem()), pathToUtf8(it->path()) });
    }
    std::sort(images.begin(), images.end(), [](const UserImage& a, const UserImage& b) {
        const std::string la = lowered(a.name), lb = lowered(b.name);
        return la != lb ? la < lb : a.id < b.id;
    });
    return images;
}

std::string userImagePath(ImageKind kind, const std::string& id)
{
    if (!validId(id))
        return {};
    const fs::path path = userImagesDir(kind) / pathFromUtf8(id);
    std::error_code ec;
    return fs::is_regular_file(path, ec) ? pathToUtf8(path) : std::string();
}

bool isUsableImage(const std::string& bytes, std::string* error)
{
    const auto starts = [&bytes](std::string_view magic, size_t at = 0) {
        return bytes.size() >= at + magic.size() && bytes.compare(at, magic.size(), magic) == 0;
    };
    // Any bit depth: the UI decodes PNG and JPEG itself (decodeRaster(), src/ui/RasterImage.*), 16-bit PNG
    // included (owner, 2026-11-02; DPF's old decoder couldn't)
    if (starts("\x89PNG\r\n\x1a\n") || starts("\xff\xd8\xff") || (starts("RIFF") && starts("WEBP", 8)))
        return true;
    return fail(error, "not a PNG, JPEG or WebP image");
}

std::optional<std::string> addUserImage(ImageKind kind, const std::string& fileName, const std::string& bytes,
                                        std::string* error)
{
    if (!isUsableImage(bytes, error))
        return std::nullopt;
    fs::path name = pathFromUtf8(fileName).filename();
    if (!validId(pathToUtf8(name)))
    {
        fail(error, "not a .png, .jpg or .webp file: " + fileName);
        return std::nullopt;
    }
    for (const UserImage& image : listUserImages(kind))
    {
        if (readFile(pathFromUtf8(image.path)) == bytes)
            return image.id;
    }

    const std::string stem = withoutDeviceName(pathToUtf8(name.stem()));
    const std::string ext = lowered(pathToUtf8(name.extension()));
    const fs::path dir = userImagesDir(kind);
    std::string id = stem + ext;
    std::error_code ec;
    for (int n = 2; fs::exists(dir / pathFromUtf8(id), ec); ++n)
        id = stem + " " + std::to_string(n) + ext;
    if (!writeFileAtomic(dir / pathFromUtf8(id), bytes))
    {
        fail(error, "can't write to " + pathToUtf8(dir));
        return std::nullopt;
    }
    return id;
}

std::optional<std::string> importUserImage(ImageKind kind, const std::string& source, std::string* error)
{
    const std::optional<std::string> bytes = readFile(pathFromUtf8(source));
    if (!bytes)
    {
        fail(error, "can't read " + source);
        return std::nullopt;
    }
    return addUserImage(kind, source, *bytes, error);
}

bool deleteUserImage(ImageKind kind, const std::string& id)
{
    const std::string path = userImagePath(kind, id);
    std::error_code ec;
    return !path.empty() && fs::remove(pathFromUtf8(path), ec);
}

namespace {

// A sidecar's extensions, in the order they're looked for
constexpr const char* kSidecarExtensions[] = { ".png", ".PNG", ".jpg", ".JPG", ".jpeg", ".JPEG", ".webp", ".WEBP" };

// The file's path without its extension ("a/b.nam" -> "a/b"; also for "x.zip!/b.nam"); "" if it has none to drop
std::string withoutExtension(const std::string& path)
{
    const size_t slash = path.find_last_of("/\\");
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash) || dot == 0
        || (slash != std::string::npos && dot == slash + 1))
        return {};
    return path.substr(0, dot);
}

} // namespace

std::string findSidecarImage(const std::string& path)
{
    const std::string base = withoutExtension(path);
    if (base.empty() || isBuiltinPath(path))
        return {};
    if (const std::optional<ArchivePath> archived = splitArchivePath(path))
    {
        // inside a zip: one inside the same zip (readable, and an image)
        for (const char* ext : kSidecarExtensions)
        {
            const std::optional<std::string> bytes = readLibraryFile(base + ext);
            if (bytes && isUsableImage(*bytes))
                return base + ext;
        }
        return {};
    }
    for (const char* ext : kSidecarExtensions)
    {
        std::error_code ec;
        const fs::path candidate = pathFromUtf8(base + ext);
        if (fs::is_regular_file(candidate, ec))
            return pathToUtf8(candidate);
    }
    return {};
}

std::string sidecarExtension(const std::string& bytes)
{
    if (!isUsableImage(bytes))
        return {};
    if (bytes.compare(0, 4, "\x89PNG") == 0)
        return ".png";
    if (bytes.compare(0, 3, "\xff\xd8\xff") == 0)
        return ".jpg";
    return ".webp";
}

bool canWriteSidecar(const std::string& path)
{
    if (path.empty() || splitArchivePath(path) || withoutExtension(path).empty())
        return false;
    const fs::path file = pathFromUtf8(path);
    std::error_code ec;
    if (!fs::is_regular_file(file, ec))
        return false;
    // Lunar Rig's own copies (a preset's extracted files, TONE3000 downloads) aren't the user's files
    const fs::path cache = fs::weakly_canonical(cacheDir(), ec);
    const fs::path real = fs::weakly_canonical(file, ec);
    if (ec)
        return true;
    const auto [end, rest] = std::mismatch(cache.begin(), cache.end(), real.begin(), real.end());
    (void)rest;
    return end != cache.end();
}

std::optional<std::string> writeSidecarImage(const std::string& path, const std::string& bytes, std::string* error)
{
    const std::string ext = sidecarExtension(bytes);
    if (ext.empty())
    {
        fail(error, "not a PNG, JPEG or WebP image");
        return std::nullopt;
    }
    if (!canWriteSidecar(path))
    {
        fail(error, "can't put an image next to " + path);
        return std::nullopt;
    }
    const std::string base = withoutExtension(path);
    const fs::path target = pathFromUtf8(base + ext);
    if (!writeFileAtomic(target, bytes))
    {
        fail(error, "can't write " + pathToUtf8(target));
        return std::nullopt;
    }
    // the file's other sidecars go, so this one is the one shown (findSidecarImage() takes the first it finds)
    for (const char* other : kSidecarExtensions)
    {
        const fs::path old = pathFromUtf8(base + other);
        std::error_code ec;
        if (old != target && fs::is_regular_file(old, ec) && !fs::equivalent(old, target, ec))
            fs::remove(old, ec);
    }
    return pathToUtf8(target);
}

} // namespace lunarrig
