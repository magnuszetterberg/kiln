// The extension in extensions/net, with a small server on this computer.

// Sockets have the same names everywhere, but not the same headers.
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <thread>

#include "extension_game.h"

namespace {

#ifdef _WIN32
using Socket = SOCKET;
void close_socket(Socket socket) {
    closesocket(socket);
}
int wait_for(Socket socket, int milliseconds) {
    WSAPOLLFD one{socket, POLLIN, 0};
    return WSAPoll(&one, 1, milliseconds);
}
int send_part(Socket socket, const char* data, size_t size) {
    return send(socket, data, static_cast<int>(size), 0);
}
#else
using Socket = int;
void close_socket(Socket socket) {
    close(socket);
}
int wait_for(Socket socket, int milliseconds) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(socket, &set);
    timeval time{milliseconds / 1000, milliseconds % 1000 * 1000};
    return select(socket + 1, &set, nullptr, nullptr, &time);
}
ssize_t send_part(Socket socket, const char* data, size_t size) {
#ifdef __APPLE__
    return send(socket, data, size, 0);  // the server has SO_NOSIGPIPE
#else
    return send(socket, data, size, MSG_NOSIGNAL);
#endif
}
#endif

// Gives every question to a function, and sends back what that returns. Without an answer, it keeps
// the connection open until the end.
class Server {
public:
    using Answer = std::function<std::string(const std::string& question)>;

    explicit Server(Answer answer) : answer_(std::move(answer)) {
#ifdef _WIN32
        WSADATA data;
        REQUIRE(WSAStartup(MAKEWORD(2, 2), &data) == 0);
#endif
        listener_ = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        REQUIRE(bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0);
        socklen_t size = sizeof(address);
        REQUIRE(getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &size) == 0);
        REQUIRE(listen(listener_, 16) == 0);
        port_ = ntohs(address.sin_port);
        thread_ = std::thread([this] { work(); });
    }
    ~Server() {
        stopping_ = true;
        thread_.join();
        for (const Socket socket : silent_) close_socket(socket);
        close_socket(listener_);
#ifdef _WIN32
        WSACleanup();
#endif
    }

    std::string url(const std::string& path) const {
        return "http://127.0.0.1:" + std::to_string(port_) + path;
    }
    std::vector<std::string> questions() {
        const std::lock_guard lock(mutex_);
        return questions_;
    }

private:
    void work() {
        while (!stopping_) {
            if (wait_for(listener_, 10) <= 0) continue;
            const Socket client = accept(listener_, nullptr, nullptr);
#ifdef __APPLE__
            const int yes = 1;
            setsockopt(client, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
#endif
            const std::string question = read(client);
            {
                const std::lock_guard lock(mutex_);
                questions_.push_back(question);
            }
            const std::string answer = answer_(question);
            if (answer.empty()) {
                silent_.push_back(client);
                continue;
            }
            for (size_t sent = 0; sent < answer.size();) {
                const size_t part = std::min<size_t>(answer.size() - sent, 1 << 16);
                const auto now = send_part(client, answer.data() + sent, part);
                if (now <= 0) break;
                sent += static_cast<size_t>(now);
            }
            close_socket(client);
        }
    }

    // Until the end of the body, which is as long as its header says.
    std::string read(Socket client) {
        std::string all;
        char part[4096];
        while (!stopping_) {
            // Somebody wants to begin with encryption, and this server knows nothing about it.
            if (!all.empty() && all[0] == '\x16') break;
            const size_t end = all.find("\r\n\r\n");
            if (end != std::string::npos) {
                const size_t at = all.find("Content-Length: ");
                const size_t body = at < end ? std::stoul(all.substr(at + 16)) : 0;
                if (all.size() >= end + 4 + body) break;
            }
            if (wait_for(client, 10) <= 0) continue;
            const auto size = recv(client, part, sizeof(part), 0);
            if (size <= 0) break;
            all.append(part, static_cast<size_t>(size));
        }
        return all;
    }

    Answer answer_;
    Socket listener_{};
    int port_ = 0;
    std::mutex mutex_;
    std::vector<std::string> questions_;
    std::vector<Socket> silent_;
    std::atomic<bool> stopping_ = false;
    std::thread thread_;
};

std::string reply(const std::string& status, const std::string& body,
                  const std::string& headers = "") {
    return "HTTP/1.1 " + status + "\r\n" + headers +
           "Content-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" +
           body;
}

// A game whose script asks something at the start, and logs what comes back.
struct Online {
    explicit Online(const std::string& script, const std::string& hosts = "127.0.0.1") {
        project.use("{\"hosts\": \"" + hosts + "\"}");
        project.write("main.scene.json", R"({"entities": {"a": {"script": {"source": "a.lua"}}}})");
        project.write("a.lua", script + R"(
            function on_net_answer(answer)
                log(answer.request, answer.status, answer.text or "-", answer.error or "-")
            end)");
        settings = kiln::load_project(project.folder.path, errors);
        auto world = kiln::load_scene(project.folder.path, project.folder.path / "main.scene.json",
                                      errors, settings.component_types());
        REQUIRE(errors.empty());
        simulation =
            std::make_unique<kiln::Simulation>(std::move(world), project.folder.path, settings, 1);
    }

    // The lines that the script logs, or fewer after 20 seconds.
    std::vector<std::string> wait(size_t lines) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (log.size() < lines && errors.empty() && std::chrono::steady_clock::now() < end) {
            simulation->step(errors);
            for (std::string& line : simulation->take_log()) log.push_back(std::move(line));
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return log;
    }
    std::string error() {
        simulation->step(errors);
        REQUIRE(errors.size() == 1);
        return errors[0].message + "|" + errors[0].hint;
    }

    Project project{"net"};
    kiln::Errors errors;
    kiln::ProjectSettings settings;
    std::unique_ptr<kiln::Simulation> simulation;
    std::vector<std::string> log;
};

std::string start(const std::string& code) {
    return "function start() " + code + " end";
}

}  // namespace

TEST_CASE("a script asks a server, and gets the answer in a later tick") {
    Server server([](const std::string&) { return reply("200 OK", "three\nscores"); });
    Online game(start("log(net.request(\"" + server.url("/top?count=3#here") + "\"))"));
    CHECK(game.wait(2) == std::vector<std::string>{"1", "1 200 three\nscores -"});
    REQUIRE(server.questions().size() == 1);
    const std::string question = server.questions()[0];
    CHECK(question.starts_with("GET /top?count=3 HTTP/1.1\r\n"));
    CHECK(question.find("User-Agent: Kiln\r\n") != std::string::npos);
}

TEST_CASE("a request can have a method, a body, and headers") {
    Server server([](const std::string&) { return reply("201 Created", ""); });
    Online game(start("net.request(\"" + server.url("") + R"(", {method = "POST", body = "a\0b",
        headers = {["Content-Type"] = "text/plain", ["X-Game"] = "low orbit"}}))"));
    CHECK(game.wait(1) == std::vector<std::string>{"1 201  -"});
    REQUIRE(server.questions().size() == 1);
    const std::string question = server.questions()[0];
    CHECK(question.starts_with("POST / HTTP/1.1\r\n"));
    CHECK(question.find("Content-Type: text/plain\r\n") != std::string::npos);
    CHECK(question.find("X-Game: low orbit\r\n") != std::string::npos);
    CHECK(question.ends_with(std::string("\r\n\r\na\0b", 7)));
}

TEST_CASE("an answer can be a refusal, or send the game elsewhere, which it does not follow") {
    Server server([](const std::string& question) {
        if (question.starts_with("GET /old")) {
            return reply("302 Found", "", "Location: /new\r\nSet-Cookie: who=me\r\n");
        }
        return reply("404 Not Found", "nothing here");
    });
    Online game(start("net.request(\"" + server.url("/old") + "\")") +
                "\nfunction update() if time.tick == 30 then net.request(\"" + server.url("/b") +
                "\") end end");
    CHECK(game.wait(2) == std::vector<std::string>{"1 302  -", "2 404 nothing here -"});
    const std::vector<std::string> questions = server.questions();
    REQUIRE(questions.size() == 2);
    CHECK(questions[1].find("Cookie") == std::string::npos);
}

TEST_CASE("without an answer, the script hears why") {
    Server silent([](const std::string&) { return ""; });
    Online slow(start("net.request(\"" + silent.url("/") + "\", {seconds = 0.2})"));
    CHECK(slow.wait(1) == std::vector<std::string>{"1 0 - the server took too long"});

    std::string url;
    {
        Server gone([](const std::string&) { return ""; });
        url = gone.url("/");
    }
    Online nobody(start("net.request(\"" + url + "\")"));
    CHECK(nobody.wait(1) == std::vector<std::string>{"1 0 - the server cannot be reached"});

    Server broken(
        [](const std::string&) { return "HTTP/1.1 200 OK\r\nContent-Length: 9\r\n\r\na"; });
    Online half(start("net.request(\"" + broken.url("/") + "\")"));
    REQUIRE(half.wait(1).size() == 1);
    CHECK(half.log[0].starts_with("1 0 - "));
    CHECK(half.log[0] != "1 0 - the server took too long");
}

TEST_CASE("a server that does not prove who it is gets no question") {
    Server server([](const std::string&) { return reply("200 OK", "secret"); });
    std::string url = server.url("/");
    url.insert(4, "s");
    Online game(start("net.request(\"" + url + "\", {method = \"POST\", body = \"password\"})"));
    REQUIRE(game.wait(1).size() == 1);
    CHECK(game.log[0].starts_with("1 0 - "));
    CHECK(game.log[0] != "1 0 - the server took too long");
    REQUIRE_FALSE(server.questions().empty());
    for (const std::string& question : server.questions()) {
        CHECK(question.find("password") == std::string::npos);
    }
}

TEST_CASE("an answer that is too long is refused") {
    Server server([](const std::string&) { return reply("200 OK", std::string(17 << 20, 'a')); });
    Online game(start("net.request(\"" + server.url("/") + "\")"));
    CHECK(game.wait(1) == std::vector<std::string>{"1 0 - the answer is longer than 16 MB"});
}

TEST_CASE("many requests wait for their turn, and each has its own answer") {
    Server server([](const std::string& question) {
        return reply("200 OK", question.substr(5, question.find(' ', 5) - 5));
    });
    Online game(start("for i = 1, 30 do net.request(\"" + server.url("/") + "\" .. i) end"));
    std::vector<std::string> log = game.wait(30);
    std::sort(log.begin(), log.end());
    std::vector<std::string> expected;
    for (int i = 1; i <= 30; ++i) {
        expected.push_back(std::to_string(i) + " 200 " + std::to_string(i) + " -");
    }
    std::sort(expected.begin(), expected.end());
    CHECK(log == expected);
}

TEST_CASE("a game ends at once while it waits for a server") {
    Server server([](const std::string&) { return ""; });
    Online game(
        start("for i = 1, 10 do net.request(\"" + server.url("/") + "\", {seconds = 60}) end"));
    game.simulation->step(game.errors);
    while (server.questions().empty()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    const auto before = std::chrono::steady_clock::now();
    game.simulation.reset();
    CHECK(std::chrono::steady_clock::now() - before < std::chrono::seconds(5));
    CHECK(game.errors.empty());
}

TEST_CASE("mistakes in a request are errors in the script") {
    const auto mistake = [](const std::string& arguments, const std::string& hosts = "a.com") {
        return Online(start("net.request(" + arguments + ")"), hosts).error();
    };
    const auto starts = [](const std::string& text, const std::string& with) {
        CAPTURE(text);
        CHECK(text.find(with) != std::string::npos);
    };
    starts(mistake(""), "request needs an address");
    starts(mistake("\"a.com/b\""), "is no address");
    starts(mistake("\"file:///etc/passwd\""), "is no address");
    starts(mistake("\"https://a.com:99999/\""), "is no address");
    starts(mistake("\"https://me:secret@a.com/\""), "is no address");
    starts(mistake("\"https://a.com/b c\""), "is no address");
    starts(mistake("\"https://a.com/\\r\\nX: y\""), "is no address");
    starts(mistake("\"https://b.com/\""), "the game may not talk to b.com (add it to the setting");
    starts(mistake("\"https://a.com/\"", ""), "the game may not talk to a.com");
    starts(mistake("\"http://a.com/\""), "everybody on the way can read");
    starts(mistake("\"https://a.com/\", {method = \"LOOK\"}"), "the method \"LOOK\"");
    starts(mistake("\"https://a.com/\", {body = \"a\"}"), "a GET request has no body");
    starts(mistake("\"https://a.com/\", {seconds = 0}"), "seconds must be");
    starts(mistake("\"https://a.com/\", {timeout = 3}"), "there is no option \"timeout\"");
    starts(mistake("\"https://a.com/\", {headers = {a = \"b\\r\\nc: d\"}}"), "the header \"a\"");
}
