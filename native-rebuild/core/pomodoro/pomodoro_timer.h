#pragma once
#include <algorithm>
#include <cstdint>

// The tomato timer: focus, short break, focus, ... and a long break after the
// last round. Pure: time comes from the caller in milliseconds of any
// monotonic clock, and nothing here sleeps, draws or stores.
namespace lume::pomodoro {
enum class Phase { Focus, ShortBreak, LongBreak };
struct Settings {
    int focusMinutes = 25;      // 1..120
    int shortBreakMinutes = 5;  // 1..60
    int longBreakMinutes = 15;  // 1..60
    int rounds = 4;             // Focus sessions before the long break, 2..8.
    bool autoStart = true;      // The next phase starts by itself.
    bool sound = true;          // A system sound when a phase ends.
};
constexpr bool Valid(const Settings& value) {
    return value.focusMinutes >= 1 && value.focusMinutes <= 120 && value.shortBreakMinutes >= 1 &&
        value.shortBreakMinutes <= 60 && value.longBreakMinutes >= 1 && value.longBreakMinutes <= 60 &&
        value.rounds >= 2 && value.rounds <= 8;
}
constexpr std::int64_t Length(const Settings& settings, Phase phase) {
    return static_cast<std::int64_t>(phase == Phase::Focus ? settings.focusMinutes :
        phase == Phase::ShortBreak ? settings.shortBreakMinutes : settings.longBreakMinutes) * 60000;
}
struct Snapshot {
    Phase phase = Phase::Focus;
    bool running = false;
    int round = 1;               // The focus session in progress or coming up, from 1.
    int rounds = 4;
    int completed = 0;           // Focus sessions finished since Reset(…, true) or the day changed.
    std::int64_t remaining = 0;  // Milliseconds left in the phase.
    std::int64_t length = 1;     // Milliseconds of the whole phase.
    // 0 at the start of the phase, 1 at its end.
    double Progress() const {
        return length <= 0 ? 0 : std::clamp(1.0 - static_cast<double>(remaining) / static_cast<double>(length), 0.0, 1.0);
    }
};
class Timer final {
public:
    explicit Timer(Settings settings = {}) : settings_(Valid(settings) ? settings : Settings{}) { remaining_ = Length(settings_, phase_); }
    const Settings& Current() const { return settings_; }
    // New lengths apply at once to a phase that has not started; a phase under
    // way keeps the time already spent.
    bool Configure(const Settings& next, std::int64_t now) {
        if (!Valid(next)) return false;
        Advance(now);
        const auto spent = Length(settings_, phase_) - remaining_;
        settings_ = next;
        round_ = std::min(round_, settings_.rounds);
        remaining_ = std::max<std::int64_t>(1000, Length(settings_, phase_) - spent);
        if (running_) endsAt_ = now + remaining_;
        return true;
    }
    void Start(std::int64_t now) { if (!running_) { running_ = true; endsAt_ = now + remaining_; } }
    void Pause(std::int64_t now) { Advance(now); running_ = false; }
    void Toggle(std::int64_t now) { if (running_) Pause(now); else Start(now); }
    // Back to the start of the current phase, paused. everything: also back
    // to the first round with the day's count cleared.
    void Reset(std::int64_t now, bool everything = false) {
        (void)now;
        running_ = false;
        if (everything) { phase_ = Phase::Focus; round_ = 1; completed_ = 0; }
        remaining_ = Length(settings_, phase_);
    }
    // Ends the current phase now. A skipped focus session is not counted.
    void Skip(std::int64_t now) { Advance(now); Finish(now, false); }
    // The day changed: the count of finished sessions starts again.
    void NewDay() { completed_ = 0; }
    void SetCompleted(int value) { completed_ = std::max(0, value); }
    // Brings the timer to `now`. True when a phase ended since the last call.
    bool Advance(std::int64_t now) {
        bool ended = false;
        // A machine asleep through several phases still ends only one: the
        // user was not there for the others.
        if (running_ && now >= endsAt_) { Finish(endsAt_, true); ended = true; if (running_) endsAt_ = now + remaining_; }
        if (running_) remaining_ = std::max<std::int64_t>(0, endsAt_ - now);
        return ended;
    }
    Snapshot State() const { return {phase_, running_, round_, settings_.rounds, completed_, remaining_, Length(settings_, phase_)}; }

private:
    void Finish(std::int64_t now, bool counted) {
        if (phase_ == Phase::Focus) {
            if (counted) ++completed_;
            phase_ = round_ >= settings_.rounds ? Phase::LongBreak : Phase::ShortBreak;
        } else {
            round_ = phase_ == Phase::LongBreak ? 1 : std::min(settings_.rounds, round_ + 1);
            phase_ = Phase::Focus;
        }
        remaining_ = Length(settings_, phase_);
        running_ = settings_.autoStart;
        endsAt_ = now + remaining_;
    }
    Settings settings_;
    Phase phase_ = Phase::Focus;
    bool running_ = false;
    int round_ = 1, completed_ = 0;
    std::int64_t remaining_ = 0, endsAt_ = 0;
};
}  // namespace lume::pomodoro
