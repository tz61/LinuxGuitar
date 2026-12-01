// Phrase trainer: the menu next to the transport, the side panel while it runs, the banner over the lane, and the
// per-phrase bookkeeping (best scores, speed changes after each loop).
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "common/I18n.h"
#include "ui/App.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

namespace gs {

using namespace ui;

namespace {

ImU32 accColor(int acc) {
    if (acc < 0) return P.textDim;
    return acc >= 90 ? P.green : acc >= 70 ? P.yellow : P.red;
}

}  // namespace

std::string App::phraseLabel(int i) const {
    if (i < 0 || i >= (int)phrases_.size()) return "";
    const auto& ph = phrases_[i];
    if (!ph.name.empty()) return loc(ph.name);
    char b[48];
    if (ph.firstBar == ph.lastBar) std::snprintf(b, sizeof b, tr("Bar %d"), ph.firstBar + 1);
    else std::snprintf(b, sizeof b, tr("Bars %d-%d"), ph.firstBar + 1, ph.lastBar + 1);
    return b;
}

void App::refreshPhrases() {
    auto tl = practice_.timeline();
    if (tl.get() == phrasesTl_) return;
    const bool sameSong = tl && tl->song.get() == phrasesSong_;
    phrasesTl_ = tl.get();
    phrasesSong_ = tl ? tl->song.get() : nullptr;
    const size_t oldCount = phrases_.size();
    phrases_ = tl ? phrase::build(*tl) : std::vector<phrase::Phrase>{};
    phraseBest_ = library_.phraseBest(songPath_, phrases_.size());
    if (!sameSong) {
        lastPhraseAcc_.clear();
        phrasePick_ = 0;
    }
    // The timeline is rebuilt for the same song when the ending setting changes: the phrases stay the same
    if (trainerOn_ && !(sameSong && phrases_.size() == oldCount)) {
        trainerOn_ = false;
        practice_.audio().loopOn = false;
        settings_.speed = trainerPrevSpeed_;
    }
}

void App::laneBanner(const std::string& text, ImU32 col) {
    bannerText_ = text;
    bannerCol_ = col;
    bannerAt_ = ImGui::GetTime();
}

void App::startTrainer(int i) {
    refreshPhrases();
    if (i < 0 || i >= (int)phrases_.size()) return;
    if (!trainerOn_) trainerPrevSpeed_ = settings_.speed;
    phrase::Config cfg{settings_.phraseStart, settings_.phraseTarget, settings_.phraseStep, settings_.phraseGoal, settings_.phraseClean};
    trainer_.start(i, cfg);
    trainerOn_ = true;
    phrasePick_ = i;
    settings_.speed = trainer_.speedPct() / 100.f;
    PracticeAudio& pa = practice_.audio();
    practice_.stop();
    pa.loopA.store(phrases_[i].start);
    pa.loopB.store(phrases_[i].end);
    pa.loopOn = true;
    syncPractice();
    trainerLastPass_ = practice_.passNumber();
    practice_.play();
    char b[160];
    std::snprintf(b, sizeof b, tr("%s at %d%%"), phraseLabel(i).c_str(), trainer_.speedPct());
    laneBanner(b, P.accent);
}

void App::stopTrainer() {
    if (!trainerOn_) return;
    trainerOn_ = false;
    practice_.stop();
    practice_.audio().loopOn = false;
    settings_.speed = trainerPrevSpeed_;
}

void App::stepTrainer() {
    if (!trainerOn_) return;
    PracticeAudio& pa = practice_.audio();
    if (!pa.loopOn.load()) {  // the loop was cleared (or replaced by hand)
        trainerOn_ = false;
        settings_.speed = trainerPrevSpeed_;
        return;
    }
    for (const PassSummary& ps : practice_.passes()) {
        if (ps.pass <= trainerLastPass_) continue;
        trainerLastPass_ = ps.pass;
        const int acc = phrase::passAccuracy(ps.stats);
        const int was = trainer_.speedPct();
        char b[160];
        switch (trainer_.onLoop(acc)) {
            case phrase::Trainer::Outcome::Again:
                std::snprintf(b, sizeof b, tr("%d%%, goal %d%%. Again!"), acc, trainer_.config().goalPct);
                laneBanner(b, P.yellow);
                break;
            case phrase::Trainer::Outcome::Clean:
                std::snprintf(b, sizeof b, tr("Clean loop! %d of %d"), trainer_.cleanInRow(), trainer_.config().cleanLoops);
                laneBanner(b, P.green);
                break;
            case phrase::Trainer::Outcome::SpeedUp:
                std::snprintf(b, sizeof b, tr("Clean loop! %d%% \xe2\x86\x92 %d%%"), was, trainer_.speedPct());
                laneBanner(b, P.green);
                settings_.speed = trainer_.speedPct() / 100.f;
                break;
            case phrase::Trainer::Outcome::Done:
                std::snprintf(b, sizeof b, tr("Nailed it at %d%%!"), trainer_.speedPct());
                laneBanner(b, P.accent);
                break;
        }
        // Loops at full speed count toward the phrase's best
        const int ph = trainer_.phrase();
        if (ps.speed >= 0.999f && !ps.wait && ph >= 0 && ph < (int)phrases_.size()) {
            std::vector<int> acc1(phrases_.size(), -1);
            acc1[ph] = acc;
            library_.recordPhrases(songPath_, acc1);
            phraseBest_ = library_.phraseBest(songPath_, phrases_.size());
        }
    }
}

// Flat | 3D switch and the phrase trainer button, at the end of the transport's status line
void App::drawPhraseTrainerMenu() {
    const float s = S();
    const float segW = TextWidth(tr("Flat")) + TextWidth(tr("3D")) + 4 * ImGui::GetStyle().FramePadding.x;
    const float trW = TextWidth(tr("Phrase trainer")) + 2 * ImGui::GetStyle().FramePadding.x;
    SameLineIfFits(segW + trW + 24 * s);
    auto segButton = [&](const char* label, bool on) {
        if (on) {
            ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(200, 128, 40, 255));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(220, 145, 55, 255));
            ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(20, 20, 22, 255));
        }
        const bool r = ImGui::Button(label);
        if (on) ImGui::PopStyleColor(3);
        return r;
    };
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, ImGui::GetStyle().ItemSpacing.y));
    if (segButton(tr("Flat"), !settings_.lane3d)) settings_.lane3d = false;
    ImGui::SameLine();
    if (segButton(tr("3D"), settings_.lane3d)) settings_.lane3d = true;
    ImGui::PopStyleVar();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Note lane view: flat, or 3D with notes coming toward you"));
    ImGui::SameLine(0, 10 * s);
    refreshPhrases();
    ImGui::BeginDisabled(phrases_.empty());
    if (segButton(tr("Phrase trainer"), trainerOn_)) {
        if (!trainerOn_) {
            int w = phrase::weakest(lastPhraseAcc_);
            if (w < 0) w = phrase::weakest(phraseBest_);
            if (w >= 0) phrasePick_ = w;
        }
        ImGui::OpenPopup("phrase_menu");
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", tr("Loop one phrase and speed up each time you play it cleanly"));
    if (!ImGui::BeginPopup("phrase_menu")) return;
    SectionTitle(tr("Phrase trainer"));
    ImGui::TextDisabled("%s", tr("Pick a phrase (colour = your best at full speed)"));
    phrasePick_ = std::clamp(phrasePick_, 0, std::max(0, (int)phrases_.size() - 1));
    ImGui::BeginChild("##phrases", ImVec2(320 * s, std::min(260.f * s, (phrases_.size() + 0.5f) * ImGui::GetFrameHeightWithSpacing())),
                      ImGuiChildFlags_Borders);
    for (int i = 0; i < (int)phrases_.size(); ++i) {
        ImGui::PushID(i);
        const int best = i < (int)phraseBest_.size() ? phraseBest_[i] : -1;
        if (ImGui::Selectable(phraseLabel(i).c_str(), phrasePick_ == i)) phrasePick_ = i;
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
            startTrainer(i);
            ImGui::CloseCurrentPopup();
        }
        char b[16];
        if (best >= 0) std::snprintf(b, sizeof b, "%d%%", best);
        else std::snprintf(b, sizeof b, "-");
        ImGui::SameLine(320 * s - TextWidth(b) - 24 * s);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(accColor(best)), "%s", b);
        ImGui::PopID();
    }
    ImGui::EndChild();
    const float sw = 200 * s;
    ImGui::SetNextItemWidth(sw);
    ImGui::SliderInt(tr("Start speed"), &settings_.phraseStart, 25, 150, "%d%%");
    ImGui::SetNextItemWidth(sw);
    ImGui::SliderInt(tr("Target speed"), &settings_.phraseTarget, 25, 150, "%d%%");
    ImGui::SetNextItemWidth(sw);
    ImGui::SliderInt(tr("Speed up by"), &settings_.phraseStep, 1, 25, "+%d%%");
    ImGui::SetNextItemWidth(sw);
    ImGui::SliderInt(tr("Goal per loop"), &settings_.phraseGoal, 50, 100, "%d%%");
    ImGui::SetNextItemWidth(sw);
    ImGui::SliderInt(tr("Clean loops to speed up"), &settings_.phraseClean, 1, 5);
    settings_.phraseStart = std::min(settings_.phraseStart, settings_.phraseTarget);
    ImGui::Separator();
    if (ImGui::Button(trainerOn_ ? tr("Restart with this phrase") : tr("Start"), ImVec2(200 * s, 0))) {
        startTrainer(phrasePick_);
        ImGui::CloseCurrentPopup();
    }
    if (trainerOn_) {
        ImGui::SameLine();
        if (ImGui::Button(tr("Stop trainer"))) {
            stopTrainer();
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndPopup();
}

// Takes the place of the next-note panel while the trainer runs
void App::drawTrainerPanel(ImVec2 size) {
    const float s = S();
    ImGui::BeginChild("##trainer", size, ImGuiChildFlags_Borders);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float w = ImGui::GetContentRegionAvail().x;
    const int ph = trainer_.phrase();
    const phrase::Config& cfg = trainer_.config();
    ImGui::PushFont(boldFont(), ImGui::GetStyle().FontSizeBase * 1.1f);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(P.accent), "%s", tr("Phrase trainer"));
    ImGui::PopFont();
    ImGui::SameLine();
    ImGui::TextUnformatted(phraseLabel(ph).c_str());
    auto row = [&](const char* k, const char* v) {
        ImGui::TextDisabled("%s", k);
        ImGui::SameLine(w * 0.55f);
        ImGui::TextUnformatted(v);
    };
    char b[96];
    std::snprintf(b, sizeof b, "%d%%", trainer_.speedPct());
    row(tr("Speed now"), b);
    std::snprintf(b, sizeof b, "%d%% \xe2\x86\x92 %d%%", cfg.startPct, cfg.targetPct);
    row(tr("Start \xe2\x86\x92 target"), b);
    std::snprintf(b, sizeof b, tr("+%d%% after %d clean"), cfg.stepPct, cfg.cleanLoops);
    row(tr("Speed up by"), b);
    std::snprintf(b, sizeof b, "%d%%", cfg.goalPct);
    row(tr("Goal per loop"), b);
    // This loop so far
    const int total = std::max(stats_.total, 1);
    const float acc = (float)stats_.hits() / total;
    ImGui::TextDisabled("%s", tr("This loop"));
    std::snprintf(b, sizeof b, tr("%d / %d notes"), stats_.hits(), stats_.total);
    ImGui::SameLine(w - TextWidth(b));
    ImGui::TextUnformatted(b);
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float h = 9 * s;
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), P.panel2, h * 0.5f);
        dl->AddRectFilled(p, ImVec2(p.x + w * std::clamp(acc, 0.f, 1.f), p.y + h), acc * 100 >= cfg.goalPct ? P.green : P.accent, h * 0.5f);
        const float gx = p.x + w * cfg.goalPct / 100.f;
        dl->AddRectFilled(ImVec2(gx - 1, p.y - 3 * s), ImVec2(gx + 1, p.y + h + 3 * s), P.text);
        ImGui::Dummy(ImVec2(w, h + 4 * s));
    }
    // Earlier loops, newest last
    const auto& loops = trainer_.loops();
    if (!loops.empty()) {
        ImGui::TextDisabled("%s", tr("Loops"));
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        float x = p0.x;
        const float chipH = ImGui::GetFontSize() + 4 * s;
        int first = (int)loops.size();
        float used = 0;
        while (first > 0) {  // as many as fit on one line
            const auto& L = loops[first - 1];
            std::snprintf(b, sizeof b, L.clean ? "%d%% \xe2\x9c\x93" : "%d%% %d%%", L.speedPct, L.accPct);
            const float cw = TextWidth(b) + 10 * s;
            if (used + cw > w) break;
            used += cw + 4 * s;
            --first;
        }
        for (int i = first; i < (int)loops.size(); ++i) {
            const auto& L = loops[i];
            std::snprintf(b, sizeof b, L.clean ? "%d%% \xe2\x9c\x93" : "%d%% %d%%", L.speedPct, L.accPct);
            const float cw = TextWidth(b) + 10 * s;
            const ImU32 c = L.clean ? P.green : P.red;
            dl->AddRectFilled(ImVec2(x, p0.y), ImVec2(x + cw, p0.y + chipH), withAlpha(c, 0.22f), 4 * s);
            dl->AddText(ImVec2(x + 5 * s, p0.y + 2 * s), c, b);
            x += cw + 4 * s;
        }
        ImGui::Dummy(ImVec2(w, chipH + 2 * s));
    }
    ImGui::Spacing();
    ImGui::BeginDisabled(ph <= 0);
    if (ImGui::Button("\xe2\x97\x80")) startTrainer(ph - 1);  // previous phrase
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr("Previous phrase"));
    ImGui::SameLine();
    ImGui::BeginDisabled(ph + 1 >= (int)phrases_.size());
    if (ImGui::Button("\xe2\x96\xb6")) startTrainer(ph + 1);  // next phrase
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr("Next phrase"));
    ImGui::SameLine();
    if (ImGui::Button(tr("Stop trainer"))) stopTrainer();
    ImGui::EndChild();
}

// Short message over the lane ("Clean loop! 60% -> 70%"): pops in, holds, fades
void App::drawLaneBanner(ImDrawList* dl, ImVec2 p, ImVec2 q) {
    const double age = ImGui::GetTime() - bannerAt_;
    if (bannerText_.empty() || age > 1.8 || age < 0) return;
    const float s = S();
    const float a = age < 0.15 ? (float)(age / 0.15) : age > 1.3 ? (float)((1.8 - age) / 0.5) : 1.f;
    const float pop = 1.f + 0.18f * std::max(0.f, 1.f - (float)age / 0.2f);
    const float fs = ImGui::GetStyle().FontSizeBase * 1.6f * pop;
    ImFont* f = boldFont();
    const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0, bannerText_.c_str());
    const ImVec2 c((p.x + q.x) * 0.5f, p.y + (q.y - p.y) * 0.4f);
    const ImVec2 pad(22 * s, 12 * s);
    const ImVec2 a0(c.x - ts.x * 0.5f - pad.x, c.y - ts.y * 0.5f - pad.y), a1(c.x + ts.x * 0.5f + pad.x, c.y + ts.y * 0.5f + pad.y);
    dl->AddRectFilled(a0, a1, IM_COL32(16, 18, 22, (int)(215 * a)), 10 * s);
    dl->AddRect(a0, a1, withAlpha(bannerCol_, a), 10 * s, 0, 2 * s);
    dl->AddText(f, fs, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), withAlpha(bannerCol_, a), bannerText_.c_str());
}

}  // namespace gs
