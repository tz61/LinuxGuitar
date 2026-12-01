#include "practice/Strum.h"

#include <algorithm>
#include <cmath>

namespace gs::strum {

namespace {
struct Pattern {
    const char* name;
    const char* slots;  // D, U or - per eighth note
};
const Pattern kTable[kPatterns] = {
    {"D \xc2\xb7 D \xc2\xb7 D \xc2\xb7 D", "D-D-D-D-"},
    {"DU \xc2\xb7 DU \xc2\xb7 DU \xc2\xb7 DU", "DUDUDUDU"},
    {"D \xc2\xb7 DU \xc2\xb7 UDU", "D-DU-UDU"},
    {"D \xc2\xb7 DU \xc2\xb7 D \xc2\xb7 DU", "D-DUD-DU"},
};
const Pattern& table(int p) { return kTable[std::clamp(p, 0, kPatterns - 1)]; }
}  // namespace

const char* patternName(int p) { return table(p).name; }

Dir patternDir(int p, int slot) {
    const char c = table(p).slots[slot % kSlots];
    return c == 'D' ? Dir::Down : c == 'U' ? Dir::Up : Dir::None;
}

Run::Run(int pattern, int bpm) : pattern_(pattern), bpm_(std::clamp(bpm, kMinBpm, kMaxBpm)) {
    const double eighth = beatLen(bpm_) / 2.0;
    for (int i = 0; i < kBars * kSlots; ++i) {
        Slot s;
        s.time = firstBeat() + i * eighth;
        s.dir = patternDir(pattern, i);
        slots_.push_back(s);
    }
}

void Run::addStrum(double t) {
    Slot* best = nullptr;
    for (Slot& s : slots_)
        if (s.dir != Dir::None && (!best || std::fabs(s.time - t) < std::fabs(best->time - t))) best = &s;
    if (!best) return;
    const double err = std::fabs(t - best->time);
    if (err > window() || (best->heard && err >= std::fabs(best->played - best->time))) return;
    best->heard = true;
    best->played = t;
}

Verdict Run::verdict(const Slot& s) const {
    if (!s.heard) return Verdict::None;
    const double err = s.played - s.time;
    if (std::fabs(err) <= tolerance(bpm_)) return Verdict::OnTime;
    return err < 0 ? Verdict::Early : Verdict::Late;
}

Summary Run::summary(double now) const {
    Summary r;
    int earlyUp = 0, lateUp = 0;
    for (const Slot& s : slots_) {
        if (s.dir == Dir::None || s.time + window() >= now) continue;
        switch (verdict(s)) {
            case Verdict::OnTime: ++r.onTime; break;
            case Verdict::Early: ++r.early; earlyUp += s.dir == Dir::Up; break;
            case Verdict::Late: ++r.late; lateUp += s.dir == Dir::Up; break;
            case Verdict::None: ++r.missed; break;
        }
    }
    if (r.scored()) r.percent = r.onTime * 100 / r.scored();
    if (r.missed >= 3 && r.missed > r.early + r.late)
        r.tip = "Some strums didn't register. Strum a little firmer, or turn the gain up a touch.";
    else if (r.early >= 3 && r.early > r.late * 2)
        r.tip = earlyUp * 2 > r.early ? "You tend to rush the up-strums a little. Relax on the \"&\"."
                                      : "You tend to rush. Let the click come to you.";
    else if (r.late >= 3 && r.late > r.early * 2)
        r.tip = lateUp * 2 > r.late ? "Your up-strums are a little late. Keep your arm moving down and up all the time."
                                    : "You're a little behind the click. Start each strum slightly sooner.";
    else
        r.tip = r.percent >= 85 ? "Nice and steady." : "Keep your strumming arm moving evenly, even on the gaps.";
    r.nextBpm = bpm_;
    if (r.clean()) r.nextBpm = std::min(bpm_ + kStepBpm, kMaxBpm);
    else if (r.percent < 60) r.nextBpm = std::max(bpm_ - kStepBpm, kMinBpm);
    return r;
}

bool measureDelay(const std::vector<double>& clicks, const std::vector<double>& strums, double& delay) {
    const double win = (clicks.size() > 1 ? clicks[1] - clicks[0] : 1.0) / 3.0;
    std::vector<double> offs;
    for (double c : clicks) {
        double best = win;
        bool have = false;
        for (double s : strums)
            if (std::fabs(s - c) < std::fabs(best)) {
                best = s - c;
                have = true;
            }
        if (have) offs.push_back(best);
    }
    if (offs.empty() || offs.size() * 2 < clicks.size()) return false;
    std::sort(offs.begin(), offs.end());
    delay = offs[offs.size() / 2];
    return true;
}

// ---------------------------------------------------------------- click track

void ClickTrack::prepare(double fs) {
    fs_ = fs;
    click_.prepare(fs);
    demo_.prepare(fs);
    run_.id = 0;
    clock_ = 0;
    Cmd c;
    while (cmds_.pop(c)) {}
}

uint32_t ClickTrack::start(int bpm, int beats, uint8_t mask) {
    if (++nextId_ == 0) ++nextId_;
    cmds_.push(Cmd{nextId_, bpm, beats, mask});
    return nextId_;
}

void ClickTrack::stop() { cmds_.push(Cmd{0, 0, 0, 0}); }

bool ClickTrack::started(uint32_t id, uint64_t& startFrame) const {
    if (idPub_.load(std::memory_order_acquire) != id) return false;
    startFrame = startPub_.load(std::memory_order_relaxed);
    return true;
}

void ClickTrack::process(float* L, float* R, int n, uint64_t frameClock, float gain) {
    Cmd c;
    while (cmds_.pop(c)) {
        run_ = c;
        if (!c.id) continue;
        startAt_ = frameClock + (uint64_t)(0.6 * fs_);  // a moment to get ready
        nextBeat_ = nextDemo_ = 0;
        startPub_.store(startAt_, std::memory_order_relaxed);
        idPub_.store(c.id, std::memory_order_release);
    }
    int i = 0;
    while (i < n) {
        int len = n - i;
        if (run_.id && nextBeat_ < run_.beats) {
            const uint64_t at = startAt_ + (uint64_t)std::llround(nextBeat_ * 60.0 / run_.bpm * fs_);
            const uint64_t now = frameClock + (uint64_t)i;
            if (at <= now) {
                click_.trigger(nextBeat_ % 4 == 0, 0);
                ++nextBeat_;
                continue;
            }
            len = (int)std::min<uint64_t>((uint64_t)len, at - now);
        }
        click_.render(L + i, R + i, len, gain);
        i += len;
    }
    clock_ = frameClock + (uint64_t)n;
}

void ClickTrack::renderDemo(float* buf, int n, int latencyFrames) {
    if (run_.id && run_.mask) {
        const double eighth = 30.0 / run_.bpm * fs_;
        const int total = (run_.beats - kCountIn) * 2;
        while (nextDemo_ < total) {
            // Made-up timing errors so every verdict shows up: a drifting wobble, some clearly early or late
            const int k = nextDemo_;
            const double err = k % 13 == 5 ? -0.065 : k % 29 == 11 ? 0.07 : 0.012 * std::sin(k * 1.7);
            const double at = (double)startAt_ + kCountIn * 2 * eighth + k * eighth + latencyFrames + err * fs_;
            const double in = at - (double)clock_;
            if (in > 0.1 * fs_) break;
            const bool skip = k % 31 == 27;
            if ((run_.mask >> (k % kSlots) & 1) && !skip) {
                static const int kG[6] = {67, 59, 55, 50, 47, 43};  // open G chord, strings 1..6
                for (int j = 0; j < 6; ++j) {
                    const int str = k % 2 ? j : 5 - j;
                    demo_.noteOn(str, kG[str], 0.8f, std::max(1, (int)in) + (int)(j * 0.004 * fs_), (int)(0.6 * fs_));
                }
            }
            ++nextDemo_;
        }
    }
    float tmp[1024];
    for (int i = 0; i < n;) {
        const int c = std::min(n - i, 1024);
        std::fill(tmp, tmp + c, 0.f);
        demo_.render(buf + i, tmp, c, 0.35f);
        i += c;
    }
}

}  // namespace gs::strum
