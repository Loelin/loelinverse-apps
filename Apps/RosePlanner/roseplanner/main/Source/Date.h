#pragma once

#include <string>

/** A local calendar date. Month and day are 1-based. */
struct PlannerDate {
    int year = 0;
    int month = 0;
    int day = 0;
};

bool operator==(const PlannerDate& left, const PlannerDate& right);
bool operator!=(const PlannerDate& left, const PlannerDate& right);

int daysInMonth(int year, int month);

/** 0 is Monday, 6 is Sunday. */
int weekdayMondayFirst(const PlannerDate& date);

PlannerDate addDays(const PlannerDate& date, int days);
/** Whole calendar days from `from` to `to` (positive when `to` is later). */
int daysBetween(const PlannerDate& from, const PlannerDate& to);
/** Moves by whole months, clamping the day when the target month is shorter. */
PlannerDate addMonths(const PlannerDate& date, int months);

PlannerDate todayLocal();
/** Local time of day in minutes since midnight (0-1439). */
int minutesSinceMidnightLocal();

/** "December 2026" */
std::string monthTitle(int year, int month);
/** "Mon" ... "Sun", indexed by weekdayMondayFirst(). */
const char* weekdayShortName(int weekday);
/** "Monday" ... "Sunday", indexed by weekdayMondayFirst(). */
const char* weekdayFullName(int weekday);
/** "Saturday, 26 December 2026" */
std::string dayTitle(const PlannerDate& date);

/** The Monday on or before the first day of the month that contains date. */
PlannerDate monthGridStart(const PlannerDate& date);

/** The Monday on or before date. */
PlannerDate weekStartFor(const PlannerDate& date);
/** "21-27 December 2026" or "28 December 2026 - 3 January 2027". */
std::string weekTitle(const PlannerDate& anyDayInWeek);
/** ISO-8601 week number (Monday-first weeks, week 1 contains the first Thursday). */
int isoWeekNumber(const PlannerDate& date);
/** "Week 52: 21-27 Dec 2026" or "Week 53: 28 Dec 2026 - 3 Jan 2027". */
std::string weekTitleNumbered(const PlannerDate& anyDayInWeek);

/** True for the fifth and sixth columns of a Monday-first week. */
bool isWeekendColumn(int column);
