// Offline tests of the 3D guitar scene's geometry (no OpenGL needed): fret spacing, string layout, note positions and
// the meshes and instances handed to the GPU.
#include <cmath>
#include <cstdio>

#include "scene/GuitarCamera.h"
#include "scene/GuitarGeometry.h"
#include "scene/NoteAnimator.h"

using namespace gs::scene;

static int g_fail = 0;
#define CHECK(c)                                                  \
    do {                                                          \
        if (!(c)) {                                               \
            std::printf("  [FAIL] line %d: %s\n", __LINE__, #c);  \
            ++g_fail;                                             \
        }                                                         \
    } while (0)

static bool near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }
static bool near(const glm::vec3& a, const glm::vec3& b) { return glm::length(a - b) < 1e-4f; }

static void meshOk(const Mesh& m, const char* what) {
    bool ok = !m.vertices.empty() && !m.indices.empty() && m.indices.size() % 3 == 0;
    for (uint32_t i : m.indices) ok = ok && i < m.vertices.size();
    for (const Vertex& v : m.vertices) ok = ok && near(glm::length(v.normal), 1.f, 1e-3f);
    if (!ok) std::printf("  mesh: %s\n", what);
    CHECK(ok);
}

static void frets() {
    std::printf("== Frets ==\n");
    const GuitarSpec g;
    CHECK(near(fretZ(g, 0.f), 0.f));
    CHECK(near(fretZ(g, 12.f), g.scaleLength * 0.5f));     // the 12th fret halves the string
    CHECK(near(fretZ(g, 24.f), g.scaleLength * 0.75f));
    for (int n = 1; n < g.frets; ++n)  // each fret is closer to the next than the one before
        CHECK(fretZ(g, n + 1.f) - fretZ(g, (float)n) < fretZ(g, (float)n) - fretZ(g, n - 1.f));
    CHECK(near(boardHalfWidth(g, 0.f) * 2.f, g.boardWidthNut));
    CHECK(near(boardHalfWidth(g, fretZ(g, 12.f)) * 2.f, g.boardWidth12));
    CHECK(boardEndZ(g) > fretZ(g, (float)g.frets));
}

static void strings() {
    std::printf("== Strings and notes ==\n");
    const GuitarSpec g;
    CHECK(near(stringX(g, 0, 0.f), g.stringSpreadNut * 0.5f));    // high e on the +X side
    CHECK(near(stringX(g, 5, 0.f), -g.stringSpreadNut * 0.5f));   // low E on the -X side
    for (int s = 0; s < 5; ++s) CHECK(stringX(g, s, 10.f) > stringX(g, s + 1, 10.f));
    for (int s = 0; s < 6; ++s) {
        CHECK(stringY(g, s, 0.f) > 0.f);                                  // above the fretboard
        CHECK(stringY(g, s, fretZ(g, 12.f)) > g.fretHeight);              // and above the frets
        CHECK(stringY(g, s, fretZ(g, 12.f)) > stringY(g, s, fretZ(g, 1.f)));  // action rises toward the body
    }
    CHECK(!isWound(0) && !isWound(2) && isWound(3) && isWound(5));
    const glm::vec3 n = getNotePosition(g, 5, 3);  // low E, 3rd fret
    CHECK(n.z > fretZ(g, 2.f) && n.z < fretZ(g, 3.f));
    CHECK(n.z - fretZ(g, 2.f) > fretZ(g, 3.f) - n.z);  // just behind the fret wire
    CHECK(n.x < 0.f && near(n.x, stringX(g, 5, n.z)));
    CHECK(n.y > stringY(g, 5, n.z));
    CHECK(getNotePosition(g, 0, 0).z > 0.f && getNotePosition(g, 0, 0).z < fretZ(g, 1.f));
}

static void meshes() {
    std::printf("== Meshes and instances ==\n");
    const GuitarSpec g;
    meshOk(makeFretboard(g), "fretboard");
    meshOk(makeNeck(g), "neck");
    meshOk(makeNut(g), "nut");
    meshOk(makeUnitFret(12, 48), "fret");
    meshOk(makeUnitCylinder(16), "cylinder");
    meshOk(makeUnitDisc(32), "disc");
    CHECK((int)fretInstances(g).size() == g.frets);
    const auto st = stringInstances(g);
    CHECK(st.size() == 18);  // along the neck, nut to post, wound round the post
    // A string's instance maps the unit cylinder's axis onto the string: start at the nut, along +Z
    const glm::vec4 a = st[5].model * glm::vec4(0.f, 0.f, 0.f, 1.f), b = st[5].model * glm::vec4(0.f, 0.f, 1.f, 1.f);
    CHECK(near(a.z, 0.f) && b.z > boardEndZ(g) && near(a.x, stringX(g, 5, 0.f)));
    CHECK(st[5].params.x == 1.f && st[0].params.x == 0.f);
    const auto in = inlayInstances(g);
    CHECK(in.size() == 20);  // 8 single + 2 at the 12th on the face, the same on the side
    // Camera: looking down the neck by default, across it when yawed
    const GuitarCamera along = GuitarCamera::alongNeck(), across = GuitarCamera::acrossNeck();
    CHECK(along.forward().z > 0.9f && along.forward().y < 0.f);
    CHECK(across.forward().x > 0.9f && across.forward().y < 0.f);
}

static void headstock() {
    std::printf("== Headstock ==\n");
    const GuitarSpec g;
    meshOk(makeHeadstock(g), "headstock");
    meshOk(makeTrussCover(g), "truss cover");
    const HeadstockFrame f = headstockFrame(g);
    CHECK(f.origin.z < -g.nutLength);                                  // starts behind the nut
    CHECK(f.at(10.f, 0.f, 0.f).z < f.origin.z && f.at(10.f, 0.f, 0.f).y < f.origin.y);  // angled back and down
    CHECK(near(glm::dot(f.along, f.up), 0.f) && near(glm::length(f.up), 1.f));
    for (int st = 0; st < 6; ++st) {
        float a, s;
        tunerPostSpot(st, a, s);
        CHECK(a > 3.f && a < g.headLength - 2.f);
        CHECK(st >= 3 ? s < 0.f : s > 0.f);  // bass tuners on the low E side
    }
    // Strings fan out from the nut to their posts without crossing: on each side, at every point along the headstock the
    // strings stay in their order across it (until each reaches its post)
    for (int side = 0; side < 2; ++side) {
        const int order[3] = {side ? 2 : 3, side ? 1 : 4, side ? 0 : 5};  // nearest the middle first
        for (float a = 0.5f; a < 12.f; a += 0.5f) {
            float prev = 0.f;
            bool first = true;
            for (int k = 0; k < 3; ++k) {
                float pa, ps;
                tunerPostSpot(order[k], pa, ps);
                if (a > pa) continue;  // this string has reached its post
                const float s0 = stringX(g, order[k], 0.f), s1 = ps + (ps < 0.f ? g.postRadius : -g.postRadius);
                const float x = s0 + (s1 - s0) * (a / pa);
                if (!first) CHECK(std::fabs(x) > std::fabs(prev));
                prev = x;
                first = false;
            }
        }
    }
    CHECK(tunerCylinderInstances(g).size() == 12 && tunerKeyInstances(g).size() == 6 && tunerDiscInstances(g).size() == 8);
}

static void notes() {
    std::printf("== Notes ==\n");
    const GuitarSpec g;
    NoteStyle st;
    for (int i = 0; i < 6; ++i) st.stringColor[i] = glm::vec3(0.1f * (i + 1));
    const NoteAnimator anim;
    // A note due now rests on its string, just above it; earlier it is farther out along the highway
    const glm::vec3 rest = getNotePosition(g, 5, 3), now = NoteAnimator::tileCentre(g, st, 5, 3, 0.f);
    CHECK(near(now.x, rest.x) && near(now.z, rest.z) && now.y > rest.y);
    const glm::vec3 early = NoteAnimator::tileCentre(g, st, 5, 3, 1.f);
    CHECK(near(early.x - rest.x, st.travelSpeed) && near(early.z, rest.z));
    CHECK(near(NoteAnimator::tileCentre(g, st, 5, 3, -0.5f).x, rest.x));  // stays on its string once due
    CHECK(near(NoteAnimator::lookahead(st), st.spawnDistance / st.travelSpeed));

    NoteFrame f;
    NoteEvent n;
    n.string = 5;
    n.fret = 3;
    n.timeUntil = 0.6f;
    anim.build(g, st, {n}, {}, f);
    CHECK(f.boxes.size() == 1 && f.labels.size() == 1 && f.labels[0].fret == 3);
    CHECK(f.rings.size() == 1);   // its finger ring shows ahead of time
    CHECK(f.glows.empty());       // no glow yet
    CHECK(!f.lines.empty());      // lane lines
    n.timeUntil = 0.2f;
    anim.build(g, st, {n}, {}, f);
    CHECK(f.glows.size() == 1);   // glowing as it arrives
    n.timeUntil = NoteAnimator::lookahead(st) + 1.f;  // not here yet
    anim.build(g, st, {n}, {}, f);
    CHECK(f.boxes.empty() && f.labels.empty());
    n.timeUntil = -0.1f;  // played
    n.state = NoteState::Hit;
    anim.build(g, st, {n}, {}, f);
    CHECK(f.stringGlow[5] > 0.f && f.boxes.size() == 1 && f.glows.size() == 1 && f.rings.size() == 1);
    CHECK(near(glm::vec3(f.boxes[0].color), st.hitColor));
    n.timeUntil = -1.f;  // long gone
    anim.build(g, st, {n}, {}, f);
    CHECK(f.boxes.empty());

    // Chord: one tile per string, each on its own string
    NoteEvent a = n, b = n;
    a.state = b.state = NoteState::Pending;
    a.timeUntil = b.timeUntil = 0.f;
    a.string = 4;
    a.fret = 2;
    b.string = 3;
    b.fret = 2;
    anim.build(g, st, {a, b}, {}, f);
    CHECK(f.labels.size() == 2 && f.labels[0].centre.x < f.labels[1].centre.x);  // A is nearer the player than D
    // Sustain: a tail behind the tile
    a.duration = 1.f;
    a.timeUntil = 0.5f;
    anim.build(g, st, {a}, {}, f);
    CHECK(f.boxes.size() == 2);
    // Open string: a bar along the neck plus its "0" tile, and the string lights up as it comes
    NoteEvent o;
    o.string = 0;
    o.fret = 0;
    o.timeUntil = 0.5f;
    anim.build(g, st, {o}, {}, f);
    CHECK(f.boxes.size() == 2 && f.labels.size() == 1 && f.labels[0].fret == 0 && f.stringGlow[0] > 0.f && f.rings.empty());
    CHECK(f.labels[0].centre.z < 0.5f * (st.viewZ0 + st.viewZ1));  // its tile sits at the nut end, clear of fretted notes
    NoteStyle nut = st, high = st;
    nut.viewZ0 = 0.5f;  // nut in view: the tile sits between the nut and fret 1, clear of fret-1 notes
    high.viewZ0 = 20.f;
    CHECK(NoteAnimator::openTileZ(nut) > 0.f && NoteAnimator::openTileZ(nut) + 0.6f < fretZ(g, 1.f) * 0.5f + 0.9f);
    CHECK(NoteAnimator::openTileZ(nut) + NoteAnimator::tileWidth(g, 0) * 0.5f <
          getNotePosition(g, 1, 1).z - NoteAnimator::tileWidth(g, 1) * 0.5f);
    CHECK(NoteAnimator::openTileZ(high) > high.viewZ0);  // up the neck: just inside the view's left end
    nut.viewZ0 = 0.51f;
    CHECK(std::fabs(NoteAnimator::openTileZ(nut) - 0.8f) < 0.05f);  // no jump as the nut leaves the view
    // Strings the next note doesn't use dim as it comes; none dim when nothing is next
    NoteEvent d;
    d.string = 2;
    d.fret = 2;
    d.next = true;
    d.timeUntil = 0.2f;
    anim.build(g, st, {d}, {}, f);
    CHECK(f.stringDim[2] == 0.f && f.stringDim[0] > 0.f && f.stringDim[5] > 0.f);
    d.next = false;
    anim.build(g, st, {d}, {}, f);
    CHECK(f.stringDim[0] == 0.f && f.stringDim[5] == 0.f);
    // Beats inside the lookahead become lines; ones beyond it do not
    NoteFrame none;
    anim.build(g, st, {}, {}, none);
    anim.build(g, st, {}, {{1.f, true}, {0.5f, false}, {NoteAnimator::lookahead(st) + 1.f, false}}, f);
    CHECK(f.lines.size() == none.lines.size() + 2);
}

int main() {
    frets();
    strings();
    meshes();
    headstock();
    notes();
    std::printf(g_fail ? "%d FAILED\n" : "All scene tests passed\n", g_fail);
    return g_fail ? 1 : 0;
}
