#include "borba/app/run.hpp"

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <thread>

#include <ftxui/component/app.hpp>
#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>

#include "borba/app/session.hpp"
#include "borba/tui/draw.hpp"
#include "borba/tui/terminal.hpp"

namespace borba::app {

namespace {

constexpr std::chrono::milliseconds TICK_EVERY{100};

/// Wakes the screen's loop from other threads, and does nothing once the screen is gone.
class Waker {
public:
    void attach(ftxui::App& screen) {
        const std::scoped_lock lock(mutex_);
        screen_ = std::ref(screen);
    }

    void detach() {
        const std::scoped_lock lock(mutex_);
        screen_.reset();
    }

    void wake() {
        const std::scoped_lock lock(mutex_);
        if (screen_.has_value()) {
            screen_->get().PostEvent(ftxui::Event::Custom);
        }
    }

private:
    std::mutex mutex_;
    std::optional<std::reference_wrapper<ftxui::App>> screen_;
};

/// The root component: draws the session's screen and feeds it the terminal's events.
class ScreenComponent final : public ftxui::ComponentBase {
public:
    ScreenComponent(Session& session, ftxui::App& screen)
        : session_(session)
        , screen_(screen) {}

    ftxui::Element OnRender() override {
        return tui::canvas_element(
            [this](tui::Canvas& canvas) { tui::draw(canvas, session_.get().app()); });
    }

    bool OnEvent(ftxui::Event event) override {
        Flow flow = Flow::Continue;
        if (tui::is_interrupt(event)) {
            flow = Flow::Quit;
        } else if (const auto key = tui::key_from_event(event)) {
            flow = session_.get().press(*key);
        } else if (const auto mouse = tui::mouse_from_event(event)) {
            flow = session_.get().click(*mouse);
        }
        session_.get().idle();
        if (flow == Flow::Quit) {
            screen_.get().Exit();
        }
        return true;
    }

private:
    std::reference_wrapper<Session> session_;
    std::reference_wrapper<ftxui::App> screen_;
};

/// Posts a wake-up every tick, so a recording advances without input.
class Ticker {
public:
    explicit Ticker(std::shared_ptr<Waker> waker)
        : thread_([waker = std::move(waker)](const std::stop_token& stop) {
            std::mutex sleeper;
            std::condition_variable_any awake;
            while (!stop.stop_requested()) {
                waker->wake();
                std::unique_lock lock(sleeper);
                awake.wait_for(lock, stop, TICK_EVERY, [] { return false; });
            }
        }) {}

private:
    std::jthread thread_;
};

/// Hands the terminal to a command: the screen's hooks step aside while it runs.
void with_real_terminal(const std::function<void()>& work) {
    if (ftxui::App* active = ftxui::App::Active()) {
        active->WithRestoredIO(work)();
    } else {
        work();
    }
}

/// Runs the loop until the person quits, then releases everything the loop used.
void loop(Session& session, const Settings& settings, const Events& events, bool ticking) {
    const auto waker = std::make_shared<Waker>();
    events->set_wakeup([waker] { waker->wake(); });

    ftxui::App screen = ftxui::App::Fullscreen();
    screen.TrackMouse(settings.mouse);
    screen.ForceHandleCtrlC(false);
    waker->attach(screen);

    {
        std::optional<Ticker> ticker;
        if (ticking) {
            ticker.emplace(waker);
        }
        const ftxui::Component root = std::make_shared<ScreenComponent>(session, screen);
        screen.Loop(root);
    }

    waker->detach();
    events->set_wakeup({});
    events->close();
}

} // namespace

std::expected<void, RunError> run_live(const Settings& settings) {
    const Events events = std::make_shared<EventQueue>();
    const auto sampler = spawn_sampler(settings, events);
    if (!sampler.has_value()) {
        return std::unexpected(
            RunError{
                "cannot start the sampler: " +
                std::generic_category().message(sampler.error().code)});
    }
    Session session(settings, events, std::nullopt, with_real_terminal);
    loop(session, settings, events, false);
    return {};
}

std::expected<void, RunError> run_replay(const Settings& settings, std::vector<tui::Model> models) {
    if (models.empty()) {
        return std::unexpected(RunError{"the recording has no samples"});
    }
    const Events events = std::make_shared<EventQueue>();
    Session session(
        settings, events, Replay(std::move(models), settings.interval), with_real_terminal);
    loop(session, settings, events, true);
    return {};
}

} // namespace borba::app
