#include "scene/NoteAnimator.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace gs::scene {

namespace {

Instance box(const glm::vec3& centre, const glm::vec3& half, const glm::vec3& col, float alpha, float glow) {
    Instance in;
    in.model = glm::scale(glm::translate(glm::mat4(1.f), centre), half);
    in.params = {0.f, 0.f, glow, 0.f};
    in.color = {col, alpha};
    return in;
}

// A flat strip on the highway: x0..x1 across the neck, z0..z1 along it
Instance strip(float x0, float x1, float z0, float z1, const glm::vec3& col, float alpha) {
    Instance in;
    in.model = glm::scale(glm::translate(glm::mat4(1.f), {0.5f * (x0 + x1), NoteAnimator::kHighwayY, 0.5f * (z0 + z1)}),
                          {0.5f * (x1 - x0), 1.f, 0.5f * (z1 - z0)});
    in.color = {col, alpha};
    return in;
}

Instance glowAt(const glm::vec3& centre, float size, const glm::vec3& col, float strength) {
    Instance in;
    in.model = glm::translate(glm::mat4(1.f), centre);
    in.model[0][0] = size;
    in.color = {col, strength};
    return in;
}

glm::vec3 colourOf(const NoteStyle& s, const NoteEvent& n) {
    switch (n.state) {
        case NoteState::Hit: return s.hitColor;
        case NoteState::Miss: return s.missColor;
        case NoteState::Wrong: return s.wrongColor;
        default: return s.stringColor[std::clamp(n.string, 0, 5)];
    }
}

float clamp01(float v) { return std::clamp(v, 0.f, 1.f); }

}  // namespace

float NoteAnimator::tileWidth(const GuitarSpec& g, int fret) {
    if (fret <= 0) return 1.2f;
    return std::clamp(0.66f * (fretZ(g, (float)fret) - fretZ(g, fret - 1.f)), 1.1f, 1.9f);
}

glm::vec3 NoteAnimator::tileCentre(const GuitarSpec& g, const NoteStyle& s, int string, int fret, float timeUntil) {
    const glm::vec3 at = getNotePosition(g, string, fret);
    return {at.x + std::max(0.f, timeUntil) * s.travelSpeed, at.y + kTileHeight * 0.5f, at.z};
}

void NoteAnimator::build(const GuitarSpec& g, const NoteStyle& style, const std::vector<NoteEvent>& notes,
                         const std::vector<BeatMark>& beats, NoteFrame& out) const {
    out = NoteFrame{};
    for (int i = 0; i < 6; ++i) out.stringColor[i] = style.stringColor[i];
    const float speed = std::max(0.1f, style.travelSpeed), look = lookahead(style);
    const float zMid = 0.5f * (style.viewZ0 + style.viewZ1);
    const float lineZ0 = std::max(0.f, style.viewZ0 - 2.f), lineZ1 = style.viewZ1 + 0.4f * (style.viewZ1 - style.viewZ0);  // from the nut on

    // Lane lines: the fret wires carried on across the highway, fading with distance
    for (int n = 0; n <= g.frets; ++n) {
        const float z = fretZ(g, (float)n);
        if (z < lineZ0 || z > lineZ1) continue;
        const float x0 = boardHalfWidth(g, z) + 0.1f, xm = x0 + style.spawnDistance * 0.45f, x1 = x0 + style.spawnDistance;
        out.lines.push_back(strip(x0, xm, z - 0.025f, z + 0.025f, style.laneColor, 0.55f));
        out.lines.push_back(strip(xm, x1, z - 0.025f, z + 0.025f, style.laneColor, 0.22f));
    }
    // Lit columns for the frets of the notes due soon
    bool hot[64] = {};
    for (const NoteEvent& n : notes)
        if (n.state == NoteState::Pending && n.fret > 0 && n.fret < 64 && n.timeUntil > 0 && n.timeUntil < 1.2f) hot[n.fret] = true;
    for (int f = 1; f <= g.frets && f < 64; ++f) {
        if (!hot[f]) continue;
        const float z0 = fretZ(g, f - 1.f), z1 = fretZ(g, (float)f), x0 = boardHalfWidth(g, z1) + 0.1f;
        out.lines.push_back(strip(x0, x0 + style.spawnDistance * 0.5f, z0 + 0.05f, z1 - 0.05f, style.beatColor, 0.10f));
    }
    // Beat lines: they reach the fretboard's edge on the beat
    for (const BeatMark& b : beats) {
        if (b.timeUntil < 0 || b.timeUntil > look) continue;
        const float x = boardHalfWidth(g, zMid) + 0.1f + b.timeUntil * speed;
        const float fade = 1.f - 0.75f * b.timeUntil / look;
        out.lines.push_back(strip(x - 0.03f, x + 0.03f, lineZ0, lineZ1, b.bar ? style.beatColor : glm::vec3(0.8f), (b.bar ? 0.6f : 0.16f) * fade));
    }

    // Strings the next note or chord doesn't use dim a little as it comes (none between notes)
    {
        bool used[6] = {};
        float near = 0.f;
        for (const NoteEvent& n : notes)
            if (n.next && n.string >= 0 && n.string < 6 && !n.dead && (n.waiting || n.timeUntil <= style.ringLead)) {
                used[n.string] = true;
                near = n.waiting ? 1.f : std::max(near, std::clamp(1.f - n.timeUntil / style.ringLead, 0.f, 1.f) * 2.f);
            }
        near = std::min(near, 1.f);
        for (int s = 0; s < 6; ++s) out.stringDim[s] = used[s] ? 0.f : style.dimUnused * near;
    }

    for (const NoteEvent& n : notes) {
        if (n.string < 0 || n.string > 5 || n.fret > g.frets) continue;
        const float t = n.timeUntil;
        const glm::vec3 col = colourOf(style, n);
        const bool open = n.fret <= 0;
        const float z = open ? openTileZ(style) : getNotePosition(g, n.string, n.fret).z;
        const glm::vec3 rest = open ? glm::vec3(stringX(g, n.string, z), getNotePosition(g, n.string, 1).y, z)
                                    : getNotePosition(g, n.string, n.fret);
        // Fade in where it appears, out once it is due
        const float travelled = std::max(0.f, t) * speed, maxDist = style.spawnDistance + (boardHalfWidth(g, z) - rest.x);
        float alpha = clamp01((maxDist - travelled) / 3.f);
        const float tailAlpha = alpha;
        if (t < 0) alpha *= clamp01(1.f + t / 0.3f);
        const bool hit = n.state == NoteState::Hit;

        // Sustain: a tail behind the tile, shrinking while the note rings
        if (n.duration > 0.25f && !n.dead) {
            const float x0 = rest.x + travelled, x1 = rest.x + std::max(0.f, t + n.duration) * speed;
            if (x1 > x0 + 0.3f)
                out.boxes.push_back(box({0.5f * (x0 + x1), rest.y + 0.08f, z}, {0.5f * (x1 - x0), 0.035f, 0.07f}, col, 0.4f * tailAlpha, 0.3f));
        }
        if (alpha <= 0.01f) continue;

        const glm::vec3 c(rest.x + travelled, rest.y + kTileHeight * 0.5f, z);
        float glow = 0.12f + 0.35f * clamp01(1.f - t / 0.3f) * (t >= 0 ? 1.f : 0.f);
        float scale = 1.f;
        if (hit && t < 0) {  // played: a quick flash
            glow = 0.9f * clamp01(1.f + t / 0.3f);
            scale = 1.f + 0.15f * clamp01(-t / 0.3f);
        }
        const glm::vec3 half(kTileDepth * 0.5f * scale, kTileHeight * 0.5f * scale, tileWidth(g, n.fret) * 0.5f * scale);
        if (open)  // open string: a bar along the neck, with a "0" tile in the middle of it
            out.boxes.push_back(box({c.x, rest.y + 0.12f, zMid}, {0.11f, 0.11f, 0.5f * (style.viewZ1 - style.viewZ0)}, col, 0.8f * alpha, glow * 0.7f));
        out.boxes.push_back(box(c, half, col, alpha, glow));

        NoteLabel lab;
        const float fx = c.x - half.x - 0.004f;
        lab.centre = {fx, c.y, c.z};
        lab.face[0] = {fx, c.y - half.y, c.z - half.z};
        lab.face[1] = {fx, c.y - half.y, c.z + half.z};
        lab.face[2] = {fx, c.y + half.y, c.z + half.z};
        lab.face[3] = {fx, c.y + half.y, c.z - half.z};
        lab.height = half.y * 2.f;
        lab.alpha = alpha;
        lab.fret = n.fret;
        lab.midi = n.midi;
        lab.dead = n.dead;
        lab.outline = n.next && n.state == NoteState::Pending;
        out.labels.push_back(lab);

        // Glow as it arrives; cyan while wait mode holds for it; a burst when played
        if (n.state == NoteState::Pending && t >= 0 && t < 0.35f)
            out.glows.push_back(glowAt(c, kTileHeight * 1.8f + 0.6f * (1.f - t / 0.35f), col, 0.30f * (1.f - t / 0.35f)));
        if (n.waiting)
            out.glows.push_back(glowAt(c, kTileHeight * 2.6f, style.waitColor, 0.35f + 0.25f * std::sin(style.clock * 7.f)));
        if (hit && t < 0 && t > -0.3f) out.glows.push_back(glowAt({rest.x, rest.y, z}, 1.6f, style.stringColor[n.string], 0.5f * (1.f + t / 0.3f)));

        // Strings light up: open strings as they come, any string when played
        if (open && n.state == NoteState::Pending && t > 0 && t <= style.ringLead)
            out.stringGlow[n.string] = std::max(out.stringGlow[n.string], 0.6f * (1.f - t / style.ringLead));
        if (hit && t < 0 && t > -0.4f) out.stringGlow[n.string] = std::max(out.stringGlow[n.string], 1.f + t / 0.4f);

        // Finger ring on the fretboard where the fingertip goes
        if (!open && !n.dead) {
            float r = 0.f, a = 0.f, rg = 0.5f;
            if (n.state == NoteState::Pending && t > 0 && t <= style.ringLead) {
                const float near = 1.f - t / style.ringLead;
                r = 0.27f + 0.12f * (1.f - near);
                a = 0.25f + 0.6f * near;
            } else if (hit && t <= 0 && t > -0.3f) {
                r = 0.3f * (1.f + 0.8f * (-t / 0.3f));
                a = 1.f + t / 0.3f;
                rg = 0.9f;
            }
            if (a > 0.f) {
                Instance ring;
                ring.model = glm::scale(glm::translate(glm::mat4(1.f), {rest.x, 0.004f, z}), {r, 1.f, r});
                ring.params = {0.f, 0.f, rg, 1.f};  // follows the fretboard's radius
                ring.color = {style.stringColor[n.string], a};
                out.rings.push_back(ring);
            }
        }
    }
}

}  // namespace gs::scene
