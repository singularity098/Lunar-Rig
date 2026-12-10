// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include <doctest/doctest.h>

#include "engine/BlockRegistry.hpp"
#include "ui/PedalFaces.hpp"
#include "ui/WebpImage.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace xythos;

TEST_CASE("pedal face knobs turn real knob parameters, with short names")
{
    for (const FaceParams& entry : allFaceParams())
    {
        CAPTURE(std::string(entry.typeId));
        const BlockDescriptor* type = BlockRegistry::builtin().find(entry.typeId);
        REQUIRE(type != nullptr);
        CHECK(faceParams(entry.typeId) == &entry);
        REQUIRE(!entry.params.empty());
        CHECK(entry.params.size() <= 3);
        for (const char* param : entry.params)
        {
            CAPTURE(std::string(param));
            int found = -1;
            for (int p = 0; p < type->numParams; ++p)
                if (std::strcmp(type->params[p].name, param) == 0)
                    found = p;
            REQUIRE(found >= 0);
            const ParamScale scale = type->params[found].scale;
            CHECK((scale == ParamScale::Linear || scale == ParamScale::Log));
            CHECK(std::strlen(faceKnobLabel(param)) <= 5);
        }
        for (size_t i = 0; i < entry.params.size(); ++i)
            for (size_t j = i + 1; j < entry.params.size(); ++j)
                CHECK(std::strcmp(faceKnobLabel(entry.params[i]), faceKnobLabel(entry.params[j])) != 0);
    }
    CHECK(faceParams("no-such-block") == nullptr);
    CHECK(std::strcmp(faceKnobLabel("Damping"), "Damp") == 0);
    CHECK(std::strcmp(faceKnobLabel("Mix"), "Mix") == 0);
}

namespace {

// A pedal of the lineup (render_lineup.py) or an alien one (render_alien.py; owner, 2026-12-10): rendered alike
bool lineupLike(const std::string& id)
{
    return id.starts_with("rpedal-") || id.starts_with("apedal-") || id.starts_with("pedal-");
}

// Those in resources/pedals/
int lineupPedals()
{
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(XYTHOS_PEDAL_IMAGES))
        count += entry.path().extension() == ".webp" && lineupLike(entry.path().stem().string());
    return count;
}

} // namespace

TEST_CASE("every rendered amp head has five knobs for the NAM tone controls, a switch, and its pointer and lamp")
{
    const std::filesystem::path images = XYTHOS_AMP_IMAGES;
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(images))
    {
        if (entry.path().extension() != ".webp")
            continue;
        const std::string id = entry.path().stem().string();
        if (!id.starts_with("darksun-") && !id.starts_with("dscombo-") && !id.starts_with("dsstack-")
            && !id.starts_with("head-") && !id.starts_with("combo-") && !id.starts_with("hstack-")
            && !id.starts_with("amp-") && !id.starts_with("acombo-") && !id.starts_with("stack-"))
            continue;
        CAPTURE(id);
        ++count;
        const PedalFace* face = ampHeadFace(id.c_str());
        REQUIRE(face != nullptr);
        REQUIRE(face->knobs.size() == 5);
        const char* const names[] = { "Input", "Bass", "Middle", "Treble", "Output" };
        for (size_t i = 0; i < 5; ++i)
        {
            CHECK(std::string(face->knobs[i].param) == names[i]);
            CHECK(face->knobs[i].radius > 0.0f);
            if (i > 0)
            {
                CHECK(face->knobs[i].x - face->knobs[i - 1].x > face->knobs[i].radius * 2.0f);
                CHECK(face->knobs[i].y == doctest::Approx(face->knobs[0].y));
            }
        }
        CHECK(face->leds.empty()); // the lamp is the render's
        const FaceSwitch& sw = face->footswitch;
        CHECK(sw.radius > 0.0f);
        CHECK(sw.x > face->knobs[4].x + face->knobs[4].radius + sw.radius);
        CHECK(sw.x + sw.radius <= 1.0f);
        const AmpSprites* sprites = ampSprites(id.c_str());
        REQUIRE(sprites != nullptr);
        CHECK(sprites->pointerHalf > face->knobs[0].radius);
        CHECK(sprites->onX >= 0.0f);
        CHECK(sprites->onY >= 0.0f);
        CHECK(sprites->onX + sprites->onW <= 1.0f);
        CHECK(sprites->onY + sprites->onH <= 1.0f);
        CHECK(sprites->onX < sw.x);
        CHECK(sprites->onX + sprites->onW > sw.x); // the switch is in the patch, so it flips
        CHECK(std::filesystem::exists(images / "parts" / (id + "-pointer.webp")));
        CHECK(std::filesystem::exists(images / "parts" / (id + "-on.webp")));
        CHECK(std::filesystem::exists(images / "thumbs" / (id + ".webp")));
    }
    CHECK(count == static_cast<int>(renderedAmpFaces().size()));
    CHECK(count + static_cast<int>(renderedPedalFaces().size()) == static_cast<int>(allAmpSprites().size()));
}

TEST_CASE("every rendered pedal has knobs that turn any block's controls, a footswitch, its pointer, LED and name")
{
    const std::filesystem::path images = XYTHOS_PEDAL_IMAGES;
    const std::filesystem::path parts = std::filesystem::path(XYTHOS_AMP_IMAGES) / "parts";
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(images))
    {
        if (entry.path().extension() != ".webp")
            continue;
        const std::string id = entry.path().stem().string();
        if (!id.starts_with("dspedal-"))
            continue; // the lineup's: below
        CAPTURE(id);
        ++count;
        const PedalFace* face = genericPedalFace(id.c_str());
        REQUIRE(face != nullptr);
        REQUIRE(face->knobs.size() >= 2);
        REQUIRE(face->knobs.size() <= 3);
        for (size_t i = 0; i < face->knobs.size(); ++i)
        {
            CHECK(std::string(face->knobs[i].param).empty()); // whatever the block's face knobs are
            CHECK(face->knobs[i].radius > 0.0f);
            if (i > 0)
                CHECK(face->knobs[i].x - face->knobs[i - 1].x > face->knobs[i].radius * 2.0f);
        }
        CHECK(face->leds.empty()); // the LED is the render's
        const FaceSwitch& sw = face->footswitch;
        CHECK(sw.radius > 0.0f);
        CHECK(sw.y > face->knobs[0].y);
        const AmpSprites* sprites = ampSprites(id.c_str());
        REQUIRE(sprites != nullptr);
        CHECK(sprites->pointerHalf > face->knobs[0].radius);
        CHECK(sprites->onY > face->knobs[0].y);       // the LED below the knobs
        CHECK(sprites->onY + sprites->onH < sw.y);    // and above the footswitch
        CHECK(sprites->nameH > 0.0f);                 // the block's name printed between them
        CHECK(sprites->nameY > sprites->onY);
        CHECK(sprites->nameY + sprites->nameH < sw.y - sw.radius);
        CHECK(sprites->nameX >= 0.0f);
        CHECK(sprites->nameX + sprites->nameW <= 1.0f);
        CHECK(std::filesystem::exists(parts / (id + "-pointer.webp")));
        CHECK(std::filesystem::exists(parts / (id + "-on.webp")));
        CHECK(std::filesystem::exists(images / "thumbs" / (id + ".webp")));
    }
    CHECK(count + lineupPedals() == static_cast<int>(renderedPedalFaces().size()));
}

TEST_CASE("every pedal of the lineup, and every alien one, has its knobs, a footswitch, its LED and name, apart")
{
    const std::filesystem::path images = XYTHOS_PEDAL_IMAGES;
    const std::filesystem::path parts = std::filesystem::path(XYTHOS_AMP_IMAGES) / "parts";
    for (const auto& entry : std::filesystem::directory_iterator(images))
    {
        const std::string id = entry.path().stem().string();
        if (entry.path().extension() != ".webp" || !lineupLike(id))
            continue;
        CAPTURE(id);
        // its shape, from the thumbnail: the faces' y are fractions of the height, the radii of the width
        std::ifstream file(images / "thumbs" / (id + ".webp"), std::ios::binary);
        const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        RgbaImage thumb;
        REQUIRE(decodeWebp(bytes.data(), bytes.size(), thumb));
        const float aspect = static_cast<float>(thumb.height) / static_cast<float>(thumb.width);
        const PedalFace* face = genericPedalFace(id.c_str());
        REQUIRE(face != nullptr);
        REQUIRE(face->knobs.size() <= 6); // a rocker (the wah, the volume pedal) has none
        const bool rocker = face->knobs.empty();
        const FaceSwitch& sw = face->footswitch;
        // circles in units of the width: the knobs and the footswitch never overlap
        struct Circle { float x, y, r; };
        std::vector<Circle> circles;
        for (const FaceKnob& knob : face->knobs)
        {
            CHECK(std::string(knob.param).empty());
            CHECK(knob.radius > 0.0f);
            circles.push_back({ knob.x, knob.y * aspect, knob.radius });
        }
        circles.push_back({ sw.x, sw.y * aspect, sw.radius });
        for (const Circle& c : circles)
        {
            CHECK(c.x - c.r >= 0.0f);
            CHECK(c.x + c.r <= 1.0f);
            CHECK(c.y - c.r >= 0.0f);
            CHECK(c.y + c.r <= aspect);
        }
        for (size_t i = 0; i < circles.size(); ++i)
            for (size_t j = i + 1; j < circles.size(); ++j)
                CHECK(std::hypot(circles[i].x - circles[j].x, circles[i].y - circles[j].y)
                      > circles[i].r + circles[j].r);
        const AmpSprites* sprites = ampSprites(id.c_str());
        REQUIRE(sprites != nullptr);
        if (!rocker)
            CHECK(sprites->pointerHalf > face->knobs[0].radius);
        CHECK(sprites->onX >= 0.0f);
        CHECK(sprites->onY >= 0.0f);
        CHECK(sprites->onX + sprites->onW <= 1.0f);
        CHECK(sprites->onY + sprites->onH <= 1.0f);
        // its LED's glow (a rocker has no LED: just the treadle; owner, 2026-12-10)
        if (sprites->led != 0) // rendered with its layers (2026-12-10)
        {
            CHECK((sprites->onW > 0.0f) == std::filesystem::exists(parts / (id + "-glow.webp")));
            CHECK((sprites->onW > 0.0f) != rocker);
        }
        else
            CHECK(std::filesystem::exists(parts / (id + "-on.webp")));
        if (!rocker)
            CHECK(std::filesystem::exists(parts / (id + "-pointer.webp")));
        // the block's name, printed by the plugin, on none of them (a rocker's has none)
        if (rocker)
            continue;
        REQUIRE(sprites->nameH > 0.0f);
        CHECK(sprites->nameX >= 0.0f);
        CHECK(sprites->nameX + sprites->nameW <= 1.0f);
        for (const Circle& c : circles)
        {
            const float nx = std::clamp(c.x, sprites->nameX, sprites->nameX + sprites->nameW);
            const float ny = std::clamp(c.y, sprites->nameY * aspect, (sprites->nameY + sprites->nameH) * aspect);
            CHECK(std::hypot(c.x - nx, c.y - ny) >= c.r * 0.9f);
        }
    }
}

TEST_CASE("each pedal block type has a rendered pedal of its own, or none yet")
{
    std::vector<std::string> seen;
    for (const BlockDescriptor* type : BlockRegistry::builtin().types())
    {
        const char* id = renderedTypePedal(type->typeId);
        if (id == nullptr)
            continue;
        CAPTURE(type->typeId);
        CHECK(isTypePedalImage(id));
        CHECK(genericPedalFace(id) != nullptr);
        CHECK(std::find(seen.begin(), seen.end(), id) == seen.end()); // its own
        seen.emplace_back(id);
    }
}

TEST_CASE("each pedal block type has an alien pedal of its own, or none yet")
{
    std::vector<std::string> seen;
    int count = 0;
    for (const BlockDescriptor* type : BlockRegistry::builtin().types())
    {
        const char* id = alienTypePedal(type->typeId);
        if (id == nullptr)
            continue;
        CAPTURE(type->typeId);
        ++count;
        CHECK(std::string(id).starts_with("apedal-"));
        CHECK(isTypePedalImage(id));
        CHECK(genericPedalFace(id) != nullptr);
        CHECK(std::filesystem::exists(std::filesystem::path(XYTHOS_PEDAL_IMAGES) / (std::string(id) + ".webp")));
        CHECK(std::find(seen.begin(), seen.end(), id) == seen.end()); // its own
        seen.emplace_back(id);
    }
    CHECK(count >= 100);
}
