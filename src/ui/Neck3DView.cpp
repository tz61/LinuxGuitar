// The Practice tab's 3D view: the OpenGL guitar scene (neck and headstock), with the song's notes coming toward the
// player across the neck. The camera follows the frets coming up, bringing the headstock into view near the nut; fret
// numbers, sparks and the usual overlay are drawn over the image. "Camera..." lets the view be tuned.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "common/I18n.h"
#include "scene/GuitarScene.h"
#include "scene/NoteAnimator.h"
#include "ui/App.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

namespace gs {

using namespace ui;

namespace {

glm::vec3 linear(ImU32 c) {  // UI colours are sRGB; the scene lights in linear RGB
    const ImVec4 v = ImGui::ColorConvertU32ToFloat4(c);
    return {std::pow(v.x, 2.2f), std::pow(v.y, 2.2f), std::pow(v.z, 2.2f)};
}

}  // namespace

bool App::drawNeck3D(ImVec2 size) {
    const float s = S();
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + size.x, p.y + size.y);
    if (!neckScene_ && neckError_.empty()) {
        neckScene_ = std::make_unique<scene::GuitarScene>();
        std::string err;
        if (neckScene_->init(err)) {
            neckScene_->camera() = scene::GuitarCamera::acrossNeck();
        } else {  // the caller falls back to the simple drawn view
            neckError_ = err.empty() ? "unknown error" : err;
            neckScene_.reset();
            std::fprintf(stderr, "[Guitar Studio] 3D guitar scene unavailable (%s); using the simple 3D view\n", neckError_.c_str());
        }
    }
    if (!neckScene_) return false;
    const scene::GuitarSpec& g = neckScene_->spec();
    scene::GuitarCamera& cam = neckScene_->camera();
    auto tl = practice_.timeline();
    PracticeAudio& pa = practice_.audio();
    const double pos = heardPos_;
    const float speed = std::max(0.1f, settings_.speed);
    const float dt = std::min(0.05f, ImGui::GetIO().DeltaTime);
    const float fsBase = ImGui::GetFontSize();

    scene::NoteStyle style;
    style.travelSpeed = 11.f * settings_.zoom;
    for (int i = 0; i < 6; ++i) style.stringColor[i] = linear(stringColor(i));
    style.hitColor = linear(P.green);
    style.wrongColor = linear(P.red);
    style.waitColor = linear(P.cyan);
    style.beatColor = linear(P.accent);
    style.clock = (float)ImGui::GetTime();
    const float look = scene::NoteAnimator::lookahead(style);

    // The notes coming up, in the scene's terms (times in seconds of real time)
    std::vector<scene::NoteEvent> notes;
    std::vector<scene::BeatMark> beats;
    int mn = 99, mx = -1;
    bool hot[64] = {};
    if (tl) {
        const int nextEv = nextEventIndex();
        const bool holding = pa.holding();
        for (int i = std::max(0, tl->eventAt(pos - 0.7 * speed)); i < (int)tl->events.size(); ++i) {
            const TimelineEvent& e = tl->events[i];
            const float until = (float)((e.time - pos) / speed);
            if (until > look + 0.2f) break;
            const Judge j = i < (int)results_.size() ? results_[i].judge : Judge::Pending;
            scene::NoteState state = scene::NoteState::Pending;
            if (j == Judge::Perfect || j == Judge::Good || j == Judge::Ok) state = scene::NoteState::Hit;
            else if (j == Judge::Miss) state = scene::NoteState::Miss;
            else if (j == Judge::WrongPitch) state = scene::NoteState::Wrong;
            for (int k = 0; k < e.noteCount; ++k) {
                const TimelineNote& n = tl->notes[e.firstNote + k];
                if (n.flags & NF_TieFromPrev) continue;
                scene::NoteEvent ne;
                ne.string = n.string;
                ne.fret = n.fret;
                ne.timeUntil = until;
                ne.duration = (float)(n.dur / speed);
                ne.state = state;
                ne.next = i == nextEv;
                ne.waiting = holding && i == nextEv;
                ne.dead = (n.flags & NF_Dead) != 0;
                ne.midi = n.midi;
                notes.push_back(ne);
                if (n.fret > 0 && n.fret <= g.frets && until > -0.1f) {
                    mn = std::min(mn, n.fret);
                    mx = std::max(mx, n.fret);
                    if (until < 1.2f && state == scene::NoteState::Pending && n.fret < 64) hot[n.fret] = true;
                }
            }
        }
        for (auto it = std::upper_bound(tl->beatTimes.begin(), tl->beatTimes.end(), pos); it != tl->beatTimes.end(); ++it) {
            const float until = (float)((*it - pos) / speed);
            if (until > look) break;
            beats.push_back({until, tl->beatAccent[(size_t)(it - tl->beatTimes.begin())] != 0});
        }
    }

    // Camera: slide along the neck and move in or out to frame the frets coming up (across-the-neck views)
    {
        float centre = glFocus_, span = glSpan_;
        if (mx >= 0) {
            float left = scene::fretZ(g, mn - 1.f) - 0.5f * (scene::fretZ(g, (float)mn) - scene::fretZ(g, mn - 1.f));
            const float right = scene::fretZ(g, (float)mx) + 0.6f * (scene::fretZ(g, mx + 1.f) - scene::fretZ(g, (float)mx));
            if (mn <= 4) left = std::min(left, -4.5f);  // playing near the nut: the nut and the start of the headstock
            span = std::max(right - left, 19.f);
            centre = 0.5f * (left + right);
        }
        centre = std::max(centre, span * 0.5f - 6.f);  // never more than the first part of the headstock
        if (glTl_ != tl.get()) {
            glTl_ = tl.get();
            glFocus_ = centre;
            glSpan_ = span;
        }
        const float k = std::min(1.f, dt * 2.5f);
        glFocus_ += (centre - glFocus_) * k;
        glSpan_ += (span - glSpan_) * k;
        if (neckFollow_ && std::fabs(cam.yawDeg - 90.f) < 30.f) cam.frame({0.3f, 1.6f, glFocus_}, glSpan_, size.x / std::max(1.f, size.y));  // aims a little above the neck
    }
    style.viewZ0 = std::max(0.5f, glFocus_ - glSpan_ * 0.5f);
    style.viewZ1 = glFocus_ + glSpan_ * 0.5f;

    static const scene::NoteAnimator animator;
    scene::NoteFrame frame;
    animator.build(g, style, notes, beats, frame);
    for (int i = 0; i < 6; ++i) {  // ease the dimming so strings fade rather than jump as the notes change
        stringDim_[i] += (frame.stringDim[i] - stringDim_[i]) * std::min(1.f, dt * 8.f);
        frame.stringDim[i] = stringDim_[i];
    }
    const ImVec2 fb = ImGui::GetIO().DisplayFramebufferScale;
    const unsigned tex = neckScene_->render((int)(size.x * fb.x), (int)(size.y * fb.y), &frame);
    if (tex) ImGui::Image((ImTextureID)(uintptr_t)tex, size, ImVec2(0, 1), ImVec2(1, 0));  // GL images are stored bottom-up
    else ImGui::Dummy(size);
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 after = ImGui::GetCursorScreenPos();

    // ---- over the image
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(p, q, true);
    auto toScreen = [&](const glm::vec3& w, ImVec2& out) {
        glm::vec2 px;
        if (!neckScene_->projectToImage(w, px)) return false;
        out = ImVec2(p.x + px.x / fb.x, p.y + px.y / fb.y);
        return true;
    };
    // Fret numbers under the neck
    for (int f = 1; f <= g.frets; ++f) {
        const float z = 0.5f * (scene::fretZ(g, f - 1.f) + scene::fretZ(g, (float)f));
        ImVec2 m;
        if (!toScreen({-scene::boardHalfWidth(g, z) - 0.05f, -g.boardThickness - g.neckDepthNut * 0.95f, z}, m)) continue;
        if (m.x < p.x + 8 * s || m.x > q.x - 8 * s) continue;
        m.y = std::min(m.y, q.y - fsBase * 1.3f - 6 * s);  // under the neck, or along the bottom edge if that is out of view
        char lab[16];
        std::snprintf(lab, sizeof lab, "%d", f);
        const bool h = f < 64 && hot[f];
        const bool dot = f == 3 || f == 5 || f == 7 || f == 9 || f == 12 || f == 15 || f == 17 || f == 19 || f == 21;
        const float fs = fsBase * (h ? 1.25f : 1.f);
        const ImVec2 ts = boldFont()->CalcTextSizeA(fs, FLT_MAX, 0, lab);
        const ImVec2 at(m.x - ts.x * 0.5f, m.y + 3 * s);
        for (int k = 0; k < 4; ++k)  // a dark outline, so the number reads over the neck
            dl->AddText(boldFont(), fs, ImVec2(at.x + (k % 2 ? 1.f : -1.f) * s, at.y + (k / 2 ? 1.f : -1.f) * s), IM_COL32(10, 10, 12, 200), lab);
        dl->AddText(boldFont(), fs, at, h ? P.accent2 : dot ? P.text : IM_COL32(190, 196, 206, 255), lab);
    }
    // Fret numbers on the tiles, and an outline round the next note
    for (const scene::NoteLabel& lab : frame.labels) {
        ImVec2 c, top;
        if (!toScreen(lab.centre, c) || !toScreen(lab.centre + glm::vec3(0.f, lab.height * 0.5f, 0.f), top)) continue;
        const float hpx = 2.f * (c.y - top.y);
        if (lab.outline) {
            ImVec2 pts[4];
            bool ok = true;
            for (int k = 0; k < 4; ++k) ok = ok && toScreen(lab.face[k], pts[k]);
            if (ok) dl->AddPolyline(pts, 4, IM_COL32(255, 255, 255, (int)(220 * lab.alpha)), ImDrawFlags_Closed, 1.5f * s);
        }
        if (hpx < 7 * s) continue;
        char t[16];
        if (lab.dead) std::snprintf(t, sizeof t, "x");
        else std::snprintf(t, sizeof t, "%d", lab.fret);
        const float fs = std::min(hpx * 0.8f, fsBase * 1.4f);
        const ImVec2 ts = boldFont()->CalcTextSizeA(fs, FLT_MAX, 0, t);
        const char* nn = settings_.noteNames && !lab.dead ? pitchClassName(lab.midi) : "";
        const ImU32 ink = IM_COL32(18, 18, 20, (int)(255 * lab.alpha));
        if (*nn) {  // "3 G": the fret number, then the note's name a little smaller
            const float fs2 = fs * 0.85f;
            const ImVec2 ns = ImGui::GetFont()->CalcTextSizeA(fs2, FLT_MAX, 0, nn);
            const float gap = fs * 0.22f, x0 = c.x - (ts.x + gap + ns.x) * 0.5f;
            dl->AddText(boldFont(), fs, ImVec2(x0, c.y - ts.y * 0.5f), ink, t);
            dl->AddText(ImGui::GetFont(), fs2, ImVec2(x0 + ts.x + gap, c.y - ns.y * 0.5f + fs * 0.06f), IM_COL32(18, 18, 20, (int)(200 * lab.alpha)), nn);
        } else {
            dl->AddText(boldFont(), fs, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), ink, t);
        }
    }
    // Sparks where a note was judged
    if (tl) {
        if (laneTl_ != tl.get() || laneJudged_.size() != tl->events.size()) {
            laneTl_ = tl.get();
            laneJudged_.assign(tl->events.size(), Judge::Pending);
            for (size_t i = 0; i < laneJudged_.size() && i < results_.size(); ++i) laneJudged_[i] = results_[i].judge;
            sparks_.clear();
        }
        for (int i = std::max(0, tl->eventAt(pos - 1.0 * speed)); i < (int)tl->events.size() && i < (int)results_.size(); ++i) {
            const TimelineEvent& e = tl->events[i];
            if (e.time > pos + 1.0) break;
            const Judge j = results_[i].judge;
            if (j == laneJudged_[i]) continue;
            laneJudged_[i] = j;
            if (j == Judge::Pending) continue;  // reset for the next loop
            const bool hit = j == Judge::Perfect || j == Judge::Good || j == Judge::Ok;
            for (int k = 0; k < e.noteCount; ++k) {
                const TimelineNote& n = tl->notes[e.firstNote + k];
                if (n.fret > g.frets) continue;
                const float zOpen = scene::NoteAnimator::openTileZ(style);
                const glm::vec3 at = n.fret > 0 ? scene::getNotePosition(g, n.string, n.fret)
                                                : glm::vec3(scene::stringX(g, n.string, zOpen), scene::stringY(g, n.string, zOpen), zOpen);
                ImVec2 sp;
                if (toScreen(at, sp)) spawnSparks(sp, hit ? stringColor(n.string) : P.red, hit ? (j == Judge::Perfect ? 16 : 11) : 4, i);
            }
        }
    }
    drawSparks(dl, dt);
    drawLaneHud(dl, p, q);
    dl->PopClipRect();
    if (hovered) {  // mouse wheel: how fast the notes come (and so how far ahead they show)
        ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
        const float wv = ImGui::GetIO().MouseWheel;
        if (wv != 0) settings_.zoom = std::clamp(settings_.zoom * (wv > 0 ? 1.1f : 1.f / 1.1f), 0.5f, 2.5f);
    }

    // Camera controls: a small button in the bottom-left corner, opening a panel
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(20, 22, 26, 215));
    if (neckCamOpen_) ImGui::SetCursorScreenPos(ImVec2(p.x + 8 * s, p.y + 56 * s));
    else ImGui::SetCursorScreenPos(ImVec2(p.x + 8 * s, q.y - ImGui::GetFrameHeight() - 18 * s));
    ImGui::BeginChild("##neckcam", ImVec2(neckCamOpen_ ? 340 * s : 0, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | (neckCamOpen_ ? 0 : ImGuiChildFlags_AutoResizeX));
    if (ImGui::SmallButton(neckCamOpen_ ? tr("Hide camera") : tr("Camera..."))) neckCamOpen_ = !neckCamOpen_;
    if (neckCamOpen_) {
        ImGui::SameLine();
        ImGui::Checkbox(tr("Follow the notes"), &neckFollow_);
        if (ImGui::Button(tr("Along the neck"))) cam = scene::GuitarCamera::alongNeck();
        ImGui::SameLine();
        if (ImGui::Button(tr("Across the neck"))) cam = scene::GuitarCamera::acrossNeck();
        const float w = 200 * s;
        ImGui::SetNextItemWidth(w);
        ImGui::DragFloat3(tr("Position (cm)"), &cam.position.x, 0.05f, -60.f, 90.f, "%.1f");
        ImGui::SetNextItemWidth(w);
        ImGui::SliderFloat(tr("Look left/right"), &cam.yawDeg, -180.f, 180.f, "%.0f\xc2\xb0");
        ImGui::SetNextItemWidth(w);
        ImGui::SliderFloat(tr("Look up/down"), &cam.pitchDeg, -89.f, 60.f, "%.0f\xc2\xb0");
        ImGui::SetNextItemWidth(w);
        ImGui::SliderFloat(tr("Field of view"), &cam.fovDeg, 15.f, 100.f, "%.0f\xc2\xb0");
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::SetCursorScreenPos(after);
    return true;
}

}  // namespace gs
