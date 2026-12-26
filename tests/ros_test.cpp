// The parts of the ROS 2 module that need no ROS 2. tests/ros has the test of the node itself.
#include <doctest/doctest.h>

#include <glm/gtc/matrix_transform.hpp>
#include <map>

#include "kiln/core/text.h"
#include "kiln/core/xml.h"
#include "kiln/ros/frames.h"
#include "kiln/ros/urdf.h"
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

// Imports a file with these elements in its <robot>.
kiln::Result<kiln::ImportedRobot> import_robot(const std::string& elements, bool fixed = false) {
    TempFolder folder;
    const std::string text = "<robot name=\"r\">\n" + elements + "</robot>";
    REQUIRE_FALSE(kiln::write_file(folder.path / "r.urdf", text).has_value());
    return kiln::import_urdf(folder.path / "r.urdf", "r", fixed);
}

std::string link_named(const std::string& name, const std::string& shape = "<box size='1 2 3'/>") {
    return "<link name='" + name + "'><inertial><mass value='2'/></inertial><collision><geometry>" +
           shape + "</geometry></collision></link>\n";
}
std::string joint_of(const std::string& type, const std::string& rest) {
    return "<joint name='j' type='" + type +
           "'><parent link='a'/><child link='b'/><axis xyz='0 0 1'/>" + rest + "</joint>\n";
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

TEST_CASE("XML elements, attributes, and what is between them") {
    const auto xml = kiln::parse_xml(
        "<?xml version='1.0'?><!DOCTYPE x>\n<!-- <b/> --><a x = \"1 &lt; &#65;\" y='\"'>text\n"
        "<b/><c><![CDATA[<d>]]></c ></a>\n",
        "a.xml");
    REQUIRE(xml.ok());
    CHECK(xml.value().name == "a");
    CHECK(xml.value().line == 2);
    CHECK(xml.value().attribute("x") == "1 < A");
    CHECK(xml.value().attribute("y") == "\"");
    CHECK(xml.value().attribute("z", "none") == "none");
    REQUIRE(xml.value().children.size() == 2);
    CHECK(xml.value().child("b")->line == 3);
    CHECK(xml.value().child("d") == nullptr);
}

TEST_CASE("mistakes in XML have a line") {
    const auto problem = [](const std::string& text) {
        const auto xml = kiln::parse_xml(text, "a.xml");
        REQUIRE_FALSE(xml.ok());
        return std::to_string(xml.error().line) + " " + xml.error().message;
    };
    CHECK(problem("") == "1 there is no element");
    CHECK(problem("<a>\n<b>\n</a>") == "3 </a> closes <b>");
    CHECK(problem("<a>\n") == "2 <a> is never closed");
    CHECK(problem("<a x=1/>") == "1 the value of x needs quotes");
    CHECK(problem("<a x='1/>") == "1 the value of x does not end");
    CHECK(problem("<a/><b/>") == "1 there is something after the outermost element");
    std::string deep;
    for (int i = 0; i < 100000; ++i) deep += "<a>";
    CHECK(problem(deep) == "1 elements are nested too deeply");
}

TEST_CASE("a URDF joint becomes a joint with the same limits and motor") {
    const auto robot =
        import_robot(link_named("a") + link_named("b") +
                     joint_of("revolute",
                              "<origin xyz='1 0 0' rpy='0 0 1.5707963'/>"
                              "<limit lower='0.5' upper='1' effort='7' velocity='1'/>"));
    REQUIRE(robot.ok());
    const kiln::Json& b = robot.value().prefab["entities"]["b"];
    CHECK(b["parent"] == "a");
    CHECK(b["transform"]["position"] == kiln::Json({0.0, 0.0, -1.0}));
    // It starts at its lowest angle, because it cannot be at 0.
    kiln::Transform turned;
    const std::vector<float> angles = b["transform"]["rotation"].get<std::vector<float>>();
    turned.rotation = {angles[0], angles[1], angles[2]};
    const float angle = glm::radians(90.0f) + 0.5f;
    check_same(glm::vec3(turned.matrix()[0]), {std::cos(angle), 0.0f, -std::sin(angle)});
    const kiln::Json& made = b["joint"];
    CHECK(made["type"] == "hinge");
    CHECK(made["name"] == "j");
    CHECK(made["axis"] == kiln::Json({0.0, 1.0, 0.0}));
    CHECK(made["min"].get<float>() == doctest::Approx(28.6479f));
    CHECK(made["max"].get<float>() == doctest::Approx(57.2958f));
    CHECK(made["start"] == made["min"]);
    CHECK(made["target"] == made["min"]);
    CHECK(made["motor"] == "position");
    CHECK(made["strength"].get<float>() == 7.0f);
    CHECK(b["rigid_body"]["mass"].get<float>() == 2.0f);
}

TEST_CASE("links that are fixed to each other are one body") {
    const auto robot = import_robot(link_named("a", "<box size='1 1 1'/>") +
                                    link_named("b", "<box size='1 1 1'/>") +
                                    joint_of("fixed", "<origin xyz='0 0 2'/>"));
    REQUIRE(robot.ok());
    const kiln::Json& entities = robot.value().prefab["entities"];
    CHECK_FALSE(entities["b"].contains("rigid_body"));
    CHECK(entities["b"]["transform"]["position"] == kiln::Json({0.0, 2.0, 0.0}));
    CHECK(entities["b_collision"]["collider"]["part"] == true);
    CHECK(entities["a"]["rigid_body"]["mass"].get<float>() == 4.0f);
    CHECK_FALSE(entities["a"]["rigid_body"].contains("center_of_mass"));

    const auto held = import_robot(link_named("a"), true);
    REQUIRE(held.ok());
    CHECK(held.value().prefab["entities"]["a"]["rigid_body"]["type"] == "static");
}

TEST_CASE("shapes have the axes of Kiln") {
    const auto robot =
        import_robot(link_named("a") + link_named("b", "<cylinder radius='2' length='5'/>") +
                     joint_of("continuous", "<limit effort='1'/>"));
    REQUIRE(robot.ok());
    const kiln::Json& entities = robot.value().prefab["entities"];
    // X, Y, and Z of the box are depth, width, and height.
    CHECK(entities["a_collision"]["transform"]["scale"] == kiln::Json({2.0, 3.0, 1.0}));
    CHECK(entities["b_collision"]["transform"]["scale"] == kiln::Json({4.0, 5.0, 4.0}));
    CHECK(entities["b"]["joint"]["motor"] == "speed");
    CHECK_FALSE(entities["b"]["joint"].contains("max"));
}

TEST_CASE("what a URDF file has too little or too much of is said") {
    const auto message = [](const std::string& elements) {
        const auto robot = import_robot(elements);
        REQUIRE_FALSE(robot.ok());
        return robot.error().message;
    };
    CHECK(message("") == "the robot has no links");
    CHECK(message(link_named("a") + link_named("b")) == "nothing holds the links \"a\" and \"b\"");
    CHECK(message(link_named("a") + joint_of("fixed", "")) ==
          "the joint \"j\" uses the link \"b\", which does not exist");
    CHECK(message(link_named("a") + link_named("b") + joint_of("planar", "")) ==
          "Kiln has no joint of the type \"planar\"");
    CHECK(message(link_named("a") + link_named("b") + joint_of("fixed", "<origin xyz='1 2'/>")) ==
          "xyz=\"1 2\" must have 3 numbers");
    CHECK(message(link_named("a", "<box size='0 1 1'/>")) == "a box needs a size above 0");
    CHECK(message("<xacro:macro/>") == "this file has xacro commands");

    const auto robot = import_robot(link_named("a", "<mesh filename='package://x/a.dae'/>"));
    REQUIRE(robot.ok());
    REQUIRE(robot.value().notes.size() == 2);
    CHECK(robot.value().notes[0].starts_with("left out \"package://x/a.dae\""));
}
