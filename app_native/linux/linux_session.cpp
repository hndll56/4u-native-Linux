#include "linux_session.h"

#include "hooks.h"

#include "mh4n/kernel.h"
#include "mh4n/options.h"
#include "mh4n/registry.h"
#include "mh4n/runtime.h"

namespace linux_port {
namespace {

std::atomic<GameSession*> g_session{nullptr};

void AttachStep(mh4n::Runtime& runtime) {
    if (GameSession* session = g_session.load()) {
        session->Attach(runtime);
    }
}
MH4N_REGISTER(mh4n::BootStep, "zz.linux.window", mh4n::BootStep{mh4n::Phase::Started, AttachStep});

void Take(const std::optional<mh4n::present::ScreenImage>& image, Picture& out) {
    if (!image) {
        out = {};  // (the screen is off)
    } else if (image->IsCpu() && image->Valid()) {
        out = {image->pixels, static_cast<int>(image->width), static_cast<int>(image->height), {}, {}};
    } else if (image->IsShared() && image->Valid()) {
        out = {{}, static_cast<int>(image->width), static_cast<int>(image->height), image->shared, image->region};
    }
}

}  // namespace

GameSession::~GameSession() { Stop(); }

bool GameSession::Start(std::vector<std::string> args, std::function<void(mh4n::Runtime&)> prepare) {
    GameSession* none = nullptr;
    if (thread_.joinable() || !g_session.compare_exchange_strong(none, this)) {
        return false;
    }
    done_ = false;
    stop_ = false;
    {
        std::lock_guard lock(screens_mutex_);
        screens_ = {};
    }
    {
        std::lock_guard options(options_mutex_);
        options_queue_.clear();
    }
    thread_ = std::thread([this, args = std::move(args), prepare = std::move(prepare)] {
        std::vector<const char*> argv{"mh4u"};
        for (const std::string& a : args) {
            argv.push_back(a.c_str());
        }
        int status = 2;
        const mh4n::Options options = mh4n::ParseOptions("runner", static_cast<int>(argv.size()), argv.data());
        if (options.ok() && !stop_) {
            mh4n::Runtime runtime;
            if (prepare) {
                prepare(runtime);
            }
            status = runtime.Boot(options);
            std::lock_guard lock(runtime_mutex_);  // (a boot that failed late has not run OnFinish)
            runtime_ = nullptr;
            input_.reset();
        }
        status_ = status;
        done_ = true;
    });
    return true;
}

void GameSession::Attach(mh4n::Runtime& runtime) {
    if (auto* display = mh4n::present::FindDisplay(runtime.Interfaces().gpu)) {
        display->AddScreenSink(this);
    }
    // (the hooks' options change only on the game's thread)
    runtime.OnFrame([this](mh4n::u32, mh4n::u64) {
        std::vector<std::pair<std::string, std::string>> todo;
        {
            std::lock_guard options(options_mutex_);
            todo.swap(options_queue_);
        }
        for (const auto& [key, value] : todo) Port::Hooks::SetOption(key, value);
    });
    std::lock_guard lock(runtime_mutex_);
    runtime_ = &runtime;
    input_ = mh4n::input_live::Find(runtime);
    runtime.OnFinish([this] {
        std::lock_guard finish(runtime_mutex_);
        runtime_ = nullptr;
        input_.reset();
    });
    if (stop_) {  // (asked while booting)
        runtime.RequestExit(0, "the window was closed");
    }
}

void GameSession::Stop() {
    if (!thread_.joinable()) {
        return;
    }
    stop_ = true;
    {
        std::lock_guard lock(runtime_mutex_);
        if (runtime_ != nullptr) {
            // RequestExit is for the scheduler thread: hand it over.
            mh4n::Runtime* runtime = runtime_;
            runtime->GetKernel().Post([runtime] { runtime->RequestExit(0, "the window was closed"); });
        }
    }
    thread_.join();
    g_session = nullptr;
}

Screens GameSession::Latest() const {
    std::lock_guard lock(screens_mutex_);
    return screens_;
}

void GameSession::SetInput(const mh4n::InputState& state) {
    std::lock_guard lock(runtime_mutex_);
    if (input_) {
        input_->Set(state);
    }
}

void GameSession::SetGameOption(const std::string& key, const std::string& value) {
    std::lock_guard options(options_mutex_);
    options_queue_.emplace_back(key, value);
}

void GameSession::SetTouch(std::optional<Touch> touch) {
    std::lock_guard lock(runtime_mutex_);
    if (!input_) {
        return;
    }
    if (touch) {
        input_->SetTouch(mh4n::input_live::TouchPoint{static_cast<mh4n::u16>(touch->x), static_cast<mh4n::u16>(touch->y)});
    } else {
        input_->SetTouch(std::nullopt);
    }
}

void GameSession::Publish(const mh4n::present::DisplayFrame& frame) {
    std::lock_guard lock(screens_mutex_);  // (held for two pointer copies: the game never waits on drawing)
    const auto prev_top = screens_.top.pixels;
    const auto prev_shared = screens_.top.shared;
    Take(frame.top, screens_.top);
    Take(frame.bottom, screens_.bottom);
    if ((screens_.top.pixels && screens_.top.pixels != prev_top) ||
        (screens_.top.shared && screens_.top.shared != prev_shared)) {
        ++screens_.new_frames;
    }
    screens_.game_frame = frame.game_frame;
    ++screens_.count;
}

}  // namespace linux_port
