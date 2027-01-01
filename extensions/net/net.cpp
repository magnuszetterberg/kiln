// Lets scripts ask servers over HTTPS. README.md says how. It only knows extension.h, and the game
// never waits for it: threads do the work, and answers come through the inbox.
#include <kiln/extension.h>

#include <algorithm>
#include <cctype>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <exception>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <thread>

#include "fetch.h"

namespace {

using net::Answer;
using net::Request;

const kiln_core* kiln = nullptr;

constexpr size_t kThreads = 4;
constexpr size_t kMostWaiting = 64;
constexpr double kMostSeconds = 120;

// What goes through the inbox, before the text.
struct Header {
    uint32_t number;
    int32_t status;
};
enum Kind : uint32_t { kAnswer, kError };

// A mistake in a script, and how to correct it.
struct Mistake : std::runtime_error {
    Mistake(const std::string& message, std::string how)
        : std::runtime_error(message), hint(std::move(how)) {}
    std::string hint;
};

class Net {
public:
    Net(kiln_inbox* inbox, std::string_view hosts) : inbox_(inbox) {
        while (!hosts.empty()) {
            const size_t end = std::min(hosts.find(' '), hosts.size());
            if (end > 0) hosts_.emplace_back(hosts.substr(0, end));
            hosts.remove_prefix(std::min(end + 1, hosts.size()));
        }
    }

    ~Net() {
        {
            const std::lock_guard lock(mutex_);
            stopping_ = true;
        }
        changed_.notify_all();
        for (std::thread& thread : threads_) thread.join();
    }

    Net(const Net&) = delete;
    Net& operator=(const Net&) = delete;

    bool knows(const std::string& host) const {
        return std::find(hosts_.begin(), hosts_.end(), host) != hosts_.end();
    }

    uint32_t ask(Request request) {
        const std::lock_guard lock(mutex_);
        if (waiting_.size() >= kMostWaiting) {
            throw Mistake("64 requests are already waiting",
                          "ask less often, and not in every update()");
        }
        if (threads_.size() < kThreads) threads_.emplace_back([this] { work(); });
        request.number = ++last_;
        waiting_.push_back(std::move(request));
        // Not only one: a thread that waits for room in the inbox would not take it.
        changed_.notify_all();
        return last_;
    }

private:
    void work() {
        while (true) {
            Request request;
            {
                std::unique_lock lock(mutex_);
                changed_.wait(lock, [this] { return stopping_ || !waiting_.empty(); });
                if (stopping_) return;
                request = std::move(waiting_.front());
                waiting_.pop_front();
            }
            Answer answer;
            try {
                answer = net::fetch(request, stopping_);
            } catch (const std::exception& problem) {
                answer = {0, {}, problem.what()};
            }
            if (!stopping_) hand_over(request.number, answer);
        }
    }

    void hand_over(uint32_t number, const Answer& answer) {
        const bool worked = answer.error.empty();
        const std::string& text = worked ? answer.text : answer.error;
        const Header header{number, answer.status};
        std::string data(sizeof(header) + text.size(), '\0');
        std::memcpy(data.data(), &header, sizeof(header));
        std::copy(text.begin(), text.end(), data.begin() + sizeof(header));
        // The inbox is full while the game stands still.
        while (!kiln->post(inbox_, worked ? kAnswer : kError, data.data(), data.size())) {
            std::unique_lock lock(mutex_);
            if (changed_.wait_for(lock, net::kPatience, [this] { return stopping_.load(); }))
                return;
        }
    }

    kiln_inbox* inbox_;
    std::vector<std::string> hosts_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<Request> waiting_;
    uint32_t last_ = 0;
    std::atomic<bool> stopping_ = false;
    std::vector<std::thread> threads_;  // last, because they use all others
};

std::string lower(std::string text) {
    for (char& letter : text) {
        letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
    }
    return text;
}

// Spaces and line breaks in an address or a header could add another header.
bool plain(std::string_view text, bool spaces) {
    return std::all_of(text.begin(), text.end(), [spaces](char letter) {
        const auto code = static_cast<unsigned char>(letter);
        return (code > 32 && code < 127) || (spaces && code == 32);
    });
}

bool on_this_computer(const std::string& host) {
    return host == "localhost" || host == "127.0.0.1";
}

void read_address(std::string_view url, Request& request) {
    const auto wrong = [&url] {
        return Mistake("\"" + std::string(url.substr(0, 200)) + "\" is no address",
                       "for example \"https://scores.example.com/top?count=10\"");
    };
    const size_t colon = url.find("://");
    if (!plain(url, false) || colon == std::string_view::npos) throw wrong();
    const std::string scheme = lower(std::string(url.substr(0, colon)));
    if (scheme != "https" && scheme != "http") throw wrong();
    request.encrypted = scheme == "https";

    std::string_view rest = url.substr(colon + 3);
    rest = rest.substr(0, rest.find('#'));
    const size_t end = std::min(rest.find_first_of("/?"), rest.size());
    std::string_view place = rest.substr(0, end);
    request.path = std::string(rest.substr(end));
    if (request.path.empty() || request.path[0] != '/') request.path.insert(0, "/");

    request.port = request.encrypted ? 443 : 80;
    if (const size_t at = place.find(':'); at != std::string_view::npos) {
        const std::string_view digits = place.substr(at + 1);
        int port = 0;
        for (const char digit : digits) {
            if (digit < '0' || digit > '9' || digits.size() > 5) throw wrong();
            port = port * 10 + (digit - '0');
        }
        if (port < 1 || port > 65535) throw wrong();
        request.port = static_cast<uint16_t>(port);
        place = place.substr(0, at);
    }
    request.host = lower(std::string(place));
    // Also refuses user:password@host, which is often a trick.
    const auto fits = [](char letter) {
        return std::isalnum(static_cast<unsigned char>(letter)) != 0 || letter == '.' ||
               letter == '-';
    };
    if (request.host.empty() || !std::all_of(request.host.begin(), request.host.end(), fits)) {
        throw wrong();
    }
}

std::string text_of(const kiln_value& value, const std::string& name) {
    if (value.type != KILN_TEXT) throw Mistake(name + " must be a text", "see `kiln schema`");
    return {value.as.text, value.count};
}

void read_headers(const kiln_value& value, Request& request) {
    // Lua cannot tell an empty table from an empty list.
    if (value.type == KILN_LIST && value.count == 0) return;
    const char* const hint = "for example headers = {[\"Content-Type\"] = \"application/json\"}";
    if (value.type != KILN_TABLE) throw Mistake("headers must be a table", hint);
    for (uint32_t i = 0; i < value.count; ++i) {
        const kiln_entry& entry = value.as.entries[i];
        const std::string name = entry.name;
        const std::string content = text_of(entry.value, "the header " + name);
        const bool fits = !name.empty() && plain(name, false) && name.find(':') == name.npos;
        if (!fits || !plain(content, true)) {
            throw Mistake("the header \"" + name + "\" has letters that cannot be in one", hint);
        }
        request.headers.emplace_back(name, content);
    }
}

void read_options(const kiln_value& options, Request& request) {
    if (options.type == KILN_NOTHING || (options.type == KILN_LIST && options.count == 0)) return;
    if (options.type != KILN_TABLE) {
        throw Mistake("the options must be a table",
                      "for example net.request(url, {method = \"POST\", body = \"12\"})");
    }
    for (uint32_t i = 0; i < options.count; ++i) {
        const std::string_view name = options.as.entries[i].name;
        const kiln_value& value = options.as.entries[i].value;
        if (name == "method") {
            request.method = text_of(value, "method");
            const char* const methods[] = {"GET", "POST", "PUT", "PATCH", "DELETE"};
            if (std::find(std::begin(methods), std::end(methods), request.method) ==
                std::end(methods)) {
                throw Mistake("the method \"" + request.method + "\" does not exist",
                              "use GET, POST, PUT, PATCH, or DELETE");
            }
        } else if (name == "body") {
            request.body = text_of(value, "body");
        } else if (name == "headers") {
            read_headers(value, request);
        } else if (name == "seconds") {
            if (value.type != KILN_NUMBER || !(value.as.number > 0) ||
                value.as.number > kMostSeconds) {
                throw Mistake("seconds must be a number above 0, and at most 120",
                              "it is how long to wait for the answer");
            }
            request.seconds = value.as.number;
        } else {
            throw Mistake("there is no option \"" + std::string(name) + "\"",
                          "use method, body, headers, or seconds");
        }
    }
    if (request.method == "GET" && !request.body.empty()) {
        throw Mistake("a GET request has no body", "add method = \"POST\"");
    }
}

Request read_request(const Net& net, const kiln_value* arguments, uint32_t count) {
    if (count < 1 || count > 2 || arguments[0].type != KILN_TEXT) {
        throw Mistake("request needs an address",
                      "for example net.request(\"https://scores.example.com/top\")");
    }
    Request request;
    request.method = "GET";
    request.seconds = 10;
    read_address({arguments[0].as.text, arguments[0].count}, request);
    if (count == 2) read_options(arguments[1], request);
    if (!net.knows(request.host)) {
        throw Mistake("the game may not talk to " + request.host,
                      "add it to the setting \"hosts\" of this extension in project.json");
    }
    if (!request.encrypted && !on_this_computer(request.host)) {
        throw Mistake("everybody on the way can read and change what goes over http",
                      "use https. Only localhost works without");
    }
    return request;
}

void request(void* state, kiln_context* context, const kiln_value* arguments, uint32_t count) {
    try {
        Net& net = *static_cast<Net*>(state);
        kiln_value number{KILN_NUMBER, 0, {}};
        number.as.number = net.ask(read_request(net, arguments, count));
        kiln->answer(context, &number);
    } catch (const Mistake& mistake) {
        kiln->fail(context, mistake.what(), mistake.hint.c_str());
    } catch (const std::exception& problem) {
        kiln->fail(context, problem.what(), "close other programs, and try again");
    }
}

void* start(kiln_context* context) {
    try {
        kiln_value hosts{};
        kiln->setting(context, "hosts", &hosts);
        return new Net(kiln->inbox(context),
                       lower(hosts.type == KILN_TEXT ? std::string(hosts.as.text, hosts.count)
                                                     : std::string()));
    } catch (const std::exception& problem) {
        kiln->fail(context, problem.what(), "close other programs, and try again");
        return nullptr;
    }
}

void stop(void* state) {
    delete static_cast<Net*>(state);
}

// On the thread of the game again.
void receive(void*, kiln_context* context, uint32_t kind, const void* data, size_t size) {
    Header header;
    std::memcpy(&header, data, sizeof(header));
    kiln_entry entries[3] = {};
    entries[0].name = "request";
    entries[0].value.type = KILN_NUMBER;
    entries[0].value.as.number = header.number;
    entries[1].name = "status";
    entries[1].value.type = KILN_NUMBER;
    entries[1].value.as.number = header.status;
    entries[2].name = kind == kAnswer ? "text" : "error";
    entries[2].value.type = KILN_TEXT;
    entries[2].value.count = static_cast<uint32_t>(size - sizeof(header));
    entries[2].value.as.text = static_cast<const char*>(data) + sizeof(header);
    kiln_value answer{KILN_TABLE, 3, {}};
    answer.as.entries = entries;
    kiln->send(context, nullptr, "net_answer", &answer);
}

}  // namespace

void kiln_extension_main(kiln_setup* setup, kiln_get get) {
    kiln = static_cast<const kiln_core*>(get(setup, KILN_CORE));
    if (kiln == nullptr) return;
    kiln_description description{};
    description.name = "net";
    description.version = "0.1.0";
    description.doc = "Asks servers over HTTPS, for example for a list of high scores";
    description.start = start;
    description.stop = stop;
    description.receive = receive;
    kiln->describe(setup, &description);
    kiln_field hosts{};
    hosts.name = "hosts";
    hosts.type = KILN_FIELD_TEXT;
    hosts.doc =
        "The only servers that the game may talk to, with spaces between them, such as "
        "\"scores.example.com localhost\"";
    kiln->add_setting(setup, &hosts);
    kiln->add_function(setup, "request",
                       "net.request(url, {method, body, headers, seconds}) -> number",
                       "Ask a server. Returns the number of the request at once, and the answer "
                       "comes with on_net_answer. All options can be left out: method is GET, and "
                       "seconds, which is how long to wait, is 10",
                       request);
    kiln->add_event(setup, "net_answer", "{request, status, text, error}",
                    "The answer to a request. Status is the one of HTTP, such as 200 or 404. If "
                    "there was no answer, it is 0, and error says why instead of text");
}
