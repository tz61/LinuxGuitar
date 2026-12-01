// Strum page: timing trainer (scrolling timeline), results and "line up timing".
#include <algorithm>
#include <cmath>
#include <cstdio>

#include <imgui_internal.h>  // PushItemFlag

#include "common/I18n.h"
#include "ui/App.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

namespace gs {

using namespace ui;
using strum::Dir;
using strum::Verdict;

namespace {
ImVec4 vec(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

bool bigButton(const char* label, ImU32 col, float w) {
    const float s = S();
    ImGui::PushStyleColor(ImGuiCol_Button, vec(withAlpha(col, 0.85f)));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, vec(col));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, vec(col));
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(16, 20, 14, 255));
    ImGui::PushFont(boldFont(), 0.f);
    const bool r = ImGui::Button(label, ImVec2(w * s, 40 * s));
    ImGui::PopFont();
    ImGui::PopStyleColor(4);
    return r;
}

void centered(const char* text, ImU32 col, float size = 1.f, bool bold = false) {
    ImGui::PushFont(bold ? boldFont() : nullptr, ImGui::GetStyle().FontSizeBase * size);
    const float avail = ImGui::GetContentRegionAvail().x;
    const float w = std::min(avail, ImGui::CalcTextSize(text).x);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - w) * 0.5f);
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextColored(vec(col), "%s", text);
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
}

void drawText(ImDrawList* dl, float x, float y, float size, ImU32 col, const char* t) {
    ImFont* f = boldFont();
    const ImVec2 ts = f->CalcTextSizeA(size, 1e9f, 0.f, t);
    dl->AddText(f, size, ImVec2(x - ts.x * 0.5f, y - ts.y * 0.5f), col, t);
}

void drawArrow(ImDrawList* dl, float x, float y, Dir d, ImU32 col, float s) {
    const float k = d == Dir::Down ? s : -s;
    const ImVec2 tip(x, y + 27 * k);
    const ImVec2 head[3] = {ImVec2(x - 12 * s, y + 14 * k), tip, ImVec2(x + 12 * s, y + 14 * k)};
    dl->AddLine(ImVec2(x, y - 27 * k), ImVec2(x, y + 24 * k), col, 5 * s);
    dl->AddPolyline(head, 3, col, 0, 5 * s);
}

void key(const char* label, ImU32 col) {
    const float s = S();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + 6 * s, p.y + ImGui::GetTextLineHeight() * 0.5f), 5.5f * s, col);
    ImGui::Dummy(ImVec2(13 * s, 1));
    ImGui::SameLine(0, 4 * s);
    ImGui::TextUnformatted(label);
}
}  // namespace

// ------------------------------------------------------------------ logic

void App::beginStrum(bool lineUp) {
    autoPlayAt_ = -1;
    practice_.pause();
    practice_.audio().freeMetronome = false;
    const int bpm = lineUp ? strum::kLineUpBpm : settings_.strumTempo[settings_.strumPattern];
    strumRun_ = strum::Run(settings_.strumPattern, bpm);
    strumLineUp_ = lineUp;
    lineUpStrums_.clear();
    lineUpState_ = 0;
    strumFilter_.reset();
    strumOnsets_.skip(strumOnsets_.readAvailable());
    uint8_t mask = 0;
    for (int i = 0; i < strum::kSlots; ++i)
        if (lineUp ? i % 2 == 0 : strum::patternDir(settings_.strumPattern, i) != Dir::None) mask |= (uint8_t)(1 << i);
    const int beats = strum::kCountIn + (lineUp ? strum::kLineUpClicks : strum::kBars * 4);
    strumId_ = practice_.audio().strumClicks().start(bpm, beats, mask);
    strumView_ = lineUp ? StrumView::LineUp : StrumView::Timeline;
}

void App::stopStrum() {
    if (strumId_) practice_.audio().strumClicks().stop();
    strumId_ = 0;
}

double App::strumHeard() {
    uint64_t start = 0;
    PracticeAudio& pa = practice_.audio();
    if (!strumId_ || !pa.strumClicks().started(strumId_, start)) return -1.0;
    return ((double)pa.frameClock() - (double)start - engine_.outputLatencyFrames()) / engine_.sampleRate();
}

void App::stepStrum() {
    if (strumId_ && tab_ != Tab::Strum) stopStrum();
    if (!strumId_) {
        strumOnsets_.skip(strumOnsets_.readAvailable());
        return;
    }
    PracticeAudio& pa = practice_.audio();
    pa.freeMetronome = false;  // one click at a time
    uint64_t start = 0;
    if (!pa.strumClicks().started(strumId_, start)) return;
    const double fs = engine_.sampleRate();
    // Same correction as practice scoring: output latency + ~1 ms AD/DA + the user's calibration. Line up timing
    // measures that calibration, so it leaves it out.
    const double offset = strumLineUp_ ? 0.0 : settings_.latencyOffsetMs / 1000.0;
    uint64_t f;
    while (strumOnsets_.pop(f)) {
        const double t = ((double)f - (double)start - engine_.outputLatencyFrames()) / fs - 0.001 - offset;
        if (!strumFilter_.accept(t)) continue;
        if (strumLineUp_) lineUpStrums_.push_back(t);
        else strumRun_.addStrum(t);
    }
    // Strums are detected a little after they happen (analysis, calibration offset): judge with that margin
    const double judged = strumHeard() - 0.08 - std::max(0.0, offset);
    if (strumLineUp_) {
        const double beat = strum::beatLen(strum::kLineUpBpm);
        if (judged < (strum::kCountIn + strum::kLineUpClicks - 1 + 0.4) * beat) return;
        std::vector<double> clicks;
        for (int i = 0; i < strum::kLineUpClicks; ++i) clicks.push_back((strum::kCountIn + i) * beat);
        double d = 0;
        lineUpState_ = strum::measureDelay(clicks, lineUpStrums_, d) ? 1 : 2;
        lineUpMs_ = (float)std::clamp(std::round(d * 1000.0), -100.0, 300.0);  // the range of the setting
        stopStrum();
    } else if (judged > strumRun_.end() + 0.3) {
        const int p = strumRun_.pattern();
        strumResult_ = strumRun_.summary(1e18);
        if (strumResult_.clean()) settings_.strumBest[p] = std::max(settings_.strumBest[p], strumRun_.bpm());
        settings_.strumTempo[p] = strumResult_.nextBpm;
        settings_.save(configDir() + "/settings.ini");
        stopStrum();
        strumView_ = StrumView::Results;
    }
}

void App::setLineUp(float ms) {
    settings_.latencyPrevMs = settings_.latencyOffsetMs;
    settings_.latencyOffsetMs = ms;
    settings_.save(configDir() + "/settings.ini");
    char b[96];
    std::snprintf(b, sizeof b, tr("Timing correction is now %+.0f ms"), ms);
    toast(b);
}

void App::strumKeys() {
    if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) return;
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
        if (strumActive()) stopStrum();
        else beginStrum(strumView_ == StrumView::LineUp);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        if (strumActive()) stopStrum();
        else strumView_ = StrumView::Timeline;
    }
    if (!strumActive() && strumView_ == StrumView::Timeline) {
        int& bpm = settings_.strumTempo[settings_.strumPattern];
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) bpm = std::min(strum::kMaxBpm, bpm + strum::kStepBpm);
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) bpm = std::max(strum::kMinBpm, bpm - strum::kStepBpm);
    }
}

// ------------------------------------------------------------------ drawing

void App::drawStrumTimeline(ImVec2 size, double heard) {
    const float s = S();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + size.x, p.y + size.y);
    ImGui::Dummy(size);
    dl->AddRectFilled(p, q, IM_COL32(22, 24, 28, 255), 6 * s);
    dl->PushClipRect(p, q, true);
    const bool run = strumActive();
    const float lineX = p.x + std::min(260 * s, size.x * 0.3f), eighth = 72 * s;
    const float arrowY = p.y + size.y * 0.33f, countY = p.y + size.y * 0.62f, dotY = p.y + size.y * 0.82f;
    const strum::Run idle(settings_.strumPattern, settings_.strumTempo[settings_.strumPattern]);
    const strum::Run& r = run ? strumRun_ : idle;
    const double beat = strum::beatLen(r.bpm());
    const double pps = eighth / (beat / 2);
    const double now = run ? heard : r.firstBeat() - beat / 2;  // at rest: the pattern starts one eighth after the line
    const double judged = now - 0.08 - std::max(0.f, settings_.latencyOffsetMs) / 1000.0;
    auto X = [&](double t) { return lineX + (float)((t - now) * pps); };
    const ImU32 gray = IM_COL32(106, 112, 122, 255);

    dl->AddLine(ImVec2(p.x, dotY), ImVec2(q.x, dotY), P.grid);
    if (run)
        for (int k = 0; k < strum::kCountIn; ++k) {
            char b[4];
            std::snprintf(b, sizeof b, "%d", k + 1);
            drawText(dl, X(k * beat), arrowY, 42 * s, k * beat < now ? gray : P.text, b);
        }
    for (size_t i = 0; i < r.slots().size(); ++i) {
        const strum::Slot& sl = r.slots()[i];
        const float x = X(sl.time);
        if (x < p.x - 60 * s || x > q.x + 60 * s) continue;
        if (i % 8 == 0) dl->AddLine(ImVec2(x - eighth / 2, p.y + 16 * s), ImVec2(x - eighth / 2, q.y - 16 * s), P.grid);
        char c[4] = "&";
        if (i % 2 == 0) std::snprintf(c, sizeof c, "%d", (int)(i % 8) / 2 + 1);
        drawText(dl, x, countY, (i % 2 ? 15 : 18) * s, P.textDim, c);
        if (sl.dir == Dir::None) continue;
        const ImU32 col = sl.dir == Dir::Down ? P.cyan : IM_COL32(181, 138, 245, 255);
        drawArrow(dl, x, arrowY, sl.dir, run && sl.time < now ? lerpColor(IM_COL32(22, 24, 28, 255), col, 0.4f) : col, s);
        if (sl.heard) dl->AddCircleFilled(ImVec2(X(sl.played), dotY), 9 * s, r.verdict(sl) == Verdict::OnTime ? P.green : P.accent);
        else if (run && sl.time + r.window() < judged) dl->AddCircle(ImVec2(x, dotY), 8 * s, gray, 0, 2.5f * s);
    }
    dl->AddRectFilled(ImVec2(lineX - 2 * s, p.y), ImVec2(lineX + 2 * s, q.y), IM_COL32_WHITE);
    dl->PopClipRect();
}

void App::drawStrumResults() {
    const float s = S();
    const strum::Summary& r = strumResult_;
    const int p = strumRun_.pattern();
    char b[200];
    ImGui::Dummy(ImVec2(1, std::max(8 * s, (ImGui::GetContentRegionAvail().y - 400 * s) * 0.4f)));
    centered(tr("Run finished"), P.textDim);
    std::snprintf(b, sizeof b, "%d%%", r.percent);
    centered(b, r.percent >= 85 ? P.green : r.percent >= 60 ? P.text : P.accent, 3.6f, true);
    std::snprintf(b, sizeof b, tr("on the beat \xc2\xb7 %s at %d BPM"), strum::patternName(p), strumRun_.bpm());
    centered(b, P.textDim);
    ImGui::Dummy(ImVec2(1, 8 * s));
    const char* names[4] = {tr("on time"), tr("early"), tr("late"), tr("missed")};
    const int nums[4] = {r.onTime, r.early, r.late, r.missed};
    const ImU32 cols[4] = {P.green, P.accent, P.accent, P.text};
    const float gap = 10 * s, total = std::min(ImGui::GetContentRegionAvail().x, 620 * s), w = (total - 3 * gap) / 4, h = 78 * s;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - total) * 0.5f);
    const ImVec2 o = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int i = 0; i < 4; ++i) {
        const float x = o.x + i * (w + gap);
        dl->AddRectFilled(ImVec2(x, o.y), ImVec2(x + w, o.y + h), P.panel, 6 * s);
        std::snprintf(b, sizeof b, "%d", nums[i]);
        drawText(dl, x + w / 2, o.y + 28 * s, 30 * s, cols[i], b);
        drawText(dl, x + w / 2, o.y + 60 * s, 16 * s, P.textDim, names[i]);
    }
    ImGui::Dummy(ImVec2(total, h + 8 * s));
    centered(tr(r.tip), P.text);
    const bool up = r.nextBpm > strumRun_.bpm(), down = r.nextBpm < strumRun_.bpm();
    std::snprintf(b, sizeof b,
                  up ? tr("Good run: next run at %d BPM") : down ? tr("Slowing down a little: next run at %d BPM") : tr("Same tempo again: %d BPM"),
                  r.nextBpm);
    centered(b, up ? P.green : down ? P.accent : P.text, 1.15f, true);
    if (settings_.strumBest[p]) {
        std::snprintf(b, sizeof b, tr("Best clean run on this pattern: %d BPM"), settings_.strumBest[p]);
        centered(b, P.textDim);
    } else {
        centered(tr("No clean run on this pattern yet (85% or more, at most 1 missed)"), P.textDim);
    }
    ImGui::Dummy(ImVec2(1, 14 * s));
    const float bw = 340 * s;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.f, (ImGui::GetContentRegionAvail().x - bw) * 0.5f));
    if (ImGui::Button(tr("Change pattern"), ImVec2(165 * s, 40 * s))) strumView_ = StrumView::Timeline;
    ImGui::SameLine(0, 10 * s);
    if (bigButton(tr("Go again"), P.green, 165)) beginStrum(false);
}

void App::drawStrumLineUp(double heard) {
    const float s = S();
    const bool run = strumActive();
    const double beat = strum::beatLen(strum::kLineUpBpm);
    char b[200];
    SectionTitle(tr("Line up timing"));
    ImGui::TextWrapped("%s", tr("Press Start, wait for the 4 count-in clicks, then strum down on every click (16 clicks). You only need to do this once for each audio setup."));
    ImGui::Dummy(ImVec2(1, 20 * s));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float step = 44 * s;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.f, (ImGui::GetContentRegionAvail().x - 8 * step) * 0.5f));
    const ImVec2 o = ImGui::GetCursorScreenPos();
    int heardN = 0;
    for (int i = 0; i < strum::kLineUpClicks; ++i) {
        const double t = (strum::kCountIn + i) * beat;
        bool hit = false;
        for (double x : lineUpStrums_) hit = hit || std::fabs(x - t) < beat / 3;
        heardN += hit;
        const ImVec2 c(o.x + (i % 8 + 0.5f) * step, o.y + (i / 8 + 0.5f) * step);
        if (hit) dl->AddCircleFilled(c, 14 * s, P.green);
        else dl->AddCircle(c, 14 * s, run && std::fabs(heard - t) < beat / 4 ? P.text : P.border, 0, 2.5f * s);
    }
    ImGui::Dummy(ImVec2(8 * step, 2 * step + 12 * s));
    std::snprintf(b, sizeof b, tr("Strums heard: %d / %d"), heardN, strum::kLineUpClicks);
    centered(b, P.text);
    if (run && heard < strum::kCountIn * beat) {
        std::snprintf(b, sizeof b, tr("Count-in: %d of 4"), std::clamp((int)std::floor(heard / beat) + 1, 1, 4));
        centered(heard < 0 ? tr("Get ready...") : b, P.textDim);
    } else if (lineUpState_ == 1 && lineUpMs_ < -20.f && !engine_.pulseOutput()) {
        // A wired setup can only make strums arrive late, so this is how the player played, not a delay to correct
        std::snprintf(b, sizeof b,
                      tr("You strummed about %.0f ms ahead of the click. A delay in your setup cannot cause that, so saving it is not recommended. Wait for the click and try again."),
                      std::fabs(lineUpMs_));
        centered(b, P.accent);
    } else if (lineUpState_ == 1) {
        std::snprintf(b, sizeof b,
                      lineUpMs_ >= 0 ? tr("Your strums arrive %.0f ms late. Press Save to correct for it.")
                                     : tr("Your strums arrive %.0f ms early. Press Save to correct for it."),
                      std::fabs(lineUpMs_));
        centered(b, P.green);
    } else if (lineUpState_ == 2) {
        centered(tr("Not enough strums heard to measure. Strum a little firmer and try again."), P.accent);
    } else {
        centered(tr("This also changes the scoring on the Practice page."), P.textDim);
    }
    std::snprintf(b, sizeof b, tr("Current setting: %+.0f ms"), settings_.latencyOffsetMs);
    centered(b, P.textDim);
    ImGui::Dummy(ImVec2(1, 20 * s));
    if (ImGui::Button(tr("Back"), ImVec2(110 * s, 40 * s))) {
        stopStrum();
        strumView_ = StrumView::Timeline;
    }
    ImGui::SameLine(0, 10 * s);
    if (bigButton(run ? tr("Stop") : lineUpState_ ? tr("Try again") : tr("Start"), run ? P.red : P.green, 130)) {
        if (run) stopStrum();
        else beginStrum(true);
    }
    ImGui::SameLine(0, 10 * s);
    ImGui::BeginDisabled(run || lineUpState_ != 1);
    if (ImGui::Button(tr("Save"), ImVec2(110 * s, 40 * s))) {
        setLineUp(lineUpMs_);
        lineUpState_ = 0;
        strumView_ = StrumView::Timeline;
    }
    ImGui::EndDisabled();
    // Undo: swaps with the value before the last change, so it can be redone too
    const float cur = settings_.latencyOffsetMs, prev = settings_.latencyPrevMs;
    ImGui::Dummy(ImVec2(1, 6 * s));
    ImGui::BeginDisabled(run || std::fabs(cur - prev) < 0.5f);
    std::snprintf(b, sizeof b, tr("Revert to %+.0f ms"), prev);
    if (ImGui::Button((std::string(b) + "###revert").c_str(), ImVec2(0, 40 * s))) setLineUp(prev);
    ImGui::EndDisabled();
    ImGui::SameLine(0, 10 * s);
    ImGui::BeginDisabled(run || std::fabs(cur) < 0.5f);
    if (ImGui::Button(tr("Reset to 0 ms"), ImVec2(0, 40 * s))) setLineUp(0.f);
    ImGui::EndDisabled();
}

void App::drawStrum() {
    const float s = S();
    // Space is this page's start/stop key: it must not also press the last clicked button
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    const double heard = strumHeard();
    if (strumView_ == StrumView::Results) {
        drawStrumResults();
        ImGui::PopItemFlag();
        return;
    }
    if (strumView_ == StrumView::LineUp) {
        drawStrumLineUp(heard);
        ImGui::PopItemFlag();
        return;
    }
    const bool run = strumActive();
    int& bpm = settings_.strumTempo[settings_.strumPattern];
    char b[128];

    SectionTitle(tr("Strum"));
    ImGui::BeginDisabled(run);
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", tr("Pattern"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(240 * s);
    if (ImGui::BeginCombo("##strumpat", strum::patternName(settings_.strumPattern))) {
        for (int i = 0; i < strum::kPatterns; ++i)
            if (ImGui::Selectable(strum::patternName(i), i == settings_.strumPattern)) settings_.strumPattern = i;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Line up timing"))) {
        strumView_ = StrumView::LineUp;
        lineUpState_ = 0;
        lineUpStrums_.clear();
    }
    ImGui::EndDisabled();
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextDisabled("%s", tr("Arrows slide left. Strum when an arrow reaches the white line. Dots show when you actually strummed."));
    ImGui::PopTextWrapPos();

    const float below = 112 * s;
    drawStrumTimeline(ImVec2(ImGui::GetContentRegionAvail().x, std::clamp(ImGui::GetContentRegionAvail().y - below, 190 * s, 420 * s)), heard);

    key(tr("down"), P.cyan);
    ImGui::SameLine(0, 16 * s);
    key(tr("up"), IM_COL32(181, 138, 245, 255));
    ImGui::SameLine(0, 30 * s);
    key(tr("on time"), P.green);
    ImGui::SameLine(0, 16 * s);
    key(tr("early / late"), P.accent);
    ImGui::SameLine(0, 16 * s);
    key(tr("missed"), IM_COL32(106, 112, 122, 255));
    if (run) {
        const strum::Summary sum = strumRun_.summary(heard - 0.08 - std::max(0.f, settings_.latencyOffsetMs) / 1000.0);
        if (sum.scored()) {
            std::snprintf(b, sizeof b, "%d%%", sum.percent);
            ImFont* f = boldFont();
            const float fsz = 30 * s;
            const char* lab = tr("on the beat");
            const ImVec2 wp = ImGui::GetWindowPos();
            const float right = wp.x + ImGui::GetWindowWidth() - 14 * s - TextWidth(lab);
            const float y = ImGui::GetItemRectMin().y;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddText(ImVec2(right, y), P.textDim, lab);
            dl->AddText(f, fsz, ImVec2(right - 10 * s - f->CalcTextSizeA(fsz, 1e9f, 0, b).x, y - 8 * s), P.green, b);
        }
    }
    ImGui::Dummy(ImVec2(1, 4 * s));

    ImGui::BeginDisabled(run);
    if (ImGui::Button("-##bpm", ImVec2(40 * s, 40 * s))) bpm = std::max(strum::kMinBpm, bpm - strum::kStepBpm);
    ImGui::SameLine();
    std::snprintf(b, sizeof b, "%d BPM", run ? strumRun_.bpm() : bpm);
    ImGui::PushFont(boldFont(), ImGui::GetStyle().FontSizeBase * 1.25f);
    const float y0 = ImGui::GetCursorPosY();
    ImGui::SetCursorPosY(y0 + (40 * s - ImGui::GetTextLineHeight()) * 0.5f);
    const float x0 = ImGui::GetCursorPosX();
    ImGui::TextUnformatted(b);
    ImGui::PopFont();
    ImGui::SetCursorPos(ImVec2(x0 + 108 * s, y0));
    if (ImGui::Button("+##bpm", ImVec2(40 * s, 40 * s))) bpm = std::min(strum::kMaxBpm, bpm + strum::kStepBpm);
    ImGui::EndDisabled();
    ImGui::SameLine(0, 16 * s);
    if (bigButton(run ? tr("Stop") : tr("Start"), run ? P.red : P.green, 120)) {
        if (run) stopStrum();
        else beginStrum(false);
    }
    ImGui::SameLine(0, 16 * s);
    ImGui::SetCursorPosY(y0 + 7 * s);
    ToggleChip(tr("Mute guitar"), &settings_.strumMute, P.cyan,
               tr("Mutes your guitar in this app while on this page. Use it when your audio interface already lets you hear yourself (direct monitoring)."));
    ImGui::SameLine(0, 16 * s);
    ImGui::SetCursorPosY(y0 + 10 * s);
    const char* st = b;
    ImU32 col = P.textDim;
    if (strumActive()) {
        const double beat = strum::beatLen(strumRun_.bpm());
        if (heard < 0) st = tr("Get ready...");
        else if (heard < strumRun_.firstBeat())
            std::snprintf(b, sizeof b, tr("Count-in: %d of 4"), std::clamp((int)(heard / beat) + 1, 1, strum::kCountIn));
        else
            std::snprintf(b, sizeof b, tr("Bar %d of %d"), std::clamp((int)((heard - strumRun_.firstBeat()) / (4 * beat)) + 1, 1, strum::kBars),
                          strum::kBars);
    } else {
        st = tr("4 clicks count you in, then 8 bars");
    }
    if (engine_.status().simulated) st = tr("No sound card: the click cannot be heard"), col = P.accent;
    else if (engine_.mute.load()) st = tr("The output is muted: you will not hear the click"), col = P.accent;
    ImGui::TextColored(vec(col), "%s", st);
    ImGui::PopItemFlag();
}

}  // namespace gs
