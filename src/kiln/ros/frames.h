#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace kiln {

// In Kiln, X is right, Y is up, and -Z is ahead. In ROS, X is ahead, Y is left, and Z is up
// (REP 103). Both use meters and are right-handed, so angles keep their sign.
inline glm::vec3 to_ros(glm::vec3 v) {
    return {-v.z, -v.x, v.y};
}
inline glm::vec3 from_ros(glm::vec3 v) {
    return {-v.y, v.z, -v.x};
}
// The axis of a rotation is a vector like any other.
inline glm::quat to_ros(glm::quat q) {
    return glm::quat(q.w, to_ros(glm::vec3(q.x, q.y, q.z)));
}
inline glm::quat from_ros(glm::quat q) {
    return glm::quat(q.w, from_ros(glm::vec3(q.x, q.y, q.z)));
}

// A place without the scale that a matrix may have.
struct RigidPose {
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};

    bool operator==(const RigidPose&) const = default;
};
inline RigidPose rigid_pose(const glm::mat4& matrix) {
    glm::mat3 axes(matrix);
    for (int i = 0; i < 3; ++i) axes[i] = glm::normalize(axes[i]);
    if (glm::determinant(axes) < 0.0f) axes[0] = -axes[0];
    return {glm::vec3(matrix[3]), glm::normalize(glm::quat_cast(axes))};
}
// The same place, seen from another one.
inline RigidPose relative(const RigidPose& pose, const RigidPose& to) {
    const glm::quat back = glm::inverse(to.rotation);
    return {back * (pose.position - to.position), back * pose.rotation};
}

}  // namespace kiln
