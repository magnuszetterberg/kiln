#pragma once

// One question to a server and its answer, with what the system has for that: fetch_windows.cpp or
// fetch_curl.cpp. Everything else is in net.cpp.

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace net {

struct Request {
    uint32_t number = 0;
    std::string method;
    bool encrypted = true;
    std::string host;
    uint16_t port = 0;
    std::string path;  // from the first slash on
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
    double seconds = 0;
};

struct Answer {
    int status = 0;  // of HTTP, and 0 if there was no answer
    std::string text;
    std::string error;  // why there was none
};

constexpr size_t kMostText = size_t{16} << 20;
// How long a thread may take to notice that the game has ended.
constexpr std::chrono::milliseconds kPatience{50};

inline const char* const kTooLong = "the answer is longer than 16 MB";
inline const char* const kTooSlow = "the server took too long";

// Waits for the whole answer, and gives up soon after `stopping` is true. Follows no redirects,
// keeps no cookies, and never tells a server who the user of the computer is.
Answer fetch(const Request& request, const std::atomic<bool>& stopping);

}  // namespace net
