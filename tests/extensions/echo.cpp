// Says everything again, from a thread of its own. Shows how anything that waits, such as a network
// connection, talks to a game without ever stopping it. docs/extensions.md goes through it.
#include <kiln/extension.h>

#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

const kiln_core* kiln = nullptr;

class Echo {
public:
    explicit Echo(kiln_inbox* inbox) : inbox_(inbox), thread_([this] { work(); }) {}

    ~Echo() {
        {
            const std::lock_guard lock(mutex_);
            stopping_ = true;
        }
        changed_.notify_one();
        thread_.join();
    }

    void say(std::string text) {
        {
            const std::lock_guard lock(mutex_);
            waiting_.push_back(std::move(text));
        }
        changed_.notify_one();
    }

private:
    void work() {
        std::unique_lock lock(mutex_);
        while (true) {
            changed_.wait(lock, [this] { return stopping_ || !waiting_.empty(); });
            if (stopping_) return;
            const std::vector<std::string> texts = std::move(waiting_);
            waiting_.clear();
            lock.unlock();
            for (const std::string& text : texts) {
                kiln->post(inbox_, 0, text.data(), text.size());
            }
            lock.lock();
        }
    }

    kiln_inbox* inbox_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::vector<std::string> waiting_;
    bool stopping_ = false;
    std::thread thread_;  // last, because it uses all others
};

void* start(kiln_context* context) {
    return new Echo(kiln->inbox(context));
}

void stop(void* state) {
    delete static_cast<Echo*>(state);
}

// On the thread of the game again, so scripts can hear it.
void receive(void*, kiln_context* context, uint32_t, const void* data, size_t size) {
    kiln_value text{KILN_TEXT, static_cast<uint32_t>(size), {}};
    text.as.text = static_cast<const char*>(data);
    kiln->send(context, nullptr, "echo_heard", &text);
}

void say(void* state, kiln_context* context, const kiln_value* arguments, uint32_t count) {
    if (count != 1 || arguments[0].type != KILN_TEXT) {
        kiln->fail(context, "say needs a text", "for example echo.say(\"hello\")");
        return;
    }
    static_cast<Echo*>(state)->say({arguments[0].as.text, arguments[0].count});
}

}  // namespace

void kiln_extension_main(kiln_setup* setup, kiln_get get) {
    kiln = static_cast<const kiln_core*>(get(setup, KILN_CORE));
    if (kiln == nullptr) return;
    kiln_description description{};
    description.name = "echo";
    description.version = "1.0.0";
    description.doc = "Says everything again a little later";
    description.start = start;
    description.stop = stop;
    description.receive = receive;
    kiln->describe(setup, &description);
    kiln->add_function(setup, "say", "echo.say(text)", "Say something, to hear it again", say);
    kiln->add_event(setup, "echo_heard", "text", "Something that was said comes back");
}
