// One run of the real runtime on its own thread: the runtime boots there, gives its screens to this object, takes the
// input from it and is asked to stop through it. Every public method is for the window's thread.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <utility>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "input_live/live_input.h"
#include "linux_layout.h"
#include "mh4n/present.h"

namespace mh4n {
class Runtime;
}

namespace linux_port {

struct Picture {
    std::shared_ptr<const std::vector<mh4n::u8>> pixels;  // RGBA8, upright; the runtime never writes it again
    int width = 0, height = 0;
    // Zero-copy (zero_copy.h): the renderer's own GPU memory instead of `pixels`; `region` is the screen inside it.
    std::shared_ptr<const mh4n::present::SharedPicture> shared;
    mh4n::present::ImageRegion region;
};
struct Screens {
    Picture top, bottom;
    mh4n::u64 count = 0;       // VBlanks published so far
    mh4n::u64 new_frames = 0;  // top-screen pixel buffers actually replaced
    mh4n::u32 game_frame = 0;  // the game's own frame counter (DisplayFrame::game_frame)
};

class GameSession final : public mh4n::present::ScreenSink {
public:
    GameSession() = default;
    ~GameSession() override;
    GameSession(const GameSession&) = delete;
    GameSession& operator=(const GameSession&) = delete;

    // `args`: the runner's command line (PROGRAM first, then its options). `prepare` runs before Boot (tests).
    // One session at a time in a process; false if one is running.
    bool Start(std::vector<std::string> args, std::function<void(mh4n::Runtime&)> prepare = {});
    // Asks the run to end and waits for it.
    void Stop();
    bool Done() const { return done_.load(); }
    int Status() const { return status_.load(); }  // Boot's result, once Done

    Screens Latest() const;
    void SetInput(const mh4n::InputState& state);
    void SetGameOption(const std::string& key, const std::string& value);  // applied at the next frame
    void SetTouch(std::optional<Touch> touch);

    // The game thread.
    void Publish(const mh4n::present::DisplayFrame& frame) override;
    // Before Start: the window can draw the renderer's buffers (ZeroCopy::Ready), so ask for them.
    void SetSharedPictures(bool on) { shared_pictures_ = on; }
    bool WantsSharedPictures() const override { return shared_pictures_.load(std::memory_order_relaxed); }
    void Attach(mh4n::Runtime& runtime);  // the boot step

    // The app draws the top screen only: said so, the renderer leaves the touch screen's draws out and the display
    // builds no picture of it (no decode, no GPU readback). Off by default, for sinks that read both screens.
    void SetTouchScreenHidden(bool hidden) { touch_hidden_.store(hidden, std::memory_order_relaxed); }
    bool ScreenHidden(mh4n::u32 screen) const override {
        return screen == 1 && touch_hidden_.load(std::memory_order_relaxed);
    }

private:
    std::atomic<bool> touch_hidden_{false};
    std::atomic<bool> shared_pictures_{false};
    std::mutex options_mutex_;
    std::vector<std::pair<std::string, std::string>> options_queue_;

    std::thread thread_;
    std::atomic<bool> done_{true};
    std::atomic<bool> stop_{false};
    std::atomic<int> status_{0};
    mutable std::mutex screens_mutex_;
    Screens screens_;
    std::mutex runtime_mutex_;  // guards runtime_ and input_: set while the run is on
    mh4n::Runtime* runtime_ = nullptr;
    std::shared_ptr<mh4n::input_live::LiveInput> input_;
};

}  // namespace linux_port
