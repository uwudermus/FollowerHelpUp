#pragma once
// The rings of a fall with textures: a metal band, embers running in its
// groove, and a simulated fire (tools/fire) played as a flipbook. Everything
// is a textured mesh with a colour at each corner, so that the game and the
// preview draw the same. Without the textures: core/RingLook.h. No Skyrim.

#include "core/RingLook.h"

#include <array>
#include <vector>

namespace fhu
{

enum class RingTexture
{
    FireGold, // 8 by 8 frames, each 4 by 4.5 radii, the centre at 0.5, 0.64
    FireRed,
    Ring,     // 2 by 3 cells, each 3 radii: gold, iron; ember gold, red; glow, flare
};

struct RingVertex
{
    float x, y, u, v;
    Rgba colour;
};

namespace ring
{

// Collects triangles, three corners each.
class Mesh
{
  public:
    std::vector<RingVertex> corners;
    void Quad(const RingVertex &a, const RingVertex &b, const RingVertex &c, const RingVertex &d)
    {
        for (const RingVertex *v : {&a, &b, &c, &a, &c, &d})
            corners.push_back(*v);
    }
};

struct Cell
{
    float u, v; // its centre in the Ring texture
};
inline constexpr Cell kGoldBand{0.25f, 1.0f / 6.0f}, kIronBand{0.75f, 1.0f / 6.0f}, kGoldEmber{0.25f, 0.5f},
    kRedEmber{0.75f, 0.5f}, kGlow{0.25f, 5.0f / 6.0f}, kFlare{0.75f, 5.0f / 6.0f};
inline constexpr float kHalfU = 0.248f, kHalfV = 0.496f / 3.0f;

// One cell as a square, `ux`, `uy` its half side as a vector.
inline void Sprite(Mesh &mesh, Cell cell, float x, float y, float ux, float uy, float narrow, const Rgba &c)
{
    const float vx = -uy * narrow, vy = ux * narrow;
    mesh.Quad({x - ux - vx, y - uy - vy, cell.u - kHalfU, cell.v - kHalfV, c},
              {x + ux - vx, y + uy - vy, cell.u + kHalfU, cell.v - kHalfV, c},
              {x + ux + vx, y + uy + vy, cell.u + kHalfU, cell.v + kHalfV, c},
              {x - ux + vx, y - uy + vy, cell.u - kHalfU, cell.v + kHalfV, c});
}

// A piece of a ring cell, from the top clockwise, its ends soft.
inline void Sector(Mesh &mesh, Cell cell, float cx, float cy, float radius, float share, const Rgba &c)
{
    const float span = std::clamp(share, 0.0f, 1.0f) * 2.0f * kPi;
    if (span < 0.01f)
        return;
    const bool whole = share > 0.999f;
    const int parts = (std::max)(2, static_cast<int>(span / 0.13f));
    constexpr float kIn = 0.62f, kOut = 1.42f;
    const auto at = [&](float a, float r) {
        const float soft = whole ? 1.0f : std::clamp((std::min)(a, span - a) / 0.09f, 0.0f, 1.0f);
        const float x = std::cos(kTop + a), y = std::sin(kTop + a);
        Rgba one = c;
        one.a *= soft;
        return RingVertex{cx + x * r * radius, cy + y * r * radius, cell.u + x * r * kHalfU / 1.5f,
                          cell.v + y * r * kHalfV / 1.5f, one};
    };
    for (int i = 0; i < parts; ++i)
    {
        // Two short pieces at the ends for the softness.
        const auto cut = [&](int k) {
            return k == 0 ? 0.0f : k == parts ? span : (std::min)(span, 0.09f) * 0.5f + (span - (std::min)(span, 0.09f)) * static_cast<float>(k) / static_cast<float>(parts);
        };
        const float a = cut(i), b = cut(i + 1);
        mesh.Quad(at(a, kOut), at(b, kOut), at(b, kIn), at(a, kIn));
    }
}

// The fire over the part of the ring that burns: `share` of it from the top.
inline void Fire(Mesh &mesh, float cx, float cy, float radius, float grown, float share, float time, const Rgba &c)
{
    const int frame = static_cast<int>(time * 30.0f) % 64;
    const float fu = static_cast<float>(frame % 8) / 8.0f, fv = static_cast<float>(frame / 8) / 8.0f;
    const bool whole = share > 0.999f;
    const float span = std::clamp(share, 0.0f, 1.0f) * 2.0f * kPi;
    constexpr int kX = 16, kY = 18;
    const auto at = [&](int i, int j) {
        const float u = static_cast<float>(i) / kX, v = static_cast<float>(j) / kY;
        const float x = (u - 0.5f) * 4.0f, y = (v - 0.64f) * 4.5f; // in radii
        float alpha = 1.0f;
        if (!whole)
        {
            // Where on the ring this flame was lit: it has risen since.
            const float out = (std::max)(0.0f, std::sqrt(x * x + y * y) - 1.0f);
            float angle = std::atan2(y + out * 0.7f, x) - kTop;
            if (angle < 0.0f)
                angle += 2.0f * kPi;
            alpha = std::clamp((std::min)(angle, span - angle) / 0.22f + 0.35f, 0.0f, 1.0f);
        }
        Rgba one = c;
        one.a *= alpha;
        // Taller, not wider: the ring itself stays where it is.
        const float up = y < 0.0f ? y * (1.0f + (grown - 1.0f) * std::clamp(-y - 0.7f, 0.0f, 1.0f)) : y;
        return RingVertex{cx + x * radius, cy + up * radius, fu + (0.004f + 0.992f * u) / 8.0f,
                          fv + (0.004f + 0.992f * v) / 8.0f, one};
    };
    for (int j = 0; j < kY; ++j)
        for (int i = 0; i < kX; ++i)
            mesh.Quad(at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1));
}

// Embers thrown up by the fire, drawn along their way.
inline void Embers(Mesh &mesh, float cx, float cy, float radius, float share, float time, float strength, int count,
                   const Rgba &hot, const Rgba &cold)
{
    for (int i = 0; i < count; ++i)
    {
        const float life = 0.8f + 1.1f * Hash(i * 13 + 5);
        const float turns = time / life + Hash(i * 17 + 3);
        const int round = static_cast<int>(std::floor(turns));
        const float t = turns - static_cast<float>(round);
        const float a = kTop + Hash(i * 101 + round * 7) * share * 2.0f * kPi;
        const float rise = (0.9f + 1.3f * Hash(i * 7 + round)) * radius;
        const auto way = [&](float s) {
            const float curl = (Noise(s * 2.6f + static_cast<float>(round), i + 40) - 0.5f) * 1.1f * s * radius;
            return std::array<float, 2>{cx + std::cos(a) * radius * (1.0f + 0.35f * s) + curl,
                                        cy + std::sin(a) * radius * (1.0f + 0.2f * s) - rise * s * (0.55f + 0.45f * s)};
        };
        const auto now = way(t), then = way(t - 0.05f);
        float dx = now[0] - then[0], dy = now[1] - then[1];
        const float along = std::sqrt(dx * dx + dy * dy) + 1e-3f;
        const float size = radius * (0.10f + 0.13f * Hash(i * 29 + round)) * (1.0f - 0.55f * t);
        const float stretch = std::clamp(along * 1.2f / size, 1.0f, 2.6f);
        dx *= size * stretch / along;
        dy *= size * stretch / along;
        const float flicker = 0.65f + 0.35f * Noise(time * 14.0f, i + 90);
        const float shine = std::clamp(t * 8.0f, 0.0f, 1.0f) * (1.0f - t) * strength * flicker;
        const Rgba c{hot.r + (cold.r - hot.r) * t, hot.g + (cold.g - hot.g) * t, hot.b + (cold.b - hot.b) * t,
                     hot.a * shine};
        Sprite(mesh, kGlow, now[0], now[1], dx, dy, 1.0f / stretch, c);
        Rgba heart = c;
        heart.g = (std::min)(255.0f, c.g + 70.0f);
        heart.b = (std::min)(255.0f, c.b + 50.0f);
        Sprite(mesh, kGlow, now[0], now[1], dx * 0.45f, dy * 0.45f, 1.0f / stretch, heart);
    }
}

} // namespace ring

// `burst`: 0 to 1 once they stood, the light thrown out as the ring goes.
template <class Canvas>
void DrawRingFire(Canvas &canvas, float cx, float cy, float radius, const RingLook &look, float burst = 0.0f)
{
    using namespace ring;
    const float a = 255.0f * std::clamp(look.alpha, 0.0f, 1.0f), r = radius;
    const float fill = std::clamp(look.fill, 0.0f, 1.0f), left = std::clamp(look.left, 0.0f, 1.0f);
    const float on = std::clamp(look.attended, 0.0f, 1.0f);
    const float flicker = 0.82f + 0.18f * Noise(look.time * 9.0f, 3);
    Mesh under, fire, over;
    const float gone = 1.0f - burst;
    if (!look.red)
    {
        Sprite(under, kGlow, cx, cy, r * 2.5f, 0, 1, {255, 150, 40, a * 0.12f * on * flicker});
        // Waiting: old gold, in the shade.
        const float lit = 0.84f + 0.16f * on;
        Sprite(under, kGoldBand, cx, cy, r * 1.5f, 0, 1, {255 * lit, 255 * lit, 255 * lit, a * (0.82f + 0.18f * on) * gone});
        const float breath = 0.5f + 0.5f * std::sin(look.time * 2.1f);
        Sector(under, kGoldEmber, cx, cy, r, 1.0f, {255, 190, 110, a * (0.07f + 0.09f * breath) * (1.0f - on) * gone});
        Sector(under, kGoldEmber, cx, cy, r, fill, {255, 255, 255, a * (0.55f + 0.45f * on)});
        if (on > 0.01f)
        {
            // Growing with the rescue: along what is filled, and taller as it fills.
            const float grow = 0.15f + 0.85f * fill;
            Fire(fire, cx, cy, r, 0.3f + 0.9f * fill, (std::max)(0.08f, fill), look.time, {255, 255, 255, a * on * gone * grow});
            Embers(over, cx, cy, r, (std::max)(0.08f, fill), look.time, on * gone * (0.3f + 0.7f * fill), 16, {255, 205, 105, a}, {255, 110, 20, a});
            for (int i = 0; i < 6; ++i)
            {
                const float turns = look.time / (0.7f + 0.5f * Hash(i + 60)) + Hash(i + 70);
                const int round = static_cast<int>(std::floor(turns));
                const float shine = std::sin(kPi * (turns - static_cast<float>(round)));
                const float at = Hash(i * 37 + round * 11) * 2.0f * kPi, d = r * (0.95f + 0.5f * Hash(i * 5 + round));
                const float size = r * (0.35f + 0.4f * Hash(i * 3 + round)) * shine;
                Sprite(over, kFlare, cx + std::cos(at) * d, cy + std::sin(at) * d - r * 0.15f, size, 0, 1,
                       {255, 240, 195, a * shine * on * gone});
            }
        }
        // The head of what is filled; waiting, a gleam now and then round the band.
        if (fill > 0.01f && fill < 0.995f)
        {
            const float at = kTop + fill * 2.0f * kPi;
            Sprite(over, kFlare, cx + std::cos(at) * r, cy + std::sin(at) * r, r * 0.62f * (0.35f + 0.65f * on) * flicker, 0, 1, {255, 246, 215, a * (0.35f + 0.65f * on)});
        }
        const float sweep = std::fmod(look.time, 3.4f) / 1.1f;
        if (sweep < 1.0f && on < 0.99f)
        {
            const float at = kTop - 1.9f + sweep * 3.2f, shine = std::sin(kPi * sweep) * (1.0f - on) * gone;
            Sprite(over, kFlare, cx + std::cos(at) * r, cy + std::sin(at) * r, r * 0.45f * shine, 0, 1, {255, 225, 160, a * 0.85f * shine});
        }
    }
    else
    {
        const float alive = 1.0f - 0.92f * fill;
        const float hurry = left < 0.25f && on < 0.5f ? 0.5f + 0.5f * std::sin(look.time * 8.5f) : 0.0f;
        Sprite(under, kGlow, cx, cy, r * 2.7f, 0, 1, {0, 0, 0, a * 0.55f * gone});
        Sprite(under, kGlow, cx, cy, r * (2.4f + 0.3f * hurry), 0, 1, {225, 22, 8, a * (0.13f * alive * flicker * (0.35f + 0.65f * left) + 0.12f * hurry) * gone});
        Sprite(under, kIronBand, cx, cy, r * 1.5f, 0, 1, {255, 255, 255, a * gone});
        Sector(under, kRedEmber, cx, cy, r, left, {255, 255, 255, a * (0.4f + 0.6f * alive) * (0.85f + 0.15f * flicker) * gone});
        if (left > 0.01f && alive > 0.02f)
        {
            // Dying down as the time runs out, and as the rescue comes along.
            const float strength = alive * (0.25f + 0.75f * left);
            Fire(fire, cx, cy, r, (0.3f + 0.9f * left) * (0.55f + 0.45f * alive) * (1.0f + 0.2f * hurry), left, look.time,
                 {255, 255, 255, a * strength * gone});
            Embers(over, cx, cy, r, left, look.time, alive * gone * (0.3f + 0.7f * left), 13, {255, 120, 45, a}, {190, 14, 4, a});
        }
        // The rescue: a gold ember inside the band.
        Sector(over, kGoldEmber, cx, cy, r * 0.79f, fill, {255, 255, 255, a});
        if (fill > 0.01f && fill < 0.995f)
        {
            const float at = kTop + fill * 2.0f * kPi;
            Sprite(over, kFlare, cx + std::cos(at) * r * 0.79f, cy + std::sin(at) * r * 0.79f, r * 0.42f * flicker, 0, 1, {255, 246, 215, a});
        }
    }
    if (burst > 0.0f && burst < 1.0f)
    {
        const float out = 1.0f - (1.0f - burst) * (1.0f - burst);
        Sector(over, kGoldEmber, cx, cy, r * (1.0f + 0.9f * out), 1.0f, {255, 235, 190, a * gone * gone});
        Sprite(over, kGlow, cx, cy, r * (1.6f + 1.6f * out), 0, 1, {255, 215, 130, a * 0.7f * gone * gone});
        Sprite(over, kFlare, cx, cy, r * (1.2f + 1.5f * out), 0, 1, {255, 248, 225, a * gone});
    }
    canvas.Triangles(RingTexture::Ring, under.corners);
    canvas.Triangles(look.red ? RingTexture::FireRed : RingTexture::FireGold, fire.corners);
    canvas.Triangles(RingTexture::Ring, over.corners);
}

} // namespace fhu
