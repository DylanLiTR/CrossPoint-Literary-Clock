#pragma once

#include <cstdint>

namespace usdst {

// Day of month of the first Sunday.
constexpr int firstSunday(int year, int month) {
  constexpr int monthShift[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (month < 3) year--;
  const int weekdayOfFirst = (year + year / 4 - year / 100 + year / 400 + monthShift[month - 1] + 1) % 7;
  return 1 + (7 - weekdayOfFirst) % 7;
}

// Minutes to add to the standard offset for a UTC date and time.
// Applies only to whole-hour North American offsets, UTC-9 to UTC-4.
constexpr int dstMinutes(int year, int month, int day, int utcMinutes, int stdOffsetMinutes) {
  if (stdOffsetMinutes < -9 * 60 || stdOffsetMinutes > -4 * 60 || stdOffsetMinutes % 60 != 0) return 0;
  if (month < 3 || month > 11) return 0;
  if (month == 3) {
    // Starts 02:00 standard time on the second Sunday.
    const int start = firstSunday(year, 3) + 7;
    return (day > start || (day == start && utcMinutes >= 2 * 60 - stdOffsetMinutes)) ? 60 : 0;
  }
  if (month == 11) {
    // Ends 01:00 standard time on the first Sunday.
    const int end = firstSunday(year, 11);
    return (day < end || (day == end && utcMinutes < 60 - stdOffsetMinutes)) ? 60 : 0;
  }
  return 60;
}

}  // namespace usdst
