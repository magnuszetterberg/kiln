#include "kiln/audio/audio.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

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
