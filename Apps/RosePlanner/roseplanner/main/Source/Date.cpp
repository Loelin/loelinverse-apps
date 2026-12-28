#include "Date.h"

#include <algorithm>
#include <cstdint>
#include <ctime>

namespace {

// Days since 1970-01-01. Based on the public-domain civil-date algorithms by
// Howard Hinnant; valid for the proleptic Gregorian calendar.
int64_t daysFromCivil(int year, int month, int day) {
    year -= month <= 2 ? 1 : 0;
    const int era = (year >= 0 ? year : year - 399) / 400;
    const unsigned yearOfEra = static_cast<unsigned>(year - era * 400);
    const unsigned dayOfYear = static_cast<unsigned>(
        (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1
    );
    const unsigned dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
    return static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(dayOfEra) - 719468;
}

PlannerDate civilFromDays(int64_t days) {
    days += 719468;
    const int64_t era = (days >= 0 ? days : days - 146096) / 146097;
    const unsigned dayOfEra = static_cast<unsigned>(days - era * 146097);
    const unsigned yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
    int year = static_cast<int>(yearOfEra) + static_cast<int>(era) * 400;
    const unsigned dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
    const unsigned monthPart = (5 * dayOfYear + 2) / 153;
    const unsigned day = dayOfYear - (153 * monthPart + 2) / 5 + 1;
    const int month = static_cast<int>(monthPart) + (monthPart < 10 ? 3 : -9);
    year += month <= 2 ? 1 : 0;
    return {year, month, static_cast<int>(day)};
}

bool isLeapYear(int year) {
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

const char* monthName(int month) {
    static constexpr const char* MONTHS[] = {
        "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December",
    };
    if (month < 1 || month > 12) return "";
    return MONTHS[month - 1];
}

} // namespace

bool operator==(const PlannerDate& left, const PlannerDate& right) {
    return left.year == right.year && left.month == right.month && left.day == right.day;
}

bool operator!=(const PlannerDate& left, const PlannerDate& right) {
    return !(left == right);
}

int daysInMonth(int year, int month) {
    static constexpr int DAYS[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) return 0;
    if (month == 2 && isLeapYear(year)) return 29;
    return DAYS[month - 1];
}

int weekdayMondayFirst(const PlannerDate& date) {
    // 1970-01-01 was a Thursday, which is index 3 in a Monday-first week.
    const int64_t days = daysFromCivil(date.year, date.month, date.day);
    int weekday = static_cast<int>((days + 3) % 7);
    if (weekday < 0) weekday += 7;
    return weekday;
}

PlannerDate addDays(const PlannerDate& date, int days) {
    return civilFromDays(daysFromCivil(date.year, date.month, date.day) + days);
}

int daysBetween(const PlannerDate& from, const PlannerDate& to) {
    const int64_t delta = daysFromCivil(to.year, to.month, to.day) - daysFromCivil(from.year, from.month, from.day);
    return static_cast<int>(delta);
}

PlannerDate addMonths(const PlannerDate& date, int months) {
    const int totalMonths = date.year * 12 + (date.month - 1) + months;
    int year = totalMonths / 12;
    int monthIndex = totalMonths % 12;
    if (monthIndex < 0) {
        monthIndex += 12;
        --year;
    }
    const int month = monthIndex + 1;
    const int day = std::max(1, std::min(date.day, daysInMonth(year, month)));
    return {year, month, day};
}

PlannerDate todayLocal() {
    const std::time_t now = std::time(nullptr);
    std::tm local {};
    localtime_r(&now, &local);
    return {local.tm_year + 1900, local.tm_mon + 1, local.tm_mday};
}

int minutesSinceMidnightLocal() {
    const std::time_t now = std::time(nullptr);
    std::tm local {};
    localtime_r(&now, &local);
    return local.tm_hour * 60 + local.tm_min;
}

std::string monthTitle(int year, int month) {
    if (month < 1 || month > 12) return std::to_string(year);
    return std::string(monthName(month)) + " " + std::to_string(year);
}

const char* weekdayShortName(int weekday) {
    static constexpr const char* NAMES[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    if (weekday < 0 || weekday > 6) return "";
    return NAMES[weekday];
}

const char* weekdayFullName(int weekday) {
    static constexpr const char* NAMES[] = {
        "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday",
    };
    if (weekday < 0 || weekday > 6) return "";
    return NAMES[weekday];
}

std::string dayTitle(const PlannerDate& date) {
    return std::string(weekdayFullName(weekdayMondayFirst(date))) + ", " + std::to_string(date.day) + " " +
        monthName(date.month) + " " + std::to_string(date.year);
}

PlannerDate monthGridStart(const PlannerDate& date) {
    const PlannerDate first {date.year, date.month, 1};
    return addDays(first, -weekdayMondayFirst(first));
}

PlannerDate weekStartFor(const PlannerDate& date) {
    return addDays(date, -weekdayMondayFirst(date));
}

std::string weekTitle(const PlannerDate& anyDayInWeek) {
    const PlannerDate start = weekStartFor(anyDayInWeek);
    const PlannerDate end = addDays(start, 6);
    const std::string startMonth = monthName(start.month);
    const std::string endMonth = monthName(end.month);
    if (start.year == end.year && start.month == end.month) {
        return std::to_string(start.day) + "-" + std::to_string(end.day) + " " +
            startMonth + " " + std::to_string(start.year);
    }
    return std::to_string(start.day) + " " + startMonth + " " + std::to_string(start.year) +
        " - " + std::to_string(end.day) + " " + endMonth + " " + std::to_string(end.year);
}

bool isWeekendColumn(int column) {
    return column == 5 || column == 6;
}

int isoWeekNumber(const PlannerDate& date) {
    const PlannerDate thursday = addDays(date, 3 - weekdayMondayFirst(date));
    const int64_t dayOfYear = daysFromCivil(thursday.year, thursday.month, thursday.day) -
        daysFromCivil(thursday.year, 1, 1) + 1;
    return static_cast<int>((dayOfYear - 1) / 7 + 1);
}

std::string weekTitleNumbered(const PlannerDate& anyDayInWeek) {
    static constexpr const char* SHORT_MONTHS[] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
    };
    const auto shortMonth = [](int month) -> std::string {
        if (month < 1 || month > 12) return {};
        return SHORT_MONTHS[month - 1];
    };
    const PlannerDate start = weekStartFor(anyDayInWeek);
    const PlannerDate end = addDays(start, 6);
    std::string title = "Week " + std::to_string(isoWeekNumber(anyDayInWeek)) + ": ";
    if (start.year == end.year && start.month == end.month) {
        return title + std::to_string(start.day) + "-" + std::to_string(end.day) + " " +
            shortMonth(start.month) + " " + std::to_string(start.year);
    }
    return title + std::to_string(start.day) + " " + shortMonth(start.month) + " " +
        std::to_string(start.year) + " - " + std::to_string(end.day) + " " + shortMonth(end.month) + " " +
        std::to_string(end.year);
}
