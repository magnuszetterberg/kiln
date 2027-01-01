// WinHTTP, which is part of Windows. It looks at certificates as the rest of the system does.
#include <windows.h>
// This one needs windows.h first.
#include <winhttp.h>

#include <memory>

#include "fetch.h"

namespace net {
namespace {

using Clock = std::chrono::steady_clock;

struct Close {
    void operator()(HINTERNET handle) const { WinHttpCloseHandle(handle); }
};
using Handle = std::unique_ptr<void, Close>;

// What WinHTTP said last. It calls from threads of its own.
struct Progress {
    HANDLE happened = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE closed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    DWORD error = 0;
    DWORD size = 0;

    Progress() = default;
    Progress(const Progress&) = delete;
    Progress& operator=(const Progress&) = delete;
    ~Progress() {
        CloseHandle(happened);
        CloseHandle(closed);
    }
};

void CALLBACK listen(HINTERNET, DWORD_PTR context, DWORD status, void* information, DWORD size) {
    auto* progress = reinterpret_cast<Progress*>(context);
    if (progress == nullptr) return;
    switch (status) {
        case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING:
            SetEvent(progress->closed);
            return;
        case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
            progress->error = static_cast<WINHTTP_ASYNC_RESULT*>(information)->dwError;
            break;
        case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
            progress->size = size;
            break;
        case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
        case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
            break;
        default:
            return;
    }
    SetEvent(progress->happened);
}

std::wstring wide(const std::string& ascii) {
    return {ascii.begin(), ascii.end()};
}

std::string explain(DWORD error) {
    switch (error) {
        case ERROR_WINHTTP_NAME_NOT_RESOLVED:
            return "there is no such server, or no connection to the internet";
        case ERROR_WINHTTP_CANNOT_CONNECT:
            return "the server cannot be reached";
        case ERROR_WINHTTP_CONNECTION_ERROR:
        case ERROR_WINHTTP_INVALID_SERVER_RESPONSE:
            return "the connection broke";
        case ERROR_WINHTTP_TIMEOUT:
            return kTooSlow;
        case ERROR_WINHTTP_SECURE_FAILURE:
            return "the server has no valid certificate";
        default:
            return "the request failed with error " + std::to_string(error) + " of Windows";
    }
}

// One request. The handles are closed, and WinHTTP is done with the buffer, before this is gone.
class Exchange {
public:
    Exchange(const Request& request, const std::atomic<bool>& stopping)
        : request_(request),
          stopping_(stopping),
          end_(Clock::now() + std::chrono::duration_cast<Clock::duration>(
                                  std::chrono::duration<double>(request.seconds))) {}

    ~Exchange() {
        if (!listening_) return;
        handle_.reset();
        WaitForSingleObject(progress_.closed, INFINITE);
    }

    Exchange(const Exchange&) = delete;
    Exchange& operator=(const Exchange&) = delete;

    Answer run() {
        Answer answer;
        if (!open() || !send()) return {0, {}, error_};
        DWORD status = 0;
        if (!read_number(WINHTTP_QUERY_STATUS_CODE, status)) {
            return {0, {}, explain(GetLastError())};
        }
        answer.status = static_cast<int>(status);
        DWORD length = 0;
        const bool has_length = read_number(WINHTTP_QUERY_CONTENT_LENGTH, length);
        while (true) {
            if (!done(WinHttpReadData(handle_.get(), part_, sizeof(part_), nullptr))) {
                return {0, {}, error_};
            }
            if (progress_.size == 0) {
                // For WinHTTP, a connection that broke is the end of an answer like any other.
                if (has_length && answer.text.size() < length) {
                    return {0, {}, explain(ERROR_WINHTTP_CONNECTION_ERROR)};
                }
                return answer;
            }
            if (answer.text.size() + progress_.size > kMostText) return {0, {}, kTooLong};
            answer.text.append(part_, progress_.size);
        }
    }

private:
    bool failed() {
        error_ = explain(GetLastError());
        return false;
    }

    bool read_number(DWORD header, DWORD& number) {
        DWORD size = sizeof(number);
        return WinHttpQueryHeaders(handle_.get(), header | WINHTTP_QUERY_FLAG_NUMBER,
                                   WINHTTP_HEADER_NAME_BY_INDEX, &number, &size,
                                   WINHTTP_NO_HEADER_INDEX) != 0;
    }

    bool open() {
        // A proxy never has to help on the way to this computer.
        session_.reset(WinHttpOpen(
            L"Kiln",
            request_.encrypted ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY : WINHTTP_ACCESS_TYPE_NO_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC));
        if (session_ == nullptr) return failed();
        // done() has the only limit.
        if (!WinHttpSetTimeouts(session_.get(), 0, 0, 0, 0)) return failed();
        connection_.reset(
            WinHttpConnect(session_.get(), wide(request_.host).c_str(), request_.port, 0));
        if (connection_ == nullptr) return failed();
        handle_.reset(WinHttpOpenRequest(
            connection_.get(), wide(request_.method).c_str(), wide(request_.path).c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
            (request_.encrypted ? WINHTTP_FLAG_SECURE : 0u) | WINHTTP_FLAG_ESCAPE_DISABLE));
        if (handle_ == nullptr) return failed();
        // Without the last one, Windows could sign in to a server with the name of its user.
        DWORD without =
            WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
        if (!WinHttpSetOption(handle_.get(), WINHTTP_OPTION_DISABLE_FEATURE, &without,
                              sizeof(without))) {
            return failed();
        }
        for (const auto& [name, content] : request_.headers) {
            if (!WinHttpAddRequestHeaders(handle_.get(), wide(name + ": " + content).c_str(),
                                          static_cast<DWORD>(-1),
                                          WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE)) {
                return failed();
            }
        }
        DWORD_PTR context = reinterpret_cast<DWORD_PTR>(&progress_);
        if (!WinHttpSetOption(handle_.get(), WINHTTP_OPTION_CONTEXT_VALUE, &context,
                              sizeof(context)) ||
            WinHttpSetStatusCallback(
                handle_.get(), listen,
                WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES,
                0) == WINHTTP_INVALID_STATUS_CALLBACK) {
            return failed();
        }
        listening_ = true;
        return true;
    }

    bool send() {
        // It only reads the body.
        void* body = request_.body.empty() ? WINHTTP_NO_REQUEST_DATA
                                           : const_cast<char*>(request_.body.data());
        const auto size = static_cast<DWORD>(request_.body.size());
        return done(WinHttpSendRequest(handle_.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, body, size,
                                       size, reinterpret_cast<DWORD_PTR>(&progress_))) &&
               done(WinHttpReceiveResponse(handle_.get(), nullptr));
    }

    // Waits for what was just started.
    bool done(BOOL started) {
        if (!started) return failed();
        while (WaitForSingleObject(progress_.happened, static_cast<DWORD>(kPatience.count())) ==
               WAIT_TIMEOUT) {
            if (stopping_ || Clock::now() > end_) {
                error_ = kTooSlow;
                return false;
            }
        }
        if (progress_.error != 0) {
            error_ = explain(progress_.error);
            return false;
        }
        return true;
    }

    const Request& request_;
    const std::atomic<bool>& stopping_;
    const Clock::time_point end_;
    std::string error_;
    char part_[16384];
    Progress progress_;
    bool listening_ = false;
    Handle session_;
    Handle connection_;
    Handle handle_;
};

}  // namespace

Answer fetch(const Request& request, const std::atomic<bool>& stopping) {
    const auto exchange = std::make_unique<Exchange>(request, stopping);
    return exchange->run();
}

}  // namespace net
