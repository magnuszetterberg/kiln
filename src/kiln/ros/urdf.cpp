#include "kiln/ros/urdf.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <locale>
#include <map>
#include <optional>
#include <set>
#include <sstream>

#include "kiln/assets/model.h"
#include "kiln/core/text.h"
#include "kiln/core/xml.h"
#include "kiln/ros/frames.h"
#include "kiln/scene/components.h"

namespace kiln {
namespace {

namespace fs = std::filesystem;

struct Shape {
    Json collider;  // without the part field
    Json mesh;
    glm::vec3 scale{1.0f};
    glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};  // of the mesh file, whose axes are those of ROS
    float volume = 0.0f;                     // in cubic meters, after scaling
    glm::vec3 middle{0.0f};                  // center of mass, after scaling and turning
};

// Where things of a body are balanced.
struct Balance {
    float weight = 0.0f;
    glm::vec3 sum{0.0f};

    void add(float amount, glm::vec3 at) {
        weight += amount;
        sum += amount * at;
    }
    glm::vec3 middle() const { return weight > 0.0f ? sum / weight : glm::vec3(0.0f); }
};

Json to_json(glm::vec3 v) {
    // Turning by angles in radians leaves digits that nobody wrote.
    const auto rounded = [](float value) {
        const double result = std::round(static_cast<double>(value) * 1e5) / 1e5;
        return result == 0.0 ? 0.0 : result;
    };
    return Json::array({rounded(v.x), rounded(v.y), rounded(v.z)});
}

RigidPose combine(const RigidPose& outer, const RigidPose& inner) {
    return {outer.position + outer.rotation * inner.position, outer.rotation * inner.rotation};
}

class Importer {
public:
    Importer(fs::path file, std::string name, bool fixed_base)
        : file_(std::move(file)), name_(std::move(name)), fixed_base_(fixed_base) {}

    Result<ImportedRobot> run() {
        const Result<std::string> text = read_file(file_);
        if (!text.ok()) return text.error();
        const Result<XmlElement> parsed = parse_xml(text.value(), file_.generic_string());
        if (!parsed.ok()) return parsed.error();
        const XmlElement& robot = parsed.value();
        if (robot.name != "robot") return error(robot, "the outermost element must be <robot>");
        for (const auto& [key, value] : robot.attributes) {
            if (key == "xmlns:xacro") uses_xacro_ = true;
        }
        if (const auto problem = read_links_and_joints(robot)) return *problem;
        if (const auto problem = add_link(root_, "", RigidPose())) return *problem;
        robot_.prefab = {{"entities", std::move(entities_)}};
        return std::move(robot_);
    }

private:
    using Problem = std::optional<Error>;

    Error error(const XmlElement& at, std::string message, std::string hint = "") const {
        return {std::move(message), std::move(hint), file_.generic_string(), at.line};
    }
    void note(const std::string& text) {
        if (std::find(robot_.notes.begin(), robot_.notes.end(), text) == robot_.notes.end()) {
            robot_.notes.push_back(text);
        }
    }

    // Reads numbers that are separated by spaces. Fails if there are not exactly as many as wanted.
    template <size_t Count>
    Problem numbers(const XmlElement& element, const std::string& attribute,
                    std::array<float, Count>& values) const {
        const auto found = element.attributes.find(attribute);
        if (found == element.attributes.end()) return std::nullopt;
        std::istringstream words(found->second);
        words.imbue(std::locale::classic());
        for (float& value : values) {
            double number = 0.0;
            if (words >> number && std::isfinite(number)) {
                value = static_cast<float>(number);
                continue;
            }
            return error(element,
                         attribute + "=\"" + found->second + "\" must have " +
                             std::to_string(Count) + (Count == 1 ? " number" : " numbers"),
                         uses_xacro_
                             ? "this is a xacro file, so first run `xacro in.xacro > out.urdf`"
                             : "");
        }
        return std::nullopt;
    }
    Problem number(const XmlElement& element, const std::string& attribute, float& value) const {
        std::array<float, 1> values = {value};
        const Problem problem = numbers(element, attribute, values);
        value = values[0];
        return problem;
    }
    Problem vector(const XmlElement& element, const std::string& attribute,
                   glm::vec3& value) const {
        std::array<float, 3> values = {value.x, value.y, value.z};
        const Problem problem = numbers(element, attribute, values);
        value = {values[0], values[1], values[2]};
        return problem;
    }
    // The <origin> of an element, in the axes of Kiln.
    Problem origin(const XmlElement& element, RigidPose& pose) const {
        const XmlElement* found = element.child("origin");
        if (found == nullptr) return std::nullopt;
        glm::vec3 position(0.0f);
        glm::vec3 angles(0.0f);
        if (const auto problem = vector(*found, "xyz", position)) return problem;
        if (const auto problem = vector(*found, "rpy", angles)) return problem;
        const glm::quat rotation = glm::angleAxis(angles.z, glm::vec3(0, 0, 1)) *
                                   glm::angleAxis(angles.y, glm::vec3(0, 1, 0)) *
                                   glm::angleAxis(angles.x, glm::vec3(1, 0, 0));
        pose = {from_ros(position), from_ros(rotation)};
        return std::nullopt;
    }

    Problem read_links_and_joints(const XmlElement& robot) {
        for (const XmlElement& element : robot.children) {
            const std::string name = element.attribute("name");
            if (element.name.starts_with("xacro:")) {
                return error(element, "this file has xacro commands",
                             "first run `xacro in.xacro > out.urdf`");
            }
            if (element.name == "material") materials_[name] = &element;
            if (element.name != "link" && element.name != "joint") continue;
            if (name.empty() || name.find('/') != std::string::npos) {
                return error(element, "every " + element.name + " needs a name without /");
            }
            auto& all = element.name == "link" ? links_ : joints_;
            if (!all.emplace(name, &element).second) {
                return error(element, "there are two " + element.name + "s named \"" + name + "\"");
            }
        }
        if (links_.empty()) return error(robot, "the robot has no links");
        std::set<std::string> held;
        for (const auto& [name, joint] : joints_) {
            const std::string parent = joint_end(*joint, "parent");
            const std::string child = joint_end(*joint, "child");
            for (const std::string& end : {parent, child}) {
                if (!links_.contains(end)) {
                    return error(*joint, "the joint \"" + name + "\" uses the link \"" + end +
                                             "\", which does not exist");
                }
            }
            if (!held.insert(child).second) {
                return error(*joint, "the link \"" + child + "\" is the child of two joints");
            }
            below_[parent].push_back(joint);
        }
        for (const auto& [name, link] : links_) {
            if (held.contains(name)) continue;
            if (!root_.empty()) {
                return error(*link,
                             "nothing holds the links \"" + root_ + "\" and \"" + name + "\"",
                             "only one link can be without a joint above it");
            }
            root_ = name;
        }
        if (root_.empty()) return error(robot, "the joints form a circle");
        return std::nullopt;
    }

    static std::string joint_end(const XmlElement& joint, const char* which) {
        const XmlElement* end = joint.child(which);
        return end == nullptr ? "" : end->attribute("link");
    }

    // A name that no entity has yet.
    std::string free_name(const std::string& wanted) {
        std::string name = wanted;
        for (int i = 2; links_.contains(name) || entities_.contains(name); ++i) {
            name = wanted + "_" + std::to_string(i);
        }
        return name;
    }

    static Json transform_of(const RigidPose& pose, glm::vec3 scale = glm::vec3(1.0f)) {
        Json transform = Json::object();
        const Json position = to_json(pose.position);
        const Json rotation = to_json(to_degrees(pose.rotation));
        if (position != to_json(glm::vec3(0.0f))) transform["position"] = position;
        if (rotation != to_json(glm::vec3(0.0f))) transform["rotation"] = rotation;
        if (scale != glm::vec3(1.0f)) transform["scale"] = to_json(scale);
        return transform;
    }

    // Adds a link, all links that are fixed to it, and those that joints hold to it.
    Problem add_link(const std::string& name, const std::string& parent, const RigidPose& place,
                     Json joint = nullptr) {
        // The entity comes before the ones below it.
        entities_[name] = Json::object();
        Balance weights;
        Balance volumes;
        std::vector<const XmlElement*> held;
        if (const auto problem = add_shapes(name, RigidPose(), weights, volumes, held)) {
            return problem;
        }

        Json& entity = entities_[name];
        if (!parent.empty()) entity["parent"] = parent;
        entity["transform"] = transform_of(place);
        const bool is_static = parent.empty() && (fixed_base_ || name == "world");
        const bool has_shape = volumes.weight > 0.0f;
        if (has_shape || !is_static) {
            Json body = Json::object();
            if (is_static) {
                body["type"] = "static";
            } else if (weights.weight > 0.0f) {
                body["mass"] = weights.weight;
                const glm::vec3 offset = weights.middle() - volumes.middle();
                if (glm::length(offset) > 1e-3f) body["center_of_mass"] = to_json(offset);
            } else {
                note("\"" + name + "\" has no mass, so it weighs 1 kg");
            }
            entity["rigid_body"] = body;
        }
        if (!has_shape && !is_static) {
            entity["collider"] = {{"shape", "sphere"}, {"radius", 0.02}, {"sensor", true}};
            note("\"" + name + "\" has no collision shape, so it goes through things");
        }
        if (!joint.is_null()) entity["joint"] = std::move(joint);
        if (parent.empty()) entity["ros_joint_states"] = Json::object();

        for (const XmlElement* next : held) {
            if (const auto problem = add_joint(*next)) return problem;
        }
        return std::nullopt;
    }

    // Adds what a link looks like and how it collides, and goes on with the links fixed to it.
    // Place is where the link is in its body. Finds the joints that hold other bodies.
    Problem add_shapes(const std::string& name, const RigidPose& place, Balance& weights,
                       Balance& volumes, std::vector<const XmlElement*>& held) {
        const XmlElement& link = *links_.at(name);
        if (const XmlElement* inertial = link.child("inertial")) {
            RigidPose middle;
            float mass = 0.0f;
            if (const auto problem = origin(*inertial, middle)) return problem;
            if (const XmlElement* element = inertial->child("mass")) {
                if (const auto problem = number(*element, "value", mass)) return problem;
            }
            if (mass < 0.0f) return error(*inertial, "the mass must not be negative");
            weights.add(mass, combine(place, middle).position);
        }
        for (const XmlElement& element : link.children) {
            const bool collision = element.name == "collision";
            if (!collision && element.name != "visual") continue;
            RigidPose at;
            if (const auto problem = origin(element, at)) return problem;
            std::optional<Shape> shape;
            if (const auto problem = read_shape(element, shape)) return problem;
            if (!shape) continue;
            Json entity = {{"parent", name}};
            const RigidPose turned = combine(at, {glm::vec3(0.0f), shape->turn});
            entity["transform"] = transform_of(turned, shape->scale);
            if (collision) {
                entity["collider"] = shape->collider;
                entity["collider"]["part"] = true;
                const RigidPose whole = combine(place, at);
                volumes.add(shape->volume, whole.position + whole.rotation * shape->middle);
            } else {
                Json mesh = shape->mesh;
                if (const auto problem = read_material(element, mesh)) return problem;
                entity["mesh"] = mesh;
            }
            entities_[free_name(name + (collision ? "_collision" : "_visual"))] = entity;
        }
        const auto below = below_.find(name);
        if (below == below_.end()) return std::nullopt;
        for (const XmlElement* joint : below->second) {
            if (joint->attribute("type") != "fixed") {
                held.push_back(joint);
                continue;
            }
            RigidPose at;
            if (const auto problem = origin(*joint, at)) return problem;
            const std::string child = joint_end(*joint, "child");
            entities_[child] = {{"parent", name}, {"transform", transform_of(at)}};
            if (const auto problem =
                    add_shapes(child, combine(place, at), weights, volumes, held)) {
                return problem;
            }
        }
        return std::nullopt;
    }

    Problem add_joint(const XmlElement& element) {
        const std::string type = element.attribute("type");
        const std::string name = element.attribute("name");
        RigidPose place;
        if (const auto problem = origin(element, place)) return problem;
        const std::string parent = joint_end(element, "parent");
        const std::string child = joint_end(element, "child");
        const bool turns = type == "revolute" || type == "continuous";
        if (type == "floating") {
            note("\"" + child + "\" moves freely, as its joint is floating");
            return add_link(child, parent, place);
        }
        if (!turns && type != "prismatic") {
            return error(element, "Kiln has no joint of the type \"" + type + "\"",
                         "use fixed, revolute, continuous, prismatic, or floating");
        }
        glm::vec3 axis(1.0f, 0.0f, 0.0f);
        if (const XmlElement* found = element.child("axis")) {
            if (const auto problem = vector(*found, "xyz", axis)) return problem;
        }
        if (glm::length(axis) < 1e-6f) return error(element, "the axis has no direction");
        axis = glm::normalize(from_ros(axis));

        Json joint = {{"type", turns ? "hinge" : "slide"}, {"name", name}};
        joint["axis"] = to_json(axis);
        const auto unit = [&](float value) {
            const float in_kiln = turns ? glm::degrees(value) : value;
            return std::round(static_cast<double>(in_kiln) * 1e4) / 1e4;
        };
        float lower = 0.0f;
        float upper = 0.0f;
        float effort = 0.0f;
        float speed = 0.0f;
        if (const XmlElement* limit = element.child("limit")) {
            for (const auto& [key, value] :
                 {std::pair("lower", &lower), std::pair("upper", &upper),
                  std::pair("effort", &effort), std::pair("velocity", &speed)}) {
                if (const auto problem = number(*limit, key, *value)) return problem;
            }
        }
        if (type != "continuous" && lower < upper) {
            joint["min"] = unit(lower);
            joint["max"] = unit(upper);
            // A knee that is never straight starts as close to it as it gets.
            const float start = std::clamp(0.0f, lower, upper);
            if (start != 0.0f) {
                joint["start"] = unit(start);
                joint["target"] = unit(start);
                if (turns) {
                    place.rotation = place.rotation * glm::angleAxis(start, axis);
                } else {
                    place.position += place.rotation * (axis * start);
                }
            }
        }
        if (const XmlElement* mimic = element.child("mimic")) {
            note("the joint \"" + name + "\" does not follow \"" + mimic->attribute("joint") +
                 "\" by itself, so a script or another program must move it");
        }
        if (effort > 0.0f) {
            joint["motor"] = type == "continuous" ? "speed" : "position";
            joint["strength"] = effort;
            if (speed > 0.0f && type != "continuous") joint["speed"] = unit(speed);
        } else {
            note("the joint \"" + name + "\" has no effort limit, so it has no motor");
        }
        if (const XmlElement* dynamics = element.child("dynamics")) {
            float friction = 0.0f;
            if (const auto problem = number(*dynamics, "friction", friction)) return problem;
            if (friction > 0.0f) joint["friction"] = friction;
        }
        return add_link(child, parent, place, std::move(joint));
    }

    // Leaves the shape empty if it cannot be used, and notes why.
    Problem read_shape(const XmlElement& element, std::optional<Shape>& result) {
        const XmlElement* geometry = element.child("geometry");
        if (geometry == nullptr || geometry->children.empty()) {
            return error(element, "<" + element.name + "> needs a <geometry> with a shape");
        }
        const XmlElement& source = geometry->children.front();
        Shape shape;
        if (source.name == "box") {
            glm::vec3 size(0.0f);
            if (const auto problem = vector(source, "size", size)) return problem;
            if (std::min({size.x, size.y, size.z}) <= 0.0f) {
                return error(source, "a box needs a size above 0");
            }
            shape.scale = {size.y, size.z, size.x};
            shape.collider = {{"shape", "box"}};
            shape.mesh = {{"source", "cube"}};
            shape.volume = size.x * size.y * size.z;
        } else if (source.name == "cylinder" || source.name == "sphere") {
            const bool round = source.name == "sphere";
            float radius = 0.0f;
            float length = 0.0f;
            if (const auto problem = number(source, "radius", radius)) return problem;
            if (const auto problem = number(source, "length", length)) return problem;
            if (radius <= 0.0f || (!round && length <= 0.0f)) {
                return error(source, "a " + source.name + " needs a size above 0");
            }
            // Built-in meshes are one meter wide and high.
            shape.scale = {radius * 2.0f, round ? radius * 2.0f : length, radius * 2.0f};
            shape.collider = {{"shape", source.name}, {"radius", 0.5}};
            if (!round) shape.collider["height"] = 1;
            shape.mesh = {{"source", source.name}};
            shape.volume =
                glm::pi<float>() * radius * radius * (round ? 4.0f / 3.0f * radius : length);
        } else if (source.name == "mesh") {
            const std::string uri = source.attribute("filename");
            const std::string target = find_mesh(uri);
            if (target.empty()) return std::nullopt;
            if (const auto problem = vector(source, "scale", shape.scale)) return problem;
            shape.turn = glm::normalize(from_ros_axes());
            shape.collider = {{"shape", "hull"}, {"source", target}};
            shape.mesh = {{"source", target}};
            measure(robot_.files.at(target), shape);
        } else {
            return error(source, "Kiln has no shape \"" + source.name + "\"",
                         "use box, cylinder, sphere, or mesh");
        }
        result = std::move(shape);
        return std::nullopt;
    }

    // Turns what is written in the axes of ROS into those of Kiln.
    static glm::quat from_ros_axes() {
        return glm::quat_cast(glm::mat3(from_ros(glm::vec3(1, 0, 0)), from_ros(glm::vec3(0, 1, 0)),
                                        from_ros(glm::vec3(0, 0, 1))));
    }

    // The volume of a closed mesh, and its center, from the pyramids between the origin and each
    // triangle. An open one gets the middle of its corners.
    void measure(const fs::path& path, Shape& shape) {
        const Result<Model> model = load_model(path, false);
        if (!model.ok()) return;  // already noted
        double volume = 0.0;
        glm::dvec3 sum(0.0);
        glm::vec3 low(INFINITY);
        glm::vec3 high(-INFINITY);
        for (const Model::Part& part : model.value().parts) {
            const Geometry& geometry = *part.geometry;
            const auto corner = [&](size_t i) {
                const glm::vec3 at = geometry.vertices[geometry.indices[i]].position * shape.scale;
                low = glm::min(low, at);
                high = glm::max(high, at);
                return glm::dvec3(at);
            };
            for (size_t i = 0; i + 2 < geometry.indices.size(); i += 3) {
                const glm::dvec3 a = corner(i);
                const glm::dvec3 b = corner(i + 1);
                const glm::dvec3 c = corner(i + 2);
                const double piece = glm::dot(a, glm::cross(b, c)) / 6.0;
                volume += piece;
                sum += piece * (a + b + c) / 4.0;
            }
        }
        const glm::vec3 size = high - low;
        const float box = size.x * size.y * size.z;
        const bool closed = std::abs(volume) > static_cast<double>(box) * 0.01;
        const glm::vec3 middle = closed ? glm::vec3(sum / volume) : (low + high) * 0.5f;
        shape.volume = closed ? static_cast<float>(std::abs(volume)) : std::max(box, 1e-9f);
        shape.middle = shape.turn * middle;
    }

    // Plans to copy a mesh into the project, and returns its path there. Empty if it cannot be
    // used.
    std::string find_mesh(const std::string& uri) {
        const fs::path source = resolve(uri);
        if (source.empty()) {
            note("left out \"" + uri + "\", because there is no such file near the URDF file");
            return "";
        }
        if (!is_model_file(source)) {
            note("left out \"" + uri + "\": export it as .glb, .obj, or .stl");
            return "";
        }
        const fs::path folder = fs::path("meshes") / name_;
        // Many robots have a visual/arm.stl and a collision/arm.stl.
        for (const std::string& name :
             {source.filename().generic_string(), source.parent_path().filename().generic_string() +
                                                      "_" + source.filename().generic_string()}) {
            const std::string target = (folder / name).generic_string();
            const auto [place, added] = robot_.files.try_emplace(target, source);
            if (place->second != source) continue;
            if (added) {
                if (const Result<Model> model = load_model(source, false); !model.ok()) {
                    note("left out \"" + uri + "\": " + model.error().message);
                    robot_.files.erase(place);
                    return "";
                }
                const fs::path colors = fs::path(source).replace_extension(".mtl");
                if (source.extension() == ".obj" && fs::is_regular_file(colors)) {
                    robot_.files[(folder / colors.filename()).generic_string()] = colors;
                }
            }
            return target;
        }
        note("left out \"" + uri + "\", because two other meshes have the same name");
        return "";
    }

    // Finds package://name/path in the folders above the URDF file.
    fs::path resolve(const std::string& uri) const {
        const fs::path folder = fs::absolute(file_).parent_path();
        const std::string package = "package://";
        const auto existing = [](const fs::path& path) {
            std::error_code ignored;
            return fs::is_regular_file(path, ignored) ? fs::weakly_canonical(path, ignored)
                                                      : fs::path();
        };
        if (!uri.starts_with(package)) {
            const std::string file = "file://";
            return existing(folder / (uri.starts_with(file) ? uri.substr(file.size()) : uri));
        }
        const std::string inside = uri.substr(package.size());
        const size_t slash = inside.find('/');
        if (slash == std::string::npos) return {};
        const std::string rest = inside.substr(slash + 1);
        for (fs::path above = folder;; above = above.parent_path()) {
            if (above.filename() == inside.substr(0, slash)) {
                if (const fs::path found = existing(above / rest); !found.empty()) return found;
            }
            if (const fs::path found = existing(above / inside); !found.empty()) return found;
            if (above == above.parent_path()) return {};
        }
    }

    Problem read_material(const XmlElement& visual, Json& mesh) {
        const XmlElement* material = visual.child("material");
        if (material == nullptr) return std::nullopt;
        const std::string name = material->attribute("name");
        // A material without a color stands for the one of this name at the top of the file.
        if (material->children.empty() && materials_.contains(name)) material = materials_[name];
        const XmlElement* color = material->child("color");
        if (material->child("texture") != nullptr) {
            note("the image of the material \"" + name + "\" is not used");
        }
        if (color == nullptr) return std::nullopt;
        std::array<float, 4> rgba = {0.8f, 0.8f, 0.8f, 1.0f};
        if (const auto problem = numbers(*color, "rgba", rgba)) return problem;
        Json content = {{"base_color", to_json({rgba[0], rgba[1], rgba[2]})}};
        if (rgba[3] < 1.0f) {
            content["transparency"] = "fade";
            content["opacity"] = to_json(glm::vec3(rgba[3]))[0];
        }
        std::string file;
        for (const char c : name) {
            file += std::isalnum(static_cast<unsigned char>(c)) || c == '-' ? c : '_';
        }
        if (file.empty()) file = "color";
        const std::string stem = "materials/" + name_ + "/" + file;
        std::string path = stem + ".material.json";
        for (int i = 2; robot_.materials.contains(path) && robot_.materials[path] != content; ++i) {
            path = stem + "_" + std::to_string(i) + ".material.json";
        }
        robot_.materials[path] = content;
        mesh["material"] = path;
        return std::nullopt;
    }

    fs::path file_;
    std::string name_;
    bool fixed_base_;
    bool uses_xacro_ = false;
    std::map<std::string, const XmlElement*> links_;
    std::map<std::string, const XmlElement*> joints_;
    std::map<std::string, const XmlElement*> materials_;
    std::map<std::string, std::vector<const XmlElement*>> below_;  // joints, by their parent
    std::string root_;
    Json entities_ = Json::object();
    ImportedRobot robot_;
};

}  // namespace

Result<ImportedRobot> import_urdf(const fs::path& file, const std::string& name, bool fixed_base) {
    return Importer(file, name, fixed_base).run();
}

}  // namespace kiln
