#include "kiln/platform/local_socket.h"

// Windows 10 and later have the same kind of socket as other systems, with a few other names.
#ifdef _WIN32
#include <winsock2.h>
// This one needs winsock2.h first.
#include <afunix.h>
#else
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#include <csignal>
#endif

#include <cstring>
#include <optional>
#include <utility>

namespace kiln {
namespace {

namespace fs = std::filesystem;

constexpr size_t kMaxQuestion = 1 << 20;

#ifdef _WIN32
using Handle = SOCKET;
constexpr Handle kNoSocket = INVALID_SOCKET;

void prepare() {
    static const int result = [] {
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data);
    }();
    static_cast<void>(result);
}

void close_socket(Handle socket) {
    closesocket(socket);
}
void end_sending(Handle socket) {
    shutdown(socket, SD_SEND);
}

void limit_waiting(Handle socket, int seconds) {
    const DWORD time = static_cast<DWORD>(seconds) * 1000;
    setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&time), sizeof(time));
    setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&time), sizeof(time));
}

bool bind_for_user(Handle socket, const sockaddr_un& address) {
    // The folder for temporary files belongs to the user.
    return bind(socket, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0;
}

int first_argument_of_select(Handle) {
    return 0;
}  // not used on Windows
#else
using Handle = int;
constexpr Handle kNoSocket = -1;

void prepare() {
    // Writing to a program that has gone away must be an error, not the end of this one.
    static const auto previous = std::signal(SIGPIPE, SIG_IGN);
    static_cast<void>(previous);
}

void close_socket(Handle socket) {
    close(socket);
}
void end_sending(Handle socket) {
    shutdown(socket, SHUT_WR);
}

void limit_waiting(Handle socket, int seconds) {
    const timeval time{seconds, 0};
    setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &time, sizeof(time));
    setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, &time, sizeof(time));
}

bool bind_for_user(Handle socket, const sockaddr_un& address) {
    const mode_t before = umask(0077);  // only for this user
    const bool bound =
        bind(socket, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0;
    umask(before);
    return bound;
}

int first_argument_of_select(Handle socket) {
    return socket + 1;
}
#endif

std::optional<sockaddr_un> make_address(const fs::path& path) {
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    const std::string text = path.string();
    if (text.size() >= sizeof(address.sun_path)) return std::nullopt;
    std::memcpy(address.sun_path, text.c_str(), text.size() + 1);
    return address;
}

// Returns false if the other side stopped before everything was there.
bool receive_all(Handle socket, std::string& text, size_t limit) {
    char buffer[4096];
    for (;;) {
        const auto count = recv(socket, buffer, sizeof(buffer), 0);
        if (count == 0) return true;
        if (count < 0 || text.size() + static_cast<size_t>(count) > limit) return false;
        text.append(buffer, static_cast<size_t>(count));
    }
}

bool send_all(Handle socket, const std::string& text) {
    for (size_t sent = 0; sent < text.size();) {
        // Small enough for the length type of both systems.
        const size_t part = std::min<size_t>(text.size() - sent, 1 << 16);
#ifdef _WIN32
        const auto count = send(socket, text.data() + sent, static_cast<int>(part), 0);
#else
        const auto count = send(socket, text.data() + sent, part, 0);
#endif
        if (count <= 0) return false;
        sent += static_cast<size_t>(count);
    }
    return true;
}

// Closes a socket at the end of a function.
struct Socket {
    explicit Socket(Handle opened) : handle(opened) {}
    ~Socket() {
        if (handle != kNoSocket) close_socket(handle);
    }
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    Handle handle;
};

bool connect_to(const Socket& socket, const sockaddr_un& address) {
    return socket.handle != kNoSocket &&
           connect(socket.handle, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) ==
               0;
}

}  // namespace

Result<std::unique_ptr<LocalServer>> LocalServer::open(const fs::path& path) {
    prepare();
    const std::optional<sockaddr_un> address = make_address(path);
    if (!address) {
        return Error{"the path of the folder for temporary files is too long",
                     "set TMPDIR to a shorter one", path.generic_string()};
    }
    {
        const Socket other(socket(AF_UNIX, SOCK_STREAM, 0));
        if (connect_to(other, *address)) {
            return Error{"this project is already running with --listen",
                         "use it with `kiln send`, or stop it with `kiln send quit`"};
        }
        std::error_code ignored;
        fs::remove(path, ignored);  // left behind by a program that crashed
    }
    Socket server(socket(AF_UNIX, SOCK_STREAM, 0));
    if (server.handle == kNoSocket || !bind_for_user(server.handle, *address) ||
        listen(server.handle, 8) != 0) {
        return Error{"cannot listen for commands", "check that this folder can be written to",
                     path.parent_path().generic_string()};
    }
    return std::unique_ptr<LocalServer>(
        new LocalServer(path, static_cast<intptr_t>(std::exchange(server.handle, kNoSocket))));
}

LocalServer::~LocalServer() {
    close_socket(static_cast<Handle>(socket_));
    std::error_code ignored;
    fs::remove(address_, ignored);
}

void LocalServer::serve(std::chrono::milliseconds wait,
                        const std::function<std::string(const std::string&)>& answer) {
    const Handle server = static_cast<Handle>(socket_);
    fd_set waiting;
    FD_ZERO(&waiting);
    FD_SET(server, &waiting);
    timeval time{};
    time.tv_sec = static_cast<decltype(time.tv_sec)>(wait.count() / 1000);
    time.tv_usec = static_cast<decltype(time.tv_usec)>(wait.count() % 1000 * 1000);
    if (select(first_argument_of_select(server), &waiting, nullptr, nullptr, &time) <= 0) return;
    const Socket client(accept(server, nullptr, nullptr));
    if (client.handle == kNoSocket) return;
    // A program that asks and then does nothing must not hold up the game.
    limit_waiting(client.handle, 2);
    std::string question;
    if (receive_all(client.handle, question, kMaxQuestion)) {
        send_all(client.handle, answer(question));
    }
}

Result<std::string> ask_local_server(const fs::path& path, const std::string& question) {
    prepare();
    const std::optional<sockaddr_un> address = make_address(path);
    const Socket client(socket(AF_UNIX, SOCK_STREAM, 0));
    if (!address || !connect_to(client, *address)) {
        return Error{"this project is not running with --listen",
                     "start it with `kiln run --headless --listen` in the background"};
    }
    std::string reply;
    const bool sent = send_all(client.handle, question);
    end_sending(client.handle);
    if (!sent || !receive_all(client.handle, reply, SIZE_MAX) || reply.empty()) {
        return Error{"the game stopped before it answered",
                     "look at the output of `kiln run` for the reason"};
    }
    return reply;
}

}  // namespace kiln
