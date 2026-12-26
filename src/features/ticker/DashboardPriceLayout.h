#pragma once
#include <stddef.h>
#include <stdio.h>
#include <string.h>

namespace smalltv {
// Built-in 5x8 font at 2x: a full glyph occupies ten pixels, with a one-
// pixel gap. A decimal dot occupies glyph columns 2 and 3, and a space
// has no ink, so they can use narrower cells without shrinking the text.
inline int marketCellAdvance(char c) {
  return (c == '.' || c == ' ') ? 5 : 11;
}
inline int marketGlyphOffset(char c) {
  return c == '.' ? -4 : 0;
}
inline int marketTextWidth(const char* text) {
  int width = 0;
  for (; *text; ++text) width += marketCellAdvance(*text);
  return width;
}

// A row, left to right: 4 px margin, name, gap, price, gap, percentage, margin.
constexpr int MARKET_MARGIN = 4, MARKET_GAP = 4;
// The name's share when it cannot have all it wants: the price shrinks to fit the rest.
constexpr int MARKET_NAME_MIN = 52;

// Pixels left for the name beside this price and percentage ("" = not shown).
inline int marketNameRoom(const char* price, const char* pct, int screen) {
  int room = screen - 2 * MARKET_MARGIN;
  if (*price) room -= marketTextWidth(price) + MARKET_GAP;
  if (*pct)   room -= marketTextWidth(pct) + MARKET_GAP;
  return room;
}
// Width in the regular 6x8 cells, without the blank column after the last glyph.
inline int marketNameWidth(const char* name, int size) {
  return *name ? (int)strlen(name) * 6 * size - size : 0;
}
// The largest text size, 3 at most, at which the name fits (1 when none does).
inline int marketNameSize(const char* name, int room) {
  int size = 3;
  while (size > 1 && marketNameWidth(name, size) > room) --size;
  return size;
}

// Preserve the normal price formatting (including currency and precision)
// whenever it fits. Very large outliers get a compact significant-digit
// format instead of smaller glyphs or overlapping the percentage.
inline void fitMarketPrice(char* text, size_t n, const char* currency,
                           float price, int width) {
  double value = price;
  double magnitude = value < 0 ? -value : value;
  if (marketTextWidth(text) <= width && (price == 0 || magnitude >= 0.000001)) return;
  const char* units[] = {"", "k", "M", "B", "T"};
  unsigned unit = 0;
  while (magnitude >= 1000 && unit < 4) {
    value /= 1000;
    magnitude /= 1000;
    ++unit;
  }
  // Round before choosing the suffix. Never print a nonzero price as zero.
  for (int places = magnitude < 1 ? 8 : 5; places >= 0; --places) {
    int len = snprintf(text, n, "%s%.*f%s", currency, places, value, units[unit]);
    if (len < 0 || size_t(len) >= n) continue;
    const char* number = text + strlen(currency);
    if (*number == '-') ++number;
    if (unit < 4 && strncmp(number, "1000", 4) == 0) {
      value = value < 0 ? -1 : 1;
      ++unit;
      places = 1;
      continue;
    }
    if (price != 0 && !strpbrk(number, "123456789")) break;
    if (marketTextWidth(text) <= width) return;
  }
  if (price > 0 && magnitude < 1 && !unit) {
    // An upper bound is more useful than a zero or an exponent.
    double limit = 0.0000001;
    for (int places = 7; places >= 0; --places, limit *= 10) {
      if (price >= limit) continue;
      int len = snprintf(text, n, "%s<%.*f", currency, places, limit);
      if (len > 0 && size_t(len) < n && marketTextWidth(text) <= width) return;
    }
  }
  snprintf(text, n, "--");
}
}  // namespace smalltv
