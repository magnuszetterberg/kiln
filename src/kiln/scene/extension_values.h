#pragma once

#include <deque>
#include <string>
#include <string_view>
#include <vector>

#include "kiln/core/json.h"
#include "kiln/extension.h"

namespace kiln {

// Keeps everything that values for extensions point to. Moving it keeps them valid.
class ValueStore {
public:
    // Also adds a zero at the end.
    kiln_value text(std::string_view text);
    // Lists and tables whose members can be filled in afterwards.
    kiln_value* items(size_t count);
    kiln_entry* entries(size_t count);
    std::vector<kiln_entity>& entities() { return entities_.emplace_back(); }
    std::vector<kiln_hit>& hits() { return hits_.emplace_back(); }

    // Copies a value with all that is in it. Returns what is wrong with it, or an empty string.
    std::string copy(const kiln_value& from, kiln_value& to, int depth = 0);
    // Vector says that an array is [x, y, z].
    kiln_value from_json(const Json& json, bool vector);

    void clear();

private:
    std::deque<std::string> texts_;
    std::deque<std::vector<kiln_value>> items_;
    std::deque<std::vector<kiln_entry>> entries_;
    std::deque<std::vector<kiln_entity>> entities_;
    std::deque<std::vector<kiln_hit>> hits_;
};

// Reads a value that ValueStore::copy has accepted. For component fields, so without entities.
// Returns what is wrong with it, or an empty string.
std::string value_to_json(const kiln_value& value, Json& json);

}  // namespace kiln
