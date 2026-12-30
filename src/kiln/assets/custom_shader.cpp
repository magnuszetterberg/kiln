#include "kiln/assets/custom_shader.h"

#include <SPIRV/GlslangToSpv.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>

#include <algorithm>
#include <regex>
#include <sstream>
#include <string_view>
#include <utility>

#include "kiln/core/text.h"
#include "shader_sources.h"

namespace kiln {
namespace {

std::string_view source_of(std::string_view name) {
    for (const ShaderSource& source : kShaderSources) {
        if (name == source.name) {
            return {reinterpret_cast<const char*>(source.text), source.size};
        }
    }
    return {};
}

// Finds the parts that Kiln's shaders are made of. All but custom.glsl are in the program.
class Includer : public glslang::TShader::Includer {
public:
    explicit Includer(const std::string& custom) : custom_(custom) {}

    IncludeResult* includeLocal(const char* name, const char*, size_t) override {
        const std::string_view text =
            std::string_view(name) == "custom.glsl" ? std::string_view(custom_) : source_of(name);
        if (text.empty()) return nullptr;
        return new IncludeResult(name, text.data(), text.size(), nullptr);
    }
    void releaseInclude(IncludeResult* result) override { delete result; }

private:
    const std::string& custom_;
};

struct StageInfo {
    const char* file;
    EShLanguage language;
};

StageInfo stage_info(CustomShader::Stage stage) {
    using Stage = CustomShader::Stage;
    switch (stage) {
        case Stage::kVertex:
            return {"gbuffer.vert", EShLangVertex};
        case Stage::kSolid:
            return {"gbuffer.frag", EShLangFragment};
        case Stage::kCutout:
            return {"gbuffer_cutout.frag", EShLangFragment};
        case Stage::kRichSolid:
            return {"gbuffer_rich.frag", EShLangFragment};
        case Stage::kRichCutout:
            return {"gbuffer_rich_cutout.frag", EShLangFragment};
        case Stage::kSeeThrough:
            return {"transparent.frag", EShLangFragment};
        case Stage::kShadowVertex:
            return {"shadow.vert", EShLangVertex};
        case Stage::kShadowCutoutVertex:
            return {"shadow_cutout.vert", EShLangVertex};
        case Stage::kShadowCutout:
            return {"shadow_cutout.frag", EShLangFragment};
        case Stage::kPicture:
        case Stage::kCount:
            break;
    }
    return {"tonemap.frag", EShLangFragment};
}

bool has_function(const std::string& source, const std::string& type, const std::string& name) {
    return std::regex_search(source,
                             std::regex("(^|\\n|\\})\\s*" + type + "\\s+" + name + "\\s*\\("));
}

// Turns a message such as "ERROR: shaders/fire.glsl:12: 'x' : undeclared identifier" into an error.
Error first_error(const std::string& log, const std::string& name) {
    std::istringstream lines(log);
    std::string line;
    while (std::getline(lines, line)) {
        std::smatch match;
        if (!std::regex_match(line, match, std::regex("ERROR: (.*):(\\d+): (.*?)\\s*"))) continue;
        std::string message = match[3];
        // How the functions are called inside of Kiln.
        message = std::regex_replace(message, std::regex("custom_(surface|vertex|picture)"), "$1");
        message = std::regex_replace(message, std::regex("MeshSurface"), "Surface");
        if (match[1] != name) {
            return {"this shader does not fit into Kiln: " + message,
                    "compare its functions with those in docs/building-games.md", name};
        }
        return {message,
                "shaders are written in GLSL. docs/building-games.md lists what they can use", name,
                std::stoi(match[2])};
    }
    return {"this shader does not compile: " + log, "make it simpler, and try again", name};
}

}  // namespace

Result<std::shared_ptr<const CustomShader>> CustomShader::load(const std::filesystem::path& file,
                                                               const std::string& name) {
    const Result<std::string> text = read_file(file);
    if (!text.ok()) return text.error();
    return read(text.value(), name, false);
}

const std::shared_ptr<const CustomShader>& CustomShader::grass() {
    static const std::shared_ptr<const CustomShader> shader = [] {
        const auto made = read(std::string(source_of("grass.glsl")), "grass.glsl", true);
        return made.ok() ? made.value() : nullptr;
    }();
    return shader;
}

Result<std::shared_ptr<const CustomShader>> CustomShader::read(const std::string& text,
                                                               const std::string& name,
                                                               bool is_grass) {
    const std::shared_ptr<CustomShader> shader(new CustomShader());
    shader->name_ = name;
    shader->is_grass_ = is_grass;

    // Plain Vulkan has no single numbers outside of a buffer, so each becomes a name for a place
    // in the material. Lines stay where they are, for the messages of the compiler.
    static const std::regex number(
        R"(^(\s*)uniform\s+float\s+([A-Za-z_]\w*)\s*(?:=\s*([-+0-9.eE]+)f?\s*)?;(.*)$)");
    static const std::regex other(R"(^\s*uniform\b.*$)");
    std::istringstream lines(text);
    std::string line;
    for (int at = 1; std::getline(lines, line); ++at) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::smatch match;
        if (std::regex_match(line, match, number)) {
            if (shader->parameters_.size() == kMaxParameters) {
                return Error{"a shader can have " + std::to_string(kMaxParameters) + " parameters",
                             "remove some", name, at};
            }
            Parameter parameter{match[2], 0.0f};
            if (match[3].matched) {
                std::istringstream value(match[3]);
                value.imbue(std::locale::classic());
                value >> parameter.value;
            }
            line = "#define " + parameter.name + " kiln_parameter(" +
                   std::to_string(shader->parameters_.size()) + ")";
            shader->parameters_.push_back(std::move(parameter));
        } else if (std::regex_match(line, other)) {
            return Error{"a parameter must look like: uniform float speed = 1.0;",
                         "use several numbers for a direction or a color, and base_color_texture "
                         "with image(uv) for an image",
                         name, at};
        }
        shader->source_ += line + "\n";
    }
    shader->has_surface_ = has_function(shader->source_, "void", "surface");
    shader->has_vertex_ = has_function(shader->source_, "void", "vertex");
    shader->has_picture_ = has_function(shader->source_, "vec3", "picture");

    std::vector<Stage> tried;
    if (shader->has_vertex_) tried.push_back(Stage::kVertex);
    if (shader->has_surface_) tried.push_back(Stage::kSolid);
    if (shader->has_picture_) tried.push_back(Stage::kPicture);
    if (tried.empty()) {
        return Error{"this shader has none of the functions that Kiln calls",
                     "add void surface(inout Surface surface, Place at), void vertex(inout vec3 "
                     "position, inout vec3 normal, Place at), or vec3 picture(vec2 uv)",
                     name};
    }
    for (const Stage stage : tried) {
        Result<std::vector<uint32_t>> compiled = shader->compile(stage);
        if (!compiled.ok()) return compiled.error();
        shader->code_[static_cast<size_t>(stage)] =
            std::make_unique<std::vector<uint32_t>>(std::move(compiled.value()));
    }
    return std::shared_ptr<const CustomShader>(shader);
}

CustomShader::Values CustomShader::values(const std::map<std::string, float>& changes) const {
    Values values{};
    for (size_t i = 0; i < parameters_.size(); ++i) {
        const auto changed = changes.find(parameters_[i].name);
        values[i] = changed != changes.end() ? changed->second : parameters_[i].value;
    }
    return values;
}

const std::vector<uint32_t>& CustomShader::code(Stage stage) const {
    std::unique_ptr<std::vector<uint32_t>>& code = code_[static_cast<size_t>(stage)];
    if (!code) {
        Result<std::vector<uint32_t>> compiled = compile(stage);
        code = std::make_unique<std::vector<uint32_t>>(compiled.ok() ? std::move(compiled.value())
                                                                     : std::vector<uint32_t>());
    }
    return *code;
}

Result<std::vector<uint32_t>> CustomShader::compile(Stage stage) const {
    static const bool started = glslang::InitializeProcess();
    if (!started) return Error{"the shader compiler does not start"};
    const StageInfo info = stage_info(stage);

    // The names are changed, because Kiln has variables that are called the same.
    std::string custom =
        "#include \"custom_tools.glsl\"\n"
        "#define Surface MeshSurface\n#define surface custom_surface\n"
        "#define vertex custom_vertex\n#define picture custom_picture\n";
    if (info.language == EShLangVertex) {
        // These only exist for pixels, but the compiler also reads functions that nobody calls.
        custom +=
            "#define dFdx(x) ((x) * 0.0)\n#define dFdy(x) ((x) * 0.0)\n"
            "#define fwidth(x) ((x) * 0.0)\n#define discard\n#define gl_FragCoord vec4(0.0)\n";
    }
    custom += "#line 1 \"" + name_ + "\"\n" + source_ + "\n#line 1 \"after\"\n";
    for (const Parameter& parameter : parameters_) custom += "#undef " + parameter.name + "\n";
    custom += "#undef Surface\n#undef surface\n#undef vertex\n#undef picture\n";

    std::string defines =
        "#extension GL_GOOGLE_cpp_style_line_directive : require\n#define CUSTOM\n";
    if (has_surface_) defines += "#define CUSTOM_SURFACE\n";
    if (has_vertex_) defines += "#define CUSTOM_VERTEX\n";
    if (is_grass_ && info.language == EShLangVertex) defines += "#define GRASS_VERTEX\n";

    glslang::TShader shader(info.language);
    const std::string_view main = source_of(info.file);
    const char* text = main.data();
    const int length = static_cast<int>(main.size());
    const char* file = info.file;
    shader.setStringsWithLengthsAndNames(&text, &length, &file, 1);
    shader.setPreamble(defines.c_str());
    shader.setEnvInput(glslang::EShSourceGlsl, info.language, glslang::EShClientVulkan, 100);
    shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_3);
    shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_6);
    const EShMessages messages = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules);
    Includer includer(custom);
    if (!shader.parse(GetDefaultResources(), 460, false, messages, includer)) {
        return first_error(shader.getInfoLog(), name_);
    }
    glslang::TProgram program;
    program.addShader(&shader);
    if (!program.link(messages)) return first_error(program.getInfoLog(), name_);
    std::vector<uint32_t> code;
    glslang::GlslangToSpv(*program.getIntermediate(info.language), code);
    return code;
}

}  // namespace kiln
