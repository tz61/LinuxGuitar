// Offline tests of the strum trainer: scoring rules, delay measurement, click track, and the whole path
// (click track -> simulated strums -> onset detection -> score).
#include <cmath>
#include <cstdio>

#include "analysis/Analyzer.h"
#include "practice/Strum.h"

using namespace gs;
using namespace gs::strum;

static int g_fail = 0;
#define CHECK(c)                                                  \
    do {                                                          \
        if (!(c)) {                                               \
            std::printf("  [FAIL] line %d: %s\n", __LINE__, #c);  \
            ++g_fail;                                             \
        }                                                         \
    } while (0)

static void strumAll(Run& r, double off) {
    const auto slots = r.slots();
    for (const auto& s : slots)
        if (s.dir != Dir::None) r.addStrum(s.time + off);
}

static void scoring() {
    Run r(2, 72);
    CHECK(std::fabs(r.firstBeat() - 3.33333) < 1e-3);
    CHECK(r.slots().size() == 64);
    CHECK(r.summary(r.firstBeat() - 1).scored() == 0);
    Summary s = r.summary(1e9);
    CHECK(s.missed == 48 && s.percent == 0 && s.nextBpm == 68);
    r.addStrum(r.slots()[1].time);  // a gap
    for (auto& x : r.slots()) CHECK(!x.heard);
    strumAll(r, 0.010);
    s = r.summary(1e9);
    CHECK(s.percent == 100 && s.missed == 0 && s.nextBpm == 76);
    Run e(2, 72);
    strumAll(e, -0.080);
    s = e.summary(1e9);
    CHECK(s.onTime == 0 && s.early == 48 && s.nextBpm == 68);
    Run l(0, 100);
    strumAll(l, 0.060);
    CHECK(l.summary(1e9).late == 32);
    Run top(0, kMaxBpm), low(0, kMinBpm);
    strumAll(top, 0);
    CHECK(top.summary(1e9).nextBpm == kMaxBpm && low.summary(1e9).nextBpm == kMinBpm);
    Run closer(0, 72);  // the strum nearest the beat counts
    const double t = closer.slots()[0].time;
    closer.addStrum(t + 0.1);
    closer.addStrum(t + 0.01);
    closer.addStrum(t - 0.1);
    CHECK(std::fabs(closer.slots()[0].played - t - 0.01) < 1e-9);
}

static void delay() {
    std::vector<double> c, s;
    for (int i = 0; i < 16; ++i) c.push_back(1 + i * 0.75);
    double d = 0;
    for (int i = 0; i < 16; ++i) s.push_back(c[i] + 0.05 + (i % 2 ? 0.008 : -0.008));
    s.push_back(5.2);
    CHECK(measureDelay(c, s, d) && std::fabs(d - 0.05) < 0.01);
    for (auto& x : s) x -= 0.09;
    CHECK(measureDelay(c, s, d) && std::fabs(d + 0.04) < 0.01);
    s.resize(5);
    CHECK(!measureDelay(c, s, d));
    OnsetFilter f;
    CHECK(f.accept(1.0) && !f.accept(1.03) && f.accept(1.08));
}

static void clicks(int block) {
    ClickTrack ct;
    ct.prepare(48000);
    const uint32_t id = ct.start(93, 8);
    std::vector<float> out, L(block), R(block);
    for (uint64_t f = 0; f < 48000 * 7; f += block) {
        std::fill(L.begin(), L.end(), 0.f);
        std::fill(R.begin(), R.end(), 0.f);
        ct.process(L.data(), R.data(), block, f, 1.f);
        out.insert(out.end(), L.begin(), L.end());
    }
    uint64_t st = 0;
    CHECK(ct.started(id, st));
    for (int k = 0; k < 9; ++k) {
        const size_t at = st + std::llround(k * 60.0 / 93 * 48000);
        float before = 0, after = 0;
        for (size_t i = at - 200; i < at; ++i) before = std::max(before, std::fabs(out[i]));
        for (size_t i = at; i < at + 200; ++i) after = std::max(after, std::fabs(out[i]));
        CHECK(before < 0.01f);
        CHECK(k < 8 ? after > 0.05f : after < 0.01f);  // nothing after the last beat
    }
}

static void endToEnd(int pattern, int bpm) {
    const int block = 64, lat = 400;
    Analyzer an;
    an.configure(48000);
    ClickTrack ct;
    ct.prepare(48000);
    Run run(pattern, bpm);
    OnsetFilter flt;
    uint8_t mask = 0;
    for (int i = 0; i < 8; ++i)
        if (patternDir(pattern, i) != Dir::None) mask |= 1 << i;
    const uint32_t id = ct.start(bpm, kCountIn + kBars * 4, mask);
    uint64_t st = 0;
    an.setFrameCallback([&](const AnalysisFrame& f) {
        if (!f.onset || !ct.started(id, st)) return;
        const double t = ((double)f.onsetFrame - (double)st - lat) / 48000;
        if (flt.accept(t)) run.addStrum(t);
    });
    std::vector<float> in(block), L(block), R(block);
    for (uint64_t f = 0; f < (uint64_t)((run.end() + 2) * 48000); f += block) {
        std::fill(in.begin(), in.end(), 0.f);
        ct.renderDemo(in.data(), block, lat);
        std::fill(L.begin(), L.end(), 0.f);
        std::fill(R.begin(), R.end(), 0.f);
        ct.process(L.data(), R.data(), block, f, 0.5f);
        an.processOffline(in.data(), block);
    }
    const Summary s = run.summary(1e9);
    // What the simulated player really did
    int on = 0, early = 0, late = 0, miss = 0;
    for (int k = 0; k < 64; ++k) {
        if (!(mask >> (k % 8) & 1)) continue;
        if (k % 31 == 27) ++miss;
        else if (k % 13 == 5) ++early;
        else if (k % 29 == 11) ++late;
        else ++on;
    }
    std::printf("  %-22s %3d BPM: on %d/%d early %d/%d late %d/%d missed %d/%d (heard/played)\n", patternName(pattern), bpm, s.onTime,
                on, s.early, early, s.late, late, s.missed, miss);
    CHECK(std::abs(s.onTime - on) <= 2 && std::abs(s.early - early) <= 2 && std::abs(s.late - late) <= 2 && std::abs(s.missed - miss) <= 2);
}

int main() {
    scoring();
    delay();
    clicks(16);
    clicks(1024);
    for (int p = 0; p < kPatterns; ++p) endToEnd(p, 72);
    endToEnd(1, 120);
    std::printf(g_fail ? "%d FAILED\n" : "All tests passed\n", g_fail);
    return g_fail != 0;
}
