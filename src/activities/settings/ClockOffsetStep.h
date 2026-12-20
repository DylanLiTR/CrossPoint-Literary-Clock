#pragma once

namespace clockoffset {

constexpr int MIN_QUARTERS = -12 * 4;
constexpr int MAX_QUARTERS = 14 * 4;

// Moves a signed quarter-hour offset, stopping at each limit before wrapping.
constexpr int step(int quarters, int delta) {
  const int next = quarters + delta;
  if (next > MAX_QUARTERS) return quarters == MAX_QUARTERS ? MIN_QUARTERS : MAX_QUARTERS;
  if (next < MIN_QUARTERS) return quarters == MIN_QUARTERS ? MAX_QUARTERS : MIN_QUARTERS;
  return next;
}

}  // namespace clockoffset
