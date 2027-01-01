#pragma once

#include <functional>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <memory>
#include <string>
#include <vector>

#include "kiln/scene/component_storage.h"
#include "kiln/scene/struct_type.h"

namespace kiln {

struct Transform {
    glm::vec3 position{0.0f};
    glm::vec3 rotation{0.0f};
    glm::vec3 scale{1.0f};

    bool operator==(const Transform&) const = default;
    glm::mat4 matrix() const;
};

struct Camera {
    float fov = 60.0f;
    float near_plane = 0.1f;
    float far_plane = 1000.0f;
    float exposure = 0.0f;
    float bloom = 0.04f;
    float f_stop = 0.0f;
    float focus = 5.0f;
    float shutter = 0.0f;
    float sharpness = 0.25f;
};

// Lets the camera get used to dark and bright places.
struct AutoExposure {
    float strength = 0.7f;
    float min = -4.0f;
    float max = 6.0f;
    float to_dark = 2.5f;
    float to_bright = 0.8f;
};

// Splits the picture of a camera in two, to compare what each side shows.
struct Compare {
    float split = 0.5f;
    float angle = 0.0f;
    float line = 3.0f;
    glm::vec3 line_color{1.0f};
    std::string left_camera;
    bool left_draws_all = false;
};
enum class PictureSide { kLeft, kRight };
struct CompareSide {
    PictureSide side = PictureSide::kLeft;
};

enum class FilmLook { kNeutral, kFilm };

// How the picture of a camera is finished.
struct Film {
    FilmLook look = FilmLook::kFilm;
    float contrast = 1.0f;
    float saturation = 1.0f;
    glm::vec3 shadows{1.0f};
    glm::vec3 highlights{1.0f};
    float vignette = 0.0f;
    float grain = 0.0f;
    float fringe = 0.0f;
    float streaks = 0.0f;
    std::string shader;
    NumbersByName parameters;
};

// The angles that Transform::rotation has for this rotation.
glm::vec3 to_degrees(const glm::quat& rotation);

struct Mesh {
    std::string source;
    std::string material;
    bool visible = true;
    bool casts_shadows = true;
    std::string rig;
    std::string copies;
    float min_distance = 0.0f;
    float max_distance = 0.0f;
    float dissolve = 0.0f;
    bool only_shadow = false;
    NumbersByName parameters;
    bool decals = true;
    NumbersByName blend_shapes;
};

struct GroundCover {
    std::string source;
    std::string material;
    float density = 4.0f;
    float distance = 60.0f;
    float min_size = 0.8f;
    float max_size = 1.2f;
    int layer = 0;
    float max_slope = 40.0f;
    bool casts_shadows = false;
    int seed = 0;
};

struct Grass {
    float density = 500.0f;
    float distance = 60.0f;
    float height = 0.3f;
    float width = 0.006f;
    float bend = 0.5f;
    float clumping = 0.5f;
    float clump_size = 0.6f;
    glm::vec3 color{0.02f, 0.05f, 0.01f};
    glm::vec3 tip_color{0.12f, 0.2f, 0.04f};
    float dry = 0.05f;
    glm::vec3 dry_color{0.3f, 0.24f, 0.1f};
    float roughness = 0.6f;
    float translucency = 0.5f;
    float wind = 3.0f;
    float wind_direction = 0.0f;
    int layer = 0;
    float max_slope = 40.0f;
    bool casts_shadows = false;
    int seed = 0;
};

struct Animator {
    std::string animation;
    float speed = 1.0f;
    float fade = 0.15f;
    bool once = false;
    std::string blend_animation;
    float blend = 0.0f;
    float from = 0.0f;
    float to = 0.0f;
};

enum class ParticleLook { kSmoke, kSpark, kImage };

struct Particles {
    ParticleLook look = ParticleLook::kSmoke;
    std::string image;
    bool emitting = true;
    float rate = 20.0f;
    float life = 1.0f;
    float speed = 1.0f;
    float spread = 25.0f;
    float radius = 0.0f;
    float inherit = 0.0f;
    float gravity = 0.0f;
    float drag = 0.0f;
    float size = 0.3f;
    float end_size = 1.0f;
    float stretch = 0.0f;
    glm::vec3 color{1.0f};
    glm::vec3 end_color{1.0f};
    float opacity = 0.5f;
    float glow = 0.0f;
};

enum class SwarmLook { kSolid, kGlow };

// Particles by the hundred thousand, which only the GPU knows.
struct Swarm {
    SwarmLook look = SwarmLook::kGlow;
    int count = 10000;
    glm::vec3 box{0.0f};
    bool round = false;
    bool fill = false;
    bool around_camera = false;
    float life = 2.0f;
    bool loop = true;
    float start = 0.0f;
    float speed = 1.0f;
    float spread = 25.0f;
    float gravity = 0.0f;
    float drag = 0.0f;
    glm::vec3 wind{0.0f};
    float turbulence = 0.0f;
    float turbulence_size = 1.0f;
    float turbulence_speed = 1.0f;
    float swirl = 0.0f;
    bool lands = false;
    float ground = 0.0f;
    float bounce = 0.0f;
    float size = 0.02f;
    float end_size = 1.0f;
    float stretch = 0.0f;
    glm::vec3 color{1.0f};
    glm::vec3 end_color{1.0f};
    float brightness = 1.0f;
    int seed = 0;
};

// Keeps an entity at a bone of its parent.
struct BoneAttachment {
    std::string bone;
};

enum class LightType { kDirectional, kPoint, kSpot, kArea };

struct Light {
    LightType type = LightType::kDirectional;
    glm::vec3 color{1.0f};
    float intensity = 1.0f;
    float range = 10.0f;
    float inner_angle = 20.0f;
    float outer_angle = 30.0f;
    bool shadows = true;
    float angle = 0.5f;
    float radius = 0.05f;
    float width = 1.0f;
    float height = 1.0f;
    float shadow_distance = 100.0f;
};

// Light that arrives from every direction, and fills the background.
struct Environment {
    glm::vec3 color{1.0f};
    float intensity = 1.0f;
    float occlusion_radius = 1.0f;
    std::string image;
    float rotation = 0.0f;
    bool sun = true;
    float sun_shadow_distance = 100.0f;
};

// A sky that is calculated: air, clouds, the sun, the moon, and stars at a time of the day.
struct Atmosphere {
    float time = 12.0f;
    float latitude = 50.0f;
    float day = 172.0f;
    float north = 0.0f;
    float sunlight = 1.0f;
    float moonlight = 1.0f;
    float stars = 1.0f;
    float haze = 1.0f;
    float clouds = 0.35f;
    float cloud_height = 1500.0f;
    float cloud_thickness = 1300.0f;
    float cloud_density = 1.0f;
    float wind = 10.0f;
    float wind_direction = 0.0f;
    float shadow_distance = 100.0f;
    float air_before_land = 0.0f;
};

// A box in which light bounces between surfaces.
struct LightProbes {
    glm::vec3 size{20.0f, 5.0f, 20.0f};
    float spacing = 1.0f;
};

struct Fog {
    glm::vec3 color{1.0f};
    float density = 0.0f;
    float height = 0.0f;
    float falloff = 0.0f;
    float shafts = 0.0f;
};

// A picture on the surfaces around it, such as a bullet hole.
struct Decal {
    std::string material;
    glm::vec3 size{1.0f, 1.0f, 0.5f};
    float opacity = 1.0f;
    float angle = 70.0f;
    int order = 0;
};

// Shows the surroundings of an entity in its own surface.
struct Mirror {
    float radius = 1.0f;
    int resolution = 256;
};

// A lake, river, or sea with waves.
struct Water {
    float width = 100.0f;
    float length = 100.0f;
    glm::vec3 color{0.02f, 0.1f, 0.12f};
    float clarity = 5.0f;
    float wind = 5.0f;
    float direction = 0.0f;
    float fetch = 0.0f;
    float waves = 1.0f;
    float choppiness = 1.0f;
    float foam = 1.0f;

    bool operator==(const Water&) const = default;
};

// A box in which water flows over and around colliders.
struct Fluid {
    glm::vec3 size{4.0f, 3.0f, 4.0f};
    float detail = 0.05f;
    int count = 200000;
    glm::vec3 color{0.02f, 0.1f, 0.12f};
    float clarity = 5.0f;
    float foam = 1.0f;

    bool operator==(const Fluid&) const = default;
};

struct FluidSource {
    float flow = 20.0f;
    float radius = 0.1f;
};

enum class ColliderShape { kBox, kSphere, kCapsule, kCylinder, kMesh, kHull };

struct Collider {
    ColliderShape shape = ColliderShape::kBox;
    glm::vec3 size{1.0f};
    float radius = 0.5f;
    float height = 2.0f;
    std::string source;
    float friction = 0.5f;
    float bounce = 0.0f;
    bool sensor = false;
    bool part = false;

    bool operator==(const Collider&) const = default;
};

enum class BodyType { kDynamic, kKinematic, kStatic };

struct RigidBody {
    BodyType type = BodyType::kDynamic;
    float mass = 1.0f;
    float gravity = 1.0f;
    bool lock_rotation = false;
    float damping = 0.05f;
    float angular_damping = 0.05f;
    glm::vec3 center_of_mass{0.0f};
    float buoyancy = 1.0f;

    bool operator==(const RigidBody&) const = default;
};

enum class JointType { kFixed, kHinge, kSlide, kBall, kRope };
enum class MotorType { kNone, kSpeed, kPosition };

// Holds a moving body to another one, or to the world.
struct Joint {
    JointType type = JointType::kHinge;
    std::string to;
    glm::vec3 anchor{0.0f};
    glm::vec3 to_anchor{0.0f};
    glm::vec3 axis{0.0f, 1.0f, 0.0f};
    float min = 0.0f;
    float max = 0.0f;
    float start = 0.0f;
    float length = 1.0f;
    MotorType motor = MotorType::kNone;
    float target = 0.0f;
    float strength = 100.0f;
    float speed = 0.0f;
    float friction = 0.0f;
    bool collide = false;
    std::string name;

    bool operator==(const Joint&) const = default;
};

// The engine, brakes, and controls of a body that drives on the wheels below it.
struct Vehicle {
    float throttle = 0.0f;
    float steer = 0.0f;
    float brake = 0.0f;
    float handbrake = 0.0f;

    struct Setup {
        float engine_torque = 500.0f;
        float max_rpm = 7000.0f;
        float gear_ratio = 3.42f;
        float shift_seconds = 0.15f;
        float anti_roll = 1000.0f;

        bool operator==(const Setup&) const = default;
    } setup;
};

struct Wheel {
    float radius = 0.35f;
    float width = 0.25f;
    float max_steer = 0.0f;
    bool driven = false;
    float brake_torque = 1500.0f;
    float handbrake_torque = 0.0f;
    float travel = 0.3f;
    float stiffness = 1.8f;
    float damping = 0.6f;
    float grip = 1.0f;

    bool operator==(const Wheel&) const = default;
};

struct AudioSource {
    std::string clip;
    float volume = 1.0f;
    float pitch = 1.0f;
    bool loop = false;
    bool play_on_start = true;
    std::string group;
    bool spatial = false;
    float min_distance = 1.0f;
    float max_distance = 50.0f;
    float doppler = 1.0f;
};

struct AudioListener {
    float volume = 1.0f;
};

struct AudioRays {
    float reverb = 0.5f;
    float muffling = 1.0f;
    float absorption = 0.15f;
    float damping = 0.5f;
    int rays = 16;
};

enum class AudioEffectTarget { kSource, kGroup, kEverything };

struct AudioEffect {
    AudioEffectTarget applies_to = AudioEffectTarget::kSource;
    std::string group;
    float low_pass = 20000.0f;
    float high_pass = 0.0f;
    float distortion = 0.0f;
    float reverb = 0.0f;
    float reverb_seconds = 1.0f;
    float reverb_damping = 0.5f;
};

struct Script {
    std::string source;
};

// In reading order, so that column = index % 3 and row = index / 3.
enum class UiAnchor {
    kTopLeft,
    kTop,
    kTopRight,
    kLeft,
    kCenter,
    kRight,
    kBottomLeft,
    kBottom,
    kBottomRight
};
enum class UiStack { kNone, kRow, kColumn };

struct UiBox {
    UiAnchor anchor = UiAnchor::kTopLeft;
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    bool fill_x = false;
    bool fill_y = false;
    UiStack stack = UiStack::kNone;
    float gap = 0.0f;
    float padding = 0.0f;
    glm::vec3 color{0.0f};
    float opacity = 0.0f;
    float corner_radius = 0.0f;
    bool follow = false;
    bool visible = true;
};

enum class TextAlign { kLeft, kCenter, kRight };

struct Text {
    std::string value;
    float size = 24.0f;
    glm::vec3 color{1.0f};
    bool bold = false;
    std::string font;
    float opacity = 1.0f;
    float shadow = 0.0f;
    TextAlign align = TextAlign::kLeft;
};
struct UiImage {
    std::string source;
    glm::vec3 color{1.0f};
    float opacity = 1.0f;
    float rotation = 0.0f;
};
struct Button {
    glm::vec3 hover_color{0.25f};
    glm::vec3 pressed_color{0.1f};
    bool enabled = true;
    bool selected = false;
};

struct Slider {
    float value = 0.0f;
    float min = 0.0f;
    float max = 1.0f;
    float step = 0.0f;
    glm::vec3 track_color{0.05f};
    glm::vec3 fill_color{0.1f, 0.35f, 0.9f};
    glm::vec3 knob_color{0.9f};
};
struct Toggle {
    bool on = false;
    glm::vec3 off_color{0.05f};
    glm::vec3 on_color{0.1f, 0.35f, 0.9f};
    glm::vec3 knob_color{0.9f};
};
struct TextInput {
    std::string placeholder;
    int max_length = 100;
};
struct Scroll {
    float offset = 0.0f;
    glm::vec3 bar_color{0.5f};
};

// How a robot part talks to ROS 2. These do nothing unless the game runs with --ros.
struct RosTopic {
    std::string topic;
    std::string frame;
    float rate = 30.0f;
    bool reliable = false;
};
struct RosCamera {
    RosTopic out{"camera", "", 30.0f};
    int width = 640;
    int height = 480;
    bool depth = false;
};
struct RosLidar {
    RosTopic out{"scan", "", 10.0f};
    int samples = 360;
    int rings = 1;
    float min_angle = -180.0f;
    float max_angle = 180.0f;
    float min_elevation = -15.0f;
    float max_elevation = 15.0f;
    float min_range = 0.1f;
    float max_range = 30.0f;
};
struct RosImu {
    RosTopic out{"imu", "", 60.0f};
};
struct RosOdometry {
    RosTopic out{"odom", "world", 30.0f, true};
};
struct RosJointStates {
    RosTopic out{"joint_states", "", 30.0f, true};
    std::string command_topic = "joint_command";
};
struct RosTwist {
    std::string topic = "cmd_vel";
    float timeout = 0.5f;
};

// Its address stands for the type. Not constant, because linkers may merge equal constants.
template <typename T>
inline char component_id = 0;

struct ComponentType {
    StructType layout;
    const void* id;
    std::function<std::unique_ptr<ComponentStorageBase>()> make_storage;
};

using ComponentTypes = std::shared_ptr<const std::vector<ComponentType>>;

// The component types of Kiln itself, in the order components are written to scene files. A World
// also has those of the extensions that its project uses.
const ComponentTypes& builtin_component_types();
const std::vector<ComponentType>& component_types();
const ComponentType* find_component_type(const std::string& name);

// Mesh sources that are built in rather than loaded from a file.
const std::vector<std::string>& builtin_meshes();
bool is_builtin_mesh(const std::string& name);

}  // namespace kiln
