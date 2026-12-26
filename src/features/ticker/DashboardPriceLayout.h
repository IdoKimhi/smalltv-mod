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
  if (marketTextWidth(text) <= width) return;
  double value = price;
  const char* suffix = "";
  double magnitude = value < 0 ? -value : value;
  if (magnitude >= 1e12) { value /= 1e12; suffix = "T"; }
  else if (magnitude >= 1e9) { value /= 1e9; suffix = "B"; }
  else if (magnitude >= 1e6) { value /= 1e6; suffix = "M"; }
  else if (magnitude >= 1e3) { value /= 1e3; suffix = "k"; }
  for (int digits = 7; digits >= 3; --digits) {
    snprintf(text, n, "%s%.*g%s", currency, digits, value, suffix);
    if (marketTextWidth(text) <= width) return;
  }
  snprintf(text, n, "--");
}
}  // namespace smalltv
