// 3D note lane: a guitar neck seen from the player's position, drawn with a real perspective camera.
//
// The neck lies along the bottom of the view, headstock on the left. The camera sits above and behind the bass edge,
// pitched down, so low E is the string nearest the bottom of the view and high e the farthest; the neck is rolled back
// a little (treble edge raised toward the eyes) so the fretboard faces the player. The note highway is the fretboard's
// own plane continued past its treble edge: notes slide down it in their fret column and come to rest on their string,
// where the fingertip goes. Rings on the neck show the coming notes (a chord shows its whole shape). The camera slides
// along the neck and zooms to frame the frets coming up, and brings the headstock into view in first position.
// Same notes and judgments as the flat highway. Lengths are millimetres.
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

struct V3 {
    float x, y, z;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

constexpr float kDeg = 3.14159265f / 180.f;
// The camera looks across the neck at this low angle to the fretboard (the treble edge tilted slightly up and away),
// so the fretboard and the highway beyond it recede to a vanishing point near the top of the view
constexpr float kGraze = 25.f * kDeg;
constexpr float kHeadAngle = 13.f * kDeg;  // headstock angled back from the neck

// Guitar dimensions (mm)
constexpr float kScaleLen = 648.f;
constexpr int kMaxFret = 22;
constexpr float kNeckDepth = 13.f;  // how much of the neck's side shows below the fretboard (its rounded back hides the rest)
constexpr float kLookSec = 2.6f;    // seconds of real time from the top of the view to the string (zoom 1)
constexpr float kRingSec = 1.4f;    // how long before a note its finger ring appears
const float kGauge[6] = {0.25f, 0.33f, 0.43f, 0.66f, 0.91f, 1.17f};  // high e .. low E

float fretX(float n) { return kScaleLen * (1.f - std::pow(2.f, -n / 12.f)); }  // fret wire n, from the nut
float boardHalf(float X) { return 21.f + 5.f * std::max(0.f, X) / (kScaleLen * 0.5f); }    // 42 mm at the nut, 52 at fret 12
float stringHalf(float X) { return 17.5f + 4.5f * std::max(0.f, X) / (kScaleLen * 0.5f); }  // string spread 35 .. 44 mm
float stringS(int st, float X) { return ((float)std::clamp(st, 0, 5) - 2.5f) / 2.5f * stringHalf(X); }  // low E far (top), high e near
float stringH(float X) { return X <= 0 ? 3.4f : 2.4f + 1.6f * X / (kScaleLen * 0.5f); }  // height above the fretboard
float fingerX(int f) { return fretX(f - 1.f) + 0.7f * (fretX((float)f) - fretX(f - 1.f)); }   // just behind the fret wire
float colX(int f) { return 0.5f * (fretX(f - 1.f) + fretX((float)f)); }

ImU32 mixRgb(int r0, int g0, int b0, int r1, int g1, int b1, float t, int a = 255) {
    t = std::clamp(t, 0.f, 1.f);
    return IM_COL32((int)(r0 + (r1 - r0) * t), (int)(g0 + (g1 - g0) * t), (int)(b0 + (b1 - b0) * t), a);
}

}  // namespace

void App::drawHighway3D(ImVec2 size) {
    const float s = S();
    auto tl = practice_.timeline();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##highway3d", size);
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q(p.x + size.x, p.y + size.y);
    dl->AddRectFilled(p, q, IM_COL32(16, 17, 21, 255), 6 * s);
    dl->PushClipRect(p, q, true);
    const float W = size.x, H = size.y;
    const float dt = std::min(0.05f, ImGui::GetIO().DeltaTime);
    const float fsBase = ImGui::GetFontSize();

    if (!tl) {
        dl->PopClipRect();
        const char* t = tr("Pick or import a song to start practicing");
        dl->AddText(ImVec2(p.x + W * 0.5f - TextWidth(t) * 0.5f, p.y + H * 0.5f), P.textDim, t);
        return;
    }

    PracticeAudio& pa = practice_.audio();
    const double pos = heardPos_;
    const float speed = std::max(0.1f, settings_.speed);
    const double look = kLookSec * speed / settings_.zoom;  // song seconds from the top of the view to the string
    auto Tn = [&](double t) { return (float)((t - pos) / look); };  // 0 = due now .. 1 = entering at the top
    const float tNow = (float)ImGui::GetTime();

    // Beat pulse: 1 on the beat, fading until the next
    float pulse = 0;
    {
        auto it = std::upper_bound(tl->beatTimes.begin(), tl->beatTimes.end(), pos);
        if (it != tl->beatTimes.begin() && it != tl->beatTimes.end()) {
            const size_t i = (size_t)(it - tl->beatTimes.begin()) - 1;
            const double len = std::max(0.05, tl->beatTimes[i + 1] - tl->beatTimes[i]);
            pulse = std::pow(1.f - (float)std::clamp((pos - tl->beatTimes[i]) / len, 0.0, 1.0), 3.f);
        }
        if (pa.state() != TransportState::Playing && pa.state() != TransportState::CountIn) pulse = 0;
    }

    // ---- camera tracking: slide along the neck and zoom to frame the frets coming up
    const int iStart = std::max(0, tl->eventAt(pos - look * 0.3));
    {
        int mn = 99, mx = -1;
        for (int i = iStart; i < (int)tl->events.size() && tl->events[i].time < pos + look; ++i) {
            const auto& e = tl->events[i];
            if (e.time < pos - 0.1) continue;
            for (int k = 0; k < e.noteCount; ++k) {
                const int f = std::min(tl->notes[e.firstNote + k].fret, kMaxFret);
                if (f == 0) continue;  // open strings don't move the camera
                mn = std::min(mn, f);
                mx = std::max(mx, f);
            }
        }
        float tgtC = laneFocus_, tgtSpan = laneSpan_;
        if (mx >= 0) {
            float left = fretX(mn - 1.f) - 0.5f * (fretX((float)mn) - fretX(mn - 1.f));
            const float right = fretX((float)mx) + 0.6f * (fretX(mx + 1.f) - fretX((float)mx));
            if (mn <= 4) left = std::min(left, -40.f);  // playing near the nut: bring the nut and some headstock into view
            tgtSpan = std::max(right - left, 190.f);
            tgtC = 0.5f * (left + right);
        }
        if (laneTl_ != tl.get()) {
            laneFocus_ = mx >= 0 ? tgtC : 60.f;
            laneSpan_ = mx >= 0 ? tgtSpan : 230.f;
        }
        const float k = std::min(1.f, dt * 2.5f);
        laneFocus_ += (tgtC - laneFocus_) * k;
        laneSpan_ += (tgtSpan - laneSpan_) * k;
    }
    if (laneTl_ != tl.get() || laneJudged_.size() != tl->events.size()) {
        laneTl_ = tl.get();
        laneJudged_.assign(tl->events.size(), Judge::Pending);
        for (size_t i = 0; i < laneJudged_.size() && i < results_.size(); ++i) laneJudged_[i] = results_[i].judge;
        sparks_.clear();
    }

    // ---- camera, set from where things should land on screen. Local coordinates: X along the neck from the nut toward
    // the body (left to right, parallel to the screen), s across the fretboard toward the treble edge (away from the
    // viewer), h up from the fretboard face.
    const V3 eX{1.f, 0.f, 0.f}, eS{0.f, 1.f, 0.f}, eH{0.f, 0.f, 1.f};
    auto W3 = [&](float X, float sA, float h) { return V3{X, sA, h}; };
    const float yV = p.y + 0.05f * H;     // vanishing line, where the highway disappears
    const float yFar = p.y + 0.45f * H;   // the fretboard's treble edge
    const float yNear = p.y + 0.78f * H;  // its bass (low E) edge
    const float bh = boardHalf(laneFocus_);
    const float kNear = W * 0.97f / std::max(60.f, laneSpan_);  // pixels per mm along the neck at the bass edge
    // Depths of the two edges follow from their distances to the vanishing line; that fixes the rest
    const float zN = 2.f * bh * std::cos(kGraze) / ((yNear - yV) / (yFar - yV) - 1.f);
    const float F = kNear * zN;                                                // focal length (px)
    const float hc = (yNear - yV) * std::cos(kGraze) / kNear;                  // camera height above the fretboard
    const float sCam = -bh - (zN - hc * std::sin(kGraze)) / std::cos(kGraze);  // in front of the bass edge
    // Never show more than ~45 mm of headstock past the nut at the left edge
    const float Xc = std::max(laneFocus_, -45.f + W * 0.5f / kNear);
    const V3 cf{0.f, std::cos(kGraze), -std::sin(kGraze)}, cu{0.f, std::sin(kGraze), std::cos(kGraze)}, cr{1.f, 0.f, 0.f};
    const V3 cam{Xc, sCam, hc};
    const float ppx = p.x + W * 0.5f, ppy = yV + F * std::tan(kGraze);
    auto depth = [&](V3 Pt) { return dot(Pt - cam, cf); };
    auto proj = [&](V3 Pt, float* ppm = nullptr) {
        const V3 v = Pt - cam;
        const float zc = std::max(1.f, dot(v, cf));
        if (ppm) *ppm = F / zc;  // pixels per mm there
        return ImVec2(ppx + F * dot(v, cr) / zc, ppy - F * dot(v, cu) / zc);
    };
    auto P2 = [&](float X, float sA, float h, float* ppm = nullptr) { return proj(W3(X, sA, h), ppm); };
    auto inView = [&](float X) {
        const float x = P2(X, 0, 0).x;
        return x > p.x - 80 * s && x < q.x + 80 * s;
    };
    auto circlePts = [&](V3 c, V3 e1, V3 e2, float rad, ImVec2* out, int n) {
        for (int k = 0; k < n; ++k) {
            const float an = 6.2831853f * k / n;
            out[k] = proj(c + e1 * (rad * std::cos(an)) + e2 * (rad * std::sin(an)));
        }
    };

    // Highway length on the plane: from the treble edge up to the top of the view
    float runway;
    {
        const float yTop = p.y + 0.11f * H, s0 = boardHalf(Xc);
        float lo = s0, hi = s0 + 3000.f;
        auto yAt = [&](float sA) { return P2(Xc, sA, 0).y; };
        if (yAt(hi) <= yTop) {
            for (int it = 0; it < 26; ++it) {
                const float mid = 0.5f * (lo + hi);
                (yAt(mid) > yTop ? lo : hi) = mid;
            }
        }
        runway = std::max(20.f, hi - s0);
    }
    // Notes come down the screen at a steady pace: a time maps to a height on screen, and that back to a place on the
    // plane (perspective would otherwise keep them tiny near the horizon for most of the way)
    const float yEntry = p.y + 0.11f * H;
    auto sAtY = [&](float y) {  // where on the fretboard's plane (h = 0) a screen height lands
        const float zc = F * hc / (std::cos(kGraze) * std::max(0.5f, y - yV));
        return sCam + (zc - hc * std::sin(kGraze)) / std::cos(kGraze);
    };
    auto rideS = [&](float sBase, float tt) {  // tt: 0 = due (resting at sBase) .. 1 = entering at the top
        if (tt <= 0) return sBase;
        const float y0 = P2(Xc, sBase, 0).y;
        return sAtY(y0 + (yEntry - y0) * std::min(tt, 1.08f));
    };
    const float XR = Xc + laneSpan_ * 1.3f + 80.f;  // far right of what's drawn along the neck (clipped)
    const float XhL = std::max(0.f, Xc - laneSpan_ * 0.95f), XhR = XR;  // highway: from the nut (or the left edge) rightward

    // Frets of the notes due soon: lit on the highway and on the neck
    bool hotFret[kMaxFret + 2] = {};
    for (int i = iStart; i < (int)tl->events.size() && tl->events[i].time < pos + 1.2 * speed; ++i) {
        const auto& e = tl->events[i];
        if (e.time < pos) continue;
        for (int k = 0; k < e.noteCount; ++k) hotFret[std::clamp(tl->notes[e.firstNote + k].fret, 0, kMaxFret + 1)] = true;
    }

    // ================================================================ highway (the fretboard's plane, past its far edge)
    {
        const int bands = 16;
        for (int i = 0; i < bands; ++i) {
            const float f0 = (float)i / bands * 1.15f, f1 = (float)(i + 1) / bands * 1.15f;  // 0 at the edge .. 1 at the top
            const float glow = std::pow(std::max(0.f, 1.f - f0), 3.f) * (0.45f + 0.55f * pulse);
            dl->AddQuadFilled(P2(XhL, boardHalf(XhL) + runway * f0, 0), P2(XhR, boardHalf(XhR) + runway * f0, 0),
                              P2(XhR, boardHalf(XhR) + runway * f1, 0), P2(XhL, boardHalf(XhL) + runway * f1, 0),
                              mixRgb(17, 18, 25, 54, 40, 58, glow));
        }
        for (int k = 12; k >= 1; --k)  // soft violet glow where the highway disappears
            dl->AddCircleFilled(ImVec2(ppx, yV), W * 0.045f * k, IM_COL32(150, 110, 240, 8));
        for (int fr = 1; fr <= kMaxFret; ++fr) {  // lit columns
            if (!hotFret[fr]) continue;
            const float x0 = fretX(fr - 1.f), x1 = fretX((float)fr);
            dl->AddQuadFilled(P2(x0, boardHalf(x0) + runway * 0.6f, 0), P2(x1, boardHalf(x1) + runway * 0.6f, 0), P2(x1, boardHalf(x1), 0),
                              P2(x0, boardHalf(x0), 0), IM_COL32(243, 156, 51, 22));
        }
        for (int n = 0; n <= kMaxFret; ++n) {  // the fret wires' lines continue up the highway
            const float X = fretX((float)n);
            if (X < XhL - 0.5f || !inView(X)) continue;
            const float b0 = boardHalf(X);
            const ImVec2 a = P2(X, b0, 0), m = P2(X, b0 + runway * 0.45f, 0), e = P2(X, b0 + runway * 1.15f, 0);
            dl->AddLine(a, m, n == 0 ? IM_COL32(214, 204, 178, 150) : IM_COL32(150, 158, 170, 115), (n == 0 ? 2.5f : 1.5f) * s);
            dl->AddLine(m, e, IM_COL32(110, 118, 130, 50), 1.f * s);
        }
        for (size_t b = 0; b < tl->beatTimes.size(); ++b) {  // beat lines reach the neck when the beat is due; bars orange
            const float tt = Tn(tl->beatTimes[b]);
            if (tt < 0 || tt > 1.15f) continue;
            const bool bar = tl->beatAccent[b] != 0;
            const float fade = 1.f - std::min(1.f, tt) * 0.8f;
            dl->AddLine(P2(XhL, rideS(boardHalf(XhL), tt), 0), P2(XhR, rideS(boardHalf(XhR), tt), 0),
                        bar ? withAlpha(P.accent, 0.5f * fade) : IM_COL32(255, 255, 255, (int)(26 * fade)), (bar ? 2.f : 1.f) * s);
        }
    }

    // ================================================================ headstock (generic three-a-side, angled back)
    const V3 dirH = eX * -std::cos(kHeadAngle) + eH * -std::sin(kHeadAngle);  // along the headstock, away from the nut
    const V3 nH = eH * std::cos(kHeadAngle) + eX * -std::sin(kHeadAngle);     // its face's normal
    const V3 H0 = W3(-4.f, 0.f, -5.f);                                         // where its face meets the neck
    auto HS = [&](float a, float sA, float hh) { return H0 + dirH * a + eS * sA + nH * hh; };
    auto postPos = [&](int st, float& a, float& sA) {
        const int k = st >= 3 ? st - 3 : 2 - st;  // D and G nearest the nut, the outer strings farthest
        a = 44.f + 38.f * k;
        sA = st >= 3 ? -31.f : 31.f;  // bass tuners on the near side, treble on the far side
    };
    if (P2(0.f, 0.f, 0.f).x > p.x + 4 * s) {
        float ppmH;
        proj(HS(90.f, 0.f, 0.f), &ppmH);
        static const float outline[][2] = {{0, -22}, {18, -34}, {42, -44}, {160, -45}, {182, -38}, {192, -22},
                                           {192, 22}, {182, 38}, {160, 45}, {42, 44},  {18, 34},  {0, 22}};
        constexpr int nO = 12;
        ImVec2 face[nO], back[nO];
        for (int k = 0; k < nO; ++k) {
            face[k] = proj(HS(outline[k][0], outline[k][1], 0.f));
            back[k] = proj(HS(outline[k][0], outline[k][1], -14.f));
        }
        auto tuner = [&](int st) {
            float a, sA;
            postPos(st, a, sA);
            const float sg = sA < 0 ? -1.f : 1.f;
            if (depth(HS(a, sg * 64.f, -6.f)) < 8.f) return;
            dl->AddLine(proj(HS(a, sg * 44.f, -6.f)), proj(HS(a, sg * 56.f, -6.f)), IM_COL32(150, 154, 160, 255), 3.f * ppmH);
            ImVec2 pts[20];
            circlePts(HS(a, sg * 64.f, -6.f), dirH * 0.78f, eS, 9.f, pts, 20);
            dl->AddConvexPolyFilled(pts, 20, IM_COL32(176, 180, 188, 255));
            dl->AddPolyline(pts, 20, IM_COL32(90, 94, 100, 255), ImDrawFlags_Closed, 1.f);
            dl->AddCircleFilled(proj(HS(a - 2.f, sg * 61.f, -5.f)), 2.2f * ppmH, IM_COL32(240, 242, 246, 220));
        };
        for (int st = 0; st < 3; ++st) tuner(st);  // far side, partly behind the paddle
        dl->AddConvexPolyFilled(back, nO, IM_COL32(110, 70, 32, 255));
        for (int k = 0; k < nO; ++k) {  // the paddle's edge
            const int k1 = (k + 1) % nO;
            const ImVec2 qd[4] = {face[k], face[k1], back[k1], back[k]};
            dl->AddConvexPolyFilled(qd, 4, IM_COL32(150, 98, 46, 255));
        }
        dl->AddConvexPolyFilled(face, nO, IM_COL32(200, 146, 78, 255));
        {  // light on the far half, faint grain along the length
            static const float half[][2] = {{0, 0}, {0, 22}, {18, 34}, {42, 44}, {160, 45}, {182, 38}, {192, 22}, {192, 0}};
            ImVec2 hp[8];
            for (int k = 0; k < 8; ++k) hp[k] = proj(HS(half[k][0], half[k][1], 0.1f));
            dl->AddConvexPolyFilled(hp, 8, IM_COL32(255, 236, 200, 30));
            for (int g = 0; g < 7; ++g) {
                const float sg = -36.f + 12.f * g;
                dl->AddLine(proj(HS(8.f, sg, 0.1f)), proj(HS(186.f, sg + 2.f * std::sin(g * 1.7f), 0.1f)), IM_COL32(120, 70, 30, 34), 1.f * s);
            }
        }
        dl->AddPolyline(face, nO, IM_COL32(112, 70, 32, 255), ImDrawFlags_Closed, 1.5f * s);
        {  // truss rod cover: a small dark bell-shaped plate with two screws
            static const float bell[][2] = {{3, -7}, {3, 7}, {14, 10}, {27, 7}, {27, -7}, {14, -10}};
            ImVec2 bp[6];
            for (int k = 0; k < 6; ++k) bp[k] = proj(HS(bell[k][0], bell[k][1], 0.3f));
            dl->AddConvexPolyFilled(bp, 6, IM_COL32(26, 26, 30, 255));
            dl->AddPolyline(bp, 6, IM_COL32(220, 220, 220, 140), ImDrawFlags_Closed, 1.f * s);
            dl->AddCircleFilled(proj(HS(21.f, -4.f, 0.5f)), 1.1f * ppmH, IM_COL32(200, 200, 205, 255));
            dl->AddCircleFilled(proj(HS(21.f, 4.f, 0.5f)), 1.1f * ppmH, IM_COL32(200, 200, 205, 255));
        }
        // Posts with their bushings, and each string running from the nut to its post and wound round it
        for (int st = 0; st < 6; ++st) {
            float a, sA;
            postPos(st, a, sA);
            ImVec2 ring[20];
            circlePts(HS(a, sA, 0.3f), dirH, eS, 6.f, ring, 20);
            dl->AddConvexPolyFilled(ring, 20, IM_COL32(188, 192, 198, 255));
            dl->AddPolyline(ring, 20, IM_COL32(100, 104, 110, 255), ImDrawFlags_Closed, 1.f);
            dl->AddLine(proj(HS(a, sA, 0.f)), proj(HS(a, sA, 10.f)), IM_COL32(128, 132, 140, 255), 6.f * ppmH);
            ImVec2 top[16];
            circlePts(HS(a, sA, 10.f), dirH, eS, 3.f, top, 16);
            dl->AddConvexPolyFilled(top, 16, IM_COL32(170, 174, 182, 255));
        }
        for (int st = 0; st < 6; ++st) {
            float a, sA;
            postPos(st, a, sA);
            const float side = sA < 0 ? 3.f : -3.f;  // the string leaves the post on the side facing the middle
            const V3 from = W3(-2.f, stringS(st, 0.f), stringH(0.f)), to = HS(a, sA + side, 7.f);
            const ImU32 sc = stringColor(st);
            const float th = std::max(1.f, kGauge[st] * 1.1f * ppmH);
            dl->AddLine(proj(HS(2.f, stringS(st, 0.f) * 0.95f, 0.2f)), proj(HS(a, sA + side, 0.2f)), IM_COL32(0, 0, 0, 70), th);  // shadow
            dl->AddLine(proj(from), proj(to), lerpColor(sc, IM_COL32(230, 230, 230, 255), 0.35f), th);
            for (int w = 0; w < 3; ++w) {
                ImVec2 wp[16];
                circlePts(HS(a, sA, 5.f + 1.4f * w), dirH, eS, 3.4f, wp, 16);
                dl->AddPolyline(wp, 16, lerpColor(sc, IM_COL32(200, 200, 200, 255), 0.4f), ImDrawFlags_Closed, 1.2f * s);
            }
        }
        for (int st = 3; st < 6; ++st) tuner(st);  // near side, sticking out toward the viewer
    }

    // ================================================================ neck
    {
        const float XL = -4.f;
        // The bass-side edge, below the fretboard: the fretboard's own edge, then the maple neck shading to its back
        auto sideQuad = [&](float h0, float h1, ImU32 c) {
            dl->AddQuadFilled(P2(XL, -boardHalf(XL), h0), P2(XR, -boardHalf(XR), h0), P2(XR, -boardHalf(XR), h1), P2(XL, -boardHalf(XL), h1), c);
        };
        sideQuad(0.f, -5.5f, IM_COL32(56, 34, 22, 255));
        for (int k = 0; k < 4; ++k) {
            const float h0 = -5.5f - (kNeckDepth - 5.5f) * k / 4.f, h1 = -5.5f - (kNeckDepth - 5.5f) * (k + 1.03f) / 4.f;
            sideQuad(h0, h1, mixRgb(214, 160, 92, 118, 76, 36, (k + 0.5f) / 4.f));
        }
        for (int fr : {3, 5, 7, 9, 12, 15, 17, 19, 21}) {  // side dots, on the fretboard's edge
            const float X = colX(fr);
            if (!inView(X)) continue;
            auto sd = [&](float dx) {
                ImVec2 pts[12];
                circlePts(W3(X + dx, -boardHalf(X) - 0.05f, -2.75f), eX, eH, 1.5f, pts, 12);
                dl->AddConvexPolyFilled(pts, 12, IM_COL32(226, 219, 202, 235));
            };
            if (fr == 12) {
                sd(-3.f);
                sd(3.f);
            } else {
                sd(0.f);
            }
        }
        // Fretboard face: rosewood, a little lighter toward the far edge, with grain
        const int bands = 8;
        auto sAt = [&](float X, float fr) { return -boardHalf(X) + 2.f * boardHalf(X) * fr; };
        for (int i = 0; i < bands; ++i) {
            const float f0 = (float)i / bands, f1 = (float)(i + 1) / bands;
            dl->AddQuadFilled(P2(0.f, sAt(0.f, f0), 0), P2(XR, sAt(XR, f0), 0), P2(XR, sAt(XR, f1), 0), P2(0.f, sAt(0.f, f1), 0),
                              mixRgb(42, 25, 17, 82, 52, 34, (f0 + f1) * 0.5f));
        }
        for (int g = 0; g < 14; ++g) {
            const float fr = 0.04f + 0.07f * g + 0.012f * std::sin(g * 2.7f);
            dl->AddLine(P2(0.f, sAt(0.f, fr), 0), P2(XR, sAt(XR, fr + 0.008f * std::sin(g * 1.3f)), 0), IM_COL32(0, 0, 0, 16 + 9 * (g % 3)), 1.f * s);
        }
        dl->AddLine(P2(0.f, -boardHalf(0.f), 0), P2(XR, -boardHalf(XR), 0), IM_COL32(24, 14, 8, 220), 1.5f * s);  // near edge
        // Far edge pulses with the beat (the highway meets the neck there)
        dl->AddLine(P2(0.f, boardHalf(0.f), 0), P2(XR, boardHalf(XR), 0), withAlpha(P.accent, 0.2f * pulse), (9.f + 6.f * pulse) * s);
        dl->AddLine(P2(0.f, boardHalf(0.f), 0), P2(XR, boardHalf(XR), 0), withAlpha(P.accent2, 0.5f + 0.5f * pulse), (1.5f + 1.5f * pulse) * s);
        // Lit frets for the notes due soon
        for (int fr = 1; fr <= kMaxFret; ++fr) {
            if (!hotFret[fr]) continue;
            const float x0 = fretX(fr - 1.f), x1 = fretX((float)fr);
            dl->AddQuadFilled(P2(x0, -boardHalf(x0), 0), P2(x1, -boardHalf(x1), 0), P2(x1, boardHalf(x1), 0), P2(x0, boardHalf(x0), 0),
                              IM_COL32(243, 156, 51, 34));
        }
        // Inlays (pearloid dots; two at the 12th)
        for (int fr : {3, 5, 7, 9, 12, 15, 17, 19, 21}) {
            const float X = colX(fr);
            if (!inView(X)) continue;
            auto dot = [&](float sA) {
                ImVec2 pts[20];
                circlePts(W3(X, sA, 0.05f), eX, eS, 3.2f, pts, 20);
                dl->AddConvexPolyFilled(pts, 20, IM_COL32(228, 222, 206, 225));
                dl->AddPolyline(pts, 20, IM_COL32(0, 0, 0, 60), ImDrawFlags_Closed, 1.f);
            };
            if (fr == 12) {
                dot(-stringHalf(X) * 0.5f);
                dot(stringHalf(X) * 0.5f);
            } else {
                dot(0.f);
            }
        }
        // Fret wires: raised nickel bars with a shadow and a highlight, rounded ends at the near edge
        for (int n = 1; n <= kMaxFret; ++n) {
            const float X = fretX((float)n);
            if (!inView(X)) continue;
            const float b = boardHalf(X);
            float ppm;
            P2(X, 0, 0, &ppm);
            const float w = std::max(2.f, 2.4f * ppm);
            dl->AddLine(P2(X + 1.4f, -b, 0), P2(X + 1.4f, b, 0), IM_COL32(0, 0, 0, 110), w);
            dl->AddLine(P2(X, -b, 1.f), P2(X, b, 1.f), IM_COL32(150, 154, 162, 255), w);
            dl->AddLine(P2(X - 0.35f, -b, 1.4f), P2(X - 0.35f, b, 1.4f), IM_COL32(236, 238, 242, 235), std::max(1.f, w * 0.3f));
            const ImVec2 end = P2(X, -b, 0.6f);
            dl->AddCircleFilled(end, w * 0.75f, IM_COL32(170, 174, 182, 255));
            dl->AddCircleFilled(ImVec2(end.x - w * 0.25f, end.y - w * 0.25f), w * 0.3f, IM_COL32(245, 246, 250, 255));
        }
        // Nut: a bone-white block
        if (inView(0.f)) {
            const float b = boardHalf(0.f) + 0.5f;
            auto quad = [&](V3 a, V3 b2, V3 c, V3 d, ImU32 col) { dl->AddQuadFilled(proj(a), proj(b2), proj(c), proj(d), col); };
            quad(W3(-5.f, -b, -1.f), W3(0.f, -b, -1.f), W3(0.f, -b, 4.f), W3(-5.f, -b, 4.f), IM_COL32(196, 190, 172, 255));  // near side
            quad(W3(0.f, -b, -1.f), W3(0.f, b, -1.f), W3(0.f, b, 4.f), W3(0.f, -b, 4.f), IM_COL32(226, 220, 204, 255));      // toward the frets
            quad(W3(-5.f, -b, 4.f), W3(0.f, -b, 4.f), W3(0.f, b, 4.f), W3(-5.f, b, 4.f), IM_COL32(246, 242, 230, 255));      // top
            for (int st = 0; st < 6; ++st)  // string slots
                dl->AddLine(P2(-4.5f, stringS(st, 0.f), 4.05f), P2(-0.5f, stringS(st, 0.f), 4.05f), IM_COL32(150, 140, 120, 200), 1.f * s);
        }
    }

    // ---- strings: round (shadow on the wood, colour, highlight), thickest at low E; a hit string glows and shivers
    float ringing[6] = {};
    float openGlow[6] = {};  // open-string notes due soon light up the whole string
    for (int i = iStart; i < (int)tl->events.size() && tl->events[i].time < pos + kRingSec * speed; ++i) {
        const auto& e = tl->events[i];
        const float until = (float)((e.time - pos) / speed);
        const Judge j = i < (int)results_.size() ? results_[i].judge : Judge::Pending;
        for (int k = 0; k < e.noteCount; ++k) {
            const auto& n = tl->notes[e.firstNote + k];
            if (n.string < 0 || n.string > 5) continue;
            if (until <= 0 && until > -0.4f && (j == Judge::Perfect || j == Judge::Good || j == Judge::Ok))
                ringing[n.string] = std::max(ringing[n.string], 1.f + until / 0.4f);
            if (n.fret == 0 && until > 0) openGlow[n.string] = std::max(openGlow[n.string], 1.f - until / kRingSec);
        }
    }
    const float XsL = std::max(-4.5f, Xc - laneSpan_ * 1.2f);
    for (int st = 0; st < 6; ++st) {  // far (high e) to near (low E)
        float ppm;
        P2(Xc, stringS(st, Xc), stringH(Xc), &ppm);
        const float th = std::max(1.f, kGauge[st] * 1.1f * ppm);
        const float amp = ringing[st] * 3.5f * s;
        const float glow = std::max(ringing[st], openGlow[st] * 0.8f);
        const ImU32 sc = stringColor(st);
        constexpr int N = 72;
        ImVec2 pts[N], shadow[N];
        for (int k = 0; k < N; ++k) {
            const float t = (float)k / (N - 1);
            const float X = XsL + (XR - XsL) * t;
            ImVec2 a = P2(X, stringS(st, X), stringH(X));
            a.y += std::sin(t * 60.f + tNow * 70.f) * amp * std::sin(3.14159f * t);
            pts[k] = a;
            const float Xs = std::max(0.f, X);
            shadow[k] = P2(Xs + 0.8f, stringS(st, Xs) - 0.9f, 0.05f);
        }
        dl->AddPolyline(shadow, N, IM_COL32(0, 0, 0, 110), 0, th);
        if (glow > 0) dl->AddPolyline(pts, N, withAlpha(sc, 0.35f * glow), 0, th + 10 * s);
        dl->AddPolyline(pts, N, lerpColor(sc, IM_COL32(20, 20, 20, 255), 0.2f), 0, th);
        ImVec2 hi[N];
        for (int k = 0; k < N; ++k) hi[k] = ImVec2(pts[k].x, pts[k].y - th * 0.22f);
        dl->AddPolyline(hi, N, lerpColor(sc, IM_COL32(255, 255, 255, 255), 0.35f + 0.4f * glow), 0, std::max(1.f, th * 0.42f));
        if (st >= 3) {  // wound strings: fine winding marks
            for (float X = std::max(0.f, XsL); X < XR; X += 2.f) {
                const ImVec2 a = P2(X, stringS(st, X), stringH(X));
                if (a.x < p.x || a.x > q.x) continue;
                dl->AddLine(ImVec2(a.x, a.y - th * 0.45f), ImVec2(a.x + 1.2f * s, a.y + th * 0.45f), IM_COL32(0, 0, 0, 50), 1.f);
            }
        }
    }

    // ---- finger rings: where each fingertip goes for the notes due soon (a chord shows its shape)
    const int nextEv = nextEventIndex();
    const bool holding = pa.holding();
    const float wpulse = 0.5f + 0.5f * std::sin(tNow * 7.f);
    for (int i = iStart; i < (int)tl->events.size() && tl->events[i].time < pos + kRingSec * speed; ++i) {
        const auto& e = tl->events[i];
        const float until = (float)((e.time - pos) / speed);
        if (until < -0.3f) continue;
        const Judge j = i < (int)results_.size() ? results_[i].judge : Judge::Pending;
        const bool hit = j == Judge::Perfect || j == Judge::Good || j == Judge::Ok;
        for (int k = 0; k < e.noteCount; ++k) {
            const auto& n = tl->notes[e.firstNote + k];
            if (n.fret == 0 || n.fret > kMaxFret || (n.flags & (NF_TieFromPrev | NF_Dead))) continue;
            const float X = fingerX(n.fret);
            if (!inView(X)) continue;
            const V3 c = W3(X, stringS(n.string, X), 0.3f);
            const ImU32 sc = stringColor(n.string);
            ImVec2 pts[28];
            if (until > 0) {
                const float near = 1.f - until / kRingSec;  // 0 when it appears .. 1 when due
                circlePts(c, eX, eS, 3.3f * (1.35f - 0.35f * near), pts, 28);
                dl->AddConvexPolyFilled(pts, 28, withAlpha(sc, 0.10f + 0.30f * near * near));
                dl->AddPolyline(pts, 28, withAlpha(sc, 0.35f + 0.65f * near), ImDrawFlags_Closed, (1.5f + 1.5f * near) * s);
                if (i == nextEv && holding) {
                    circlePts(c, eX, eS, 5.2f + 1.2f * wpulse, pts, 28);
                    dl->AddPolyline(pts, 28, withAlpha(P.cyan, 0.5f + 0.4f * wpulse), ImDrawFlags_Closed, 3 * s);
                }
            } else {  // just played: a flash that grows and fades
                const float a = 1.f + until / 0.3f;
                circlePts(c, eX, eS, 3.3f * (1.f + (1.f - a) * 0.8f), pts, 28);
                dl->AddPolyline(pts, 28, withAlpha(hit || j == Judge::Pending ? sc : judgeColor(j), a), ImDrawFlags_Closed, 3 * s);
                if (hit) {
                    circlePts(c, eX, eS, 2.6f, pts, 28);
                    dl->AddConvexPolyFilled(pts, 28, withAlpha(sc, 0.5f * a));
                }
            }
        }
    }

    // ---- notes: slide down the highway in their fret column and come to rest on their string
    // A note is an upright tile facing the viewer (the camera is low, so its front face is what reads): the front in
    // the string's colour with the fret number on it, a lighter top rim, and a shadow on the plane
    auto block = [&](float X0, float X1, float sC, float depth, float h0, float h1, ImU32 col, float alpha, bool outline, float glow,
                     const char* lab, float* topY) {
        const float s0 = sC - depth * 0.5f, s1 = sC + depth * 0.5f;
        dl->AddQuadFilled(P2(X0 - 1.f, s0 - 0.8f, 0.05f), P2(X1 + 1.f, s0 - 0.8f, 0.05f), P2(X1 + 1.f, s1 + 0.8f, 0.05f),
                          P2(X0 - 1.f, s1 + 0.8f, 0.05f), IM_COL32(0, 0, 0, (int)(80 * alpha)));  // shadow
        const ImVec2 f0 = P2(X0, s0, h0), f1 = P2(X1, s0, h0), t0 = P2(X0, s0, h1), t1 = P2(X1, s0, h1);  // front face
        const ImVec2 t2 = P2(X1, s1, h1), t3 = P2(X0, s1, h1);                                          // top's far edge
        if (glow > 0) {
            for (int L = 3; L >= 1; --L) {
                const float g = L * 1.2f * glow;
                dl->AddQuadFilled(P2(X0 - g, s0, h0 - g), P2(X1 + g, s0, h0 - g), P2(X1 + g, s0, h1 + g), P2(X0 - g, s0, h1 + g),
                                  withAlpha(col, 0.12f * glow * alpha));
            }
        }
        dl->AddQuadFilled(t0, t1, t2, t3, withAlpha(lerpColor(col, IM_COL32(255, 255, 255, 255), 0.35f), alpha));  // top rim
        dl->AddQuadFilled(f0, f1, t1, t0, withAlpha(col, alpha));                                                    // front
        const ImVec2 hiA = P2(X0, s0, h1 - (h1 - h0) * 0.3f), hiB = P2(X1, s0, h1 - (h1 - h0) * 0.3f);
        dl->AddQuadFilled(hiA, hiB, t1, t0, IM_COL32(255, 255, 255, (int)(60 * alpha)));  // light along its top
        const ImVec2 fq[4] = {f0, f1, t1, t0};
        dl->AddPolyline(fq, 4, IM_COL32(0, 0, 0, (int)(120 * alpha)), ImDrawFlags_Closed, 1.f);
        if (outline) dl->AddPolyline(fq, 4, IM_COL32(255, 255, 255, (int)(220 * alpha)), ImDrawFlags_Closed, 1.5f * s);
        if (lab && lab[0]) {
            const ImVec2 c((f0.x + f1.x + t0.x + t1.x) * 0.25f, (f0.y + f1.y + t0.y + t1.y) * 0.25f);
            const float hgt = std::fabs(f0.y - t0.y);
            const float fs = std::clamp(hgt * 0.95f, 8.f * s, fsBase * 1.3f);
            const ImVec2 ts = boldFont()->CalcTextSizeA(fs, FLT_MAX, 0, lab);
            if (f1.x - f0.x > ts.x * 0.9f && hgt > 7 * s)
                dl->AddText(boldFont(), fs, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), IM_COL32(18, 18, 20, (int)(255 * alpha)), lab);
        }
        if (topY) *topY = std::min({*topY, t0.y, t2.y, t3.y});
    };
    int iEnd = iStart;
    while (iEnd < (int)tl->events.size() && tl->events[iEnd].time < pos + look * 1.15) ++iEnd;
    for (int i = iEnd - 1; i >= iStart; --i) {  // far ones first
        const TimelineEvent& e = tl->events[i];
        const float tt = Tn(e.time);
        const float passed = (float)((pos - e.time) / speed);  // real seconds since it reached its string
        if (passed > 0.3f) continue;
        const Judge j = i < (int)results_.size() ? results_[i].judge : Judge::Pending;
        const float alpha = passed > 0 ? std::max(0.f, 1.f - passed / 0.3f) : std::clamp((1.15f - tt) * 4.f, 0.f, 1.f);
        const float glow = (j == Judge::Pending && tt >= 0 && tt < 0.1f) ? 1.f - tt / 0.1f : 0.f;
        float topY = 1e9f, sumX = 0;
        int shown = 0;
        int order[16];
        const int cnt = std::min(e.noteCount, 16);
        for (int k = 0; k < cnt; ++k) order[k] = e.firstNote + k;
        std::sort(order, order + cnt, [&](int a, int b) { return tl->notes[a].string < tl->notes[b].string; });  // far strings first
        for (int k = 0; k < cnt; ++k) {
            const TimelineNote& n = tl->notes[order[k]];
            if (n.fret > kMaxFret || (n.flags & NF_TieFromPrev)) continue;
            ImU32 col = stringColor(n.string);
            if (j != Judge::Pending) col = judgeColor(j);
            if (j == Judge::Miss) col = IM_COL32(85, 88, 96, 255);
            if (n.fret == 0) {  // open string: a bar across the highway that settles onto its string
                const float sC = rideS(stringS(n.string, Xc), tt);
                block(XhL + 2.f, XhR, sC, 2.f, 0.4f, 1.6f, col, alpha * 0.7f, false, 0.f, nullptr, nullptr);
                float ppm;
                const ImVec2 m = proj(W3(Xc, sC, 2.8f), &ppm);
                const float r = std::max(7.f * s, 3.4f * ppm);
                dl->AddCircleFilled(m, r, withAlpha(col, alpha));
                const float fs = std::clamp(r * 1.3f, 9.f * s, fsBase * 1.2f);
                const ImVec2 ts = boldFont()->CalcTextSizeA(fs, FLT_MAX, 0, "0");
                dl->AddText(boldFont(), fs, ImVec2(m.x - ts.x * 0.5f, m.y - ts.y * 0.5f), IM_COL32(18, 18, 20, (int)(255 * alpha)), "0");
                topY = std::min(topY, m.y - r);
                sumX += m.x;
                ++shown;
                continue;
            }
            const float X = fingerX(n.fret);
            if (!inView(X)) continue;
            const float sC = rideS(stringS(n.string, X), tt);
            const float bw = std::clamp(0.5f * (fretX((float)n.fret) - fretX(n.fret - 1.f)), 9.f, 15.f);
            // Sustain: a ribbon up the highway behind the note
            if (n.dur > 0.3 && !(n.flags & NF_Dead)) {
                const float s1 = rideS(stringS(n.string, X), Tn(e.time + n.dur));
                if (s1 > sC + 1.f)
                    dl->AddQuadFilled(P2(X - bw * 0.15f, sC, 0.3f), P2(X + bw * 0.15f, sC, 0.3f), P2(X + bw * 0.15f, s1, 0.3f),
                                      P2(X - bw * 0.15f, s1, 0.3f), withAlpha(col, 0.38f * alpha));
            }
            char lab[12];
            if (n.flags & NF_Dead) std::snprintf(lab, sizeof lab, "x");
            else if (settings_.noteNames) std::snprintf(lab, sizeof lab, "%d %s", n.fret, pitchClassName(n.midi));
            else std::snprintf(lab, sizeof lab, "%d", n.fret);
            if (i == nextEv && holding) {  // wait mode: a cyan halo around the tile it is waiting for
                const float g = 1.5f + 1.f * wpulse, sf = sC - 1.6f;
                dl->AddQuadFilled(P2(X - bw * 0.5f - g, sf, 0.6f - g), P2(X + bw * 0.5f + g, sf, 0.6f - g), P2(X + bw * 0.5f + g, sf, 7.f + g),
                                  P2(X - bw * 0.5f - g, sf, 7.f + g), withAlpha(P.cyan, 0.35f + 0.3f * wpulse));
            }
            block(X - bw * 0.5f, X + bw * 0.5f, sC, 3.2f, 0.6f, 7.f, col, alpha, i == nextEv, glow, lab, &topY);
            sumX += P2(X, sC, 4.f).x;
            ++shown;
        }
        if (!e.chordName.empty() && tt > 0.05f && shown > 0 && topY < 1e8f) {
            const float fs = std::max(10.f * s, fsBase * 1.05f);
            const ImVec2 ts = boldFont()->CalcTextSizeA(fs, FLT_MAX, 0, e.chordName.c_str());
            dl->AddText(boldFont(), fs, ImVec2(sumX / shown - ts.x * 0.5f, topY - ts.y - 3 * s), withAlpha(P.text, alpha), e.chordName.c_str());
        }
    }

    // ---- sparks where a note was judged
    for (int i = iStart; i < (int)tl->events.size() && i < (int)results_.size() && tl->events[i].time < pos + 1.0; ++i) {
        const Judge j = results_[i].judge;
        if (j == laneJudged_[i]) continue;
        laneJudged_[i] = j;
        if (j == Judge::Pending) continue;  // reset for the next loop
        const TimelineEvent& e = tl->events[i];
        const bool hit = j == Judge::Perfect || j == Judge::Good || j == Judge::Ok;
        for (int k = 0; k < e.noteCount; ++k) {
            const TimelineNote& n = tl->notes[e.firstNote + k];
            const float X = n.fret == 0 ? Xc : fingerX(std::min(n.fret, kMaxFret));
            if (!inView(X)) continue;
            const ImVec2 at = P2(X, stringS(n.string, X), stringH(X));
            spawnSparks(at, hit ? stringColor(n.string) : P.red, hit ? (j == Judge::Perfect ? 16 : 11) : 4, i);
        }
    }
    drawSparks(dl, dt);

    // ---- labels: fret numbers under the neck, string names at the right edge
    for (int fr = 1; fr <= kMaxFret; ++fr) {
        const float X = colX(fr);
        const ImVec2 m = P2(X, -boardHalf(X), -kNeckDepth);
        if (m.x < p.x + 8 * s || m.x > q.x - 8 * s) continue;
        char lab[8];
        std::snprintf(lab, sizeof lab, "%d", fr);
        const bool hot = hotFret[fr];
        const bool dot = fr == 3 || fr == 5 || fr == 7 || fr == 9 || fr == 12 || fr == 15 || fr == 17;
        const float fs = fsBase * (hot ? 1.25f : 1.f);
        const ImVec2 ts = boldFont()->CalcTextSizeA(fs, FLT_MAX, 0, lab);
        dl->AddText(boldFont(), fs, ImVec2(m.x - ts.x * 0.5f, m.y + 3 * s), hot ? P.accent2 : dot ? P.text : P.textDim, lab);
    }
    {
        const float xLab = q.x - 14 * s;
        for (int st = 0; st < 6; ++st) {
            float lo = Xc, hi = Xc + 3000.f;
            for (int it = 0; it < 24; ++it) {
                const float mid = 0.5f * (lo + hi);
                (P2(mid, stringS(st, mid), stringH(mid)).x < xLab ? lo : hi) = mid;
            }
            const ImVec2 a = P2(lo, stringS(st, lo), stringH(lo));
            dl->AddText(boldFont(), fsBase * 0.9f, ImVec2(xLab, a.y - fsBase * 0.5f), withAlpha(stringColor(st), 0.95f), stringLabel(st));
        }
    }

    drawLaneHud(dl, p, q);
    dl->PopClipRect();

    if (hovered) {
        ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
        const float wv = ImGui::GetIO().MouseWheel;
        if (wv != 0) settings_.zoom = std::clamp(settings_.zoom * (wv > 0 ? 1.1f : 1.f / 1.1f), 0.5f, 2.5f);
    }
}

// Sparks where a note was judged: a burst from `at`, falling under gravity (screen space)
void App::spawnSparks(ImVec2 at, ImU32 col, int count, int seed) {
    const float s = S();
    for (int m = 0; m < count; ++m) {
        const float ang = 3.14159f * (1.1f + 0.8f * ((m * 37 + seed * 13) % 100) / 100.f);
        const float sp = (90.f + ((m * 53 + seed * 7) % 100) * 2.2f) * s;
        sparks_.push_back({at, ImVec2(std::cos(ang) * sp, std::sin(ang) * sp), 1.f, col});
    }
    if (sparks_.size() > 600) sparks_.erase(sparks_.begin(), sparks_.begin() + 200);
}

void App::drawSparks(ImDrawList* dl, float dt) {
    const float s = S();
    for (size_t i = 0; i < sparks_.size();) {
        Spark& sp = sparks_[i];
        sp.life -= dt * 2.2f;
        if (sp.life <= 0) {
            sparks_[i] = sparks_.back();
            sparks_.pop_back();
            continue;
        }
        sp.vel.y += 520.f * s * dt;
        sp.pos.x += sp.vel.x * dt;
        sp.pos.y += sp.vel.y * dt;
        dl->AddCircleFilled(sp.pos, (2.4f * sp.life + 0.6f) * s, withAlpha(sp.col, sp.life));
        ++i;
    }
}

// Over a 3D view: the section (or the trainer's phrase), the streak counter, the count-in or "waiting", and the banner
void App::drawLaneHud(ImDrawList* dl, ImVec2 p, ImVec2 q) {
    const float s = S(), fsBase = ImGui::GetFontSize();
    const float W = q.x - p.x, H = q.y - p.y;
    auto tl = practice_.timeline();
    PracticeAudio& pa = practice_.audio();
    std::string head, sub;
    if (trainerOn_) {
        head = phraseLabel(trainer_.phrase());
        char b[96];
        std::snprintf(b, sizeof b, tr("loop %d \xc2\xb7 %d%% speed \xc2\xb7 goal %d%%"), (int)trainer_.loops().size() + 1, trainer_.speedPct(),
                      trainer_.config().goalPct);
        sub = b;
    } else if (tl) {
        for (auto& sec : tl->sections)
            if (sec.first <= heardPos_ + 1e-6) head = loc(sec.second);
    }
    if (!head.empty()) dl->AddText(boldFont(), fsBase * 1.15f, ImVec2(p.x + 12 * s, p.y + 8 * s), P.accent, head.c_str());
    if (!sub.empty()) dl->AddText(ImVec2(p.x + 12 * s, p.y + 10 * s + fsBase * 1.2f), P.textDim, sub.c_str());
    const int combo = stats_.combo;
    if (combo > 0) {
        const float heat = std::min(1.f, combo / 16.f);
        char b[16];
        std::snprintf(b, sizeof b, "%d\xc3\x97", combo);  // multiplication sign
        const float big = fsBase * (1.5f + 0.5f * heat);
        const ImVec2 ts = boldFont()->CalcTextSizeA(big, FLT_MAX, 0, b);
        const ImU32 c = heat < 0.5f ? lerpColor(P.text, P.accent2, heat * 2) : lerpColor(P.accent2, P.accent, heat * 2 - 1);
        dl->AddText(boldFont(), big, ImVec2(q.x - 14 * s - ts.x, p.y + 6 * s), c, b);
        const char* lab = tr("streak");
        dl->AddText(ImVec2(q.x - 14 * s - TextWidth(lab), p.y + 8 * s + ts.y), P.textDim, lab);
    }
    if (pa.state() == TransportState::CountIn) {
        char b[16];
        std::snprintf(b, sizeof b, "%d", std::max(1, (int)std::ceil(pa.countInLeft())));
        const float fs = ImGui::GetStyle().FontSizeBase * 4.f;
        const ImVec2 ts = boldFont()->CalcTextSizeA(fs, FLT_MAX, 0, b);
        dl->AddText(boldFont(), fs, ImVec2(p.x + W * 0.5f - ts.x * 0.5f, p.y + H * 0.25f - ts.y * 0.5f), withAlpha(P.yellow, 0.85f), b);
    } else if (pa.holding()) {
        const char* t = tr("Waiting for you...");
        dl->AddText(boldFont(), fsBase * 1.1f, ImVec2(p.x + W * 0.5f - TextWidth(t) * 0.55f, p.y + 10 * s), P.cyan, t);
    }
    drawLaneBanner(dl, p, q);
}

}  // namespace gs
