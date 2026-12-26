#include "kiln/cli/command.h"

#include "kiln/core/text.h"

#include <ostream>

namespace kiln {

std::string Context::option(const std::string& name, const std::string& fallback) const {
    const auto found = options.find(name);
    return found != options.end() ? found->second : fallback;
}

int report(Context& context, const Errors& errors, Json details) {
    if (context.json) {
        Json list = Json::array();
        for (const Error& error : errors) {
            Json entry = Json::object();
            if (!error.file.empty()) entry["file"] = error.file;
            if (error.line > 0) entry["line"] = error.line;
            entry["message"] = error.message;
            if (!error.hint.empty()) entry["hint"] = error.hint;
            list.push_back(std::move(entry));
        }
        details["ok"] = errors.empty();
        details["errors"] = std::move(list);
        context.out << details.dump() << "\n";
        return errors.empty() ? 0 : 1;
    }
    for (const Error& error : errors) context.err << to_string(error) << "\n";
    return errors.empty() ? 0 : 1;
}

void print(Context& context, const Json& value) {
    context.out << (context.json ? value.dump() + "\n" : format_json(value));
}

}  // namespace kiln
