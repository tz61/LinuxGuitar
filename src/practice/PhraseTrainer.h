#pragma once
// Phrase trainer: splits a song into phrases (its section markers, or 4-bar chunks when it has none), scores each
// phrase from a pass's results, and loops one phrase while raising the speed after clean loops.
// Pure logic, used from the UI thread; the looping itself is the transport's A-B loop.
#include <string>
#include <vector>

#include "practice/Practice.h"
#include "practice/Timeline.h"

namespace gs::phrase {

constexpr int kBarsPerPhrase = 4;  // songs without section markers

struct Phrase {
    std::string name;  // section name (may be bilingual, show through loc()), or "" for a bar range
    int firstBar = 0, lastBar = 0;  // 0-based, inclusive (for the "Bars 1-4" label)
    double start = 0, end = 0;      // seconds at 100% speed; [start, end)
    int notes = 0;                  // events with notes to play
};

std::vector<Phrase> build(const SongTimeline& tl);
// Percentage (0..100) of the phrase's notes that were hit, counting only notes already judged; -1 = none judged
std::vector<int> accuracy(const SongTimeline& tl, const std::vector<Phrase>& phrases, const std::vector<EventResult>& results);
int weakest(const std::vector<int>& acc);  // lowest scored phrase, -1 if none
// Accuracy of one pass (a loop): hits / notes in the loop, 0..100
int passAccuracy(const PracticeStats& st);

struct Config {
    int startPct = 50, targetPct = 100, stepPct = 10, goalPct = 90, cleanLoops = 1;
};

struct Loop {
    int speedPct = 0, accPct = 0;
    bool clean = false;
};

class Trainer {
public:
    enum class Outcome { Again, Clean, SpeedUp, Done };  // Done: a clean loop at the target speed
    void start(int phrase, const Config& cfg);
    Outcome onLoop(int accPct);
    int phrase() const { return phrase_; }
    int speedPct() const { return speed_; }
    int cleanInRow() const { return clean_; }
    const Config& config() const { return cfg_; }
    const std::vector<Loop>& loops() const { return loops_; }

private:
    Config cfg_;
    int phrase_ = -1, speed_ = 100, clean_ = 0;
    std::vector<Loop> loops_;
};

}  // namespace gs::phrase
