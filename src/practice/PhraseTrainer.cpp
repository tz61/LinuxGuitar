#include "practice/PhraseTrainer.h"

#include <algorithm>

namespace gs::phrase {

std::vector<Phrase> build(const SongTimeline& tl) {
    std::vector<Phrase> out;
    if (tl.events.empty() || tl.length <= 0) return out;
    // Boundaries: section starts, or every few bars
    std::vector<std::pair<double, std::string>> cuts;
    for (auto& s : tl.sections) cuts.push_back(s);
    if (cuts.empty()) {
        for (size_t b = 0; b < tl.barTimes.size(); b += kBarsPerPhrase) cuts.push_back({tl.barTimes[b], ""});
        if (cuts.empty()) cuts.push_back({0.0, ""});
    }
    std::sort(cuts.begin(), cuts.end(), [](auto& a, auto& b) { return a.first < b.first; });
    if (cuts.front().first > 1e-6) cuts.insert(cuts.begin(), {0.0, ""});  // notes before the first marker
    for (size_t i = 0; i < cuts.size(); ++i) {
        Phrase p;
        p.name = cuts[i].second;
        p.start = cuts[i].first;
        p.end = i + 1 < cuts.size() ? cuts[i + 1].first : tl.length;
        if (p.end - p.start < 1e-6) continue;
        for (auto& e : tl.events)
            if (e.judged && e.time >= p.start && e.time < p.end) ++p.notes;
        if (p.notes == 0) continue;  // nothing to play (lead-in, empty section)
        p.firstBar = tl.barAt(p.start + 1e-6);
        p.lastBar = std::max(p.firstBar, tl.barAt(p.end - 1e-6));
        out.push_back(std::move(p));
    }
    return out;
}

std::vector<int> accuracy(const SongTimeline& tl, const std::vector<Phrase>& phrases, const std::vector<EventResult>& results) {
    std::vector<int> acc(phrases.size(), -1);
    for (size_t k = 0; k < phrases.size(); ++k) {
        int hit = 0, judged = 0;
        for (size_t i = 0; i < tl.events.size() && i < results.size(); ++i) {
            const auto& e = tl.events[i];
            if (!e.judged || e.time < phrases[k].start || e.time >= phrases[k].end) continue;
            const Judge j = results[i].judge;
            if (j == Judge::Pending) continue;
            ++judged;
            if (j == Judge::Perfect || j == Judge::Good || j == Judge::Ok) ++hit;
        }
        if (judged) acc[k] = (int)(100.0 * hit / judged + 0.5);
    }
    return acc;
}

int weakest(const std::vector<int>& acc) {
    int best = -1;
    for (int i = 0; i < (int)acc.size(); ++i)
        if (acc[i] >= 0 && (best < 0 || acc[i] < acc[best])) best = i;
    return best;
}

int passAccuracy(const PracticeStats& st) {
    const int n = std::max(st.total, st.judged);
    return n ? (int)(100.0 * st.hits() / n + 0.5) : 0;
}

void Trainer::start(int phrase, const Config& cfg) {
    cfg_ = cfg;
    cfg_.targetPct = std::clamp(cfg_.targetPct, 25, 150);
    cfg_.startPct = std::clamp(cfg_.startPct, 25, cfg_.targetPct);
    cfg_.stepPct = std::max(1, cfg_.stepPct);
    cfg_.cleanLoops = std::max(1, cfg_.cleanLoops);
    phrase_ = phrase;
    speed_ = cfg_.startPct;
    clean_ = 0;
    loops_.clear();
}

Trainer::Outcome Trainer::onLoop(int accPct) {
    const bool clean = accPct >= cfg_.goalPct;
    loops_.push_back({speed_, accPct, clean});
    if (!clean) {
        clean_ = 0;
        return Outcome::Again;
    }
    if (++clean_ < cfg_.cleanLoops) return Outcome::Clean;
    clean_ = 0;
    if (speed_ >= cfg_.targetPct) return Outcome::Done;
    speed_ = std::min(cfg_.targetPct, speed_ + cfg_.stepPct);
    return Outcome::SpeedUp;
}

}  // namespace gs::phrase
