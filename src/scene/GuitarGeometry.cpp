#include "scene/GuitarGeometry.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace gs::scene {

namespace {

constexpr float kPi = 3.14159265f;

float lerp(float a, float b, float t) { return a + (b - a) * t; }
float halfScale(const GuitarSpec& g, float z) { return std::max(0.f, z) / (g.scaleLength * 0.5f); }  // 0 at the nut, 1 at fret 12

uint32_t add(Mesh& m, glm::vec3 p, glm::vec3 n, glm::vec2 uv) {
    m.vertices.push_back({p, glm::normalize(n), uv});
    return (uint32_t)m.vertices.size() - 1;
}
void tri(Mesh& m, uint32_t a, uint32_t b, uint32_t c) { m.indices.insert(m.indices.end(), {a, b, c}); }
void quad(Mesh& m, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    tri(m, a, b, c);
    tri(m, a, c, d);
}
// Grid of (rows + 1) x (cols + 1) vertices already added from `base`, row by row
void grid(Mesh& m, uint32_t base, int rows, int cols) {
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
            const uint32_t a = base + r * (cols + 1) + c;
            quad(m, a, a + 1, a + cols + 2, a + cols + 1);
        }
}

}  // namespace

float fretZ(const GuitarSpec& g, float n) { return g.scaleLength * (1.f - std::pow(2.f, -n / 12.f)); }
float boardEndZ(const GuitarSpec& g) { return fretZ(g, (float)g.frets) + g.boardOverhang; }
float boardHalfWidth(const GuitarSpec& g, float z) { return 0.5f * lerp(g.boardWidthNut, g.boardWidth12, halfScale(g, z)); }
float boardDrop(const GuitarSpec& g, float x) { return x * x / (2.f * g.boardRadius); }
float stringX(const GuitarSpec& g, int string, float z) {
    const float spread = lerp(g.stringSpreadNut, g.stringSpreadBridge, std::max(0.f, z) / g.scaleLength);
    return (2.5f - (float)std::clamp(string, 0, 5)) / 5.f * spread;
}
float stringY(const GuitarSpec& g, int string, float z) {
    const int s = std::clamp(string, 0, 5);
    const float bottom = lerp(g.nutSlot, g.fretHeight + g.action12, halfScale(g, z));  // a straight line from the nut
    return bottom + g.gauge[s] * 0.5f - boardDrop(g, stringX(g, s, z));                 // over the curved face
}
bool isWound(int string) { return string >= 3; }

glm::vec3 getNotePosition(const GuitarSpec& g, int string, int fret) {
    const int s = std::clamp(string, 0, 5);
    const float z = fret <= 0 ? 0.8f : fretZ(g, fret - 1.f) + 0.7f * (fretZ(g, (float)fret) - fretZ(g, fret - 1.f));
    return {stringX(g, s, z), stringY(g, s, z) + g.gauge[s] * 0.5f + 0.06f, z};
}

Mesh makeFretboard(const GuitarSpec& g) {
    Mesh m;
    const float z0 = 0.f, z1 = boardEndZ(g);
    const int nx = 24, nz = 16;
    // Face: curved to the fretboard's radius
    uint32_t base = (uint32_t)m.vertices.size();
    for (int iz = 0; iz <= nz; ++iz) {
        const float z = lerp(z0, z1, (float)iz / nz);
        for (int ix = 0; ix <= nx; ++ix) {
            const float t = -1.f + 2.f * ix / nx;
            const float x = t * boardHalfWidth(g, z);
            add(m, {x, -boardDrop(g, x), z}, {x / g.boardRadius, 1.f, 0.f}, {t, z});
        }
    }
    grid(m, base, nz, nx);
    // Edges (the taper tilts them slightly)
    const float taper = 0.5f * (g.boardWidth12 - g.boardWidthNut) / (g.scaleLength * 0.5f);
    for (float side : {-1.f, 1.f}) {
        base = (uint32_t)m.vertices.size();
        for (int iz = 0; iz <= nz; ++iz) {
            const float z = lerp(z0, z1, (float)iz / nz);
            const float x = side * boardHalfWidth(g, z);
            add(m, {x, -boardDrop(g, x), z}, {side, 0.f, -taper}, {z, 0.f});
            add(m, {x, -g.boardThickness, z}, {side, 0.f, -taper}, {z, 1.f});
        }
        grid(m, base, nz, 1);
    }
    // Ends
    for (float z : {z0, z1}) {
        base = (uint32_t)m.vertices.size();
        for (int ix = 0; ix <= nx; ++ix) {
            const float x = (-1.f + 2.f * ix / nx) * boardHalfWidth(g, z);
            add(m, {x, -boardDrop(g, x), z}, {0.f, 0.f, z == z0 ? -1.f : 1.f}, {x, 0.f});
            add(m, {x, -g.boardThickness, z}, {0.f, 0.f, z == z0 ? -1.f : 1.f}, {x, 1.f});
        }
        for (int ix = 0; ix < nx; ++ix) {
            const uint32_t a = base + ix * 2;
            quad(m, a, a + 2, a + 3, a + 1);
        }
    }
    return m;
}

Mesh makeNeck(const GuitarSpec& g) {
    Mesh m;
    const float zA = headstockFrame(g).origin.z, zB = boardEndZ(g);  // from where the headstock starts
    const int nTheta = 24, nz = 16;
    auto halfW = [&](float z) { return boardHalfWidth(g, std::max(0.f, z)); };
    auto depth = [&](float z) { return lerp(g.neckDepthNut, g.neckDepth12, halfScale(g, z)); };
    // Rounded back: half an ellipse under the fretboard
    uint32_t base = (uint32_t)m.vertices.size();
    for (int iz = 0; iz <= nz; ++iz) {
        const float z = lerp(zA, zB, (float)iz / nz);
        const float a = halfW(z), b = depth(z);
        for (int it = 0; it <= nTheta; ++it) {
            const float th = kPi * it / nTheta;
            add(m, {a * std::cos(th), -g.boardThickness - b * std::sin(th), z}, {std::cos(th) / a, -std::sin(th) / b, 0.f},
                {(float)it / nTheta, z});
        }
    }
    grid(m, base, nz, nTheta);
    // Flat top where there is no fretboard (behind the nut)
    {
        const float a = halfW(0.f), y = -g.boardThickness;
        const uint32_t p0 = add(m, {-a, y, zA}, {0, 1, 0}, {0, 0}), p1 = add(m, {a, y, zA}, {0, 1, 0}, {1, 0});
        const uint32_t p2 = add(m, {a, y, -g.nutLength}, {0, 1, 0}, {1, 1}), p3 = add(m, {-a, y, -g.nutLength}, {0, 1, 0}, {0, 1});
        quad(m, p0, p1, p2, p3);
    }
    // Ends
    for (float z : {zA, zB}) {
        const float a = halfW(z), b = depth(z), nzz = z == zA ? -1.f : 1.f;
        const uint32_t c = add(m, {0.f, -g.boardThickness - b * 0.4f, z}, {0, 0, nzz}, {0.5f, 0.5f});
        uint32_t prev = 0;
        for (int it = 0; it <= nTheta; ++it) {
            const float th = kPi * it / nTheta;
            const uint32_t v = add(m, {a * std::cos(th), -g.boardThickness - b * std::sin(th), z}, {0, 0, nzz}, {0, 0});
            if (it > 0) tri(m, c, prev, v);
            prev = v;
        }
        const uint32_t l = add(m, {-a, -g.boardThickness, z}, {0, 0, nzz}, {0, 0}), r = add(m, {a, -g.boardThickness, z}, {0, 0, nzz}, {0, 0});
        tri(m, c, l, r);
    }
    return m;
}

Mesh makeNut(const GuitarSpec& g) {
    Mesh m;
    const float a = boardHalfWidth(g, 0.f) + 0.03f;
    const glm::vec3 lo(-a, -g.boardThickness, -g.nutLength), hi(a, g.nutHeight, 0.f);
    auto face = [&](glm::vec3 n, glm::vec3 p0, glm::vec3 p1, glm::vec3 p2, glm::vec3 p3) {
        quad(m, add(m, p0, n, {0, 0}), add(m, p1, n, {1, 0}), add(m, p2, n, {1, 1}), add(m, p3, n, {0, 1}));
    };
    face({0, 1, 0}, {lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z});  // top
    face({0, 0, 1}, {lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z});  // toward the frets
    face({0, 0, -1}, {lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {lo.x, hi.y, lo.z}); // toward the headstock
    face({-1, 0, 0}, {lo.x, lo.y, lo.z}, {lo.x, lo.y, hi.z}, {lo.x, hi.y, hi.z}, {lo.x, hi.y, lo.z}); // bass end
    face({1, 0, 0}, {hi.x, lo.y, lo.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {hi.x, hi.y, lo.z});  // treble end
    return m;
}

Mesh makeUnitFret(int profileSegments, int lengthSegments) {
    Mesh m;
    const uint32_t base = (uint32_t)m.vertices.size();
    for (int ix = 0; ix <= lengthSegments; ++ix) {
        const float x = -1.f + 2.f * ix / lengthSegments;
        const float ax = std::fabs(x);
        // Fret ends are filed round: the crown shrinks to nothing over the last few percent
        const float e = ax < 0.95f ? 1.f : std::sqrt(std::max(0.f, 1.f - ((ax - 0.95f) / 0.05f) * ((ax - 0.95f) / 0.05f)));
        for (int ip = 0; ip <= profileSegments; ++ip) {
            const float ph = kPi * ip / profileSegments;
            const float y = std::sin(ph) * e, z = std::cos(ph) * (0.6f + 0.4f * e);
            add(m, {x, y, z}, {(x < 0 ? -1.f : 1.f) * (1.f - e) * 2.f, std::sin(ph), std::cos(ph)}, {(x + 1.f) * 0.5f, (float)ip / profileSegments});
        }
    }
    grid(m, base, lengthSegments, profileSegments);
    return m;
}

Mesh makeUnitCylinder(int sides) {
    Mesh m;
    const uint32_t base = (uint32_t)m.vertices.size();
    for (int iz = 0; iz <= 1; ++iz)
        for (int i = 0; i <= sides; ++i) {
            const float a = 2.f * kPi * i / sides;
            add(m, {std::cos(a), std::sin(a), (float)iz}, {std::cos(a), std::sin(a), 0.f}, {(float)i / sides, (float)iz});
        }
    grid(m, base, 1, sides);
    for (int iz = 0; iz <= 1; ++iz) {  // caps
        const float n = iz ? 1.f : -1.f;
        const uint32_t c = add(m, {0.f, 0.f, (float)iz}, {0, 0, n}, {0.5f, 0.5f});
        uint32_t prev = 0;
        for (int i = 0; i <= sides; ++i) {
            const float a = 2.f * kPi * i / sides;
            const uint32_t v = add(m, {std::cos(a), std::sin(a), (float)iz}, {0, 0, n}, {0, 0});
            if (i > 0) tri(m, c, prev, v);
            prev = v;
        }
    }
    return m;
}

Mesh makeUnitDisc(int sides) {
    Mesh m;
    const uint32_t c = add(m, {0, 0, 0}, {0, 1, 0}, {0.5f, 0.5f});
    uint32_t prev = 0;
    for (int i = 0; i <= sides; ++i) {
        const float a = 2.f * kPi * i / sides;
        const uint32_t v = add(m, {std::cos(a), 0.f, std::sin(a)}, {0, 1, 0}, {0.5f + 0.5f * std::cos(a), 0.5f + 0.5f * std::sin(a)});
        if (i > 0) tri(m, c, prev, v);
        prev = v;
    }
    return m;
}

Mesh makeUnitRing(int sides, float inner) {
    Mesh m;
    for (int i = 0; i <= sides; ++i) {
        const float a = 2.f * kPi * i / sides, c = std::cos(a), s = std::sin(a);
        add(m, {c, 0.f, s}, {0, 1, 0}, {1.f, (float)i / sides});
        add(m, {c * inner, 0.f, s * inner}, {0, 1, 0}, {0.f, (float)i / sides});
        if (i > 0) {
            const uint32_t b = (uint32_t)m.vertices.size() - 4;
            quad(m, b, b + 2, b + 3, b + 1);
        }
    }
    return m;
}

Mesh makeUnitQuad() {
    Mesh m;
    quad(m, add(m, {-1, 0, -1}, {0, 1, 0}, {0, 0}), add(m, {1, 0, -1}, {0, 1, 0}, {1, 0}), add(m, {1, 0, 1}, {0, 1, 0}, {1, 1}),
         add(m, {-1, 0, 1}, {0, 1, 0}, {0, 1}));
    return m;
}

Mesh makeUnitRoundedBox(int segments, float radius) {
    // A subdivided cube whose points are pulled onto a rounded box: flat faces, rounded edges and corners
    Mesh m;
    const float inner = 1.f - radius;
    const glm::vec3 axes[6][3] = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},  {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}}, {{0, 1, 0}, {0, 0, 1}, {1, 0, 0}},
                                  {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}}, {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},  {{0, 0, -1}, {0, 1, 0}, {1, 0, 0}}};
    for (const auto& f : axes) {
        const uint32_t base = (uint32_t)m.vertices.size();
        for (int j = 0; j <= segments; ++j)
            for (int i = 0; i <= segments; ++i) {
                const glm::vec3 v = f[0] + f[1] * (-1.f + 2.f * i / segments) + f[2] * (-1.f + 2.f * j / segments);
                const glm::vec3 c = glm::clamp(v, glm::vec3(-inner), glm::vec3(inner));
                const glm::vec3 d = v - c;
                const float len = glm::length(d);
                const glm::vec3 n = len > 1e-5f ? d / len : f[0];
                add(m, c + n * radius, n, {(float)i / segments, (float)j / segments});
            }
        grid(m, base, segments, segments);
    }
    return m;
}

std::vector<Instance> fretInstances(const GuitarSpec& g) {
    std::vector<Instance> out;
    for (int n = 1; n <= g.frets; ++n) {
        const float z = fretZ(g, (float)n);
        Instance in;
        in.model = glm::scale(glm::translate(glm::mat4(1.f), {0.f, 0.f, z}), {boardHalfWidth(g, z) - 0.01f, g.fretHeight, g.fretWidth * 0.5f});
        in.params = {0.f, 0.f, 0.f, 1.f};  // follows the fretboard's radius
        out.push_back(in);
    }
    return out;
}

namespace {

// The unit cylinder (along Z, radius 1) stretched from a to b with radius r
Instance cylinderBetween(const glm::vec3& a, const glm::vec3& b, float r) {
    const glm::vec3 d = b - a, dn = glm::normalize(d);
    const glm::vec3 ref = std::fabs(dn.y) > 0.9f ? glm::vec3(1.f, 0.f, 0.f) : glm::vec3(0.f, 1.f, 0.f);
    const glm::vec3 x = glm::normalize(glm::cross(ref, dn)), y = glm::cross(dn, x);
    Instance in;
    in.model = glm::mat4(glm::vec4(x * r, 0.f), glm::vec4(y * r, 0.f), glm::vec4(d, 0.f), glm::vec4(a, 1.f));
    return in;
}

// Outline of the headstock paddle (a, s) in cm, corners rounded; the straight edge at a = 0 meets the neck
std::vector<glm::vec2> headstockOutline() {
    return {{0.f, -2.2f},   {0.8f, -2.65f}, {1.8f, -3.35f}, {3.f, -4.f},     {4.2f, -4.35f}, {6.f, -4.5f},   {15.5f, -4.55f}, {17.2f, -4.3f},
            {18.4f, -3.7f}, {19.f, -3.f},   {19.25f, -2.2f}, {19.3f, -1.f},  {19.3f, 1.f},   {19.25f, 2.2f}, {19.f, 3.f},     {18.4f, 3.7f},
            {17.2f, 4.3f},  {15.5f, 4.55f}, {6.f, 4.5f},     {4.2f, 4.35f},  {3.f, 4.f},     {1.8f, 3.35f},  {0.8f, 2.65f},   {0.f, 2.2f}};
}

// A flat polygon (convex, in the headstock's frame) given thickness: top at hh = top, bottom at hh = top - thick
void extrude(Mesh& m, const HeadstockFrame& f, const std::vector<glm::vec2>& pts, float top, float thick) {
    glm::vec2 c(0.f);
    for (const glm::vec2& p : pts) c += p;
    c /= (float)pts.size();
    for (int side = 0; side < 2; ++side) {  // top and bottom faces: fans from the middle
        const float hh = side ? top - thick : top;
        const glm::vec3 n = side ? -f.up : f.up;
        const uint32_t ci = add(m, f.at(c.x, c.y, hh), n, c);
        const uint32_t first = (uint32_t)m.vertices.size();
        for (const glm::vec2& p : pts) add(m, f.at(p.x, p.y, hh), n, p);
        for (size_t i = 0; i < pts.size(); ++i) tri(m, ci, first + (uint32_t)i, first + (uint32_t)((i + 1) % pts.size()));
    }
    for (size_t i = 0; i < pts.size(); ++i) {  // the edge all round
        const glm::vec2 a = pts[i], b = pts[(i + 1) % pts.size()];
        glm::vec2 n2 = glm::normalize(glm::vec2(b.y - a.y, a.x - b.x));
        if (glm::dot(n2, 0.5f * (a + b) - c) < 0.f) n2 = -n2;
        const glm::vec3 n = f.along * n2.x + f.across * n2.y;
        quad(m, add(m, f.at(a.x, a.y, top), n, a), add(m, f.at(b.x, b.y, top), n, b), add(m, f.at(b.x, b.y, top - thick), n, b),
             add(m, f.at(a.x, a.y, top - thick), n, a));
    }
}

}  // namespace

HeadstockFrame headstockFrame(const GuitarSpec& g) {
    const float th = glm::radians(g.headAngleDeg);
    HeadstockFrame f;
    f.origin = {0.f, -g.boardThickness, -g.nutLength - 0.3f};  // the neck wood's surface, just behind the nut
    f.along = {0.f, -std::sin(th), -std::cos(th)};               // tilted back, away from the player's view
    f.across = {1.f, 0.f, 0.f};
    f.up = {0.f, std::cos(th), -std::sin(th)};
    return f;
}

void tunerPostSpot(int string, float& a, float& s) {
    const int st = std::clamp(string, 0, 5);
    const int k = st >= 3 ? st - 3 : 2 - st;  // 0: D or G, nearest the nut
    a = 4.4f + 3.8f * k;
    s = (st >= 3 ? -1.f : 1.f) * (1.9f + 0.55f * k);
}

Mesh makeHeadstock(const GuitarSpec& g) {
    Mesh m;
    extrude(m, headstockFrame(g), headstockOutline(), 0.f, g.headThickness);
    return m;
}

Mesh makeTrussCover(const GuitarSpec& g) {
    Mesh m;
    extrude(m, headstockFrame(g), {{0.3f, -0.7f}, {1.4f, -1.0f}, {2.7f, -0.7f}, {2.7f, 0.7f}, {1.4f, 1.0f}, {0.3f, 0.7f}}, 0.06f, 0.05f);
    return m;
}

std::vector<Instance> tunerCylinderInstances(const GuitarSpec& g) {
    const HeadstockFrame f = headstockFrame(g);
    std::vector<Instance> out;
    for (int st = 0; st < 6; ++st) {
        float a, s;
        tunerPostSpot(st, a, s);
        out.push_back(cylinderBetween(f.at(a, s, 0.f), f.at(a, s, g.postHeight), g.postRadius));  // post
        const float side = s < 0.f ? -1.f : 1.f;
        out.push_back(cylinderBetween(f.at(a, side * 4.2f, -0.55f), f.at(a, side * 5.7f, -0.55f), 0.12f));  // key shaft
    }
    return out;
}

std::vector<Instance> tunerDiscInstances(const GuitarSpec& g) {
    const HeadstockFrame f = headstockFrame(g);
    std::vector<Instance> out;
    auto disc = [&](const glm::vec3& c, float r) {  // the unit disc laid on the headstock's face
        Instance in;
        in.model = glm::mat4(glm::vec4(f.across * r, 0.f), glm::vec4(f.up, 0.f), glm::vec4(f.along * r, 0.f), glm::vec4(c, 1.f));
        out.push_back(in);
    };
    for (int st = 0; st < 6; ++st) {
        float a, s;
        tunerPostSpot(st, a, s);
        disc(f.at(a, s, 0.015f), 0.55f);  // bushing
    }
    disc(f.at(2.2f, -0.45f, 0.075f), 0.09f);  // cover screws
    disc(f.at(2.2f, 0.45f, 0.075f), 0.09f);
    return out;
}

std::vector<Instance> tunerKeyInstances(const GuitarSpec& g) {
    const HeadstockFrame f = headstockFrame(g);
    std::vector<Instance> out;
    for (int st = 0; st < 6; ++st) {
        float a, s;
        tunerPostSpot(st, a, s);
        const float side = s < 0.f ? -1.f : 1.f;
        Instance in;  // a flat oval key standing out from the side
        in.model = glm::mat4(glm::vec4(f.across * 0.65f, 0.f), glm::vec4(f.up * 0.6f, 0.f), glm::vec4(f.along * 0.17f, 0.f),
                             glm::vec4(f.at(a, side * 6.3f, -0.55f), 1.f));
        out.push_back(in);
    }
    return out;
}

std::vector<Instance> stringInstances(const GuitarSpec& g) {
    std::vector<Instance> out;
    const float zEnd = boardEndZ(g) + 2.f;
    const HeadstockFrame f = headstockFrame(g);
    auto add = [&](Instance in, int s, float windings) {
        in.params = {isWound(s) ? 1.f : 0.f, isWound(s) ? windings : 0.f, (float)s, 0.f};
        out.push_back(in);
    };
    for (int s = 0; s < 6; ++s) {  // along the neck
        const glm::vec3 a(stringX(g, s, 0.f), stringY(g, s, 0.f), 0.f), b(stringX(g, s, zEnd), stringY(g, s, zEnd), zEnd);
        add(cylinderBetween(a, b, g.gauge[s] * 0.5f), s, glm::length(b - a) * 38.f);  // ~38 windings per cm
    }
    for (int s = 0; s < 6; ++s) {  // over the nut to the tuner post, leaving the post on the side facing the middle
        float pa, ps;
        tunerPostSpot(s, pa, ps);
        const glm::vec3 a(stringX(g, s, 0.f), stringY(g, s, 0.f), -g.nutLength);
        const glm::vec3 b = f.at(pa, ps + (ps < 0.f ? 1.f : -1.f) * g.postRadius, 0.72f);
        add(cylinderBetween(a, b, g.gauge[s] * 0.5f), s, glm::length(b - a) * 38.f);
        Instance wrap = cylinderBetween(f.at(pa, ps, 0.5f), f.at(pa, ps, 0.9f), g.postRadius + g.gauge[s] * 0.6f);  // wound round the post
        wrap.params = {1.f, 0.4f / std::max(0.03f, g.gauge[s]), (float)s, 0.f};
        out.push_back(wrap);
    }
    return out;
}

std::vector<Instance> inlayInstances(const GuitarSpec& g) {
    std::vector<Instance> out;
    auto centre = [&](int f) { return 0.5f * (fretZ(g, f - 1.f) + fretZ(g, (float)f)); };
    auto faceDot = [&](float x, float z) {
        Instance in;
        in.model = glm::scale(glm::translate(glm::mat4(1.f), {x, 0.003f, z}), {0.3f, 1.f, 0.3f});
        in.params = {0.f, 0.f, 0.f, 1.f};
        out.push_back(in);
    };
    auto sideDot = [&](float z, float dz) {
        Instance in;
        glm::mat4 t = glm::translate(glm::mat4(1.f), {-boardHalfWidth(g, z) - 0.003f, -g.boardThickness * 0.45f, z + dz});
        t = glm::rotate(t, kPi * 0.5f, {0.f, 0.f, 1.f});  // face the bass side (-X)
        in.model = glm::scale(t, {0.1f, 1.f, 0.1f});
        in.params = {1.f, 0.f, 0.f, 0.f};
        out.push_back(in);
    };
    for (int f : {3, 5, 7, 9, 12, 15, 17, 19, 21, 24}) {
        if (f > g.frets) continue;
        const float z = centre(f);
        if (f % 12 == 0) {
            const float x = 0.3f * (g.stringSpreadNut + (g.stringSpreadBridge - g.stringSpreadNut) * z / g.scaleLength);
            faceDot(-x, z);
            faceDot(x, z);
            sideDot(z, -0.25f);
            sideDot(z, 0.25f);
        } else {
            faceDot(0.f, z);
            sideDot(z, 0.f);
        }
    }
    return out;
}

}  // namespace gs::scene
