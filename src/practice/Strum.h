#pragma once
// Strum timing trainer: patterns, matching strums to the beat, scoring, tempo suggestions, "line up timing", and the
// click track (audio thread). Scores timing only: strum direction cannot be heard, and pitch is ignored.
// All times are seconds; 0 = the first count-in click as the player hears it.
#include <atomic>
#include <cstdint>
#include <vector>

#include "common/SpscRing.h"
#include "practice/PluckSynth.h"

namespace gs {

namespace strum {
constexpr int kPatterns = 4;
constexpr int kSlots = 8;  // one bar of eighth notes: 1 & 2 & 3 & 4 &
constexpr int kCountIn = 4;
constexpr int kBars = 8;
constexpr int kMinBpm = 40, kMaxBpm = 200, kStepBpm = 4, kDefaultBpm = 72;
constexpr int kLineUpBpm = 80, kLineUpClicks = 16;

enum class Dir : uint8_t { None, Down, Up };
enum class Verdict : uint8_t { None, OnTime, Early, Late };

const char* patternName(int pattern);
Dir patternDir(int pattern, int slot);
inline double beatLen(int bpm) { return 60.0 / bpm; }
inline double tolerance(int bpm) {  // 40 ms, less at very fast tempos
    const double t = beatLen(bpm) / 8.0;
    return t < 0.040 ? t : 0.040;
}

struct Slot {
    double time = 0;
    Dir dir = Dir::None;
    bool heard = false;
    double played = 0;
};

struct Summary {
    int onTime = 0, early = 0, late = 0, missed = 0;
    int percent = 0;
    const char* tip = "";  // English; display through tr()
    int nextBpm = kDefaultBpm;
    int scored() const { return onTime + early + late + missed; }
    bool clean() const { return percent >= 85 && missed <= 1; }
};

class Run {
public:
    Run() = default;
    Run(int pattern, int bpm);
    // Match a strum to the nearest one in the pattern (within half an eighth note); strums in the gaps are ignored
    void addStrum(double t);
    Verdict verdict(const Slot& s) const;
    Summary summary(double now) const;  // only strums whose window has passed by now
    const std::vector<Slot>& slots() const { return slots_; }
    double firstBeat() const { return kCountIn * beatLen(bpm_); }
    double end() const { return firstBeat() + kBars * 4 * beatLen(bpm_); }
    double window() const { return beatLen(bpm_) / 4.0; }
    int bpm() const { return bpm_; }
    int pattern() const { return pattern_; }

private:
    int pattern_ = 0, bpm_ = kDefaultBpm;
    std::vector<Slot> slots_;
};

// Line up timing: the median delay between clicks and strums. False if fewer than half the clicks were strummed.
bool measureDelay(const std::vector<double>& clicks, const std::vector<double>& strums, double& delay);

// A strum brushes six strings over a few tens of ms and can trigger several onsets: keep only the first
class OnsetFilter {
public:
    void reset() { have_ = false; }
    bool accept(double t) {
        if (have_ && t - last_ < 0.07) return false;
        have_ = true;
        last_ = t;
        return true;
    }

private:
    bool have_ = false;
    double last_ = 0;
};

// Sample-accurate clicks for one run. start()/stop() from the UI thread; the rest on the audio thread.
class ClickTrack {
public:
    ClickTrack() { cmds_.init(32); }
    void prepare(double fs);  // audio stopped
    // demoMask: strums (bit = slot) a simulated player plays in no-device mode; returns the run's id
    uint32_t start(int bpm, int beats, uint8_t demoMask = 0);
    void stop();
    // True once the audio thread has started run `id`; startFrame = the engine frame of the first click
    bool started(uint32_t id, uint64_t& startFrame) const;

    void process(float* L, float* R, int n, uint64_t frameClock, float gain);
    void renderDemo(float* buf, int n, int latencyFrames);  // before process(), adds the simulated guitar

private:
    struct Cmd {
        uint32_t id;  // 0 = stop
        int bpm, beats;
        uint8_t mask;
    };
    double fs_ = 48000;
    SpscRing<Cmd> cmds_;
    ClickSynth click_;
    PluckSynth demo_;
    Cmd run_{0, 0, 0, 0};
    uint64_t startAt_ = 0, clock_ = 0;
    int nextBeat_ = 0, nextDemo_ = 0;
    uint32_t nextId_ = 0;
    std::atomic<uint32_t> idPub_{0};
    std::atomic<uint64_t> startPub_{0};
};

}  // namespace strum
}  // namespace gs
