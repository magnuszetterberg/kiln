#include "kiln/assets/animation.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include "kiln/assets/model.h"
#include "kiln/core/text.h"
#include "kiln/scene/project.h"
#include "kiln/sim/animations.h"
#include "kiln/sim/simulation.h"
#include "temp_folder.h"

namespace {

namespace fs = std::filesystem;

void write(const TempFolder& folder, const std::string& name, const std::string& text) {
    REQUIRE_FALSE(kiln::write_file(folder.path / name, text).has_value());
}

void check_near(glm::vec3 value, glm::vec3 expected) {
    CAPTURE(value.x);
    CAPTURE(value.y);
    CAPTURE(value.z);
    CHECK(glm::distance(value, expected) < 0.001f);
}

// Where the vertices of the first part are at a time, calculated like deform.comp does.
std::vector<glm::vec3> deformed(const kiln::Model& model, const kiln::Animation& animation,
                                float time) {
    const kiln::Skeleton& skeleton = *model.skeleton;
    const auto pose =
        kiln::sample(animation, skeleton, kiln::bones_of_tracks(animation, skeleton), time);
    std::vector<glm::mat4> bones;
    for (size_t i = 0; i < pose.size(); ++i) {
        const int parent = skeleton.bones[i].parent;
        const glm::mat4 local = pose[i].matrix();
        bones.push_back(parent < 0 ? local : bones[static_cast<size_t>(parent)] * local);
    }
    const kiln::Geometry& mesh = *model.parts.at(0).geometry;
    REQUIRE(mesh.skin.size() == mesh.vertices.size());
    std::vector<glm::vec3> positions;
    for (size_t i = 0; i < mesh.vertices.size(); ++i) {
        glm::vec3 sum(0.0f);
        for (int j = 0; j < 4; ++j) {
            const kiln::Skeleton::Bind& bind = skeleton.binds.at(mesh.skin[i].binds[j]);
            sum += mesh.skin[i].weights[j] * glm::vec3(bones[bind.bone] * bind.inverse *
                                                       glm::vec4(mesh.vertices[i].position, 1.0f));
        }
        positions.push_back(sum);
    }
    return positions;
}

void check_contains(const std::vector<glm::vec3>& positions, glm::vec3 expected) {
    float nearest = 1e9f;
    for (const glm::vec3 position : positions) {
        nearest = std::min(nearest, glm::distance(position, expected));
    }
    CAPTURE(expected.x);
    CAPTURE(expected.y);
    CHECK(nearest < 0.001f);
}

// The contents of a glTF buffer.
struct Bytes {
    std::string data;

    template <typename T>
    void add(const std::vector<T>& values) {
        data.append(reinterpret_cast<const char*>(values.data()), values.size() * sizeof(T));
    }
    std::string base64() const {
        const char* letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string text;
        for (size_t i = 0; i < data.size(); i += 3) {
            uint32_t bits = 0;
            for (size_t j = 0; j < 3; ++j) {
                bits = bits << 8 |
                       (i + j < data.size() ? static_cast<unsigned char>(data[i + j]) : 0u);
            }
            for (size_t j = 0; j < 4; ++j) {
                text += i + j <= data.size() ? letters[bits >> (18 - 6 * j) & 63] : '=';
            }
        }
        return text;
    }
};

// A mast of 2 m whose upper half is a second bone, named "top". It has a mesh of one triangle.
const std::string kRig = R"({"bones": {
    "top": {"parent": "mast", "position": [0, 1, 0], "tail": [0, 2, 0]},
    "mast": {"position": [0, 0, 0]}}})";

struct Mast {
    explicit Mast(const std::string& animator, const std::string& script = "") {
        write(folder, "mast.rig.json", kRig);
        fs::copy_file(fs::path(KILN_TEST_DATA) / "crate.glb", folder.path / "crate.glb");
        write(folder, "bend.animation.json", R"({"length": 1, "loop": false,
            "poses": {"0": {"top": [0, 0, 0]}, "1": {"top": [0, 0, 90]}},
            "events": {"0": "begin", "0.5": "half", "1": "last"}})");
        write(folder, "rise.animation.json", R"({"length": 2, "smooth": false,
            "poses": {"0": {"mast": {"position": [0, 0, 0]}},
                      "2": {"mast": {"position": [0, 2, 0]}}}, "events": {"0": "again"}})");
        write(folder, "a.lua", script);
        write(folder, "a.scene.json",
              R"({"entities": {
            "mast": {"transform": {"position": [10, 0, 0]}, "script": {"source": "a.lua"},
                     "mesh": {"source": "crate.glb", "rig": "mast.rig.json"}, "animator": )" +
                  animator + R"(},
            "flag": {"parent": "mast", "bone_attachment": {"bone": "top"}},
            "cloth": {"parent": "flag", "transform": {"position": [0, 1, 0]}}}})");
        auto world = kiln::load_scene(folder.path, folder.path / "a.scene.json", errors);
        for (const kiln::Error& error : errors) FAIL(error.message);
        simulation = std::make_unique<kiln::Simulation>(std::move(world), folder.path,
                                                        kiln::ProjectSettings{}, 1);
    }
    void run(int ticks) {
        for (int i = 0; i < ticks; ++i) simulation->step(errors);
    }
    // The end of the upper half.
    glm::vec3 end() {
        const kiln::World& world = simulation->world();
        return glm::vec3(world.world_matrix(world.find("cloth"))[3]) - glm::vec3(10, 0, 0);
    }
    kiln::Animator& animator() {
        return *simulation->world().get<kiln::Animator>(simulation->world().find("mast"));
    }
    std::string log() {
        std::string all;
        for (const std::string& line : simulation->take_log()) all += line + "\n";
        return all;
    }

    TempFolder folder;
    kiln::Errors errors;
    std::unique_ptr<kiln::Simulation> simulation;
};

}  // namespace

TEST_CASE("a pose moves bones and what is attached to them") {
    Mast mast(R"({"animation": "bend.animation.json"})");
    mast.run(1);
    check_near(mast.end(), {-0.00131f, 2, 0});
    mast.run(29);
    // Half way of a movement that speeds up and slows down.
    check_near(mast.end(), {-0.70711f, 1.70711f, 0});
    mast.run(60);
    check_near(mast.end(), {-1, 1, 0});
    CHECK(mast.errors.empty());
}

TEST_CASE("animations call their events once and in order") {
    Mast mast(R"({"animation": "bend.animation.json"})", R"(
        function on_animation_event(name) log(time.tick, name) end
        function on_animation_end(animation)
            log(time.tick, "end", animation, entity:animation_time())
            entity:animate("rise.animation.json")
        end)");
    mast.run(300);
    CHECK(mast.log() ==
          "0 begin\n29 half\n59 last\n59 end bend.animation.json 1.0\n60 again\n179 again\n299 "
          "again\n");
    CHECK(mast.errors.empty());

    Mast once(R"({"animation": "rise.animation.json", "once": true, "speed": 4})", R"(
        function on_animation_end() log(time.tick) end)");
    once.run(100);
    CHECK(once.log() == "29\n");
    check_near(once.end(), {0, 4, 0});
}

TEST_CASE("changing an animation fades, and blending mixes two") {
    Mast mast(R"({"animation": "bend.animation.json", "fade": 0.5})");
    mast.run(90);
    mast.animator().animation = "";
    mast.run(1);
    CHECK(mast.end().x < -0.99f);
    mast.run(14);
    check_near(mast.end(), {-0.70711f, 1.70711f, 0});
    mast.run(16);
    check_near(mast.end(), {0, 2, 0});

    // The mix lasts 1.5 seconds, and both halves of it are always at the same step.
    Mast both(R"({"animation": "bend.animation.json", "blend_animation": "rise.animation.json",
                  "blend": 0.5})");
    both.run(45);
    check_near(both.end(), {-0.38268f, 1.5f + 0.92388f, 0});
}

TEST_CASE("a part of an animation plays by itself, with its events") {
    // From a height of 0.5 to one of 1.5 in one second, again and again.
    Mast mast(R"({"animation": "rise.animation.json", "from": 0.5, "to": 1.5})", R"(
        function on_animation_event(name) log(time.tick, name) end
        function on_animation_end(animation) log(time.tick, "end") end)");
    mast.run(30);
    check_near(mast.end(), {0, 3, 0});
    mast.run(60);
    check_near(mast.end(), {0, 3, 0});
    CHECK(mast.log().empty());
    // Another part of the same animation is another animation.
    mast.animator().from = 0.0f;
    mast.animator().once = true;
    mast.animator().fade = 0.0f;
    mast.run(45);
    check_near(mast.end(), {0, 2.75f, 0});
    mast.run(100);
    check_near(mast.end(), {0, 3.5f, 0});
    CHECK(mast.log() == "90 again\n179 end\n");
    // A part without a length stays where it is.
    mast.animator().from = 1.0f;
    mast.animator().to = 1.0f;
    mast.run(5);
    check_near(mast.end(), {0, 3, 0});
    CHECK(mast.errors.empty());
}

TEST_CASE("scripts find bones, and mistakes with animations are explained") {
    Mast mast(R"({"animation": "bend.animation.json"})", R"(
        function update()
            if time.tick == 59 then log(entity:bone_position("top")) end
            if time.tick == 60 then log(pcall(entity.bone_position, entity, "tops")) end
        end)");
    mast.run(61);
    const std::string log = mast.log();
    CHECK(log.find("vec3(10, 1, 0)\n") == 0);
    CHECK(log.find("there is no bone \"tops\" (did you mean \"top\"?)") != std::string::npos);

    write(mast.folder, "wrong.animation.json", R"({"poses": {"0": {"tops": [0, 0, 0]}}})");
    mast.animator().animation = "wrong.animation.json";
    mast.run(5);
    REQUIRE(mast.errors.size() == 1);
    CHECK(mast.errors[0].hint == "did you mean \"top\"?");

    const auto first_problem = [&](const std::string& name, const std::string& text) {
        write(mast.folder, name, text);
        kiln::Errors errors;
        if (name.ends_with(kiln::kRigSuffix)) {
            kiln::load_rig(mast.folder.path / name, errors);
        } else {
            kiln::load_animation(mast.folder.path / name, errors);
        }
        REQUIRE_FALSE(errors.empty());
        CHECK(errors[0].line == 2);
        return errors[0].message;
    };
    CHECK(first_problem("x.animation.json", "{\"poses\":\n{\"3\": {}}}") ==
          "\"3\" is not a time in this animation");
    CHECK(first_problem("x.animation.json", "{\"poses\": {\"0\":\n{\"a\": [1, 2]}}}")
              .find("rotation") != std::string::npos);
    CHECK(first_problem("x.animation.json", "{\n\"lenght\": 2}").find("lenght") !=
          std::string::npos);
    CHECK(first_problem("x.rig.json",
                        "{\"bones\": {\"a\":\n{\"parent\": \"b\", \"position\": "
                        "[0, 0, 0]}}}") == "bone \"a\" has no parent \"b\"");
}

TEST_CASE("curves never go past their poses, and loops have no stop") {
    TempFolder folder;
    write(folder, "a.animation.json", R"({"length": 1, "poses": {
        "0": {"a": {"position": [0, 0, 0]}}, "0.25": {"a": {"position": [1, 0.5, 0]}},
        "0.5": {"a": {"position": [1, 1, 0]}}, "0.75": {"a": {"position": [0, 0.5, 0]}},
        "1": {"a": {"position": [0, 0, 0]}}}})");
    kiln::Errors errors;
    const kiln::Animation animation =
        kiln::load_animation(folder.path / "a.animation.json", errors);
    CHECK(errors.empty());
    const auto& keys = animation.tracks.at(0).positions;
    REQUIRE(keys.size() == 61);
    for (const auto& [time, position] : keys) {
        CHECK(position.x >= 0.0f);
        CHECK(position.x <= 1.0f);
    }
    // X stays put between its equal poses.
    CHECK(keys[20].second.x == doctest::Approx(1.0f));
    // Y moves on evenly through 0.25, where it has no turning point.
    const float before = keys[15].second.y - keys[14].second.y;
    const float after = keys[16].second.y - keys[15].second.y;
    CHECK(before == doctest::Approx(after).epsilon(0.05));
    CHECK(before > 0.02f);
}

TEST_CASE("a rig attaches vertices to the bones near them") {
    kiln::Model model;
    kiln::Geometry strip;
    for (const float y : {0.0f, 0.5f, 1.0f, 1.5f, 2.0f}) {
        kiln::Vertex vertex{};
        vertex.position = {0.1f, y, 0};
        strip.vertices.push_back(vertex);
    }
    model.parts.push_back({std::make_shared<kiln::Geometry>(strip), 0});
    TempFolder folder;
    write(folder, "mast.rig.json", kRig);
    kiln::Errors errors;
    kiln::apply_rig(model, kiln::load_rig(folder.path / "mast.rig.json", errors));
    CHECK(errors.empty());
    CHECK(model.skeleton->names() == std::vector<std::string>{"mast", "top"});
    const auto weight = [&](size_t vertex, uint32_t bone) {
        const kiln::VertexSkin& skin = model.parts[0].geometry->skin.at(vertex);
        float sum = 0.0f;
        for (int i = 0; i < 4; ++i) sum += skin.binds[i] == bone ? skin.weights[i] : 0.0f;
        return sum;
    };
    CHECK(weight(0, 0) > 0.999f);
    CHECK(weight(1, 0) > 0.99f);
    CHECK(weight(2, 0) == doctest::Approx(0.5));
    CHECK(weight(3, 1) > 0.99f);
    CHECK(weight(4, 1) > 0.999f);
}

TEST_CASE("skeletons and animations are read from glTF") {
    // Vertices are in centimeters, and the node above the joints makes them meters, as many tools
    // write it.
    Bytes bytes;
    bytes.add<float>({0, 0, 0, 100, 0, 0, 0, 200, 0});                    // 0: positions
    bytes.add<uint8_t>({0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0});             // 36: joints
    bytes.add<float>({1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0});               // 48: weights
    bytes.add<float>({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0,    0, 1,  // 96: inverse binds
                      1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -100, 0, 1});
    bytes.add<float>({0, 2});                                        // 224: times
    bytes.add<float>({0, 0, 0, 1, 0, 0, 0.70710678f, 0.70710678f});  // 232: rotations
    const auto file = [&](const std::string& interpolation) {
        return R"({"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}],
            "nodes": [{"name": "Armature", "scale": [0.01, 0.01, 0.01], "children": [1, 3]},
                      {"name": "low", "children": [2]},
                      {"name": "high", "translation": [0, 100, 0]},
                      {"name": "body", "mesh": 0, "skin": 0, "translation": [7, 7, 7]}],
            "skins": [{"joints": [1, 2], "inverseBindMatrices": 3}],
            "animations": [{"name": "Bend", "channels": [
                {"sampler": 0, "target": {"node": 2, "path": "rotation"}}],
                "samplers": [{"input": 4, "output": 5, "interpolation": ")" +
               interpolation + R"("}]}],
            "buffers": [{"byteLength": 264, "uri": "data:application/octet-stream;base64,)" +
               bytes.base64() + R"("}],
            "bufferViews": [{"buffer": 0, "byteLength": 36},
                            {"buffer": 0, "byteOffset": 36, "byteLength": 12},
                            {"buffer": 0, "byteOffset": 48, "byteLength": 48},
                            {"buffer": 0, "byteOffset": 96, "byteLength": 128},
                            {"buffer": 0, "byteOffset": 224, "byteLength": 8},
                            {"buffer": 0, "byteOffset": 232, "byteLength": 32}],
            "accessors": [
                {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                 "min": [0, 0, 0], "max": [100, 200, 0]},
                {"bufferView": 1, "componentType": 5121, "count": 3, "type": "VEC4"},
                {"bufferView": 2, "componentType": 5126, "count": 3, "type": "VEC4"},
                {"bufferView": 3, "componentType": 5126, "count": 2, "type": "MAT4"},
                {"bufferView": 4, "componentType": 5126, "count": 2, "type": "SCALAR",
                 "min": [0], "max": [2]},
                {"bufferView": 5, "componentType": 5126, "count": 2, "type": "VEC4"}],
            "meshes": [{"primitives": [{"attributes":
                {"POSITION": 0, "JOINTS_0": 1, "WEIGHTS_0": 2}}]}]})";
    };
    const TempFolder folder;
    write(folder, "a.gltf", file("LINEAR"));
    const auto loaded = kiln::load_model(folder.path / "a.gltf");
    REQUIRE_MESSAGE(loaded.ok(), loaded.error().message);
    const kiln::Model& model = loaded.value();
    // At rest, everything is where it would be without a skeleton, in meters.
    for (const glm::vec3 corner : {glm::vec3(0, 0, 0), glm::vec3(1, 0, 0), glm::vec3(0, 2, 0)}) {
        std::vector<glm::vec3> positions;
        for (const kiln::Vertex& vertex : model.parts.at(0).geometry->vertices) {
            positions.push_back(vertex.position);
        }
        check_contains(positions, corner);
    }
    REQUIRE(model.animations.size() == 1);
    const kiln::Animation& bend = *model.animations[0];
    CHECK(bend.name == "Bend");
    CHECK(bend.length == 2.0f);
    check_contains(deformed(model, bend, 0.0f), {0, 2, 0});
    check_contains(deformed(model, bend, 1.0f), {-0.70711f, 1.70711f, 0});
    check_contains(deformed(model, bend, 2.0f), {-1, 1, 0});
    check_contains(deformed(model, bend, 2.0f), {1, 0, 0});

    write(folder, "b.gltf", file("STEP"));
    const auto stepped = kiln::load_model(folder.path / "b.gltf");
    REQUIRE(stepped.ok());
    check_contains(deformed(stepped.value(), *stepped.value().animations[0], 1.9f), {0, 2, 0});
    check_contains(deformed(stepped.value(), *stepped.value().animations[0], 2.0f), {-1, 1, 0});
}

TEST_CASE("skeletons and animations are read from FBX") {
    // The same mast as in the glTF test. One second of FBX time is 46186158000.
    const TempFolder folder;
    write(folder, "a.fbx", R"(; FBX 7.4.0 project file
FBXHeaderExtension:  {
	FBXHeaderVersion: 1003
	FBXVersion: 7400
}
GlobalSettings:  {
	Version: 1000
	Properties70:  {
		P: "UpAxis", "int", "Integer", "",1
		P: "UpAxisSign", "int", "Integer", "",1
		P: "FrontAxis", "int", "Integer", "",2
		P: "FrontAxisSign", "int", "Integer", "",1
		P: "CoordAxis", "int", "Integer", "",0
		P: "CoordAxisSign", "int", "Integer", "",1
		P: "UnitScaleFactor", "double", "Number", "",1
	}
}
Objects:  {
	Geometry: 10, "Geometry::", "Mesh" {
		Vertices: *9 { a: 0,0,0,100,0,0,0,200,0 }
		PolygonVertexIndex: *3 { a: 0,1,-3 }
	}
	Model: 20, "Model::body", "Mesh" { Version: 232 }
	Model: 21, "Model::low", "LimbNode" { Version: 232 }
	Model: 22, "Model::high", "LimbNode" {
		Version: 232
		Properties70:  { P: "Lcl Translation", "Lcl Translation", "", "A",0,100,0 }
	}
	Deformer: 30, "Deformer::", "Skin" { Version: 101 }
	Deformer: 31, "SubDeformer::", "Cluster" {
		Version: 100
		Indexes: *2 { a: 0,1 }
		Weights: *2 { a: 1,1 }
		Transform: *16 { a: 1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1 }
		TransformLink: *16 { a: 1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1 }
	}
	Deformer: 32, "SubDeformer::", "Cluster" {
		Version: 100
		Indexes: *1 { a: 2 }
		Weights: *1 { a: 1 }
		Transform: *16 { a: 1,0,0,0,0,1,0,0,0,0,1,0,0,-100,0,1 }
		TransformLink: *16 { a: 1,0,0,0,0,1,0,0,0,0,1,0,0,100,0,1 }
	}
	AnimationStack: 40, "AnimStack::Bend", "" {
		Properties70:  { P: "LocalStop", "KTime", "Time", "",92372316000 }
	}
	AnimationLayer: 41, "AnimLayer::Base", "" { }
	AnimationCurveNode: 42, "AnimCurveNode::R", "" {
		Properties70:  { P: "d|Z", "Number", "", "A",0 }
	}
	AnimationCurve: 43, "AnimCurve::", "" {
		Default: 0
		KeyVer: 4008
		KeyTime: *2 { a: 0,92372316000 }
		KeyValueFloat: *2 { a: 0,90 }
		KeyAttrFlags: *1 { a: 4 }
		KeyAttrDataFloat: *4 { a: 0,0,0,0 }
		KeyAttrRefCount: *1 { a: 2 }
	}
}
Connections:  {
	C: "OO",20,0
	C: "OO",21,0
	C: "OO",22,21
	C: "OO",10,20
	C: "OO",30,10
	C: "OO",31,30
	C: "OO",32,30
	C: "OO",21,31
	C: "OO",22,32
	C: "OO",41,40
	C: "OO",42,41
	C: "OP",42,22, "Lcl Rotation"
	C: "OP",43,42, "d|Z"
}
)");
    const auto loaded = kiln::load_model(folder.path / "a.fbx");
    REQUIRE_MESSAGE(loaded.ok(), loaded.error().message);
    const kiln::Model& model = loaded.value();
    REQUIRE(model.animations.size() == 1);
    const kiln::Animation& bend = *model.animations[0];
    CHECK(bend.name == "Bend");
    CHECK(bend.length == doctest::Approx(2.0));
    CHECK(model.skeleton->find("high") > model.skeleton->find("low"));
    check_contains(deformed(model, bend, 0.0f), {0, 2, 0});
    check_contains(deformed(model, bend, 1.0f), {-0.70711f, 1.70711f, 0});
    check_contains(deformed(model, bend, 2.0f), {-1, 1, 0});
    check_contains(deformed(model, bend, 2.0f), {1, 0, 0});
}

namespace {

// One vertex of the first part with a blend shape, calculated like deform.comp does.
struct Shaped {
    glm::vec3 position;
    glm::vec3 normal;
};
Shaped shaped(const kiln::Geometry& mesh, glm::vec3 at, const std::string& shape, float weight) {
    const kiln::BlendShapes& shapes = mesh.shapes;
    REQUIRE(shapes.first.size() == mesh.vertices.size() + 1);
    const auto name = std::find(shapes.names.begin(), shapes.names.end(), shape);
    REQUIRE(name != shapes.names.end());
    for (size_t i = 0; i < mesh.vertices.size(); ++i) {
        if (glm::distance(mesh.vertices[i].position, at) > 1e-4f) continue;
        Shaped result{at, mesh.vertices[i].normal};
        for (uint32_t j = shapes.first[i]; j < shapes.first[i + 1]; ++j) {
            const kiln::ShapeMove& move = shapes.moves[j];
            if (move.shape != static_cast<uint32_t>(name - shapes.names.begin())) continue;
            result.position += weight * move.position();
            result.normal += weight * move.normal();
        }
        result.normal = glm::normalize(result.normal);
        return result;
    }
    FAIL("there is no vertex at this place");
    return {};
}

// The weights of a model at a time of an animation.
kiln::NumbersByName shapes_at(const kiln::Model& model, const kiln::Animation& animation,
                              float time) {
    std::vector<std::string> names;
    std::vector<float> rest;
    for (const auto& [name, weight] : model.shapes()) {
        names.push_back(name);
        rest.push_back(weight);
    }
    const std::vector<float> weights =
        kiln::sample_shapes(animation, kiln::places_of_shapes(animation, names), rest, time);
    kiln::NumbersByName result;
    for (size_t i = 0; i < names.size(); ++i) result[names[i]] = weights[i];
    return result;
}

}  // namespace

TEST_CASE("blend shapes and their weights are read from glTF") {
    // A triangle in centimeters, on a node that turns it by 90 degrees around Z.
    Bytes bytes;
    bytes.add<float>({0, 0, 0, 100, 0, 0, 0, 200, 0});  // 0: positions
    bytes.add<float>({0, 0, 1, 0, 0, 1, 0, 0, 1});      // 36: normals
    bytes.add<float>({0, 0, 0, 0, 0, 50, 0, 0, 0});     // 72: only the second vertex moves
    bytes.add<float>({0, 0, 0, 1, 0, -1, 0, 0, 0});     // 108: and its normal turns to X
    bytes.add<uint16_t>({2, 0});                        // 144: a number of a vertex
    bytes.add<float>({0, 100, 0});                      // 148: and how that one moves
    bytes.add<float>({0, 1, 2});                        // 160: times
    bytes.add<float>({0, 1, 1, 0.5f, 0, 0});            // 172: two weights for each
    const auto file = [&](const std::string& mesh, const std::string& node,
                          const std::string& animations) {
        return R"({"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}],
            "nodes": [{"name": "face", "mesh": 0, "scale": [0.01, 0.01, 0.01],
                       "rotation": [0, 0, 0.70710678, 0.70710678])" +
               node + R"(}],)" + animations +
               R"("buffers": [{"byteLength": 196, "uri": "data:application/octet-stream;base64,)" +
               bytes.base64() + R"("}],
            "bufferViews": [{"buffer": 0, "byteLength": 36},
                            {"buffer": 0, "byteOffset": 36, "byteLength": 36},
                            {"buffer": 0, "byteOffset": 72, "byteLength": 36},
                            {"buffer": 0, "byteOffset": 108, "byteLength": 36},
                            {"buffer": 0, "byteOffset": 144, "byteLength": 2},
                            {"buffer": 0, "byteOffset": 148, "byteLength": 12},
                            {"buffer": 0, "byteOffset": 160, "byteLength": 12},
                            {"buffer": 0, "byteOffset": 172, "byteLength": 24}],
            "accessors": [
                {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                 "min": [0, 0, 0], "max": [100, 200, 0]},
                {"bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC3"},
                {"bufferView": 2, "componentType": 5126, "count": 3, "type": "VEC3",
                 "min": [0, 0, 0], "max": [0, 0, 50]},
                {"bufferView": 3, "componentType": 5126, "count": 3, "type": "VEC3"},
                {"componentType": 5126, "count": 3, "type": "VEC3", "min": [0, 0, 0],
                 "max": [0, 100, 0], "sparse": {"count": 1,
                    "indices": {"bufferView": 4, "componentType": 5123},
                    "values": {"bufferView": 5}}},
                {"bufferView": 6, "componentType": 5126, "count": 3, "type": "SCALAR",
                 "min": [0], "max": [2]},
                {"bufferView": 7, "componentType": 5126, "count": 6, "type": "SCALAR"}],
            "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1},
                "targets": [{"POSITION": 2, "NORMAL": 3}, {"POSITION": 4}]}])" +
               mesh + R"(}]})";
    };
    const TempFolder folder;
    const std::string names = R"(, "extras": {"targetNames": ["smile", "blink"]})";
    write(folder, "a.gltf", file(names + R"(, "weights": [0.25, 0])", "", ""));
    const auto loaded = kiln::load_model(folder.path / "a.gltf");
    REQUIRE_MESSAGE(loaded.ok(), loaded.error().message);
    CHECK(loaded.value().skeleton == nullptr);
    CHECK(loaded.value().shapes() == kiln::NumbersByName{{"blink", 0.0f}, {"smile", 0.25f}});
    const kiln::Geometry& mesh = *loaded.value().parts.at(0).geometry;
    // Only what moves is kept.
    CHECK(mesh.shapes.moves.size() == 2);
    // X of the file points up.
    const Shaped half = shaped(mesh, {0, 1, 0}, "smile", 0.5f);
    check_near(half.position, {0, 1, 0.25f});
    check_near(half.normal, glm::normalize(glm::vec3(0, 1, 1)));
    check_near(shaped(mesh, {0, 1, 0}, "smile", 1.0f).normal, {0, 1, 0});
    check_near(shaped(mesh, {0, 1, 0}, "blink", 1.0f).position, {0, 1, 0});
    check_near(shaped(mesh, {-2, 0, 0}, "blink", 1.0f).position, {-3, 0, 0});

    // The weights of a node go before those of its mesh. Without names, shapes have numbers.
    write(folder, "b.gltf", file(R"(, "weights": [0.25, 0])", R"(, "weights": [0, 0.75])", ""));
    const auto unnamed = kiln::load_model(folder.path / "b.gltf");
    REQUIRE(unnamed.ok());
    CHECK(unnamed.value().shapes() == kiln::NumbersByName{{"shape_0", 0.0f}, {"shape_1", 0.75f}});

    write(folder, "c.gltf", file(names, "", R"("animations": [{"name": "Talk",
        "channels": [{"sampler": 0, "target": {"node": 0, "path": "weights"}}],
        "samplers": [{"input": 5, "output": 6}]}],)"));
    const auto moving = kiln::load_model(folder.path / "c.gltf");
    REQUIRE_MESSAGE(moving.ok(), moving.error().message);
    REQUIRE(moving.value().animations.size() == 1);
    const kiln::Animation& talk = *moving.value().animations[0];
    CHECK(talk.length == 2.0f);
    CHECK(shapes_at(moving.value(), talk, 0.0f) ==
          kiln::NumbersByName{{"blink", 1.0f}, {"smile", 0.0f}});
    CHECK(shapes_at(moving.value(), talk, 0.5f) ==
          kiln::NumbersByName{{"blink", 0.75f}, {"smile", 0.5f}});
    CHECK(shapes_at(moving.value(), talk, 2.0f) ==
          kiln::NumbersByName{{"blink", 0.0f}, {"smile", 0.0f}});

    // A game plays them, together with an animation in a file of its own.
    write(folder, "wink.animation.json", R"({"length": 1, "smooth": false, "blend_shapes": {
        "0": {"blink": 0}, "1": {"blink": 1}}})");
    write(folder, "a.scene.json", R"({"entities": {
        "talker": {"mesh": {"source": "c.gltf"}, "animator": {"animation": "#Talk", "fade": 0.1}},
        "still": {"mesh": {"source": "a.gltf"},
                  "animator": {"animation": "wink.animation.json"}}}})");
    kiln::Errors errors;
    auto world = kiln::load_scene(folder.path, folder.path / "a.scene.json", errors);
    REQUIRE(errors.empty());
    kiln::Simulation simulation(std::move(world), folder.path, kiln::ProjectSettings{}, 1);
    const auto weight = [&](const char* entity, const char* shape) {
        const auto weights = simulation.world().shapes(simulation.world().find(entity));
        REQUIRE(weights != nullptr);
        const float* const found = weights->find(shape);
        REQUIRE(found != nullptr);
        return *found;
    };
    for (int i = 0; i < 30; ++i) simulation.step(errors);
    CHECK(errors.empty());
    CHECK(weight("talker", "smile") == doctest::Approx(0.5f).epsilon(0.001));
    CHECK(weight("talker", "blink") == doctest::Approx(0.75f).epsilon(0.001));
    // Needs no skeleton, and leaves other shapes as they are in the file.
    CHECK(weight("still", "blink") == doctest::Approx(0.5f).epsilon(0.001));
    CHECK(weight("still", "smile") == 0.25f);
    // Another animation fades in from there.
    const kiln::Entity talker = simulation.world().find("talker");
    simulation.world().get<kiln::Animator>(talker)->animation = "wink.animation.json";
    simulation.step(errors);
    CHECK(weight("talker", "smile") > 0.3f);
    CHECK(weight("talker", "smile") < 0.5f);
    for (int i = 0; i < 10; ++i) simulation.step(errors);
    CHECK(weight("talker", "smile") == 0.0f);
    CHECK(errors.empty());
    // Names that the mesh lacks are reported once.
    write(folder, "frown.animation.json", R"({"blend_shapes": {"0": {"frown": 1}}})");
    simulation.world().get<kiln::Animator>(talker)->animation = "frown.animation.json";
    for (int i = 0; i < 3; ++i) simulation.step(errors);
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].message.find("\"frown\"") != std::string::npos);
    // The weights must be numbers.
    write(folder, "bad.animation.json", R"({"blend_shapes": {"0": {"smile": "much"}, "1": 3}})");
    kiln::Errors problems;
    kiln::load_animation(folder.path / "bad.animation.json", problems);
    CHECK(problems.size() == 2);
}

TEST_CASE("blend shapes are read from FBX") {
    const TempFolder folder;
    write(folder, "a.fbx", R"(; FBX 7.4.0 project file
FBXHeaderExtension:  {
	FBXHeaderVersion: 1003
	FBXVersion: 7400
}
GlobalSettings:  {
	Version: 1000
	Properties70:  {
		P: "UpAxis", "int", "Integer", "",1
		P: "UpAxisSign", "int", "Integer", "",1
		P: "FrontAxis", "int", "Integer", "",2
		P: "FrontAxisSign", "int", "Integer", "",1
		P: "CoordAxis", "int", "Integer", "",0
		P: "CoordAxisSign", "int", "Integer", "",1
		P: "UnitScaleFactor", "double", "Number", "",1
	}
}
Objects:  {
	Geometry: 10, "Geometry::", "Mesh" {
		Vertices: *9 { a: 0,0,0,100,0,0,0,200,0 }
		PolygonVertexIndex: *3 { a: 0,1,-3 }
	}
	Model: 20, "Model::face", "Mesh" { Version: 232 }
	Geometry: 11, "Geometry::smile", "Shape" {
		Version: 100
		Indexes: *1 { a: 1 }
		Vertices: *3 { a: 0,0,50 }
		Normals: *3 { a: 1,0,-1 }
	}
	Deformer: 30, "Deformer::", "BlendShape" { Version: 100 }
	Deformer: 31, "SubDeformer::smile", "BlendShapeChannel" {
		Version: 100
		DeformPercent: 25
		FullWeights: *1 { a: 100 }
		Properties70:  { P: "DeformPercent", "Number", "", "A",25 }
	}
	AnimationStack: 40, "AnimStack::Talk", "" {
		Properties70:  { P: "LocalStop", "KTime", "Time", "",92372316000 }
	}
	AnimationLayer: 41, "AnimLayer::Base", "" { }
	AnimationCurveNode: 42, "AnimCurveNode::DeformPercent", "" {
		Properties70:  { P: "d|DeformPercent", "Number", "", "A",0 }
	}
	AnimationCurve: 43, "AnimCurve::", "" {
		Default: 0
		KeyVer: 4008
		KeyTime: *2 { a: 0,92372316000 }
		KeyValueFloat: *2 { a: 0,100 }
		KeyAttrFlags: *1 { a: 4 }
		KeyAttrDataFloat: *4 { a: 0,0,0,0 }
		KeyAttrRefCount: *1 { a: 2 }
	}
}
Connections:  {
	C: "OO",20,0
	C: "OO",10,20
	C: "OO",30,10
	C: "OO",31,30
	C: "OO",11,31
	C: "OO",41,40
	C: "OO",42,41
	C: "OP",42,31, "DeformPercent"
	C: "OP",43,42, "d|DeformPercent"
}
)");
    const auto loaded = kiln::load_model(folder.path / "a.fbx");
    REQUIRE_MESSAGE(loaded.ok(), loaded.error().message);
    const kiln::Model& model = loaded.value();
    CHECK(model.shapes() == kiln::NumbersByName{{"smile", 0.25f}});
    const Shaped smile = shaped(*model.parts.at(0).geometry, {1, 0, 0}, "smile", 1.0f);
    check_near(smile.position, {1, 0, 0.5f});
    check_near(smile.normal, {1, 0, 0});
    REQUIRE(model.animations.size() == 1);
    CHECK(model.animations[0]->length == doctest::Approx(2.0));
    CHECK(shapes_at(model, *model.animations[0], 1.0f).at("smile") == doctest::Approx(0.5f));
}
