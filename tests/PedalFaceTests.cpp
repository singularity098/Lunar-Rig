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

using namespace lunarrig;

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
            CHECK((scale == ParamScale::Linear || scale == ParamScale::Log || scale == ParamScale::Stepped));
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

// A pedal (tools/blender/decal_pedals.py; owner, 2026-12-22)
bool lineupLike(const std::string& id)
{
    return id.starts_with("apedal-") || id.starts_with("pedal-");
}

// Those in resources/pedals/
int lineupPedals()
{
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(LUNAR_RIG_PEDAL_IMAGES))
        count += entry.path().extension() == ".webp" && lineupLike(entry.path().stem().string());
    return count;
}

} // namespace

TEST_CASE("every amp image has five knobs for the NAM tone controls, a switch, a channel LED, and what lights")
{
    const std::filesystem::path images = LUNAR_RIG_AMP_IMAGES;
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(images))
    {
        if (entry.path().extension() != ".webp")
            continue;
        const std::string id = entry.path().stem().string();
        CAPTURE(id);
        ++count;
        const PedalFace* face = ampHeadFace(id.c_str());
        REQUIRE(face != nullptr);
        REQUIRE(face->knobs.size() == 5);
        std::ifstream file(images / "thumbs" / (id + ".webp"), std::ios::binary);
        const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        RgbaImage thumb;
        REQUIRE(decodeWebp(bytes.data(), bytes.size(), thumb));
        const float aspect = static_cast<float>(thumb.height) / static_cast<float>(thumb.width);
        // the knobs and the power switch in the image, apart (the radii are fractions of the width)
        const char* const names[] = { "Input", "Bass", "Middle", "Treble", "Output" };
        struct Circle { float x, y, r; };
        std::vector<Circle> circles;
        for (size_t i = 0; i < 5; ++i)
        {
            CHECK(std::string(face->knobs[i].param) == names[i]);
            circles.push_back({ face->knobs[i].x, face->knobs[i].y * aspect, face->knobs[i].radius });
        }
        circles.push_back({ face->footswitch.x, face->footswitch.y * aspect, face->footswitch.radius });
        for (size_t i = 0; i < circles.size(); ++i)
        {
            const Circle& c = circles[i];
            CHECK(c.r > 0.0f);
            CHECK(c.x - c.r >= 0.0f);
            CHECK(c.x + c.r <= 1.0f);
            CHECK(c.y - c.r >= 0.0f);
            CHECK(c.y + c.r <= aspect);
            for (size_t j = i + 1; j < circles.size(); ++j)
                CHECK(std::hypot(c.x - circles[j].x, c.y - circles[j].y) > c.r + circles[j].r);
        }
        const AmpSprites* sprites = ampSprites(id.c_str());
        REQUIRE(sprites != nullptr);
        // a combo with its controls on top, facing up, shows no pointers or dots (owner, 2026-12-23)
        const bool up = sprites->pointerHalf == 0.0f;
        if (up)
        {
            CHECK((id.starts_with("lcombo-") || id.starts_with("ltwin-")));
            CHECK(sprites->dots == 0.0f);
        }
        else
        {
            CHECK(sprites->pointerHalf > face->knobs[0].radius);
            CHECK(sprites->dots > face->knobs[0].radius);
        }
        CHECK(sprites->onX >= 0.0f);
        CHECK(sprites->onY >= 0.0f);
        CHECK(sprites->onX + sprites->onW <= 1.0f);
        CHECK(sprites->onY + sprites->onH <= 1.0f);
        CHECK(sprites->led != 0u);
        CHECK(sprites->accent != 0u);
        CHECK(sprites->nameH == 0.0f);
        const auto part = [&](const char* name) { return std::filesystem::exists(images / "parts" / (id + name)); };
        CHECK(part("-pointer.webp") == !up);
        CHECK(part("-glow.webp"));
        CHECK(part("-lights.webp"));
        CHECK(std::filesystem::exists(images / "parts" / "thumbs" / (id + "-lights.webp")));
    }
    CHECK(count == static_cast<int>(renderedAmpFaces().size()));
    CHECK(count + static_cast<int>(renderedPedalFaces().size()) == static_cast<int>(allAmpSprites().size()));
}

TEST_CASE("every cabinet has a colour for its covering in Light")
{
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(LUNAR_RIG_CAB_IMAGES))
        if (entry.path().extension() == ".webp")
        {
            CAPTURE(entry.path().stem().string());
            CHECK(cabColour(entry.path().stem().string().c_str()) != 0u);
            ++count;
        }
    CHECK(count >= 40);
}

TEST_CASE("every built-in pedal image has a face, and every face an image")
{
    CHECK(lineupPedals() == static_cast<int>(renderedPedalFaces().size()));
}

TEST_CASE("every pedal has its knobs, a footswitch, its LED and name, apart")
{
    const std::filesystem::path images = LUNAR_RIG_PEDAL_IMAGES;
    const std::filesystem::path parts = std::filesystem::path(LUNAR_RIG_AMP_IMAGES) / "parts";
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
        REQUIRE(face->knobs.size() <= 9); // a DI box up to nine (owner, 2026-12-11); a rocker (the wah, the volume pedal) none
        const bool rocker = face->knobs.empty() && face->sliders.empty();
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
        // a slider pedal (the EQs; owner, 2026-12-11): sliders instead of knobs, in a row, apart, inside the pedal and
        // clear of the footswitch and the name
        CHECK((face->knobs.empty() || face->sliders.empty()));
        struct Box { float x0, y0, x1, y1; };
        std::vector<Box> tracks;
        for (size_t k = 0; k < face->sliders.size(); ++k)
        {
            const FaceSlider& slider = face->sliders[k];
            CHECK(std::string(slider.param).empty());
            CHECK(slider.width > 0.0f);
            CHECK(slider.top < slider.bottom);
            const float h = slider.width * 0.35f; // the cap's half height, in units of the width
            tracks.push_back({ slider.x - slider.width / 2, slider.top * aspect - h, slider.x + slider.width / 2,
                               slider.bottom * aspect + h });
            if (k > 0)
                CHECK(slider.x - face->sliders[k - 1].x > slider.width);
        }
        for (const Box& b : tracks)
        {
            CHECK(b.x0 >= 0.0f);
            CHECK(b.x1 <= 1.0f);
            CHECK(b.y0 >= 0.0f);
            CHECK(b.y1 <= aspect);
            const float nx = std::clamp(sw.x, b.x0, b.x1), ny = std::clamp(sw.y * aspect, b.y0, b.y1);
            CHECK(std::hypot(sw.x - nx, sw.y * aspect - ny) > sw.radius);
        }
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
        if (!face->knobs.empty())
            CHECK(sprites->pointerHalf > face->knobs[0].radius);
        if (!face->sliders.empty())
            CHECK(sprites->pointerHalf > face->sliders[0].width / 2); // the cap's square holds the cap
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
        if (std::filesystem::exists(parts / (id + "-lights.webp"))) // tinted with the LED's colour, drawn with its glow
        {
            CHECK(sprites->led != 0);
            CHECK(std::filesystem::exists(parts / "thumbs" / (id + "-lights.webp"))); // for the tiles and lists
        }
        if (sprites->dots > 0.0f && !face->knobs.empty()) // the dots clear the knob and the next one's dots
        {
            CHECK(sprites->dots > face->knobs[0].radius);
            const float reach = sprites->dots / face->knobs[0].radius; // knobs may differ in size on one pedal
            for (size_t k = 0; k < circles.size() - 1; ++k)
                for (size_t j = k + 1; j < circles.size() - 1; ++j) // the last is the footswitch
                    CHECK(std::hypot(circles[k].x - circles[j].x, circles[k].y - circles[j].y)
                          > (circles[k].r + circles[j].r) * reach);
        }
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
        for (const FaceSlider& slider : face->sliders) // the names under the tracks (drawFaceSliders(): centred 1.16
                                                       // cap widths below, about 0.45 high) clear the block's name
            if (slider.x + slider.width > sprites->nameX && slider.x - slider.width < sprites->nameX + sprites->nameW)
                CHECK(slider.bottom * aspect + slider.width * 1.4f < sprites->nameY * aspect);
    }
}

TEST_CASE("each pedal block type has a pedal of its own, or none yet")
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
        CHECK(std::filesystem::exists(std::filesystem::path(LUNAR_RIG_PEDAL_IMAGES) / (std::string(id) + ".webp")));
        CHECK(std::find(seen.begin(), seen.end(), id) == seen.end()); // its own
        seen.emplace_back(id);
    }
    CHECK(count >= 100);
}
