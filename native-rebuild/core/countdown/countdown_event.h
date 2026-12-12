#pragma once
#include "core/calendar/calendar_date.h"
#include "core/calendar/lunar_calendar.h"
#include <optional>
#include <string>
#include <string_view>

// One day to count down to (or up from): a holiday that comes round by
// itself, or a title and a date of the user's own. Pure date arithmetic.
namespace lume::countdown {
// Custom is the user's own title and date; the others find their next date.
enum class Preset { Custom, NewYear, SpringFestival, LabourDay, DragonBoat, MidAutumn, NationalDay, Christmas };
inline constexpr int kPresetCount = 8;
constexpr bool ValidPreset(int value) { return value >= 0 && value < kPresetCount; }
constexpr std::string_view PresetName(Preset preset) {
    switch (preset) {
        case Preset::Custom: return "custom";
        case Preset::NewYear: return "newYear";
        case Preset::SpringFestival: return "springFestival";
        case Preset::LabourDay: return "labourDay";
        case Preset::DragonBoat: return "dragonBoat";
        case Preset::MidAutumn: return "midAutumn";
        case Preset::NationalDay: return "nationalDay";
        case Preset::Christmas: return "christmas";
    }
    return "custom";
}
constexpr std::optional<Preset> ParsePreset(std::string_view name) {
    for (int value = 0; value < kPresetCount; ++value)
        if (PresetName(static_cast<Preset>(value)) == name) return static_cast<Preset>(value);
    return std::nullopt;
}
constexpr const char* PresetTitle(Preset preset) {
    switch (preset) {
        case Preset::NewYear: return u8"元旦";
        case Preset::SpringFestival: return u8"春节";
        case Preset::LabourDay: return u8"劳动节";
        case Preset::DragonBoat: return u8"端午节";
        case Preset::MidAutumn: return u8"中秋节";
        case Preset::NationalDay: return u8"国庆节";
        case Preset::Christmas: return u8"圣诞节";
        case Preset::Custom: break;
    }
    return u8"倒数日";
}
struct Event {
    // Spring Festival by default: the next one, found again every year.
    Preset preset = Preset::SpringFestival;
    std::string title;   // Custom only; UTF-8, at most kTitleLimit bytes.
    int date = 0;        // Custom only: days since 1970-01-01, 0 when unset.
    bool yearly = false; // Custom only: the same month and day every year.
    // Custom only: count the days since the date instead (an anniversary,
    // "已经 N 天"). The date is then taken as it is, never moved to next year.
    bool countUp = false;
};
inline constexpr std::size_t kTitleLimit = 120;
inline constexpr int kLatestDate = 2932896;  // 9999-12-31.
struct Reading {
    std::string title;
    calendar::Date target{};
    bool set = false;   // False: a custom event without a date yet.
    int days = 0;       // target - today: positive ahead, 0 today, negative past.
    // For the ring and bar styles: how far through the wait, 0..1. A holiday
    // or yearly event is measured over the year before it; a single date over
    // the 100 days before it.
    double progress = 0;
    // Counting up: the next round number of days (100, 200, ...) and how far
    // off it is; the ring and bar then show the way to it.
    bool countUp = false;
    int milestone = 0, toMilestone = 0;
};
namespace detail {
inline std::optional<calendar::Date> Fixed(calendar::Date today, int month, int day) {
    calendar::Date candidate{today.year, month, day};
    if (!calendar::IsValidDate(candidate)) candidate.day = calendar::DaysInMonth(candidate.year, month);
    if (candidate < today) {
        candidate = {today.year + 1, month, day};
        if (!calendar::IsValidDate(candidate)) candidate.day = calendar::DaysInMonth(candidate.year, month);
    }
    return calendar::IsValidDate(candidate) ? std::optional<calendar::Date>{candidate} : std::nullopt;
}
// The next day (today included) whose lunar date is `lunar`.
inline std::optional<calendar::Date> Lunar(calendar::Date today, std::string_view lunar) {
    for (int offset = 0; offset < 400; ++offset) {
        const auto date = calendar::AddDays(today, offset);
        if (!date) break;
        if (calendar::LookupLunar(*date).lunarDate == lunar) return date;
    }
    return std::nullopt;
}
}  // namespace detail
inline std::optional<calendar::Date> Target(const Event& event, calendar::Date today) {
    switch (event.preset) {
        case Preset::NewYear: return detail::Fixed(today, 1, 1);
        case Preset::SpringFestival: return detail::Lunar(today, u8"正月初一");
        case Preset::LabourDay: return detail::Fixed(today, 5, 1);
        case Preset::DragonBoat: return detail::Lunar(today, u8"五月初五");
        case Preset::MidAutumn: return detail::Lunar(today, u8"八月十五");
        case Preset::NationalDay: return detail::Fixed(today, 10, 1);
        case Preset::Christmas: return detail::Fixed(today, 12, 25);
        case Preset::Custom: break;
    }
    if (event.date <= 0 || event.date > kLatestDate) return std::nullopt;
    const auto chosen = calendar::AddDays({1970, 1, 1}, event.date);
    if (!chosen) return std::nullopt;
    return event.yearly && !event.countUp ? detail::Fixed(today, chosen->month, chosen->day) : chosen;
}
inline Reading Read(const Event& event, calendar::Date today) {
    Reading reading;
    reading.title = event.preset == Preset::Custom ? (event.title.empty() ? std::string(u8"倒数日") : event.title) : PresetTitle(event.preset);
    const auto target = Target(event, today);
    if (!target || !calendar::IsValidDate(today)) return reading;
    reading.set = true;
    reading.target = *target;
    reading.days = calendar::DaysSinceUnixEpoch(*target) - calendar::DaysSinceUnixEpoch(today);
    if (event.preset == Preset::Custom && event.countUp && reading.days <= 0) {
        const int elapsed = -reading.days;
        reading.countUp = true;
        reading.milestone = (elapsed / 100 + 1) * 100;
        reading.toMilestone = reading.milestone - elapsed;
        reading.progress = (elapsed % 100) / 100.0;
        return reading;
    }
    const bool recurring = event.preset != Preset::Custom || event.yearly;
    const double span = recurring ? 365.0 : 100.0;
    reading.progress = reading.days <= 0 ? 1.0 : reading.days >= span ? 0.0 : 1.0 - reading.days / span;
    return reading;
}
inline bool Valid(const Event& event) {
    return ValidPreset(static_cast<int>(event.preset)) && event.title.size() <= kTitleLimit && event.date >= 0 && event.date <= kLatestDate;
}
}  // namespace lume::countdown
