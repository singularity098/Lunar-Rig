// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// What TONE3000 sends back (src/state/Tone3000.hpp): the API's JSON (users, tones, models, lists, tokens, errors), the
// browser's redirect to the loopback server, and the origin a block keeps in its config (presets from anyone): never
// crash, links stay http(s) (downloads https only), file names stay plain names inside the models folder, and what's
// stored survives a round trip.

#include "FuzzTarget.hpp"

#include "state/Paths.hpp"
#include "state/Tone3000.hpp"

#include <nlohmann/json.hpp>

using namespace lunarrig;
using namespace lunarrig::t3k;

namespace {

bool webUrl(const std::string& url)
{
    return url.empty() || url.starts_with("https://") || url.starts_with("http://");
}

// <models folder>/<a model id>/<a plain file name>
bool insideModels(const std::filesystem::path& file)
{
    const std::string name = pathToUtf8(file.filename());
    const std::string id = pathToUtf8(file.parent_path().filename());
    return file.parent_path().parent_path() == modelsDir() && !name.empty() && name != "." && name != ".."
        && name.find_first_of("/\\:") == std::string::npos && !id.empty()
        && id.find_first_not_of("0123456789-") == std::string::npos;
}

void checkTone(const Tone& tone)
{
    FUZZ_CHECK(webUrl(tone.url));
    FUZZ_CHECK(webUrl(tone.user.avatarUrl));
    FUZZ_CHECK(webUrl(tone.user.url));
    for (const std::string& image : tone.images)
        FUZZ_CHECK(webUrl(image) && !image.empty());
    (void)gearLabel(tone.gear);
    (void)formatLabel(tone.format);
    (void)licenseLabel(tone.license);
    for (const std::string& architecture : architecturesOf(tone))
        (void)architectureLabel(architecture);
    (void)defaultArchitecture(tone);
}

void checkModel(const Model& model, const std::string& format)
{
    FUZZ_CHECK(model.modelUrl.empty() || model.modelUrl.starts_with("https://"));
    FUZZ_CHECK(insideModels(modelFile(model, format)));
}

} // namespace

LUNAR_RIG_FUZZ_TARGET(tone3000)
{
    fuzz::scratchDir();
    const std::string_view text(reinterpret_cast<const char*>(data), size);

    if (const std::optional<User> user = parseUser(text))
    {
        FUZZ_CHECK(webUrl(user->avatarUrl));
        FUZZ_CHECK(webUrl(user->url));
    }
    if (const std::optional<Tone> tone = parseTone(text))
        checkTone(*tone);
    if (const std::optional<Page<Tone>> tones = parseTones(text))
        for (const Tone& tone : tones->items)
            checkTone(tone);
    if (const std::optional<Model> model = parseModel(text))
    {
        checkModel(*model, "nam");
        checkModel(*model, "ir");
    }
    if (const std::optional<Page<Model>> models = parseModels(text))
        for (const Model& model : models->items)
            checkModel(model, "nam");

    if (const std::optional<Tokens> tokens = parseTokenResponse(text, 1767225600))
        FUZZ_CHECK(Tokens::fromJson(tokens->toJson()) == tokens);
    if (const std::optional<Tokens> tokens = Tokens::fromJson(text))
        FUZZ_CHECK(Tokens::fromJson(tokens->toJson()) == tokens);
    (void)parseOAuthError(text);

    (void)parseCallback(text);
    (void)parseQuery(text);
    (void)urlEncode(urlDecode(text));

    const std::string name = plainFileName(text);
    FUZZ_CHECK(!name.empty());
    FUZZ_CHECK(name.find_first_of("/\\:") == std::string::npos && name != "." && name != "..");
    FUZZ_CHECK(insideModels(toneImageFile(static_cast<int64_t>(size), text)));

    // a block's origin, as a preset or project brings it
    const nlohmann::json config = nlohmann::json::parse(text, nullptr, false);
    if (const std::optional<BlockOrigin> origin = blockOrigin(config.is_object() ? config : nlohmann::json::object()))
    {
        FUZZ_CHECK(webUrl(origin->url) && webUrl(origin->imageUrl) && webUrl(origin->avatarUrl));
        const nlohmann::json stored = origin->toJson();
        const std::optional<BlockOrigin> again = BlockOrigin::fromJson(stored);
        FUZZ_CHECK(again && again->toJson() == stored);
        FUZZ_CHECK(insideModels(toneImageFile(origin->modelId, origin->imageUrl)));
    }
    if (const std::optional<BlockOrigin> origin = BlockOrigin::fromJson(config))
        FUZZ_CHECK(BlockOrigin::fromJson(origin->toJson()).has_value());
    return 0;
}
