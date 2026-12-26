#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "kiln/core/result.h"

namespace kiln {

// An element with its attributes and the elements in it. Text between elements is left out.
struct XmlElement {
    std::string name;
    std::map<std::string, std::string> attributes;
    std::vector<XmlElement> children;
    int line = 0;

    // The first child of this name, or null.
    const XmlElement* child(std::string_view child_name) const;
    std::string attribute(const std::string& attribute_name,
                          const std::string& fallback = "") const;
};

// Reads the outermost element. The file is only used in errors.
Result<XmlElement> parse_xml(std::string_view text, const std::string& file);

}  // namespace kiln
