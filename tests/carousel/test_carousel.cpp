// The carousel's rules (src/Carousel.h), run with stand-in modes that write
// down what is asked of them: "-radar" is freeForRequest() on the radar page,
// "+radar" is wake(). Built with the stand-in core headers of the fuzz target
// (see tests/carousel/run.sh).
#include <ESP8266WiFi.h>
#include <LittleFS.h>
#include "Carousel.h"
#include <stdio.h>
#include <initializer_list>
#include <string>

FSClass LittleFS;
EspClass ESP;

static int g_failed = 0, g_checks = 0;
#define CHECK(cond)                                              \
  do {                                                           \
    g_checks++;                                                  \
    if (!(cond)) {                                               \
      g_failed++;                                                \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
    }                                                            \
  } while (0)

static std::string g_calls;
static std::string calls() { std::string c = g_calls; g_calls.clear(); return c; }

struct Page : DisplayMode {
  Page(const char* name, uint8_t mode) : name_(name), mode_(mode) {}
  const char* id() const override { return name_; }
  uint8_t modeConst() const override { return mode_; }
  void invalidate(const Settings&) override { g_calls += std::string("!") + name_ + " "; }
  void wake(const Settings&) override { g_calls += std::string("+") + name_ + " "; }
  void freeForRequest() override { g_calls += std::string("-") + name_ + " "; }
  bool carouselReady(const Settings&) override {
    if (!asks_) return true;
    g_calls += std::string("?") + name_ + " ";
    return ready_;
  }
  const char* name_;
  uint8_t mode_;
  bool asks_ = false, ready_ = true;
};
static Page ticker("ticker", MODE_STOCKS), usage("usage", MODE_USAGE), radar("radar", MODE_RADAR),
            rain("rain", MODE_RAIN), calendar("calendar", MODE_CALENDAR), ha("ha", MODE_HA),
            theme("theme", MODE_THEME);
// In main.cpp's order.
static DisplayMode* const ALL[] = {&ticker, &usage, &radar, &rain, &calendar, &ha, &theme};
static const size_t N = sizeof(ALL) / sizeof(ALL[0]);
// The theme is this fork's home page. Without it the first mode is, as upstream:
// the tests that are upstream's too run over these.
static const size_t PLAIN = N - 1;

static const uint32_t SEC = 10, SLICE = SEC * 1000;

// Settings with these pages ticked, and SEC seconds a page.
static Settings ticked(std::initializer_list<const Page*> pages) {
  Settings s;
  s.setDefaults();
  s.mode = MODE_CAROUSEL;
  s.carouselSec = SEC;
  bool on[16] = {};
  for (const Page* p : pages) on[p->mode_] = true;
  s.carouselTicker = on[MODE_STOCKS];
  s.carouselUsage = on[MODE_USAGE];
  s.carouselRadar = on[MODE_RADAR];
  s.carouselRain = on[MODE_RAIN];
  s.carouselCalendar = on[MODE_CALENDAR];
  s.carouselHa = on[MODE_HA];
  s.carouselTheme = on[MODE_THEME];
  return s;
}

// Each page answers to its own tick and no other.
static void testTicks() {
  for (size_t i = 0; i < N; i++) {
    const Settings s = ticked({static_cast<const Page*>(ALL[i])});
    for (size_t k = 0; k < N; k++) CHECK(smalltv::carouselHas(s, ALL[k]) == (i == k));
  }
}

static void testRotation() {
  smalltv::Carousel c(ALL, PLAIN);
  const Settings s = ticked({&ticker, &radar, &ha});
  CHECK(c.service(s, 5000) == &ticker);
  CHECK(c.service(s, 5000 + SLICE - 1) == &ticker);   // a full slice, from the first pass
  CHECK(calls() == "");
  CHECK(c.service(s, 5000 + SLICE) == &radar);        // usage is not ticked
  CHECK(calls() == "-ticker +radar ");                // the outgoing page frees first
  CHECK(c.service(s, 5000 + 2 * SLICE - 1) == &radar);
  CHECK(c.service(s, 5000 + 2 * SLICE) == &ha);    // over two pages that are not ticked
  CHECK(c.service(s, 5000 + 3 * SLICE) == &ticker);   // and round
  CHECK(calls() == "-radar +ha -ha +ticker ");
}

static void testLatePassStartsAFullSlice() {
  smalltv::Carousel c(ALL, PLAIN);
  const Settings s = ticked({&ticker, &usage, &radar});
  c.service(s, 1000);
  const uint32_t late = 1000 + 5 * SLICE;             // a loop pass that waited on the network
  CHECK(c.service(s, late) == &usage);                // one page on, not five
  CHECK(c.service(s, late + SLICE - 1) == &usage);
  CHECK(c.service(s, late + SLICE) == &radar);
}

static void testClockWrap() {
  smalltv::Carousel c(ALL, PLAIN);
  const Settings s = ticked({&ticker, &usage});
  const uint32_t start = 0u - 4000u;                  // millis() wraps 4 s into the slice
  CHECK(c.service(s, start) == &ticker);
  CHECK(c.service(s, start + SLICE - 1) == &ticker);
  CHECK(c.service(s, start + SLICE) == &usage);
}

static void testOnePage() {
  smalltv::Carousel c(ALL, PLAIN);
  const Settings s = ticked({&ticker});
  c.service(s, 1000);
  CHECK(c.service(s, 1000 + SLICE) == &ticker);
  CHECK(calls() == "");                               // no switch: no repaint
}

static void testNoPageTicked() {
  smalltv::Carousel c(ALL, PLAIN);
  const Settings s = ticked({});
  CHECK(c.service(s, 1000) == &ticker);               // StockClient's stocksWanted() counts on it
  CHECK(c.service(s, 1000 + SLICE) == &ticker);
  c.home(s, 2000);
  c.step(s, 3000);
  CHECK(c.service(s, 3000) == &ticker);
  CHECK(calls() == "");
}

static void testFirstPageNotTicked() {
  smalltv::Carousel c(ALL, PLAIN);
  CHECK(c.service(ticked({&radar, &ha}), 1000) == &radar);
  CHECK(calls() == "-ticker +radar ");
}

static void testTickTakenAway() {
  smalltv::Carousel c(ALL, PLAIN);
  c.service(ticked({&ticker, &usage, &radar}), 1000);
  CHECK(c.service(ticked({&usage, &radar}), 1001) == &usage);   // at once, not at the end of the slice
  CHECK(calls() == "-ticker +usage ");
  c.step(ticked({&usage, &radar}), 1002);                       // paused on the radar
  calls();
  CHECK(c.service(ticked({&usage}), 1003) == &usage);           // also when paused
  CHECK(calls() == "-radar +usage ");
}

static void testStepPauses() {
  smalltv::Carousel c(ALL, PLAIN);
  const Settings s = ticked({&ticker, &usage, &radar});
  c.service(s, 1000);
  c.step(s, 2000);
  CHECK(calls() == "-ticker +usage ");
  CHECK(c.service(s, 2000 + 29 * SLICE) == &usage);            // stays put
  c.step(s, 3000);
  CHECK(c.service(s, 3000) == &radar);                          // each press is one page
  c.resume();
  CHECK(c.service(s, 3000 + SLICE - 1) == &radar);              // resumed: its slice began at the press
  CHECK(c.service(s, 3000 + SLICE) == &ticker);
}

static void testHome() {
  smalltv::Carousel c(ALL, PLAIN);
  const Settings s = ticked({&ticker, &usage, &radar});
  c.service(s, 1000);
  c.step(s, 2000);
  c.step(s, 2100);
  calls();
  c.resume();
  c.home(s, 9000);
  CHECK(calls() == "-radar +ticker ");
  CHECK(c.service(s, 9000 + SLICE - 1) == &ticker);             // a full slice from the press
  CHECK(c.service(s, 9000 + SLICE) == &usage);                  // and the rotation runs again
  c.home(s, 30000);
  calls();
  c.home(s, 30001);                                             // home already: a repaint only
  CHECK(calls() == "+ticker ");
}

static void testHomeSkipsToTheFirstTicked() {
  smalltv::Carousel c(ALL, PLAIN);
  const Settings s = ticked({&usage, &radar});
  c.service(s, 1000);
  c.step(s, 2000);
  CHECK(c.service(s, 2000) == &radar);
  c.resume();
  c.home(s, 3000);
  CHECK(c.service(s, 3000) == &usage);
}

static void testOverlay() {
  smalltv::Carousel c(ALL, PLAIN);
  const Settings s = ticked({&ticker, &usage});
  c.credit(5000);                                               // before the first pass: nothing to credit
  c.service(s, 1000);
  c.release();                                                  // the overlay appears at 4 s ...
  CHECK(calls() == "-ticker ");
  c.credit(60000);                                              // ... and hid the page for 60 s
  CHECK(c.service(s, 1000 + 60000) == &ticker);
  CHECK(c.service(s, 1000 + 60000 + SLICE - 1) == &ticker);     // the rest of its slice
  CHECK(c.service(s, 1000 + 60000 + SLICE) == &usage);
}

static void testNothingCompiledIn() {
  smalltv::Carousel c(ALL, 0);
  const Settings s = ticked({&ticker});
  c.home(s, 1);
  c.step(s, 2);
  c.release();
  c.credit(3);
  CHECK(c.service(s, 4) == nullptr);
  CHECK(calls() == "");
}

// The fork's rules: the theme is the home page, and a press pauses for BTN_PAUSE_MS.
static void testThemeIsHome() {
  smalltv::Carousel c(ALL, N);
  const Settings s = ticked({&ticker, &usage, &theme});
  CHECK(c.service(s, 1000) == &theme);
  CHECK(calls() == "");
  CHECK(c.service(s, 1000 + SLICE) == &ticker);
  CHECK(c.service(s, 1000 + 2 * SLICE) == &usage);
  calls();
  c.resume();
  c.home(s, 50000);
  CHECK(calls() == "-usage +theme ");
  CHECK(c.service(s, 50000 + SLICE - 1) == &theme);
  CHECK(c.service(s, 50000 + SLICE) == &ticker);
}

static void testPauseEnds() {
  smalltv::Carousel c(ALL, N);
  const Settings s = ticked({&ticker, &usage, &theme});
  c.service(s, 1000);
  c.step(s, 2000);
  CHECK(c.service(s, 2000 + BTN_PAUSE_MS - 1) == &ticker);
  c.step(s, 100000);                                            // each press starts it again
  CHECK(c.service(s, 100000 + BTN_PAUSE_MS - 1) == &usage);
  c.credit(7000);                                               // an overlay does not eat it
  CHECK(c.service(s, 100000 + BTN_PAUSE_MS + 6999) == &usage);
  CHECK(c.service(s, 100000 + BTN_PAUSE_MS + 7000) == &theme);  // over: moves on at once
}

// A page with nothing to show is passed over, for this time round only.
static void testNotReadyIsSkipped() {
  smalltv::Carousel c(ALL, PLAIN);
  const Settings s = ticked({&ticker, &radar, &ha});
  radar.asks_ = true; radar.ready_ = false;
  c.service(s, 1000);
  CHECK(calls() == "");                                       // not asked before its turn
  CHECK(c.service(s, 1000 + SLICE) == &ha);
  CHECK(calls() == "-ticker ?radar +ha ");                    // memory freed first, once
  CHECK(c.service(s, 1000 + 2 * SLICE - 1) == &ha);           // a full slice
  CHECK(calls() == "");
  c.service(s, 1000 + 2 * SLICE);
  radar.ready_ = true;
  calls();
  CHECK(c.service(s, 1000 + 3 * SLICE) == &radar);            // back once it has something
  CHECK(calls() == "-ticker ?radar +radar ");
  radar.ready_ = false;
  CHECK(c.service(s, 1000 + 4 * SLICE - 1) == &radar);        // keeps the slice it has
  c.home(s, 100000);
  calls();
  c.step(s, 101000);                                          // the button skips it too
  CHECK(c.service(s, 101000) == &ha);
  radar.asks_ = false; radar.ready_ = true;
}

// Nothing else to show: the page stays, and asks again a slice later.
static void testNothingElseReady() {
  smalltv::Carousel c(ALL, PLAIN);
  const Settings s = ticked({&ticker, &radar});
  radar.asks_ = true; radar.ready_ = false;
  c.service(s, 1000);
  CHECK(c.service(s, 1000 + SLICE) == &ticker);
  CHECK(calls() == "-ticker ?radar ");
  CHECK(c.service(s, 1000 + 2 * SLICE - 1) == &ticker);
  CHECK(calls() == "");
  radar.ready_ = true;
  CHECK(c.service(s, 1000 + 2 * SLICE) == &radar);
  radar.asks_ = false;
}

static void testNearSetting() {
  Settings s; s.setDefaults();
  CHECK(s.radar.nearKm == 0);
  JsonDocument d; d["nearKm"] = 10;
  s.radar.fromJson(d.as<JsonObjectConst>());
  CHECK(s.radar.nearKm == 10);
  JsonDocument out; s.radar.toJson(out.to<JsonObject>());
  CHECK(out["nearKm"] == 10);
  d["nearKm"] = 999; s.radar.fromJson(d.as<JsonObjectConst>());
  CHECK(s.radar.nearKm == 50);
  d["nearKm"] = -3; s.radar.fromJson(d.as<JsonObjectConst>());
  CHECK(s.radar.nearKm == 0);
}

int main() {
  void (*const tests[])() = {
    testTicks,
    testRotation,
    testLatePassStartsAFullSlice,
    testClockWrap,
    testOnePage,
    testNoPageTicked,
    testFirstPageNotTicked,
    testTickTakenAway,
    testStepPauses,
    testHome,
    testHomeSkipsToTheFirstTicked,
    testOverlay,
    testNothingCompiledIn,
    testThemeIsHome,
    testPauseEnds,
    testNotReadyIsSkipped,
    testNothingElseReady,
    testNearSetting,
  };
  for (void (*test)() : tests) {
    g_calls.clear();
    test();
  }
  printf("carousel: %d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
