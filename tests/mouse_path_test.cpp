#include "kiln/runtime/mouse_path.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

constexpr double kTick = 1.0 / 60.0;

// How far the mouse moves in each tick while a hand moves evenly, 1000 steps per second.
std::vector<float> movements(double frames_per_second, float smoothing) {
    kiln::MousePath path(smoothing);
    std::vector<float> places;
    double pending = 0.0;
    double last = 0.0;
    path.add(0.0, {0.0, 0.0});
    for (int frame = 1; last < 3.0; ++frame) {
        const double now = frame / frames_per_second;
        pending += now - last;
        last = now;
        path.add(now, {std::floor(now * 1000.0), 0.0});
        for (; pending >= kTick; pending -= kTick) {
            places.push_back(path.at(now - (pending - kTick), kTick).x);
        }
    }
    std::vector<float> moved;
    for (size_t i = 30; i < places.size(); ++i) moved.push_back(places[i] - places[i - 1]);
    return moved;
}

}  // namespace

TEST_CASE("an even movement of the mouse is even in every tick, at any frame rate") {
    for (const double rate : {24.0, 30.0, 45.0, 60.0, 75.0, 100.0, 144.0, 240.0}) {
        for (const float smoothing : {0.0f, 10.0f}) {
            CAPTURE(rate);
            CAPTURE(smoothing);
            const std::vector<float> moved = movements(rate, smoothing);
            REQUIRE(moved.size() > 100);
            const auto [least, most] = std::minmax_element(moved.begin(), moved.end());
            // A thousand steps in 60 ticks, and the mouse only counts whole ones.
            CHECK(*least > 15.0f);
            CHECK(*most < 18.5f);
        }
    }
}

TEST_CASE("smoothing spreads a movement, but loses none of it") {
    kiln::MousePath path(20.0f);
    path.add(0.0, {5.0, 5.0});
    CHECK(path.at(0.0, kTick) == glm::vec2(5.0f));
    path.add(kTick, {105.0, 5.0});
    const float first = path.at(kTick, kTick).x;
    CHECK(first > 45.0f);
    CHECK(first < 85.0f);
    for (int i = 2; i < 60; ++i) {
        path.add(i * kTick, {105.0, 5.0});
        path.at(i * kTick, kTick);
    }
    CHECK(path.at(1.0, kTick).x == doctest::Approx(105.0f));
}

TEST_CASE("what the mouse does while it is not for the game leaves no gap") {
    kiln::MousePath path(0.0f);
    path.add(0.0, {10.0, 0.0});
    path.add(0.1, {20.0, 0.0});
    path.add(0.2, {500.0, 300.0}, false);
    path.add(0.3, {900.0, 300.0}, false);
    CHECK(path.at(0.3, kTick) == glm::vec2(20.0f, 0.0f));
    path.add(0.4, {905.0, 301.0});
    CHECK(path.at(0.4, kTick) == glm::vec2(25.0f, 1.0f));
}
