// libcurl, which macOS and nearly every Linux have. It is only looked for when a game asks for
// something, so the extension needs no files of it to be built, and a game without it still runs.
// The numbers below are from curl.h, where they never change.
#include <dlfcn.h>

#include <algorithm>
#include <memory>

#include "fetch.h"

namespace net {
namespace {

enum Option : int {
    kWriteData = 10001,
    kUrl = 10002,
    kPostFields = 10015,
    kUserAgent = 10018,
    kHttpHeader = 10023,
    kCustomRequest = 10036,
    kNoProxy = 10177,
    kProtocols = 181,
    kNoSignal = 99,
    kPostFieldSize = 30120,
    kTimeoutMs = 155,
    kWriteFunction = 20011
};
constexpr int kResponseCode = 0x200002;
constexpr int kDone = 1;  // CURLMSG_DONE
constexpr long kHttp = 1, kHttps = 2;

struct Message {
    int kind;
    void* easy;
    union {
        void* whatever;
        int result;
    } data;
};

struct Curl {
    int (*global_init)(long);
    void* (*easy_init)();
    int (*easy_setopt)(void*, int, ...);
    int (*easy_getinfo)(void*, int, ...);
    void (*easy_cleanup)(void*);
    const char* (*easy_strerror)(int);
    void* (*slist_append)(void*, const char*);
    void (*slist_free_all)(void*);
    void* (*multi_init)();
    int (*multi_add_handle)(void*, void*);
    int (*multi_remove_handle)(void*, void*);
    int (*multi_perform)(void*, int*);
    int (*multi_poll)(void*, void*, unsigned, int, int*);
    Message* (*multi_info_read)(void*, int*);
    int (*multi_cleanup)(void*);
    bool works = false;

    Curl() {
        void* library = nullptr;
        for (const char* name : {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.4.dylib"}) {
            if (library == nullptr) library = dlopen(name, RTLD_NOW | RTLD_LOCAL);
        }
        if (library == nullptr) return;
        works = find(library, "curl_global_init", global_init) &&
                find(library, "curl_easy_init", easy_init) &&
                find(library, "curl_easy_setopt", easy_setopt) &&
                find(library, "curl_easy_getinfo", easy_getinfo) &&
                find(library, "curl_easy_cleanup", easy_cleanup) &&
                find(library, "curl_easy_strerror", easy_strerror) &&
                find(library, "curl_slist_append", slist_append) &&
                find(library, "curl_slist_free_all", slist_free_all) &&
                find(library, "curl_multi_init", multi_init) &&
                find(library, "curl_multi_add_handle", multi_add_handle) &&
                find(library, "curl_multi_remove_handle", multi_remove_handle) &&
                find(library, "curl_multi_perform", multi_perform) &&
                find(library, "curl_multi_poll", multi_poll) &&
                find(library, "curl_multi_info_read", multi_info_read) &&
                find(library, "curl_multi_cleanup", multi_cleanup) && global_init(3) == 0;
    }

    template <typename Function>
    static bool find(void* library, const char* name, Function& function) {
        function = reinterpret_cast<Function>(dlsym(library, name));
        return function != nullptr;
    }
};

const Curl& curl() {
    static const Curl loaded;
    return loaded;
}

size_t keep(const char* data, size_t size, size_t count, void* text) {
    auto& all = *static_cast<std::string*>(text);
    if (all.size() + size * count > kMostText) return 0;
    all.append(data, size * count);
    return size * count;
}

std::string explain(int result) {
    switch (result) {
        case 6:
            return "there is no such server, or no connection to the internet";
        case 7:
            return "the server cannot be reached";
        case 23:
            return kTooLong;
        case 28:
            return kTooSlow;
        case 52:
        case 55:
        case 56:
            return "the connection broke";
        case 60:
            return "the server has no valid certificate";
        default:
            return curl().easy_strerror(result);
    }
}

}  // namespace

Answer fetch(const Request& request, const std::atomic<bool>& stopping) {
    const Curl& c = curl();
    if (!c.works) return {0, {}, "this needs libcurl, which is in the package libcurl4 or curl"};
    const std::unique_ptr<void, decltype(c.multi_cleanup)> multi(c.multi_init(), c.multi_cleanup);
    const std::unique_ptr<void, decltype(c.easy_cleanup)> easy(c.easy_init(), c.easy_cleanup);
    if (multi == nullptr || easy == nullptr) return {0, {}, "there is not enough memory"};

    const std::string url = (request.encrypted ? "https://" : "http://") + request.host + ":" +
                            std::to_string(request.port) + request.path;
    std::unique_ptr<void, decltype(c.slist_free_all)> headers(nullptr, c.slist_free_all);
    const auto add = [&](const std::string& line) {
        if (void* longer = c.slist_append(headers.get(), line.c_str())) {
            static_cast<void>(headers.release());
            headers.reset(longer);
        }
    };
    // Otherwise it waits up to a second for the server to allow a long body, and says that every
    // body is a form.
    add("Expect:");
    add("Content-Type:");
    for (const auto& [name, content] : request.headers) add(name + ": " + content);

    Answer answer;
    void* const e = easy.get();
    c.easy_setopt(e, kUrl, url.c_str());
    c.easy_setopt(e, kProtocols, request.encrypted ? kHttps : kHttp);
    c.easy_setopt(e, kUserAgent, "Kiln");
    c.easy_setopt(e, kNoSignal, 1L);
    c.easy_setopt(e, kTimeoutMs, static_cast<long>(request.seconds * 1000) + 1);
    // A proxy never has to help on the way to this computer.
    if (!request.encrypted) c.easy_setopt(e, kNoProxy, "*");
    if (request.method != "GET") {
        c.easy_setopt(e, kPostFieldSize, static_cast<int64_t>(request.body.size()));
        c.easy_setopt(e, kPostFields, request.body.c_str());
        c.easy_setopt(e, kCustomRequest, request.method.c_str());
    }
    c.easy_setopt(e, kHttpHeader, headers.get());
    c.easy_setopt(e, kWriteFunction, keep);
    c.easy_setopt(e, kWriteData, &answer.text);

    c.multi_add_handle(multi.get(), e);
    int result = -1;
    int running = 1;
    while (running > 0 && !stopping) {
        if (c.multi_perform(multi.get(), &running) != 0) break;
        if (running > 0) {
            c.multi_poll(multi.get(), nullptr, 0, static_cast<int>(kPatience.count()), nullptr);
        }
    }
    int left = 0;
    while (const Message* message = c.multi_info_read(multi.get(), &left)) {
        if (message->kind == kDone) result = message->data.result;
    }
    long status = 0;
    c.easy_getinfo(e, kResponseCode, &status);
    c.multi_remove_handle(multi.get(), e);
    if (result == 0) {
        answer.status = static_cast<int>(status);
        return answer;
    }
    return {0, {}, result < 0 ? kTooSlow : explain(result)};
}

}  // namespace net
