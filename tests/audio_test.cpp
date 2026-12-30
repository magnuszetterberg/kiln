#include "kiln/audio/audio.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

#include "kiln/audio/effects.h"
#include "kiln/audio/mixer.h"
#include "kiln/core/text.h"
#include "kiln/scene/project.h"
#include "kiln/sim/simulation.h"
#include "temp_folder.h"

namespace {

const std::filesystem::path kData = KILN_TEST_DATA;

// The value of a stereo sine wave at a frame.
float tone(size_t frame, float volume = 0.5f) {
    const double angle = 2.0 * std::numbers::pi * 480.0 * static_cast<double>(frame);
    return volume * static_cast<float>(std::sin(angle / kiln::kSampleRate));
}

std::vector<float> tone_samples(double seconds, float volume = 0.5f) {
    std::vector<float> samples;
    for (size_t i = 0; i < static_cast<size_t>(seconds * kiln::kSampleRate); ++i) {
        samples.insert(samples.end(), 2, tone(i, volume));
    }
    return samples;
}

float peak(const std::vector<float>& samples, size_t side, size_t from = 0) {
    float highest = 0.0f;
    for (size_t i = from * 2 + side; i < samples.size(); i += 2) {
        highest = std::max(highest, std::abs(samples[i]));
    }
    return highest;
}

// A game with one 1 second tone in beep.wav, whose script and entities are given.
struct Game {
    explicit Game(const std::string& script, const std::string& entities = "") {
        REQUIRE_FALSE(kiln::write_wav(folder.path / "beep.wav", tone_samples(1.0)).has_value());
        REQUIRE_FALSE(kiln::write_file(folder.path / "a.lua", script).has_value());
        const std::string scene =
            R"({"entities": {"listener": {"transform": {}, "audio_listener": {}},
                "game": {"transform": {}, "script": {"source": "a.lua"}})" +
            entities + "}}";
        REQUIRE_FALSE(kiln::write_file(folder.path / "a.scene.json", scene).has_value());
        auto world = kiln::load_scene(folder.path, folder.path / "a.scene.json", errors);
        for (const kiln::Error& error : errors) FAIL(error.message);
        kiln::ProjectSettings settings;
        settings.audio_groups = {{"music", 0.5f}};
        simulation = std::make_unique<kiln::Simulation>(std::move(world), folder.path, settings, 1);
    }

    // Returns what was heard.
    std::vector<float> run(int ticks) {
        std::vector<float> samples(static_cast<size_t>(ticks) * 800 * 2);
        for (int i = 0; i < ticks; ++i) {
            simulation->step(errors);
            mixer.sync(simulation->audio());
            mixer.mix(samples.data() + static_cast<size_t>(i) * 1600, 800);
        }
        return samples;
    }
    const std::vector<kiln::Sound>& sounds() { return simulation->audio().sounds(); }

    TempFolder folder;
    std::unique_ptr<kiln::Simulation> simulation;
    kiln::Mixer mixer;
    kiln::Errors errors;
};

std::string source(const std::string& fields, const std::string& position = "0, 0, 0") {
    return R"(, "s": {"transform": {"position": [)" + position +
           R"(]}, "audio_source": {"clip": "beep.wav")" + fields + "}}";
}

}  // namespace

TEST_CASE("every sound format is read") {
    for (const std::string name : {"tone.ogg", "tone.mp3", "tone.flac"}) {
        CAPTURE(name);
        const auto clip = kiln::load_clip(kData / name);
        REQUIRE_MESSAGE(clip.ok(), clip.error().message);
        CHECK(clip.value()->channels == 1);
        CHECK(clip.value()->seconds() == doctest::Approx(0.5).epsilon(0.12));
        // A 440 Hz tone crosses zero 880 times per second.
        int crossings = 0;
        const std::vector<float>& samples = clip.value()->samples;
        for (size_t i = 6001; i < 18000; ++i) crossings += (samples[i] < 0) != (samples[i - 1] < 0);
        CHECK(crossings == doctest::Approx(220).epsilon(0.02));
    }
}

TEST_CASE("long clips are decoded while they play") {
    const auto loaded = kiln::load_clip(kData / "long.mp3");
    REQUIRE(loaded.ok());
    const kiln::Clip& clip = *loaded.value();
    CHECK(clip.samples.empty());
    CHECK(clip.seconds() == doctest::Approx(12.0).epsilon(0.01));
    kiln::ClipReader reader(loaded.value());
    std::vector<float> samples(kiln::kSampleRate);
    CHECK(reader.read(samples.data(), samples.size()) == samples.size());
    CHECK(*std::max_element(samples.begin(), samples.end()) > 0.05f);
    reader.seek(clip.frames - 1000);
    CHECK(reader.read(samples.data(), samples.size()) <= 1010);  // converting the rate can round up
}

TEST_CASE("files that are not sounds are rejected") {
    const TempFolder folder;
    REQUIRE_FALSE(kiln::write_file(folder.path / "a.wav", "not a sound").has_value());
    const auto clip = kiln::load_clip(folder.path / "a.wav");
    REQUIRE_FALSE(clip.ok());
    CHECK(clip.error().file.ends_with("a.wav"));
    REQUIRE_FALSE(kiln::write_wav(folder.path / "b.wav", {}).has_value());
    CHECK_FALSE(kiln::load_clip(folder.path / "b.wav").ok());
}

TEST_CASE("a source plays its clip once, from the first sample to the last") {
    Game game("", source(""));
    const std::vector<float> heard = game.run(70);
    CHECK(game.errors.empty());
    for (size_t i = 0; i < 48000; i += 7) {
        REQUIRE(heard[i * 2] == doctest::Approx(tone(i)).epsilon(0.001).scale(1.0));
        REQUIRE(heard[i * 2 + 1] == heard[i * 2]);
    }
    CHECK(peak(heard, 0, 48000) == 0.0f);
    CHECK(game.sounds().empty());
}

TEST_CASE("a loop has no gap") {
    Game game("", source(R"(, "loop": true)"));
    const std::vector<float> heard = game.run(150);
    // The clip holds a whole number of waves, so the tone goes on without a step.
    for (size_t i = 0; i < 120000; i += 7) {
        REQUIRE(heard[i * 2] == doctest::Approx(tone(i)).epsilon(0.001).scale(1.0));
    }
    REQUIRE(game.sounds().size() == 1);
    CHECK(game.sounds()[0].time < 1.0);
}

TEST_CASE("a sound goes back to where the game has it after a long picture") {
    // Rises from 0 to 1 over 10 seconds, so that every moment sounds different.
    std::vector<float> ramp;
    for (size_t i = 0; i < 480000; ++i) ramp.insert(ramp.end(), 2, static_cast<float>(i) / 480000);
    for (const std::string loop : {"false", "true"}) {
        Game game("", source(R"(, "loop": )" + loop));
        REQUIRE_FALSE(kiln::write_wav(game.folder.path / "beep.wav", ramp).has_value());
        std::vector<float> heard = game.run(30);
        REQUIRE(heard.back() == doctest::Approx(0.05f).epsilon(0.01));

        // The speakers go on for half a second in which the game stands still.
        std::vector<float> late(48000);
        game.mixer.mix(late.data(), 24000);
        CHECK(late.back() == doctest::Approx(0.1f).epsilon(0.01));
        heard = game.run(30);
        CHECK(game.errors.empty());
        CHECK(heard.back() == doctest::Approx(0.1f).epsilon(0.01));
        // It moved once, and not again.
        CHECK(heard[heard.size() / 2] == doctest::Approx(0.075f).epsilon(0.01));
    }
}

TEST_CASE("a sound does not move while the game catches up a few ticks at a time") {
    Game game("", source(R"(, "loop": true)"));
    std::vector<float> heard = game.run(1);
    for (int i = 0; i < 40; ++i) {
        std::vector<float> samples(3 * 1600);
        for (int tick = 0; tick < 3; ++tick) {
            game.simulation->step(game.errors);
            game.mixer.sync(game.simulation->audio());
        }
        game.mixer.mix(samples.data(), 2400);
        heard.insert(heard.end(), samples.begin(), samples.end());
    }
    for (size_t i = 0; i < heard.size() / 2; i += 7) {
        REQUIRE(heard[i * 2] == doctest::Approx(tone(i)).epsilon(0.001).scale(1.0));
    }
}

TEST_CASE("pitch changes the speed") {
    Game game("", source(R"(, "pitch": 2)"));
    const std::vector<float> heard = game.run(40);
    for (size_t i = 0; i < 23990; i += 7) {
        REQUIRE(heard[i * 2] == doctest::Approx(tone(i * 2)).epsilon(0.001).scale(1.0));
    }
    CHECK(peak(heard, 0, 24000) == 0.0f);
    CHECK(game.sounds().empty());
}

TEST_CASE("spatial sounds come from their side and fade with distance") {
    const auto hear = [](const std::string& position) {
        Game game("", source(R"(, "spatial": true, "max_distance": 100)", position));
        const std::vector<float> heard = game.run(10);
        return glm::vec2(peak(heard, 0), peak(heard, 1));
    };
    const glm::vec2 right = hear("1, 0, 0");
    CHECK(right.y > right.x * 4.0f);
    const glm::vec2 left = hear("-1, 0, 0");
    CHECK(left.x == doctest::Approx(right.y));
    const glm::vec2 front = hear("0, 0, -1");
    CHECK(front.x == doctest::Approx(front.y));
    CHECK(hear("0, 0, -2").x == doctest::Approx(front.x / 2.0f).epsilon(0.01));
    CHECK(hear("0, 0, -100").x == 0.0f);
}

TEST_CASE("moving a sound makes no steps") {
    Game game(R"(function update() local s = world.find("s")
                     s.transform.position = vec3(-s.transform.position.x, 0, 0) end)",
              source(R"(, "spatial": true, "loop": true)", "3, 0, 0"));
    const std::vector<float> heard = game.run(60);
    float steepest = 0.0f;
    for (size_t i = 2; i < heard.size(); ++i) {
        steepest = std::max(steepest, std::abs(heard[i] - heard[i - 2]));
    }
    // The tone itself changes by at most 0.031 per frame.
    CHECK(steepest < 0.032f);
}

TEST_CASE("scripts control sounds") {
    Game game(R"(
        function start() s = world.find("s"); log(audio.playing(s)) end
        function update()
            if time.tick == 0 then audio.play(s) log(audio.playing(s)) end
            if time.tick == 10 then audio.pause(s) log(audio.playing(s)) end
            if time.tick == 20 then audio.resume(s) end
            if time.tick == 30 then audio.fade(s, 0.2, 0.1) end
            if time.tick == 40 then audio.stop(s, 0.1) log(audio.playing(s), audio.playing("beep.wav")) end
            if time.tick == 50 then log(audio.playing("beep.wav")) end
        end)",
              source(R"(, "play_on_start": false)"));
    game.run(11);
    REQUIRE(game.sounds().size() == 1);
    CHECK(game.sounds()[0].paused);
    const double paused_at = game.sounds()[0].time;
    game.run(2);
    const std::vector<float> silence = game.run(5);
    CHECK(peak(silence, 0) == 0.0f);
    CHECK(game.sounds()[0].time == paused_at);
    const std::vector<float> resumed = game.run(12);
    CHECK(peak(resumed, 0, 4000) == doctest::Approx(0.5f).epsilon(0.01));
    const std::vector<float> faded = game.run(10);
    CHECK(peak(faded, 0, 7000) == doctest::Approx(0.1f).epsilon(0.01));
    const std::vector<float> stopped = game.run(12);
    CHECK(peak(stopped, 0) > 0.05f);
    CHECK(peak(stopped, 0, 8000) == 0.0f);
    CHECK(game.sounds().empty());
    for (const kiln::Error& error : game.errors) FAIL_CHECK(error.message);
    CHECK(game.simulation->take_log() ==
          std::vector<std::string>{"false", "true", "false", "false true", "false"});
}

TEST_CASE("groups and the listener change the volume") {
    Game game(R"(function update()
                     if time.tick == 10 then audio.set_group_volume("music", 0.25) end
                     if time.tick == 20 then world.find("listener").audio_listener.volume = 0 end
                 end)",
              source(R"(, "group": "music", "loop": true)"));
    CHECK(peak(game.run(10), 0) == doctest::Approx(0.25f).epsilon(0.01));
    CHECK(peak(game.run(10), 0, 1600) == doctest::Approx(0.125f).epsilon(0.01));
    CHECK(peak(game.run(10), 0, 1600) == 0.0f);
}

TEST_CASE("sounds end with their entity, and one-shots do not need one") {
    Game game(R"(function update()
                     if time.tick == 5 then
                         audio.play_once("beep.wav", {volume = 0.5, position = vec3(2, 0, 0)})
                         world.find("s"):destroy()
                     end
                 end)",
              source(""));
    game.run(6);
    REQUIRE(game.sounds().size() == 1);
    const kiln::Json sound = game.simulation->audio().describe(game.simulation->world())[0];
    CHECK(sound["clip"] == "beep.wav");
    CHECK_FALSE(sound.contains("entity"));
    CHECK(sound["state"] == "playing");
    CHECK(sound["volume"].get<float>() == doctest::Approx(0.25f).epsilon(0.01));
    CHECK(sound["length"] == 1);
    game.run(60);
    CHECK(game.sounds().empty());
}

TEST_CASE("many loud sounds stay within range, and extra ones are dropped") {
    Game game(R"(function start()
                     for i = 1, 200 do audio.play_once("beep.wav", {pitch = 1 + i / 500}) end
                 end)");
    const std::vector<float> heard = game.run(30);
    CHECK(game.sounds().size() == 200);
    CHECK(peak(heard, 0) <= 1.0f);
    CHECK(peak(heard, 0) > 0.5f);
}

TEST_CASE("mistakes with sounds are explained") {
    const auto error_of = [](const std::string& call) {
        Game game("function start() " + call + " end", source(""));
        game.run(1);
        REQUIRE(game.errors.size() == 1);
        return game.errors[0].message;
    };
    CHECK(error_of("audio.play_once('bep.wav')").find("beep.wav") != std::string::npos);
    CHECK(error_of("audio.play_once('beep.wav', {volum = 1})").find("volume") != std::string::npos);
    CHECK(error_of("audio.play_once('beep.wav', {group = 'musik'})").find("music") !=
          std::string::npos);
    CHECK(error_of("audio.play(entity)").find("audio_source") != std::string::npos);
    CHECK(error_of("audio.stop(world.find('s'), -1)").find("negative") != std::string::npos);
    CHECK(error_of("audio.set_group_volume('musik', 1)").find("music") != std::string::npos);
}

namespace {

// How strong a tone is that a sound holds, as its peak. Looks at whole waves only.
float strength(const std::vector<float>& samples, double hertz, size_t from) {
    double sine = 0.0;
    double cosine = 0.0;
    const size_t frames = (samples.size() / 2 - from) / 4800 * 4800;
    for (size_t i = 0; i < frames; ++i) {
        const double angle =
            2.0 * std::numbers::pi * hertz * static_cast<double>(i) / kiln::kSampleRate;
        const double value = static_cast<double>(samples[(from + i) * 2]);
        sine += value * std::sin(angle);
        cosine += value * std::cos(angle);
    }
    return static_cast<float>(2.0 * std::hypot(sine, cosine) / static_cast<double>(frames));
}

float steepest(const std::vector<float>& samples) {
    float most = 0.0f;
    for (size_t i = 2; i < samples.size(); ++i) {
        most = std::max(most, std::abs(samples[i] - samples[i - 2]));
    }
    return most;
}

// The loudness of a part of a sound in decibels.
float decibels(const std::vector<float>& samples, size_t from, size_t to) {
    double energy = 1e-20;
    for (size_t i = from * 2; i < to * 2; ++i) {
        energy += static_cast<double>(samples[i]) * static_cast<double>(samples[i]);
    }
    return static_cast<float>(10.0 * std::log10(energy / static_cast<double>(2 * (to - from))));
}

std::string with_effect(const std::string& effect, const std::string& more = "") {
    return source(R"(, "loop": true)" + more + R"(}, "audio_effect": {)" + effect);
}

}  // namespace

TEST_CASE("an audio effect filters the sound of its entity") {
    const auto hear = [](const std::string& effect) {
        Game game("", with_effect(effect));
        const std::vector<float> heard = game.run(60);
        for (const kiln::Error& error : game.errors) FAIL_CHECK(error.message);
        return strength(heard, 480.0, 4800);
    };
    // At the frequency, half of the power is left. Two octaves on, it is a sixteenth of the size.
    CHECK(hear(R"("low_pass": 480)") == doctest::Approx(0.3536f).epsilon(0.01));
    CHECK(hear(R"("low_pass": 120)") == doctest::Approx(0.5f / 16.0f).epsilon(0.05));
    CHECK(hear(R"("low_pass": 4000)") == doctest::Approx(0.5f).epsilon(0.01));
    CHECK(hear(R"("high_pass": 480)") == doctest::Approx(0.3536f).epsilon(0.01));
    CHECK(hear(R"("high_pass": 1920)") == doctest::Approx(0.5f / 16.0f).epsilon(0.05));
    CHECK(hear(R"("high_pass": 60)") == doctest::Approx(0.5f).epsilon(0.01));
}

TEST_CASE("an audio effect that changes nothing leaves every sample as it is") {
    Game with("", with_effect(""));
    Game without("", source(R"(, "loop": true)"));
    CHECK(with.run(30) == without.run(30));
}

TEST_CASE("scripts change audio effects without a click") {
    for (const std::string change :
         {"low_pass = 300", "high_pass = 2000", "distortion = 0.02", "reverb = 0.2"}) {
        CAPTURE(change);
        const std::string field = change.substr(0, change.find(' '));
        const std::string neutral = field == "low_pass" ? "20000" : "0";
        Game game("function update() local e = world.find('s').audio_effect\n" +
                      std::string("if time.tick == 20 then e.") + change + " end\n" +
                      "if time.tick == 60 then e." + field + " = " + neutral + " end end",
                  with_effect(""));
        const std::vector<float> before = game.run(20);
        const std::vector<float> during = game.run(40);
        const std::vector<float> after = game.run(200);
        for (const kiln::Error& error : game.errors) FAIL_CHECK(error.message);
        CHECK(during != before);
        // The tone itself changes by at most 0.031 per frame, and the room adds a fifth to it.
        CHECK(steepest(during) < 0.045f);
        CHECK(steepest(after) < 0.045f);
        // Then it is the plain tone again.
        for (size_t i = after.size() / 2 - 4800; i < after.size() / 2; i += 7) {
            REQUIRE(after[i * 2] == doctest::Approx(tone(i + 48000)).epsilon(0.001).scale(1.0));
        }
    }
}

TEST_CASE("distortion adds high notes, and does not depend on the distance") {
    const auto hear = [](const std::string& effect, const std::string& position) {
        Game game("", source(R"(, "loop": true, "spatial": true, "max_distance": 1000},
                              "audio_effect": {)" +
                                 effect,
                             position));
        return game.run(30);
    };
    const std::vector<float> clean = hear("", "0, 0, -1");
    const std::vector<float> near = hear(R"("distortion": 0.5)", "0, 0, -1");
    const std::vector<float> far = hear(R"("distortion": 0.5)", "0, 0, -8");
    CHECK(strength(clean, 1440.0, 4800) < 0.001f);
    const float added = strength(near, 1440.0, 4800) / strength(near, 480.0, 4800);
    CHECK(added > 0.15f);
    CHECK(strength(far, 1440.0, 4800) / strength(far, 480.0, 4800) ==
          doctest::Approx(added).epsilon(0.01));
    CHECK(peak(near, 0) == doctest::Approx(peak(clean, 0)).epsilon(0.02));
}

TEST_CASE("audio effects apply to a group or to everything") {
    const std::string sound = source(R"(, "loop": true, "group": "music")");
    const auto hear = [&](const std::string& effect, const std::string& script = "") {
        Game game(script, sound + R"(, "effect": {"audio_effect": {)" + effect + "}}");
        const std::vector<float> heard = game.run(60);
        for (const kiln::Error& error : game.errors) FAIL_CHECK(error.message);
        return strength(heard, 480.0, 4800);
    };
    CHECK(hear(R"("applies_to": "group", "group": "music", "low_pass": 120)") < 0.02f);
    CHECK(hear(R"("applies_to": "group", "group": "other", "low_pass": 120)") > 0.24f);
    CHECK(hear(R"("applies_to": "everything", "low_pass": 120)") < 0.02f);
    // Sounds without an entity too.
    const std::string once =
        "function start() audio.play_once('beep.wav') "
        "world.find('s'):destroy() end";
    CHECK(hear(R"("applies_to": "everything", "low_pass": 120)", once) < 0.04f);
    CHECK(hear(R"("applies_to": "group", "group": "music", "low_pass": 120)", once) > 0.4f);

    Game game("", sound + R"(, "effect": {"audio_effect": {"applies_to": "everything"}})");
    game.run(1);
    const kiln::Json listed = game.simulation->audio().describe(game.simulation->world())[0];
    CHECK(listed["effects"] == kiln::Json::array({"effect"}));
}

TEST_CASE("a room goes on after a sound, for as long as it should") {
    for (const float seconds : {0.5f, 2.0f}) {
        CAPTURE(seconds);
        Game game("", source(R"(}, "audio_effect": {"reverb": 1, "reverb_damping": 0,
                              "reverb_seconds": )" +
                             std::to_string(seconds)));
        const std::vector<float> heard = game.run(60 + static_cast<int>(seconds * 60.0f));
        CHECK(game.sounds().empty());
        // It loses 60 decibels in the given time, so 30 in half of it.
        const size_t half = static_cast<size_t>(seconds * 0.5f * kiln::kSampleRate);
        const size_t from = 50400;
        CHECK(decibels(heard, from, from + 2400) -
                  decibels(heard, from + half, from + half + 2400) ==
              doctest::Approx(30.0f).epsilon(0.12));
        // Both ears hear it differently, although the sound is the same for both.
        CHECK(heard[from * 2] != heard[from * 2 + 1]);
        const std::vector<float> rest = game.run(static_cast<int>(seconds * 90.0f) + 30);
        CHECK(peak(rest, 0, rest.size() / 2 - 800) == 0.0f);
    }
}

TEST_CASE("a room loses high notes first") {
    const auto left = [](float damping) {
        kiln::Reverb reverb;
        reverb.set(1.0f, damping, true);
        std::vector<float> in(48000 * 2);
        for (size_t i = 0; i < 4800; ++i) {
            const double angle = 2.0 * std::numbers::pi * 5000.0 * static_cast<double>(i);
            in[i * 2] = in[i * 2 + 1] = static_cast<float>(std::sin(angle / kiln::kSampleRate));
        }
        std::vector<float> out(in.size());
        reverb.process(in.data(), out.data(), in.size() / 2);
        return decibels(out, 9600, 12000) - decibels(out, 24000, 26400);
    };
    // 0.3 seconds are 18 decibels, and twice that where high notes take half the time.
    CHECK(left(0.0f) == doctest::Approx(18.0f).epsilon(0.15));
    CHECK(left(0.5f) == doctest::Approx(36.0f).epsilon(0.15));
}

TEST_CASE("audio effects sound the same however many frames are asked for at once") {
    const std::string effect = R"("low_pass": 900, "distortion": 0.3, "reverb": 0.5)";
    Game whole("", with_effect(effect));
    Game parts("", with_effect(effect));
    whole.simulation->step(whole.errors);
    parts.simulation->step(parts.errors);
    whole.mixer.sync(whole.simulation->audio());
    parts.mixer.sync(parts.simulation->audio());
    std::vector<float> one(4000 * 2);
    std::vector<float> many(one.size());
    whole.mixer.mix(one.data(), 4000);
    for (size_t at = 0, count = 1; at < 4000; at += count, count = count * 2 % 1021 + 1) {
        count = std::min<size_t>(count, 4000 - at);
        parts.mixer.mix(many.data() + at * 2, count);
    }
    CHECK(one == many);
}

namespace {

std::string box(const std::string& name, const std::string& position, const std::string& size,
                const std::string& more = "") {
    return ", \"" + name + R"(": {"transform": {"position": [)" + position +
           R"(]}, "collider": {"size": [)" + size + "]" + more + "}}";
}

// Six walls around the listener at 0, 0, 0, that leave this much space.
std::string room(float x, float y, float z) {
    std::string walls;
    const glm::vec3 size(x, y, z);
    for (int axis = 0; axis < 3; ++axis) {
        for (const float side : {-1.0f, 1.0f}) {
            glm::vec3 position(0.0f);
            glm::vec3 wall = size + 2.0f;
            position[axis] = side * (size[axis] * 0.5f + 0.5f);
            wall[axis] = 1.0f;
            const auto list = [](glm::vec3 v) {
                return std::to_string(v.x) + "," + std::to_string(v.y) + "," + std::to_string(v.z);
            };
            walls += box("wall" + std::to_string(axis) + (side < 0.0f ? "a" : "b"), list(position),
                         list(wall));
        }
    }
    return walls;
}

const std::string kRays = R"(, "rays": {"audio_rays": {}})";
const std::string kSpatial = R"(, "loop": true, "spatial": true)";

kiln::Json listed(Game& game) {
    for (const kiln::Error& error : game.errors) FAIL_CHECK(error.message);
    return game.simulation->audio().describe(game.simulation->world())[0];
}

}  // namespace

TEST_CASE("rays find how long a room rings") {
    const auto seconds = [](float x, float y, float z, const std::string& absorption) {
        Game game("", source(kSpatial, "1, 0, 0") + room(x, y, z) +
                          R"(, "rays": {"audio_rays": {"absorption": )" + absorption + "}}");
        game.run(2);
        return listed(game)["reverb_seconds"].get<float>();
    };
    // What Eyring's formula says: 0.161 * volume / (surface * -ln(1 - absorption)).
    CHECK(seconds(6, 4, 8, "0.15") == doctest::Approx(0.914f).epsilon(0.1));
    CHECK(seconds(6, 4, 8, "0.4") == doctest::Approx(0.291f).epsilon(0.1));
    CHECK(seconds(24, 16, 32, "0.15") == doctest::Approx(3.657f).epsilon(0.1));
}

TEST_CASE("a closed room answers, and an open field does not") {
    const std::string ground = box("ground", "0, -2, 0", "400, 1, 400");
    Game inside("", source(kSpatial, "2, 0, 0") + room(8, 4, 8) + kRays);
    Game outside("", source(kSpatial, "2, 0, 0") + ground + kRays);
    Game alone("", source(kSpatial, "2, 0, 0") + kRays);
    inside.run(2);
    outside.run(2);
    alone.run(2);
    CHECK(listed(inside)["reverb"].get<float>() > 0.1f);
    CHECK(listed(outside)["reverb"].get<float>() < 0.5f * listed(inside)["reverb"].get<float>());
    CHECK(listed(outside)["reverb_seconds"].get<float>() < 0.4f);
    CHECK(listed(alone)["reverb"] == 0);
    CHECK(listed(alone)["low_pass"] == 20000);
}

TEST_CASE("walls muffle a sound until a door opens") {
    const std::string walls =
        box("left", "2, 0, -6", "0.2, 4, 10") + box("right", "2, 0, 6", "0.2, 4, 10") +
        box("ceiling", "0, 2, 0", "20, 0.2, 22") + box("floor", "0, -2, 0", "20, 0.2, 22") +
        box("door", "2, 0, 0", "0.1, 4, 2");
    const std::string script = R"(function update()
        if time.tick == 40 then world.find("door"):destroy() end
    end)";
    Game game(script, source(kSpatial, "4, 0, 0") + walls + kRays);
    game.run(1);
    const kiln::Json first = listed(game);
    game.run(39);
    const kiln::Json closed = listed(game);
    CHECK(closed["low_pass"].get<float>() < 900.0f);
    CHECK(closed["volume"].get<float>() < 0.1f);
    // The first moment is already right, and nothing wavers while nothing moves.
    CHECK(first["low_pass"].get<float>() ==
          doctest::Approx(closed["low_pass"].get<float>()).epsilon(0.3));
    float before = closed["low_pass"].get<float>();
    for (int i = 0; i < 40; ++i) {
        game.run(1);
        const float now = listed(game)["low_pass"].get<float>();
        CHECK(now < before * 1.5f);
        before = now;
    }
    CHECK(before == 20000.0f);
    CHECK(listed(game)["volume"].get<float>() == doctest::Approx(0.25f).epsilon(0.01));
    game.run(1);
    CHECK(listed(game)["low_pass"] == 20000);

    Game off(script,
             source(kSpatial, "4, 0, 0") + walls + R"(, "rays": {"audio_rays": {"muffling": 0}})");
    off.run(10);
    CHECK(listed(off)["low_pass"] == 20000);
    CHECK(listed(off)["volume"].get<float>() == doctest::Approx(0.25f).epsilon(0.01));
}

TEST_CASE("a still scene sounds the same in every tick") {
    Game game("", source(kSpatial, "4, 0, 1") + box("wall", "2, 0, 0", "0.2, 3, 3") +
                      box("floor", "0, -2, 0", "30, 1, 30") + kRays);
    game.run(64);
    const kiln::Json before = listed(game);
    game.run(17);
    kiln::Json after = listed(game);
    for (const char* field : {"low_pass", "volume", "reverb", "reverb_seconds"}) {
        CAPTURE(field);
        CHECK(after[field].get<float>() ==
              doctest::Approx(before[field].get<float>()).epsilon(0.001));
    }
    CHECK(after["low_pass"].get<float>() < 15000.0f);
}

TEST_CASE("rays pass sensors, and the bodies of the listener and the sound") {
    const std::string entities =
        R"(, "body": {"transform": {}, "collider": {"shape": "capsule"},
                      "rigid_body": {"type": "kinematic"}},
             "head": {"parent": "body", "transform": {}, "audio_listener": {}},
             "s": {"transform": {"position": [4, 0, 0]}, "collider": {}, "audio_source":
                   {"clip": "beep.wav", "loop": true, "spatial": true}})" +
        box("zone", "2, 0, 0", "1, 9, 9", R"(, "sensor": true)") + kRays;
    Game game("function start() world.find('listener'):destroy() end", entities);
    game.run(3);
    CHECK(listed(game)["low_pass"] == 20000);
    CHECK(listed(game)["volume"].get<float>() == doctest::Approx(0.25f).epsilon(0.01));
}

TEST_CASE("rays leave sounds alone that come from nowhere") {
    const std::string sound = source(R"(, "loop": true)");
    Game with("", sound + room(8, 4, 8) + kRays);
    Game without("", sound + room(8, 4, 8));
    CHECK(with.run(30) == without.run(30));
}

TEST_CASE("the room that rays found is heard after a sound") {
    const std::string sound = source(R"(, "spatial": true)", "1, 0, 0") + room(24, 12, 24);
    // One entity can have rays and an effect.
    Game with("", sound + R"(, "rays": {"audio_rays": {},
                               "audio_effect": {"applies_to": "everything"}})");
    Game without("", sound);
    const std::vector<float> rings = with.run(90);
    const std::vector<float> silent = without.run(90);
    for (const kiln::Error& error : with.errors) FAIL_CHECK(error.message);
    CHECK(decibels(rings, 50400, 55200) > -45.0f);
    CHECK(decibels(silent, 50400, 55200) < -100.0f);
}

TEST_CASE("sounds that come closer are higher, and those that go away lower") {
    // Tones per second, while the sound and the listener move along x, in meters per second.
    const auto hear = [](const std::string& sound, const std::string& listener,
                         const std::string& more = "") {
        Game game(
            "function update() local t = time.seconds\n" +
                std::string("world.find('s').transform.position = vec3(100 + t * ") + sound +
                ", 0, 0)\nworld.find('listener').transform.position = vec3(t * " + listener +
                ", 0, 0) end",
            source(R"(, "loop": true, "spatial": true, "max_distance": 1000)" + more, "100, 0, 0"));
        const std::vector<float> heard = game.run(90);
        for (const kiln::Error& error : game.errors) FAIL_CHECK(error.message);
        CHECK(steepest(heard) < 0.001f);
        int crossings = 0;
        for (size_t i = 24000; i < 72000; ++i) {
            crossings += (heard[i * 2] < 0.0f) != (heard[i * 2 - 2] < 0.0f) ? 1 : 0;
        }
        return static_cast<float>(crossings) * 0.5f;
    };
    CHECK(hear("0", "0") == doctest::Approx(480.0f).epsilon(0.003));
    CHECK(hear("-34.3", "0") == doctest::Approx(480.0f / 0.9f).epsilon(0.003));
    CHECK(hear("34.3", "0") == doctest::Approx(480.0f / 1.1f).epsilon(0.003));
    CHECK(hear("0", "34.3") == doctest::Approx(480.0f * 1.1f).epsilon(0.003));
    CHECK(hear("0", "-34.3") == doctest::Approx(480.0f * 0.9f).epsilon(0.003));
    // Nothing changes for somebody who sits in the car.
    CHECK(hear("34.3", "34.3") == doctest::Approx(480.0f).epsilon(0.003));
    CHECK(hear("-34.3", "0", R"(, "doppler": 0)") == doctest::Approx(480.0f).epsilon(0.003));
}

TEST_CASE("a jump is not a movement") {
    Game game(R"(function update()
                     if time.tick == 20 then world.find("s").transform.position = vec3(9, 0, 0) end
                     if time.tick == 40 then
                         world.cut()
                         world.find("listener").transform.position = vec3(1, 0, 0)
                     end
                 end)",
              source(R"(, "loop": true, "spatial": true)", "4, 0, 0"));
    for (int i = 0; i < 60; ++i) {
        game.run(1);
        CHECK(listed(game)["pitch"] == 1);
    }
}
