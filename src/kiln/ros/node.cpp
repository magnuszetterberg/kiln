#include "kiln/ros/node.h"

#include <cmath>
#include <cstring>
#include <geometry_msgs/msg/transform_stamped.hpp>
#include <geometry_msgs/msg/twist.hpp>
#include <glm/gtc/constants.hpp>
#include <limits>
#include <map>
#include <nav_msgs/msg/odometry.hpp>
#include <rclcpp/rclcpp.hpp>
#include <regex>
#include <rosgraph_msgs/msg/clock.hpp>
#include <sensor_msgs/msg/camera_info.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <sensor_msgs/msg/imu.hpp>
#include <sensor_msgs/msg/joint_state.hpp>
#include <sensor_msgs/msg/laser_scan.hpp>
#include <sensor_msgs/msg/point_cloud2.hpp>
#include <set>
#include <simulation_interfaces/srv/delete_entity.hpp>
#include <simulation_interfaces/srv/get_entities.hpp>
#include <simulation_interfaces/srv/get_entity_state.hpp>
#include <simulation_interfaces/srv/get_simulation_state.hpp>
#include <simulation_interfaces/srv/get_simulator_features.hpp>
#include <simulation_interfaces/srv/reset_simulation.hpp>
#include <simulation_interfaces/srv/set_entity_state.hpp>
#include <simulation_interfaces/srv/set_simulation_state.hpp>
#include <simulation_interfaces/srv/spawn_entity.hpp>
#include <simulation_interfaces/srv/step_simulation.hpp>
#include <tf2_msgs/msg/tf_message.hpp>

#include "kiln/core/text.h"
#include "kiln/render/gpu_device.h"
#include "kiln/render/render_scene.h"
#include "kiln/render/renderer.h"
#include "kiln/ros/frames.h"
#include "kiln/ros/messages.h"

namespace kiln {
namespace {

namespace srv = simulation_interfaces::srv;
using SimResult = simulation_interfaces::msg::Result;
using SimState = simulation_interfaces::msg::SimulationState;
using Stamp = builtin_interfaces::msg::Time;

constexpr const char* kWorldFrame = "world";
constexpr glm::vec3 kGravity{0.0f, -9.81f, 0.0f};
constexpr std::chrono::seconds kCallTimeout{5};

template <typename Vector>
Vector to_message(glm::vec3 v) {
    Vector message;
    message.x = static_cast<double>(v.x);
    message.y = static_cast<double>(v.y);
    message.z = static_cast<double>(v.z);
    return message;
}
geometry_msgs::msg::Quaternion to_message(const glm::quat& q) {
    geometry_msgs::msg::Quaternion message;
    message.x = static_cast<double>(q.x);
    message.y = static_cast<double>(q.y);
    message.z = static_cast<double>(q.z);
    message.w = static_cast<double>(q.w);
    return message;
}
template <typename Vector>
glm::vec3 from_message(const Vector& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}
geometry_msgs::msg::Pose to_pose(const RigidPose& pose) {
    geometry_msgs::msg::Pose message;
    message.position = to_message<geometry_msgs::msg::Point>(to_ros(pose.position));
    message.orientation = to_message(to_ros(pose.rotation));
    return message;
}

// Whether a message is due in this tick. Depends on nothing else, so it survives restarts.
bool due(uint64_t tick, double dt, float rate) {
    const auto count = [&](uint64_t ticks) {
        return std::floor(static_cast<double>(ticks) * dt * static_cast<double>(rate) + 1e-6);
    };
    return tick > 0 && count(tick) > count(tick - 1);
}

rclcpp::QoS quality(bool reliable) {
    return reliable ? rclcpp::QoS(10) : rclcpp::QoS(rclcpp::SensorDataQoS());
}

template <typename Response>
void answer(Response& response, uint8_t result, std::string message = {}) {
    response.result.result = result;
    response.result.error_message = std::move(message);
}
// A result that only this service has.
template <typename Response>
void answer(Response& response, int result, std::string message) {
    answer(response, static_cast<uint8_t>(result), std::move(message));
}

class Node final : public RosNode, public Messenger {
public:
    Node(std::filesystem::path root, const ProjectSettings& settings, std::string gpu,
         Simulation& simulation)
        : root_(std::move(root)),
          settings_(settings),
          gpu_name_(std::move(gpu)),
          simulation_(simulation),
          first_scene_(simulation.scene()),
          loader_(root_),
          dt_(1.0 / settings.tick_rate),
          assets_(root_),
          node_(std::make_shared<rclcpp::Node>("kiln")) {
        executor_.add_node(node_);
        clock_ = node_->create_publisher<rosgraph_msgs::msg::Clock>("/clock", rclcpp::ClockQoS());
        moving_ = node_->create_publisher<tf2_msgs::msg::TFMessage>("/tf", rclcpp::QoS(100));
        fixed_ = node_->create_publisher<tf2_msgs::msg::TFMessage>(
            "/tf_static", rclcpp::QoS(1).transient_local());
        offer_services();
        simulation_.set_messenger(this);
        follow_components();
        send_frames();
    }

    ~Node() override {
        simulation_.set_messenger(nullptr);
        executor_.remove_node(node_);
    }

    void serve(std::chrono::microseconds wait, Errors& errors) override {
        errors_ = &errors;
        try {
            if (wait.count() > 0) {
                executor_.spin_once(wait);
            }
            executor_.spin_some();
            send_calls();
        } catch (const std::exception& error) {
            errors.push_back({std::string("ROS 2: ") + error.what()});
        }
        // A script may subscribe, call, or restart the game while it handles a message.
        while (!inbox_.empty() && errors.empty()) {
            const auto [number, message] = std::move(inbox_.front());
            inbox_.pop_front();
            simulation_.scripts().receive(number, message, errors);
        }
        errors_ = nullptr;
    }

    bool paused() const override { return state_ != SimState::STATE_PLAYING; }
    bool quit() const override { return state_ == SimState::STATE_QUITTING || !rclcpp::ok(); }

    void step(Errors& errors) override {
        try {
            obey_twists();
            const std::map<Entity, glm::vec3> before = imu_velocities();
            simulation_.step(errors);
            if (!errors.empty()) return;
            follow_components();
            send_all(before, errors);
        } catch (const std::exception& error) {
            errors.push_back({std::string("ROS 2: ") + error.what()});
        }
    }

    std::vector<std::string> take_messages() override { return std::exchange(messages_, {}); }

    // For scripts.
    std::optional<Error> publish(const std::string& topic, const std::string& type,
                                 const Json& message) override {
        const auto found = types_.message(type);
        if (!found.ok()) return found.error();
        const auto created = MessageTypes::create(*found.value().members, message);
        if (!created.ok()) return created.error();
        return guarded([&] {
            auto& publisher = script_publishers_[{topic, type}];
            if (!publisher) {
                publisher = node_->create_generic_publisher(topic, type, rclcpp::QoS(10));
            }
            publisher->publish(MessageTypes::serialize(found.value(), created.value().get()));
        });
    }

    std::optional<Error> subscribe(const std::string& topic, const std::string& type,
                                   int number) override {
        const auto found = types_.message(type);
        if (!found.ok()) return found.error();
        return guarded([&] {
            // A subscription that asks for more than its publisher offers gets nothing. Before
            // there is a publisher, only the lowest quality is sure to fit.
            const rclcpp::QoS qos = node_->count_publishers(topic) == 0
                                        ? rclcpp::QoS(10).best_effort()
                                        : rclcpp::QoS(rclcpp::BestAvailableQoS());
            subscriptions_.push_back(node_->create_generic_subscription(
                topic, type, qos,
                [this, number,
                 info = found.value()](std::shared_ptr<const rclcpp::SerializedMessage> data) {
                    inbox_.emplace_back(number, MessageTypes::deserialize(info, *data));
                }));
        });
    }

    std::optional<Error> call(const std::string& service, const std::string& type,
                              const Json& request, int number) override {
        const auto found = types_.service(type);
        if (!found.ok()) return found.error();
        auto created = MessageTypes::create(*found.value().request, request);
        if (!created.ok()) return created.error();
        return guarded([&] {
            auto& client = clients_[{service, type}];
            if (!client) client = node_->create_generic_client(service, type);
            calls_.push_back({client, std::move(created.value()), found.value().response, number,
                              Clock::now() + kCallTimeout, std::nullopt});
        });
    }

    void forget() override {
        subscriptions_.clear();
        calls_.clear();
        inbox_.clear();
    }

private:
    using Clock = std::chrono::steady_clock;

    struct Call {
        rclcpp::GenericClient::SharedPtr client;
        std::shared_ptr<void> request;
        const MessageTypes::Members* response = nullptr;
        int number = 0;
        Clock::time_point deadline;
        std::optional<rclcpp::GenericClient::FutureAndRequestId> sent;
    };

    // What the last command to a body was, and when it came.
    struct Command {
        rclcpp::Subscription<geometry_msgs::msg::Twist>::SharedPtr subscription;
        glm::vec3 velocity{0.0f};
        float turn = 0.0f;
        double time = -1.0;  // less than 0 before the first one
    };
    struct JointCommand {
        rclcpp::Subscription<sensor_msgs::msg::JointState>::SharedPtr subscription;
    };
    struct Eye {
        std::unique_ptr<Renderer> renderer;
        glm::ivec2 size{0};
    };

    template <typename Function>
    std::optional<Error> guarded(Function&& function) {
        try {
            function();
            return std::nullopt;
        } catch (const std::exception& error) {
            return Error{error.what()};
        }
    }

    double now() const { return static_cast<double>(simulation_.tick()) * dt_; }
    Stamp stamp() const {
        const auto nanoseconds = static_cast<int64_t>(std::llround(now() * 1e9));
        Stamp time;
        time.sec = static_cast<int32_t>(nanoseconds / 1'000'000'000);
        time.nanosec = static_cast<uint32_t>(nanoseconds % 1'000'000'000);
        return time;
    }
    std_msgs::msg::Header header(const std::string& frame) const {
        std_msgs::msg::Header result;
        result.stamp = stamp();
        result.frame_id = frame;
        return result;
    }
    std::string frame_of(Entity entity, const RosTopic& out) const {
        return out.frame.empty() ? simulation_.world().name(entity) : out.frame;
    }
    RigidPose pose_of(Entity entity) const {
        return rigid_pose(simulation_.world().world_matrix(entity));
    }

    void say_once(const std::string& message) {
        if (said_.insert(message).second) messages_.push_back(message);
    }

    // Null if the topic cannot be used.
    template <typename Message>
    rclcpp::Publisher<Message>* publisher(const std::string& topic, bool reliable) {
        const auto found = publishers_.find(topic);
        if (found != publishers_.end()) {
            auto* typed = dynamic_cast<rclcpp::Publisher<Message>*>(found->second.get());
            if (typed == nullptr) {
                say_once("ROS 2: two components send different messages to the topic " + topic);
            }
            return typed;
        }
        if (const auto error = guarded([&] {
                publishers_[topic] = node_->create_publisher<Message>(topic, quality(reliable));
            })) {
            publishers_.erase(topic);
            say_once("ROS 2: cannot send to the topic \"" + topic + "\": " + error->message);
            return nullptr;
        }
        return static_cast<rclcpp::Publisher<Message>*>(publishers_[topic].get());
    }

    // Makes all topics known, also those that have nothing to say yet, and listens to commands.
    void follow_components() {
        const World& world = simulation_.world();
        for (const Entity entity : world.with<RosCamera>()) {
            const RosCamera& camera = *world.get<RosCamera>(entity);
            const std::string& topic = camera.out.topic;
            publisher<sensor_msgs::msg::Image>(topic + "/image_raw", camera.out.reliable);
            publisher<sensor_msgs::msg::CameraInfo>(topic + "/camera_info", camera.out.reliable);
            if (camera.depth) {
                publisher<sensor_msgs::msg::Image>(topic + "/depth/image_raw", camera.out.reliable);
            }
        }
        for (const Entity entity : world.with<RosLidar>()) {
            const RosLidar& lidar = *world.get<RosLidar>(entity);
            if (lidar.rings == 1) {
                publisher<sensor_msgs::msg::LaserScan>(lidar.out.topic, lidar.out.reliable);
            } else {
                publisher<sensor_msgs::msg::PointCloud2>(lidar.out.topic, lidar.out.reliable);
            }
        }
        for (const Entity entity : world.with<RosImu>()) {
            const RosTopic& out = world.get<RosImu>(entity)->out;
            publisher<sensor_msgs::msg::Imu>(out.topic, out.reliable);
        }
        for (const Entity entity : world.with<RosOdometry>()) {
            const RosTopic& out = world.get<RosOdometry>(entity)->out;
            publisher<nav_msgs::msg::Odometry>(out.topic, out.reliable);
        }
        for (const Entity entity : world.with<RosJointStates>()) {
            const RosJointStates& states = *world.get<RosJointStates>(entity);
            publisher<sensor_msgs::msg::JointState>(states.out.topic, states.out.reliable);
            listen(joint_commands_, entity, states.command_topic,
                   [this, entity](const auto& told) { obey_joints(entity, told); });
        }
        for (const Entity entity : world.with<RosTwist>()) {
            listen(commands_, entity, world.get<RosTwist>(entity)->topic,
                   [this, entity](const geometry_msgs::msg::Twist& twist) {
                       Command& command = commands_[entity];
                       command.velocity = from_ros(from_message(twist.linear));
                       command.turn = static_cast<float>(twist.angular.z);
                       command.time = now();
                   });
        }
        std::erase_if(commands_,
                      [&](const auto& item) { return world.get<RosTwist>(item.first) == nullptr; });
        std::erase_if(joint_commands_, [&](const auto& item) {
            return world.get<RosJointStates>(item.first) == nullptr;
        });
        std::erase_if(
            eyes_, [&](const auto& item) { return world.get<RosCamera>(item.first) == nullptr; });
    }

    template <typename Listener, typename Function>
    void listen(std::map<Entity, Listener>& listeners, Entity entity, const std::string& topic,
                Function function) {
        const auto [place, added] = listeners.try_emplace(entity);
        if (!added) return;
        using Message = typename decltype(Listener::subscription)::element_type::SubscribedType;
        if (const auto error = guarded([&] {
                place->second.subscription = node_->create_subscription<Message>(
                    topic, rclcpp::QoS(10),
                    [function](std::shared_ptr<const Message> message) { function(*message); });
            })) {
            say_once("ROS 2: cannot listen to the topic \"" + topic + "\": " + error->message);
        }
    }

    void obey_twists() {
        const World& world = simulation_.world();
        for (auto& [entity, command] : commands_) {
            const RosTwist* twist = world.get<RosTwist>(entity);
            if (twist == nullptr || command.time < 0.0) continue;
            const bool late =
                twist->timeout > 0.0f && now() - command.time > static_cast<double>(twist->timeout);
            Physics& physics = simulation_.physics();
            // Only the direction ahead counts, so that a robot on a slope does not dig into it.
            glm::vec3 ahead = pose_of(entity).rotation * glm::vec3(0.0f, 0.0f, -1.0f);
            ahead.y = 0.0f;
            if (glm::length(ahead) < 1e-3f) continue;
            ahead = glm::normalize(ahead);
            const glm::vec3 right = glm::cross(ahead, glm::vec3(0.0f, 1.0f, 0.0f));
            glm::vec3 velocity =
                late ? glm::vec3(0.0f) : right * command.velocity.x - ahead * command.velocity.z;
            velocity.y = physics.velocity(entity).y;
            physics.set_velocity(entity, velocity);
            glm::vec3 turning = physics.angular_velocity(entity);
            turning.y = late ? 0.0f : command.turn;
            physics.set_angular_velocity(entity, turning);
        }
    }

    // The hinges and slides of an entity and those below it, with their names. Parts of a prefab go
    // by their name in the prefab.
    std::vector<std::pair<std::string, Entity>> joints_of(Entity robot) const {
        const World& world = simulation_.world();
        const std::string prefix = world.name(robot) + "/";
        std::vector<std::pair<std::string, Entity>> joints;
        for (const Entity entity : world.with<Joint>()) {
            const JointType type = world.get<Joint>(entity)->type;
            if (type != JointType::kHinge && type != JointType::kSlide) continue;
            Entity above = entity;
            while (world.alive(above) && above != robot) above = world.parent(above);
            if (above != robot) continue;
            const std::string& own = world.get<Joint>(entity)->name;
            const std::string& name = own.empty() ? world.name(entity) : own;
            joints.emplace_back(name.starts_with(prefix) ? name.substr(prefix.size()) : name,
                                entity);
        }
        return joints;
    }

    void obey_joints(Entity robot, const sensor_msgs::msg::JointState& told) {
        const World& world = simulation_.world();
        const auto joints = joints_of(robot);
        for (size_t i = 0; i < told.name.size(); ++i) {
            const auto found = std::find_if(joints.begin(), joints.end(), [&](const auto& joint) {
                return joint.first == told.name[i];
            });
            if (found == joints.end()) {
                say_once("ROS 2: a command for the joint \"" + told.name[i] + "\", which " +
                         world.name(robot) + " does not have");
                continue;
            }
            Joint& joint = *world.get<Joint>(found->second);
            const std::vector<double>& values =
                joint.motor == MotorType::kSpeed ? told.velocity : told.position;
            if (i >= values.size() || !std::isfinite(values[i])) continue;
            if (joint.motor == MotorType::kNone) {
                say_once("ROS 2: a command for the joint \"" + told.name[i] +
                         "\", which has no motor");
                continue;
            }
            const auto value = static_cast<float>(values[i]);
            joint.target = joint.type == JointType::kHinge ? glm::degrees(value) : value;
        }
    }

    void send_all(const std::map<Entity, glm::vec3>& before, Errors& errors) {
        rosgraph_msgs::msg::Clock time;
        time.clock = stamp();
        clock_->publish(time);
        send_frames();
        send_bodies(before);
        send_joints();
        const World& world = simulation_.world();
        const uint64_t tick = simulation_.tick();
        for (const Entity entity : world.with<RosLidar>()) {
            const RosLidar& lidar = *world.get<RosLidar>(entity);
            if (due(tick, dt_, lidar.out.rate)) send_scan(entity, lidar);
        }
        for (const Entity entity : world.with<RosCamera>()) {
            const RosCamera camera = *world.get<RosCamera>(entity);
            if (due(tick, dt_, camera.out.rate)) send_picture(entity, camera, errors);
        }
    }

    bool moves(Entity entity) const {
        const World& world = simulation_.world();
        const RigidBody* body = world.get<RigidBody>(entity);
        return (body != nullptr && body->type != BodyType::kStatic) ||
               world.get<Wheel>(entity) != nullptr || world.get<BoneAttachment>(entity) != nullptr;
    }

    geometry_msgs::msg::TransformStamped frame(const std::string& parent, const std::string& name,
                                               const glm::vec3& position,
                                               const glm::quat& rotation) const {
        geometry_msgs::msg::TransformStamped message;
        message.header = header(parent);
        message.child_frame_id = name;
        message.transform.translation = to_message<geometry_msgs::msg::Vector3>(position);
        message.transform.rotation = to_message(rotation);
        return message;
    }

    // A frame for every entity, relative to its parent. Those that have never moved go to
    // /tf_static, which is only sent again when it changes.
    void send_frames() {
        const World& world = simulation_.world();
        tf2_msgs::msg::TFMessage moving;
        tf2_msgs::msg::TFMessage fixed;
        std::map<Entity, Place> places;
        bool changed = false;
        for (const Entity entity : world.entities()) {
            if (world.get<Transform>(entity) == nullptr) continue;
            const Entity parent = world.parent(entity);
            const bool below = world.alive(parent) && world.get<Transform>(parent) != nullptr;
            Place place;
            place.pose = below ? relative(pose_of(entity), pose_of(parent)) : pose_of(entity);
            const auto old = places_.find(entity);
            place.moves =
                moves(entity) ||
                (old != places_.end() && (old->second.moves || !(old->second.pose == place.pose)));
            changed = changed || old == places_.end() || old->second.moves != place.moves;
            (place.moves ? moving : fixed)
                .transforms.push_back(frame(below ? world.name(parent) : kWorldFrame,
                                            world.name(entity), to_ros(place.pose.position),
                                            to_ros(place.pose.rotation)));
            places.emplace(entity, place);
        }
        changed = changed || places.size() != places_.size();
        places_ = std::move(places);
        if (!moving.transforms.empty()) moving_->publish(moving);
        if (!changed) return;
        std::set<std::string> names;
        for (const Entity entity : world.with<RosCamera>()) {
            // Pictures have X to the right, Y down, and Z ahead.
            const std::string name = frame_of(entity, world.get<RosCamera>(entity)->out);
            fixed.transforms.push_back(frame(name, name + "_optical", glm::vec3(0.0f),
                                             glm::quat(0.5f, -0.5f, 0.5f, -0.5f)));
        }
        // Other programs often call the world odom or map.
        for (const Entity entity : world.with<RosOdometry>()) {
            const std::string& name = world.get<RosOdometry>(entity)->out.frame;
            if (name.empty() || name == kWorldFrame || !names.insert(name).second) continue;
            fixed.transforms.push_back(
                frame(kWorldFrame, name, glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f)));
        }
        fixed_->publish(fixed);
    }

    std::map<Entity, glm::vec3> imu_velocities() {
        std::map<Entity, glm::vec3> velocities;
        for (const Entity entity : simulation_.world().with<RosImu>()) {
            velocities[entity] = simulation_.physics().velocity(entity);
        }
        return velocities;
    }

    void send_bodies(const std::map<Entity, glm::vec3>& before) {
        const World& world = simulation_.world();
        Physics& physics = simulation_.physics();
        for (const Entity entity : world.with<RosImu>()) {
            const RosTopic& out = world.get<RosImu>(entity)->out;
            const auto old = before.find(entity);
            if (!due(simulation_.tick(), dt_, out.rate) || old == before.end()) continue;
            const glm::quat rotation = pose_of(entity).rotation;
            const glm::quat back = glm::inverse(rotation);
            const glm::vec3 acceleration =
                (physics.velocity(entity) - old->second) / static_cast<float>(dt_) - kGravity;
            sensor_msgs::msg::Imu message;
            message.header = header(frame_of(entity, out));
            message.orientation = to_message(to_ros(rotation));
            message.angular_velocity = to_message<geometry_msgs::msg::Vector3>(
                to_ros(back * physics.angular_velocity(entity)));
            message.linear_acceleration =
                to_message<geometry_msgs::msg::Vector3>(to_ros(back * acceleration));
            if (auto* topic = publisher<sensor_msgs::msg::Imu>(out.topic, out.reliable)) {
                topic->publish(message);
            }
        }
        for (const Entity entity : world.with<RosOdometry>()) {
            const RosTopic& out = world.get<RosOdometry>(entity)->out;
            if (!due(simulation_.tick(), dt_, out.rate)) continue;
            const RigidPose pose = pose_of(entity);
            const glm::quat back = glm::inverse(pose.rotation);
            nav_msgs::msg::Odometry message;
            message.header = header(out.frame.empty() ? kWorldFrame : out.frame);
            message.child_frame_id = world.name(entity);
            message.pose.pose = to_pose(pose);
            message.twist.twist.linear =
                to_message<geometry_msgs::msg::Vector3>(to_ros(back * physics.velocity(entity)));
            message.twist.twist.angular = to_message<geometry_msgs::msg::Vector3>(
                to_ros(back * physics.angular_velocity(entity)));
            if (auto* topic = publisher<nav_msgs::msg::Odometry>(out.topic, out.reliable)) {
                topic->publish(message);
            }
        }
    }

    void send_joints() {
        const World& world = simulation_.world();
        for (const Entity entity : world.with<RosJointStates>()) {
            const RosTopic& out = world.get<RosJointStates>(entity)->out;
            if (!due(simulation_.tick(), dt_, out.rate)) continue;
            sensor_msgs::msg::JointState message;
            message.header = header(frame_of(entity, out));
            for (const auto& [name, joint] : joints_of(entity)) {
                const std::optional<JointState> state = simulation_.physics().joint(joint);
                if (!state) continue;
                const bool hinge = world.get<Joint>(joint)->type == JointType::kHinge;
                const auto value = [&](float v) {
                    return static_cast<double>(hinge ? glm::radians(v) : v);
                };
                message.name.push_back(name);
                message.position.push_back(value(state->position));
                message.velocity.push_back(value(state->speed));
            }
            if (auto* topic = publisher<sensor_msgs::msg::JointState>(out.topic, out.reliable)) {
                topic->publish(message);
            }
        }
    }

    void send_scan(Entity entity, const RosLidar& lidar) {
        const World& world = simulation_.world();
        auto* scans = lidar.rings == 1 ? publisher<sensor_msgs::msg::LaserScan>(lidar.out.topic,
                                                                                lidar.out.reliable)
                                       : nullptr;
        auto* clouds = lidar.rings > 1 ? publisher<sensor_msgs::msg::PointCloud2>(
                                             lidar.out.topic, lidar.out.reliable)
                                       : nullptr;
        // Rays take time, so they are only cast for someone.
        const size_t listeners = scans != nullptr    ? scans->get_subscription_count()
                                 : clouds != nullptr ? clouds->get_subscription_count()
                                                     : 0;
        if (listeners == 0) return;
        const Entity body = body_of(world, entity);
        const RigidPose pose = pose_of(entity);
        // The last ray of a full circle would be the first one again.
        const float width = lidar.max_angle - lidar.min_angle;
        const int gaps = width >= 360.0f ? lidar.samples : std::max(lidar.samples - 1, 1);
        const float step = glm::radians(width) / static_cast<float>(gaps);
        // In the frame of the sensor in ROS. Infinite if nothing is hit.
        const auto measure = [&](int sample, float elevation) {
            const float angle = glm::radians(lidar.min_angle) + step * static_cast<float>(sample);
            const glm::vec3 direction(std::cos(elevation) * std::cos(angle),
                                      std::cos(elevation) * std::sin(angle), std::sin(elevation));
            const glm::vec3 ray = pose.rotation * from_ros(direction);
            const auto hit =
                simulation_.physics().raycast(pose.position + ray * lidar.min_range, ray,
                                              lidar.max_range - lidar.min_range, body);
            const float range =
                hit ? hit->distance + lidar.min_range : std::numeric_limits<float>::infinity();
            return std::pair(range, direction);
        };
        if (scans != nullptr) {
            sensor_msgs::msg::LaserScan message;
            message.header = header(frame_of(entity, lidar.out));
            message.angle_min = glm::radians(lidar.min_angle);
            message.angle_increment = step;
            message.angle_max = message.angle_min + step * static_cast<float>(lidar.samples - 1);
            message.scan_time = 1.0f / lidar.out.rate;
            message.range_min = lidar.min_range;
            message.range_max = lidar.max_range;
            for (int i = 0; i < lidar.samples; ++i) message.ranges.push_back(measure(i, 0).first);
            scans->publish(message);
            return;
        }
        std::vector<glm::vec3> points;
        for (int ring = 0; ring < lidar.rings; ++ring) {
            const float elevation = glm::radians(
                glm::mix(lidar.min_elevation, lidar.max_elevation,
                         static_cast<float>(ring) / static_cast<float>(lidar.rings - 1)));
            for (int i = 0; i < lidar.samples; ++i) {
                const auto [range, direction] = measure(i, elevation);
                if (std::isfinite(range)) points.push_back(direction * range);
            }
        }
        sensor_msgs::msg::PointCloud2 message;
        message.header = header(frame_of(entity, lidar.out));
        message.height = 1;
        message.width = static_cast<uint32_t>(points.size());
        message.point_step = sizeof(glm::vec3);
        message.row_step = message.point_step * message.width;
        message.is_dense = true;
        for (const char* name : {"x", "y", "z"}) {
            sensor_msgs::msg::PointField field;
            field.name = name;
            field.offset = static_cast<uint32_t>(message.fields.size() * sizeof(float));
            field.datatype = sensor_msgs::msg::PointField::FLOAT32;
            field.count = 1;
            message.fields.push_back(field);
        }
        message.data.resize(message.row_step);
        if (!points.empty()) std::memcpy(message.data.data(), points.data(), message.data.size());
        clouds->publish(message);
    }

    void send_picture(Entity entity, const RosCamera& camera, Errors& errors) {
        const std::string& name = camera.out.topic;
        const bool reliable = camera.out.reliable;
        auto* pictures = publisher<sensor_msgs::msg::Image>(name + "/image_raw", reliable);
        auto* infos = publisher<sensor_msgs::msg::CameraInfo>(name + "/camera_info", reliable);
        auto* depths = camera.depth
                           ? publisher<sensor_msgs::msg::Image>(name + "/depth/image_raw", reliable)
                           : nullptr;
        const World& world = simulation_.world();
        const Camera* lens = world.get<Camera>(entity);
        if (lens == nullptr) return;
        const auto width = static_cast<uint32_t>(camera.width);
        const auto height = static_cast<uint32_t>(camera.height);
        const std_msgs::msg::Header head = header(frame_of(entity, camera.out) + "_optical");
        if (infos != nullptr && infos->get_subscription_count() > 0) {
            // ROS counts from the middle of the first pixel.
            const double focal =
                0.5 * camera.height / std::tan(0.5 * static_cast<double>(glm::radians(lens->fov)));
            const double x = 0.5 * camera.width - 0.5;
            const double y = 0.5 * camera.height - 0.5;
            sensor_msgs::msg::CameraInfo info;
            info.header = head;
            info.width = width;
            info.height = height;
            info.distortion_model = "plumb_bob";
            info.d.assign(5, 0.0);
            info.k = {focal, 0.0, x, 0.0, focal, y, 0.0, 0.0, 1.0};
            info.r = {1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0};
            info.p = {focal, 0.0, x, 0.0, 0.0, focal, y, 0.0, 0.0, 0.0, 1.0, 0.0};
            infos->publish(info);
        }
        const bool wants_picture = pictures != nullptr && pictures->get_subscription_count() > 0;
        const bool wants_depth = depths != nullptr && depths->get_subscription_count() > 0;
        if (!wants_picture && !wants_depth) return;
        if (!gpu_) {
            GpuDeviceOptions options;
            options.device_name = gpu_name_;
            auto device = GpuDevice::create(options);
            if (!device.ok()) return errors.push_back(device.error());
            gpu_ = std::move(device.value());
        }
        Eye& eye = eyes_[entity];
        if (!eye.renderer || eye.size != glm::ivec2(camera.width, camera.height)) {
            eye.renderer.reset();
            RendererOptions options = renderer_options(settings_);
            options.picture_aspect = 0.0f;  // the bars are for players
            auto created = Renderer::create(*gpu_, width, height, options);
            if (!created.ok()) return errors.push_back(created.error());
            eye = {std::move(created.value()), {camera.width, camera.height}};
        }
        RenderScene scene =
            extract_render_scene(world, assets_, simulation_.ui(),
                                 {static_cast<float>(width), static_cast<float>(height)}, errors);
        for (std::string& line : assets_.take_messages()) messages_.push_back(std::move(line));
        if (!errors.empty()) return;
        scene.camera = *lens;
        scene.camera_world = world.world_matrix(entity);
        scene.ui = {};
        eye.renderer->render(scene);
        if (wants_picture) {
            const Result<Image> image = eye.renderer->capture("final");
            if (!image.ok()) return errors.push_back(image.error());
            const std::vector<std::byte>& pixels = image.value().pixels;
            sensor_msgs::msg::Image message;
            message.header = head;
            message.width = width;
            message.height = height;
            message.encoding = "rgb8";
            message.step = width * 3;
            message.data.resize(static_cast<size_t>(message.step) * height);
            for (size_t i = 0; i < static_cast<size_t>(width) * height; ++i) {
                std::memcpy(&message.data[i * 3], &pixels[i * 4], 3);
            }
            pictures->publish(message);
        }
        if (wants_depth) {
            const Result<Image> image = eye.renderer->capture("depth");
            if (!image.ok()) return errors.push_back(image.error());
            sensor_msgs::msg::Image message;
            message.header = head;
            message.width = width;
            message.height = height;
            message.encoding = "32FC1";
            message.step = width * static_cast<uint32_t>(sizeof(float));
            message.data.resize(static_cast<size_t>(message.step) * height);
            for (size_t i = 0; i < message.data.size(); i += sizeof(float)) {
                float depth = 0.0f;
                std::memcpy(&depth, &image.value().pixels[i], sizeof(depth));
                // REP 117: infinite where nothing is.
                if (depth <= 0.0f) depth = std::numeric_limits<float>::infinity();
                std::memcpy(&message.data[i], &depth, sizeof(depth));
            }
            depths->publish(message);
        }
    }

    // Sends calls whose service has been found, and gives up on old ones.
    void send_calls() {
        const auto time = Clock::now();
        for (Call& call : calls_) {
            if (!call.sent && call.client->service_is_ready()) {
                call.sent = call.client->async_send_request(call.request.get());
            }
            if (call.sent &&
                call.sent->wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                inbox_.emplace_back(call.number,
                                    MessageTypes::to_json(*call.response, call.sent->get().get()));
                call.number = -1;
            } else if (time > call.deadline) {
                if (call.sent) call.client->remove_pending_request(call.sent->request_id);
                inbox_.emplace_back(call.number, Json());
                call.number = -1;
            }
        }
        std::erase_if(calls_, [](const Call& call) { return call.number == -1; });
    }

    // Where a pose from a message is in the world. Nothing if its frame is unknown.
    std::optional<RigidPose> place(const std::string& frame,
                                   const geometry_msgs::msg::Pose& message) const {
        const auto& q = message.orientation;
        const glm::quat rotation(static_cast<float>(q.w), static_cast<float>(q.x),
                                 static_cast<float>(q.y), static_cast<float>(q.z));
        const glm::vec3 position = from_message(message.position);
        const float length = glm::length(rotation);
        if (!std::isfinite(length) || length < 0.5f || !std::isfinite(glm::dot(position, position)))
            return std::nullopt;
        const RigidPose pose{from_ros(position), from_ros(glm::normalize(rotation))};
        if (frame.empty() || frame == kWorldFrame) return pose;
        const World& world = simulation_.world();
        const Entity entity = world.find(frame);
        if (!world.alive(entity)) return std::nullopt;
        const RigidPose origin = pose_of(entity);
        return RigidPose{origin.position + origin.rotation * pose.position,
                         origin.rotation * pose.rotation};
    }

    void put(Entity entity, const RigidPose& pose) {
        World& world = simulation_.world();
        Transform& transform = *world.get<Transform>(entity);
        const Entity parent = world.parent(entity);
        const glm::mat4 above = world.alive(parent) ? world.world_matrix(parent) : glm::mat4(1.0f);
        transform.position = glm::vec3(glm::inverse(above) * glm::vec4(pose.position, 1.0f));
        transform.rotation = to_degrees(glm::inverse(rigid_pose(above).rotation) * pose.rotation);
    }

    bool restart(std::string& problem) {
        Errors errors;
        std::unique_ptr<World> world =
            load_scene(root_, root_ / first_scene_, errors, simulation_.world().component_types());
        if (!errors.empty()) {
            problem = to_string(errors.front());
            return false;
        }
        simulation_.restart(std::move(world), first_scene_);
        commands_.clear();
        joint_commands_.clear();
        places_.clear();
        eyes_.clear();
        follow_components();
        send_frames();
        return true;
    }

    template <typename Service, typename Function>
    void offer(const char* name, Function function) {
        services_.push_back(node_->create_service<Service>(
            name, [function](const std::shared_ptr<typename Service::Request> request,
                             std::shared_ptr<typename Service::Response> response) {
                function(*request, *response);
            }));
    }

    // Calls a function with the entity of this name, or answers that there is none.
    template <typename Response, typename Function>
    void with_entity(const std::string& name, Response& response, Function function) {
        const World& world = simulation_.world();
        const Entity entity = world.find(name);
        if (!world.alive(entity) || world.get<Transform>(entity) == nullptr) {
            return answer(
                response, SimResult::RESULT_NOT_FOUND,
                "there is no entity \"" + name + "\" (" + suggest(name, world.names()) + ")");
        }
        function(entity);
    }

    void offer_services() {
        offer<srv::GetSimulatorFeatures>("get_simulator_features", [](const auto&, auto& response) {
            using Features = simulation_interfaces::msg::SimulatorFeatures;
            response.features.features = {
                Features::SPAWNING,
                Features::DELETING,
                Features::ENTITY_STATE_GETTING,
                Features::ENTITY_STATE_SETTING,
                Features::SIMULATION_RESET,
                Features::SIMULATION_STATE_GETTING,
                Features::SIMULATION_STATE_SETTING,
                Features::SIMULATION_STATE_PAUSE,
                Features::STEP_SIMULATION_SINGLE,
                Features::STEP_SIMULATION_MULTIPLE,
            };
            response.features.spawn_formats = {"prefab.json"};
            response.features.custom_info =
                "Kiln. The uri of something to spawn is the path of a prefab in the project";
        });
        offer<srv::GetSimulationState>("get_simulation_state", [this](const auto&, auto& response) {
            response.state.state = state_;
            answer(response, SimResult::RESULT_OK);
        });
        offer<srv::SetSimulationState>(
            "set_simulation_state", [this](const auto& request, auto& response) {
                using Response = srv::SetSimulationState::Response;
                const uint8_t wanted = request.state.state;
                if (wanted > SimState::STATE_QUITTING) {
                    return answer(response, SimResult::RESULT_FEATURE_UNSUPPORTED,
                                  "a game can be stopped, played, paused, or quit");
                }
                if (wanted == state_) {
                    return answer(response, int{Response::ALREADY_IN_TARGET_STATE},
                                  "nothing to change");
                }
                if (wanted == SimState::STATE_PAUSED && state_ == SimState::STATE_STOPPED) {
                    return answer(response, int{Response::INCORRECT_TRANSITION},
                                  "a stopped game must play before it can be paused");
                }
                if (std::string problem; wanted == SimState::STATE_STOPPED && !restart(problem)) {
                    return answer(response, int{Response::STATE_TRANSITION_ERROR}, problem);
                }
                state_ = wanted;
                answer(response, SimResult::RESULT_OK);
            });
        offer<srv::StepSimulation>("step_simulation", [this](const auto& request, auto& response) {
            if (state_ != SimState::STATE_PAUSED) {
                return answer(response, SimResult::RESULT_INCORRECT_STATE,
                              "only a paused game can make steps");
            }
            for (uint64_t i = 0; i < request.steps && rclcpp::ok(); ++i) {
                step(*errors_);
                if (errors_->empty()) continue;
                return answer(response, SimResult::RESULT_OPERATION_FAILED,
                              to_string(errors_->front()));
            }
            answer(response, SimResult::RESULT_OK);
        });
        offer<srv::ResetSimulation>("reset_simulation", [this](const auto& request,
                                                               auto& response) {
            using Request = srv::ResetSimulation::Request;
            if (request.scope != Request::SCOPE_DEFAULT && request.scope != Request::SCOPE_ALL) {
                return answer(response, SimResult::RESULT_FEATURE_UNSUPPORTED,
                              "only everything can be reset, with scope 0");
            }
            if (std::string problem; !restart(problem)) {
                return answer(response, SimResult::RESULT_OPERATION_FAILED, problem);
            }
            answer(response, SimResult::RESULT_OK);
        });
        offer_entity_services();
    }

    void offer_entity_services() {
        offer<srv::GetEntities>("get_entities", [this](const auto& request, auto& response) {
            if (!request.filters.categories.empty() || !request.filters.tags.tags.empty()) {
                return answer(response, SimResult::RESULT_FEATURE_UNSUPPORTED,
                              "entities have no categories or tags");
            }
            if (request.filters.bounds.type != simulation_interfaces::msg::Bounds::TYPE_EMPTY) {
                return answer(response, SimResult::RESULT_FEATURE_UNSUPPORTED,
                              "entities cannot be found by bounds");
            }
            const World& world = simulation_.world();
            const auto error = guarded([&] {
                const std::regex pattern(request.filters.filter, std::regex::extended);
                for (const Entity entity : world.entities()) {
                    if (world.get<Transform>(entity) == nullptr) continue;
                    const std::string& name = world.name(entity);
                    if (request.filters.filter.empty() || std::regex_search(name, pattern)) {
                        response.entities.push_back(name);
                    }
                }
            });
            if (error) {
                return answer(response, SimResult::RESULT_OPERATION_FAILED,
                              "the filter is not a regular expression: " + error->message);
            }
            answer(response, SimResult::RESULT_OK);
        });
        offer<srv::GetEntityState>("get_entity_state", [this](const auto& request, auto& response) {
            with_entity(request.entity, response, [&](Entity entity) {
                Physics& physics = simulation_.physics();
                response.state.header = header(kWorldFrame);
                response.state.pose = to_pose(pose_of(entity));
                response.state.twist.linear =
                    to_message<geometry_msgs::msg::Vector3>(to_ros(physics.velocity(entity)));
                response.state.twist.angular = to_message<geometry_msgs::msg::Vector3>(
                    to_ros(physics.angular_velocity(entity)));
                answer(response, SimResult::RESULT_OK);
            });
        });
        offer<srv::SetEntityState>("set_entity_state", [this](const auto& request, auto& response) {
            with_entity(request.entity, response, [&](Entity entity) {
                const auto pose = place(request.state.header.frame_id, request.state.pose);
                if (!pose) {
                    return answer(response, int{srv::SetEntityState::Response::INVALID_POSE},
                                  "the pose is not valid, or its frame is not an entity");
                }
                put(entity, *pose);
                Physics& physics = simulation_.physics();
                physics.set_velocity(entity, from_ros(from_message(request.state.twist.linear)));
                physics.set_angular_velocity(entity,
                                             from_ros(from_message(request.state.twist.angular)));
                answer(response, SimResult::RESULT_OK);
            });
        });
        offer<srv::DeleteEntity>("delete_entity", [this](const auto& request, auto& response) {
            with_entity(request.entity, response, [&](Entity entity) {
                simulation_.world().destroy(entity);
                answer(response, SimResult::RESULT_OK);
            });
        });
        offer<srv::SpawnEntity>("spawn_entity", [this](const auto& request, auto& response) {
            spawn(request, response);
        });
    }

    void spawn(const srv::SpawnEntity::Request& request, srv::SpawnEntity::Response& response) {
        using Response = srv::SpawnEntity::Response;
        World& world = simulation_.world();
        const std::string file = path_of(request);
        if (file.empty()) {
            return answer(response, int{Response::NO_RESOURCE}, "uri must be the path of a prefab");
        }
        if (!file.ends_with(".prefab.json")) {
            return answer(response, int{Response::UNSUPPORTED_FORMAT},
                          "only .prefab.json files of the project can be spawned");
        }
        const auto pose = place(request.initial_pose.header.frame_id, request.initial_pose.pose);
        if (!pose) {
            return answer(response, int{Response::INVALID_POSE},
                          "the pose is not valid, or its frame is not an entity");
        }
        const std::string stem = !request.name.empty()
                                     ? request.name
                                     : std::filesystem::path(file).stem().stem().generic_string();
        std::string name = stem;
        const bool rename = request.allow_renaming || request.name.empty();
        for (int i = 2; rename && world.alive(world.find(name)); ++i) {
            name = stem + "_" + std::to_string(i);
        }
        if (world.alive(world.find(name))) {
            return answer(response, int{Response::NAME_NOT_UNIQUE},
                          "there already is an entity \"" + name + "\"");
        }
        Errors errors;
        const Entity entity = loader_.spawn(world, name, file, Json::object(), errors);
        if (!errors.empty()) {
            if (world.alive(entity)) world.destroy(entity);
            return answer(response, int{Response::RESOURCE_PARSE_ERROR}, to_string(errors.front()));
        }
        if (world.get<Transform>(entity) != nullptr) put(entity, *pose);
        response.entity_name = name;
        answer(response, SimResult::RESULT_OK);
    }

    // Newer versions of the message have the path one level deeper.
    static std::string path_of(const auto& request) {
        if constexpr (requires { request.entity_resource.uri; }) {
            return request.entity_resource.uri;
        } else {
            return request.uri;
        }
    }

    struct Place {
        RigidPose pose;  // relative to the parent
        bool moves = false;
    };

    std::filesystem::path root_;
    ProjectSettings settings_;
    std::string gpu_name_;
    Simulation& simulation_;
    std::string first_scene_;
    SceneLoader loader_;
    double dt_;
    uint8_t state_ = SimState::STATE_PLAYING;
    Errors* errors_ = nullptr;  // while serving
    std::vector<std::string> messages_;
    std::set<std::string> said_;

    std::unique_ptr<GpuDevice> gpu_;
    AssetCache assets_;
    std::map<Entity, Eye> eyes_;  // the renderer of each camera
    std::map<Entity, Place> places_;

    rclcpp::Node::SharedPtr node_;
    rclcpp::executors::SingleThreadedExecutor executor_;
    rclcpp::Publisher<rosgraph_msgs::msg::Clock>::SharedPtr clock_;
    rclcpp::Publisher<tf2_msgs::msg::TFMessage>::SharedPtr moving_;
    rclcpp::Publisher<tf2_msgs::msg::TFMessage>::SharedPtr fixed_;
    std::vector<rclcpp::ServiceBase::SharedPtr> services_;
    std::map<std::string, rclcpp::PublisherBase::SharedPtr> publishers_;
    std::map<Entity, Command> commands_;
    std::map<Entity, JointCommand> joint_commands_;

    // Of scripts. The types must outlive everything that uses them.
    MessageTypes types_;
    std::map<std::pair<std::string, std::string>, rclcpp::GenericPublisher::SharedPtr>
        script_publishers_;
    std::map<std::pair<std::string, std::string>, rclcpp::GenericClient::SharedPtr> clients_;
    std::vector<rclcpp::GenericSubscription::SharedPtr> subscriptions_;
    std::vector<Call> calls_;
    std::deque<std::pair<int, Json>> inbox_;
};

}  // namespace

Result<std::unique_ptr<RosNode>> RosNode::open(std::filesystem::path root,
                                               const ProjectSettings& settings, std::string gpu,
                                               Simulation& simulation) {
    try {
        if (!rclcpp::ok()) rclcpp::init(0, nullptr);
        return std::unique_ptr<RosNode>(
            std::make_unique<Node>(std::move(root), settings, std::move(gpu), simulation));
    } catch (const std::exception& error) {
        return Error{std::string("cannot start the ROS 2 node: ") + error.what()};
    }
}

}  // namespace kiln
