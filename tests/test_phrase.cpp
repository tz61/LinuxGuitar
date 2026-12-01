// Offline tests of the phrase trainer: splitting a song into phrases, per-phrase accuracy, and the speed-up rules.
#include <cstdio>

#include "practice/PhraseTrainer.h"

using namespace gs;
using namespace gs::phrase;

static int g_fail = 0;
#define CHECK(c)                                                  \
    do {                                                          \
        if (!(c)) {                                               \
            std::printf("  [FAIL] line %d: %s\n", __LINE__, #c);  \
            ++g_fail;                                             \
        }                                                         \
    } while (0)

static std::shared_ptr<SongTimeline> tlFrom(const std::string& gtab) {
    auto song = std::make_shared<Song>();
    std::string err;
    if (!parseGtab(gtab, *song, err)) {
        std::printf("  parse failed: %s\n", err.c_str());
        ++g_fail;
    }
    return SongTimeline::build(song);
}

static void sections() {
    std::printf("== Phrases from section markers ==\n");
    auto tl = tlFrom("bpm: 60\ntime: 4/4\n---\n@A\n3.0 3.0 3.0 3.0 |\n@B\n3.2 3.2 3.2 3.2 | 3.2 3.2 3.2 3.2 |\n");
    auto ph = build(*tl);
    CHECK(ph.size() == 2);
    if (ph.size() == 2) {
        CHECK(ph[0].name == "A" && ph[0].notes == 4 && ph[0].firstBar == 0 && ph[0].lastBar == 0);
        CHECK(ph[1].name == "B" && ph[1].notes == 8 && ph[1].firstBar == 1 && ph[1].lastBar == 2);
        CHECK(ph[0].end == ph[1].start);
    }
    // Per-phrase accuracy: A all hit, B half missed, nothing pending counted
    std::vector<EventResult> r(tl->events.size());
    for (size_t i = 0; i < r.size(); ++i) r[i].judge = i < 4 ? Judge::Perfect : (i % 2 ? Judge::Miss : Judge::Good);
    auto acc = accuracy(*tl, ph, r);
    CHECK(acc.size() == 2 && acc[0] == 100 && acc[1] == 50);
    CHECK(weakest(acc) == 1);
    for (auto& x : r) x.judge = Judge::Pending;
    acc = accuracy(*tl, ph, r);
    CHECK(acc[0] == -1 && acc[1] == -1 && weakest(acc) == -1);
}

static void noSections() {
    std::printf("== 4-bar phrases without markers ==\n");
    std::string body;
    for (int b = 0; b < 10; ++b) body += "3.0 3.0 3.0 3.0 |\n";
    auto tl = tlFrom("bpm: 120\ntime: 4/4\n---\n" + body);
    auto ph = build(*tl);
    CHECK(ph.size() == 3);
    if (ph.size() == 3) {
        CHECK(ph[0].name.empty() && ph[0].firstBar == 0 && ph[0].lastBar == 3 && ph[0].notes == 16);
        CHECK(ph[2].firstBar == 8 && ph[2].lastBar == 9 && ph[2].notes == 8);
    }
}

static void trainer() {
    std::printf("== Speed-up rules ==\n");
    Trainer t;
    t.start(1, Config{50, 70, 10, 90, 2});
    CHECK(t.phrase() == 1 && t.speedPct() == 50);
    CHECK(t.onLoop(95) == Trainer::Outcome::Clean);    // 1 of 2 clean loops
    CHECK(t.onLoop(80) == Trainer::Outcome::Again);    // a miss resets the run of clean loops
    CHECK(t.onLoop(90) == Trainer::Outcome::Clean);
    CHECK(t.onLoop(100) == Trainer::Outcome::SpeedUp);
    CHECK(t.speedPct() == 60);
    t.onLoop(100);
    CHECK(t.onLoop(100) == Trainer::Outcome::SpeedUp && t.speedPct() == 70);
    t.onLoop(100);
    CHECK(t.onLoop(100) == Trainer::Outcome::Done && t.speedPct() == 70);
    CHECK(t.loops().size() == 8 && !t.loops()[1].clean && t.loops()[1].speedPct == 50);
    // Odd settings are clamped
    t.start(0, Config{200, 100, 0, 90, 0});
    CHECK(t.speedPct() == 100 && t.onLoop(90) == Trainer::Outcome::Done);
    PracticeStats st;
    st.total = 10;
    st.judged = 8;
    st.perfect = 6;
    st.ok = 1;
    CHECK(passAccuracy(st) == 70);
}

int main() {
    sections();
    noSections();
    trainer();
    std::printf(g_fail ? "%d FAILED\n" : "All phrase trainer tests passed\n", g_fail);
    return g_fail ? 1 : 0;
}
