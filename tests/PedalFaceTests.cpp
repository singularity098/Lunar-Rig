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

namespace {

// New pedals whose photo the owner hasn't rendered yet (their prompts are in docs/PedalImagePrompts.md). Take a pedal
// off this list when its photo and face are added.
bool awaitingPhoto(const std::string& typeId)
{
    static const std::vector<std::string> kAwaiting = { "theremin", "synclead", "pdsynth",         "wavetable",
                                                        "subbass",  "laser",    "drone",           "harmonicpainter",
                                                        "laserwhammy",  "sampler" };
    for (const std::string& id : kAwaiting)
        if (typeId == id)
            return true;
    return false;
}

} // namespace

TEST_CASE("pedal face knobs turn real knob parameters, inside their image, with short names")
{
    for (const PedalFace& face : pedalFaces())
    {
        CAPTURE(std::string(face.typeId));
        const BlockDescriptor* type = BlockRegistry::builtin().find(face.typeId);
        REQUIRE(type != nullptr);
        CHECK(pedalFace(face.typeId) == &face);
        REQUIRE(!face.knobs.empty());
        CHECK(face.knobs.size() <= 3);
        for (const FaceKnob& knob : face.knobs)
        {
            CAPTURE(std::string(knob.param));
            int found = -1;
            for (int p = 0; p < type->numParams; ++p)
                if (std::strcmp(type->params[p].name, knob.param) == 0)
                    found = p;
            REQUIRE(found >= 0);
            const ParamScale scale = type->params[found].scale;
            CHECK((scale == ParamScale::Linear || scale == ParamScale::Log));
            CHECK(knob.radius > 0.0f);
            CHECK(knob.x - knob.radius >= 0.0f);
            CHECK(knob.x + knob.radius <= 1.0f);
            CHECK(knob.y > 0.0f);
            CHECK(knob.y < 1.0f);
            CHECK(std::strlen(faceKnobLabel(knob.param)) <= 5);
        }
        for (size_t i = 0; i < face.knobs.size(); ++i)
            for (size_t j = i + 1; j < face.knobs.size(); ++j)
                CHECK(std::strcmp(faceKnobLabel(face.knobs[i].param), faceKnobLabel(face.knobs[j].param)) != 0);
    }
    CHECK(pedalFace("no-such-block") == nullptr);
    CHECK(std::strcmp(faceKnobLabel("Damping"), "Damp") == 0);
    CHECK(std::strcmp(faceKnobLabel("Mix"), "Mix") == 0);
}

TEST_CASE("pedal face LEDs sit inside their image")
{
    for (const PedalFace& face : pedalFaces())
    {
        CAPTURE(std::string(face.typeId));
        for (const FaceLed& led : face.leds)
        {
            CHECK(led.radius > 0.0f);
            CHECK(led.x - led.radius >= 0.0f);
            CHECK(led.x + led.radius <= 1.0f);
            CHECK(led.y > 0.0f);
            CHECK(led.y < 1.0f);
        }
    }
}

TEST_CASE("every pedal has an image with its knobs, power LED and footswitch")
{
    const std::filesystem::path images = XYTHOS_BLOCK_IMAGES;
    for (const BlockDescriptor* type : BlockRegistry::builtin().types())
    {
        const std::string typeId = type->typeId;
        CAPTURE(typeId);
        if (typeId == "nam" || typeId == "ir")
            continue; // these get a look per file (FileLooks.cpp)
        if (awaitingPhoto(typeId))
        {
            // drawn with the placeholder art until the owner sends its render (docs/PedalImagePrompts.md)
            CHECK_FALSE(std::filesystem::exists(images / (typeId + ".webp")));
            CHECK(pedalFace(type->typeId) == nullptr);
            continue;
        }
        CHECK(std::filesystem::exists(images / (typeId + ".webp")));
        CHECK(std::filesystem::exists(images / "thumbs" / (typeId + ".webp")));
        const PedalFace* face = pedalFace(type->typeId);
        REQUIRE(face != nullptr);
        CHECK(face->leds.size() == 1);
        const FaceSwitch& sw = face->footswitch;
        CHECK(sw.radius > 0.0f);
        CHECK(sw.x - sw.radius >= 0.0f);
        CHECK(sw.x + sw.radius <= 1.0f);
        CHECK(sw.y > 0.0f);
        CHECK(sw.y < 1.0f);

        // nothing on the face overlaps (the images are 1:2, so y distances count twice the x ones)
        const auto apart = [](float x1, float y1, float r1, float x2, float y2, float r2) {
            return std::hypot(x1 - x2, (y1 - y2) * 2.0f) >= r1 + r2;
        };
        for (size_t i = 0; i < face->knobs.size(); ++i)
        {
            const FaceKnob& a = face->knobs[i];
            CAPTURE(std::string(a.param));
            for (size_t j = i + 1; j < face->knobs.size(); ++j)
                CHECK(apart(a.x, a.y, a.radius, face->knobs[j].x, face->knobs[j].y, face->knobs[j].radius));
            CHECK(apart(a.x, a.y, a.radius, sw.x, sw.y, sw.radius));
            for (const FaceLed& led : face->leds)
                CHECK(apart(a.x, a.y, a.radius, led.x, led.y, led.radius));
        }
    }
}

namespace {

// The lineup's pedals (render_lineup.py) in resources/pedals/
int lineupPedals()
{
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(XYTHOS_PEDAL_IMAGES))
        count += entry.path().extension() == ".webp" && entry.path().stem().string().starts_with("rpedal-");
    return count;
}

} // namespace

TEST_CASE("every generic pedal photo has a footswitch and an LED, and no knobs")
{
    const std::filesystem::path images = XYTHOS_PEDAL_IMAGES;
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(images))
    {
        if (entry.path().extension() != ".webp")
            continue;
        const std::string id = entry.path().stem().string();
        if (id.starts_with("dspedal-") || id.starts_with("rpedal-"))
            continue; // the rendered ones: below
        CAPTURE(id);
        ++count;
        const PedalFace* face = genericPedalFace(id.c_str());
        REQUIRE(face != nullptr);
        CHECK(face->knobs.empty()); // the painted knobs aren't any particular controls
        REQUIRE(face->leds.size() == 1);
        const FaceLed& led = face->leds[0];
        const FaceSwitch& sw = face->footswitch;
        CHECK(sw.radius > 0.0f);
        CHECK(sw.x - sw.radius >= 0.0f);
        CHECK(sw.x + sw.radius <= 1.0f);
        CHECK(led.radius > 0.0f);
        CHECK(led.x - led.radius * 1.42f >= 0.0f);
        CHECK(led.x + led.radius * 1.42f <= 1.0f);
        // above the footswitch, not on it (the photos are 823 x 1280)
        CHECK(led.y < sw.y);
        CHECK(std::hypot(led.x - sw.x, (led.y - sw.y) * 1280.0f / 823.0f) >= led.radius + sw.radius);
    }
    CHECK(count == static_cast<int>(genericPedalFaces().size()));
}

TEST_CASE("every amp head photo has five knobs for the NAM tone controls, a power LED and a switch")
{
    const std::filesystem::path images = XYTHOS_AMP_IMAGES;
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(images))
    {
        if (entry.path().extension() != ".webp")
            continue;
        const std::string id = entry.path().stem().string();
        if (!id.starts_with("amp-"))
            continue; // the half stacks: below
        CAPTURE(id);
        ++count;
        const PedalFace* face = ampHeadFace(id.c_str());
        REQUIRE(face != nullptr);
        REQUIRE(face->knobs.size() == 5);
        const char* const names[] = { "Input", "Bass", "Middle", "Treble", "Output" };
        for (size_t i = 0; i < 5; ++i)
        {
            CHECK(std::string(face->knobs[i].param) == names[i]);
            if (i > 0)
                CHECK(face->knobs[i].x > face->knobs[i - 1].x);
        }
        REQUIRE(face->leds.size() == 1);
        const FaceLed& led = face->leds[0];
        const FaceSwitch& sw = face->footswitch;
        CHECK(sw.radius > 0.0f);
        CHECK(sw.x + sw.radius <= 1.0f);
        // nothing overlaps (the photos are 1920 x 1088: y in width units is y * 1088 / 1920)
        const auto apart = [](float ax, float ay, float ar, float bx, float by, float br) {
            return std::hypot(ax - bx, (ay - by) * 1088.0f / 1920.0f) >= ar + br;
        };
        CHECK(apart(led.x, led.y, led.radius * 1.42f, sw.x, sw.y, sw.radius * 0.8f));
        for (const FaceKnob& knob : face->knobs)
        {
            CHECK(apart(knob.x, knob.y, knob.radius, led.x, led.y, led.radius * 1.42f));
            CHECK(apart(knob.x, knob.y, knob.radius, sw.x, sw.y, sw.radius));
        }
        for (size_t i = 1; i < face->knobs.size(); ++i)
            CHECK(apart(face->knobs[i].x, face->knobs[i].y, face->knobs[i].radius, face->knobs[i - 1].x,
                        face->knobs[i - 1].y, face->knobs[i - 1].radius));
    }
    CHECK(count == static_cast<int>(ampHeadFaces().size()));
}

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
            && !id.starts_with("head-") && !id.starts_with("combo-") && !id.starts_with("hstack-"))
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

TEST_CASE("every pedal of the lineup has its knobs, a footswitch, its LED and name, inside it and apart")
{
    const std::filesystem::path images = XYTHOS_PEDAL_IMAGES;
    const std::filesystem::path parts = std::filesystem::path(XYTHOS_AMP_IMAGES) / "parts";
    for (const auto& entry : std::filesystem::directory_iterator(images))
    {
        const std::string id = entry.path().stem().string();
        if (entry.path().extension() != ".webp" || !id.starts_with("rpedal-"))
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

TEST_CASE("every half stack photo's head has five knobs for the NAM tone controls, a power LED and a switch")
{
    const std::filesystem::path images = XYTHOS_AMP_IMAGES;
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(images))
    {
        if (entry.path().extension() != ".webp")
            continue;
        const std::string id = entry.path().stem().string();
        if (!id.starts_with("stack-"))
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
            if (i > 0)
                CHECK(face->knobs[i].x > face->knobs[i - 1].x);
        }
        REQUIRE(face->leds.size() == 1);
        const FaceLed& led = face->leds[0];
        const FaceSwitch& sw = face->footswitch;
        CHECK(sw.radius > 0.0f);
        CHECK(sw.x + sw.radius <= 1.0f);
        CHECK(led.x < sw.x); // left of the switch
        // nothing overlaps (the photos are 823 x 1280: y in width units is y * 1280 / 823)
        const auto apart = [](float ax, float ay, float ar, float bx, float by, float br) {
            return std::hypot(ax - bx, (ay - by) * 1280.0f / 823.0f) >= ar + br;
        };
        CHECK(apart(led.x, led.y, led.radius * 1.42f, sw.x, sw.y, sw.radius * 0.8f));
        for (const FaceKnob& knob : face->knobs)
        {
            CHECK(knob.x - knob.radius >= 0.0f);
            CHECK(apart(knob.x, knob.y, knob.radius, led.x, led.y, led.radius * 1.42f));
            CHECK(apart(knob.x, knob.y, knob.radius, sw.x, sw.y, sw.radius));
        }
        for (size_t i = 1; i < face->knobs.size(); ++i)
            CHECK(apart(face->knobs[i].x, face->knobs[i].y, face->knobs[i].radius, face->knobs[i - 1].x,
                        face->knobs[i - 1].y, face->knobs[i - 1].radius));
    }
    CHECK(count >= 34);
    CHECK(count == static_cast<int>(halfStackFaces().size()));
}
