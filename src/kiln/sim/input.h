#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "kiln/core/result.h"

namespace kiln {

// Names of all keys and mouse buttons, as used by scripts and input files.
const std::vector<std::string>& key_names();

// Which keys are held, and which changed during the current tick.
class Input {
public:
    void press(const std::string& key);
    void release(const std::string& key);
    // Forgets the changes of the last tick. Held keys stay held.
    void end_tick();

    bool down(const std::string& key) const { return down_.contains(key); }
    bool pressed(const std::string& key) const { return pressed_.contains(key); }
    bool released(const std::string& key) const { return released_.contains(key); }

private:
    std::set<std::string> down_;
    std::set<std::string> pressed_;
    std::set<std::string> released_;
};

// Key presses planned ahead of time. Each line of the file is "<tick> press|release|tap <key>",
// and lines starting with # are ignored.
class InputScript {
public:
    static InputScript parse(const std::string& text, const std::string& file, Errors& errors);
    void apply(uint64_t tick, Input& input) const;

private:
    struct Event {
        bool press;
        std::string key;
    };
    std::map<uint64_t, std::vector<Event>> events_;
};

}  // namespace kiln
