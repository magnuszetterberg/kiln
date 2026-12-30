#pragma once

#include <glm/glm.hpp>
#include <optional>

namespace kiln {

// Where the mouse was at any time since the last frame. The window only knows its place once per
// frame, but the game runs in ticks. If each tick took the newest place, some would get the
// movement of two frames and others none, and turning around would look rough even if the hand
// moves evenly.
class MousePath {
public:
    // Movements arrive over about this many milliseconds, which hides that a mouse counts in steps.
    // 0 turns this off.
    explicit MousePath(float smoothing) : smoothing_(static_cast<double>(smoothing) / 1000.0) {}

    // Where the mouse is now. Times are in seconds, and must not go back. What it does while it is
    // not for the game leaves no gap in the path.
    void add(double time, glm::dvec2 place, bool for_game = true);
    // Where it was for a tick that ends at this time and takes this long.
    glm::vec2 at(double time, double tick);

private:
    struct Point {
        double time = 0.0;
        glm::dvec2 place{0.0};
    };

    double smoothing_;  // in seconds
    std::optional<Point> last_;
    Point before_;
    glm::dvec2 left_out_{0.0};
    std::optional<glm::dvec2> smooth_;
};

// The share of a movement that has arrived after this time.
double smoothed_share(double seconds, double smoothing);

}  // namespace kiln
