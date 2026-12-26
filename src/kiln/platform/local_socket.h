#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

#include "kiln/core/result.h"

namespace kiln {

// Lets other programs of the same user on this computer ask this one something. The address is a
// path in the file system, and nothing can be reached from the network.
class LocalServer {
public:
    // Fails if another program already listens there.
    static Result<std::unique_ptr<LocalServer>> open(const std::filesystem::path& address);
    ~LocalServer();

    LocalServer(const LocalServer&) = delete;
    LocalServer& operator=(const LocalServer&) = delete;

    // Answers one question, if somebody asks within this time.
    void serve(std::chrono::milliseconds wait,
               const std::function<std::string(const std::string&)>& answer);

private:
    LocalServer(std::filesystem::path address, intptr_t socket)
        : address_(std::move(address)), socket_(socket) {}

    std::filesystem::path address_;
    intptr_t socket_;
};

// Sends a question, and waits for the answer.
Result<std::string> ask_local_server(const std::filesystem::path& address,
                                     const std::string& question);

}  // namespace kiln
