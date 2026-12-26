// The parts of the ROS 2 module that need no ROS 2. tests/ros has the test of the node itself.
#include <doctest/doctest.h>

#include <glm/gtc/matrix_transform.hpp>
#include <map>

#include "kiln/core/text.h"
#include "kiln/ros/frames.h"
#include "kiln/scene/project.h"
#include "kiln/sim/simulation.h"
#include "temp_folder.h"

namespace {

void check_same(glm::vec3 a, glm::vec3 b) {
    CAPTURE(a.x);
    CAPTURE(a.y);
    CAPTURE(a.z);
    CHECK(glm::length(a - b) < 1e-5f);
}

// Remembers what scripts send.
struct FakeMessenger final : kiln::Messenger {
    std::optional<kiln::Error> publish(const std::string& topic, const std::string& type,
                                       const kiln::Json& message) override {
        if (type == "wrong") return kiln::Error{"there is no such type", "use another"};
        sent.push_back(topic + " " + type + " " + message.dump());
        return std::nullopt;
    }
    std::optional<kiln::Error> subscribe(const std::string& topic, const std::string&,
                                         int number) override {
        waiting[topic] = number;
        return std::nullopt;
    }
    std::optional<kiln::Error> call(const std::string& service, const std::string&,
                                    const kiln::Json& request, int number) override {
        sent.push_back(service + " " + request.dump());
        waiting[service] = number;
        return std::nullopt;
    }
    void forget() override { waiting.clear(); }

    std::vector<std::string> sent;
    std::map<std::string, int> waiting;
};

struct ScriptedGame {
    explicit ScriptedGame(const std::string& script) {
        const std::string scene =
            R"({"entities": {"a": {"transform": {}, "script": {"source": "a.lua"}}}})";
        REQUIRE_FALSE(kiln::write_file(folder.path / "a.lua", script).has_value());
        REQUIRE_FALSE(kiln::write_file(folder.path / "a.scene.json", scene).has_value());
        simulation = std::make_unique<kiln::Simulation>(
            kiln::load_scene(folder.path, folder.path / "a.scene.json", errors), folder.path,
            kiln::ProjectSettings{}, 1);
        REQUIRE(errors.empty());
    }

    TempFolder folder;
    kiln::Errors errors;
    FakeMessenger messenger;
    std::unique_ptr<kiln::Simulation> simulation;
};

kiln::Errors problems_of(const std::string& components) {
    TempFolder folder;
    kiln::Errors errors;
    const std::string scene = R"({"entities": {"a": {"transform": {}, )" + components + "}}}";
    REQUIRE_FALSE(kiln::write_file(folder.path / "a.scene.json", scene).has_value());
    kiln::load_scene(folder.path, folder.path / "a.scene.json", errors);
    return errors;
}

}  // namespace

TEST_CASE("vectors turn into the axes of ROS and back") {
    check_same(kiln::to_ros(glm::vec3(0, 0, -1)), {1, 0, 0});  // ahead
    check_same(kiln::to_ros(glm::vec3(-1, 0, 0)), {0, 1, 0});  // left
    check_same(kiln::to_ros(glm::vec3(0, 1, 0)), {0, 0, 1});   // up
    check_same(kiln::from_ros(kiln::to_ros(glm::vec3(1, 2, 3))), {1, 2, 3});
}

TEST_CASE("rotations mean the same in both systems") {
    const glm::quat rotation = glm::normalize(glm::quat(0.3f, 0.5f, -0.2f, 0.7f));
    const glm::vec3 v(1, 2, 3);
    check_same(kiln::to_ros(rotation) * kiln::to_ros(v), kiln::to_ros(rotation * v));
    check_same(kiln::from_ros(kiln::to_ros(rotation)) * v, rotation * v);
    // Turning left is positive around the vertical axis of both.
    const glm::quat left = kiln::to_ros(glm::angleAxis(1.0f, glm::vec3(0, 1, 0)));
    CHECK(left.z > 0.0f);
}

TEST_CASE("places leave out scale and can be relative to each other") {
    glm::mat4 parent = glm::translate(glm::mat4(1.0f), {5, 0, 0});
    parent = glm::rotate(parent, glm::radians(90.0f), {0, 1, 0});
    parent = glm::scale(parent, {2, 3, 4});
    const glm::mat4 child = glm::translate(parent, {1, 1, 0});
    const kiln::RigidPose above = kiln::rigid_pose(parent);
    CHECK(glm::length(above.rotation) == doctest::Approx(1.0f));
    const kiln::RigidPose pose = kiln::relative(kiln::rigid_pose(child), above);
    check_same(pose.position, {2, 3, 0});
    CHECK(std::abs(pose.rotation.w) == doctest::Approx(1.0f));
}

TEST_CASE("the camera of a robot is not the one of the player") {
    kiln::World world;
    const kiln::Entity robot = world.create("robot").value();
    world.add<kiln::Camera>(robot);
    world.add<kiln::RosCamera>(robot);
    CHECK(kiln::main_camera(world) == robot);
    const kiln::Entity player = world.create("player").value();
    world.add<kiln::Camera>(player);
    CHECK(kiln::main_camera(world) == player);
}

TEST_CASE("components for ROS say what they need") {
    CHECK(problems_of(R"("camera": {}, "ros_camera": {})").empty());
    const kiln::Errors camera = problems_of(R"("ros_camera": {})");
    REQUIRE(camera.size() == 1);
    CHECK(camera[0].message == "a ros_camera needs a camera");
    const kiln::Errors body = problems_of(R"("collider": {}, "ros_imu": {})");
    REQUIRE(body.size() == 1);
    CHECK(body[0].message == "a ros_imu needs a dynamic rigid_body");
    CHECK(problems_of(R"("ros_lidar": {"min_range": 5, "max_range": 5})").size() == 1);
    CHECK(problems_of(R"("ros_lidar": {"min_angle": 90, "max_angle": -90})").size() == 1);
}

TEST_CASE("scripts send messages and get answers") {
    ScriptedGame game(R"(
        function start()
            log(ros.active())
            ros.publish("out", "std_msgs/msg/Int32", {data = 3})
            ros.subscribe("in", "std_msgs/msg/Int32", function(m) log("got " .. m.data) end)
            ros.call("ask", "std_srvs/srv/Trigger", {}, function(m) log(m and m.message or "nobody") end)
        end)");
    game.simulation->set_messenger(&game.messenger);
    game.simulation->step(game.errors);
    REQUIRE(game.errors.empty());
    CHECK(game.messenger.sent ==
          std::vector<std::string>{R"(out std_msgs/msg/Int32 {"data":3})", "ask {}"});
    kiln::Scripts& scripts = game.simulation->scripts();
    const int in = game.messenger.waiting.at("in");
    const int ask = game.messenger.waiting.at("ask");
    scripts.receive(in, {{"data", 1}}, game.errors);
    scripts.receive(in, {{"data", 2}}, game.errors);
    scripts.receive(ask, kiln::Json(), game.errors);
    scripts.receive(ask, {{"message", "too late"}}, game.errors);
    CHECK(game.errors.empty());
    CHECK(scripts.take_log() == std::vector<std::string>{"true", "got 1", "got 2", "nobody"});

    scripts.forget_messages();
    CHECK(game.messenger.waiting.empty());
    scripts.receive(in, {{"data", 3}}, game.errors);
    CHECK(scripts.take_log().empty());
}

TEST_CASE("without ROS, scripts can call the same functions") {
    ScriptedGame game(R"(
        function start()
            log(ros.active())
            ros.publish("out", "std_msgs/msg/Int32", {data = 3})
            ros.subscribe("in", "std_msgs/msg/Int32", function() end)
            ros.call("ask", "std_srvs/srv/Trigger", {}, function() end)
        end)");
    game.simulation->step(game.errors);
    CHECK(game.errors.empty());
    CHECK(game.simulation->scripts().take_log() == std::vector<std::string>{"false"});
}

TEST_CASE("a message that cannot be sent is a mistake in the script") {
    ScriptedGame game(R"(function start() ros.publish("out", "wrong", {}) end)");
    game.simulation->set_messenger(&game.messenger);
    game.simulation->step(game.errors);
    REQUIRE(game.errors.size() == 1);
    CHECK(game.errors[0].message.find("there is no such type (use another)") != std::string::npos);
    CHECK(game.errors[0].line == 1);
}
