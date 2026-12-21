#pragma once
// How the two rings of a fall look: gold, unlit while it waits and burning
// with sparks while somebody helps; red, a black-edged fire that dies down as
// the rescue comes along, with the time left as its arc. Drawn on any canvas
// with Circle, Disc, Arc and Triangle, so that the game and the preview
// (tools/ring_preview.cpp) show the same thing. No Skyrim.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace fhu
{

struct Rgba
{
    float r, g, b, a; // 0 to 255
};

struct RingLook
{
    bool red{false};
    float fill{0.0f};     // of the rescue, 0 to 1
    float left{1.0f};     // of the stage's time, 0 to 1
    float attended{0.0f}; // 0 to 1, eased
    float time{0.0f};     // seconds, for the flicker
    float alpha{1.0f};
    float scale{1.0f};
};

namespace ring
{

inline constexpr float kPi = 3.14159265f;
inline constexpr float kTop = -kPi / 2.0f;

[[nodiscard]] inline float Hash(int n) noexcept
{
    auto x = static_cast<std::uint32_t>(n) * 747796405u + 2891336453u;
    x = ((x >> ((x >> 28) + 4u)) ^ x) * 277803737u;
    return static_cast<float>((x >> 22) ^ x) / 4294967295.0f;
}

// Smooth noise, 0 to 1.
[[nodiscard]] inline float Noise(float x, int seed) noexcept
{
    const float whole = std::floor(x);
    const float t = x - whole;
    const int i = static_cast<int>(whole) + seed * 7919;
    const float a = Hash(i), b = Hash(i + 1);
    return a + (b - a) * t * t * (3.0f - 2.0f * t);
}

template <class Canvas>
void Tongues(Canvas &canvas, float cx, float cy, float radius, float height, float width, int count, float from,
             float span, float time, int seed, Rgba base, Rgba tip)
{
    constexpr int kParts = 5;
    const int shown = static_cast<int>(std::ceil(static_cast<float>(count) * span / (2.0f * kPi)));
    for (int i = 0; i < shown; ++i)
    {
        const float a = from + (static_cast<float>(i) + 0.5f) * span / static_cast<float>(shown);
        const float beat = Noise(time * (2.6f + 1.8f * Hash(i + seed * 31)) + Hash(i * 3 + seed) * 50.0f, i + seed * 97);
        const float tall = height * (0.35f + 0.9f * beat);
        const float sway = (Noise(time * 1.7f + static_cast<float>(i), seed + 11) - 0.5f) * 0.9f;
        const float dx = std::cos(a), dy = std::sin(a);
        float px = 0, py = 0, qx = 0, qy = 0;
        for (int k = 0; k <= kParts; ++k)
        {
            const float t = static_cast<float>(k) / kParts;
            // Out from the ring, bending upwards as fire does.
            const float out = tall * t * (0.75f - 0.35f * t);
            const float up = tall * t * t * 0.95f;
            const float x = cx + dx * (radius + out) - dy * sway * tall * t * t * 0.5f;
            const float y = cy + dy * (radius + out) - up;
            const float half = width * 0.5f * (1.0f - t) * (0.75f + 0.9f * t);
            const float lx = x - dy * half, ly = y + dx * half, rx = x + dy * half, ry = y - dx * half;
            if (k > 0)
            {
                const float s = t - 0.5f / kParts;
                const float fade = 1.0f - s * s;
                const Rgba c{base.r + (tip.r - base.r) * s, base.g + (tip.g - base.g) * s,
                             base.b + (tip.b - base.b) * s, (base.a + (tip.a - base.a) * s) * fade};
                canvas.Triangle(px, py, qx, qy, lx, ly, c);
                canvas.Triangle(qx, qy, rx, ry, lx, ly, c);
            }
            px = lx, py = ly, qx = rx, qy = ry;
        }
    }
}

// A four-pointed glint.
template <class Canvas> void Glint(Canvas &canvas, float x, float y, float size, Rgba c)
{
    const float thin = size * 0.16f;
    canvas.Triangle(x, y - size, x + thin, y, x - thin, y, c);
    canvas.Triangle(x, y + size, x - thin, y, x + thin, y, c);
    canvas.Triangle(x - size, y, x, y - thin, x, y + thin, c);
    canvas.Triangle(x + size, y, x, y + thin, x, y - thin, c);
}

template <class Canvas>
void Sparks(Canvas &canvas, float cx, float cy, float radius, float scale, float time, float strength, int count,
            bool glint, Rgba colour)
{
    for (int i = 0; i < count; ++i)
    {
        const float life = 0.7f + 0.8f * Hash(i * 13 + 5);
        const float turns = time / life + Hash(i * 17 + 3);
        const int round = static_cast<int>(std::floor(turns));
        const float t = turns - static_cast<float>(round);
        const float a = Hash(i * 101 + round * 7) * 2.0f * kPi;
        const float out = radius + scale * (2.0f + 9.0f * t);
        const float x = cx + std::cos(a) * out + scale * 4.0f * (Noise(time * 2.0f, i) - 0.5f);
        const float y = cy + std::sin(a) * out - scale * 24.0f * t;
        const float shine = std::sin(kPi * t) * strength;
        Rgba c = colour;
        c.a *= shine;
        if (glint)
            Glint(canvas, x, y, scale * (2.5f + 4.0f * Hash(i * 29 + round)) * (0.5f + 0.5f * shine), c);
        else
            canvas.Disc(x, y, scale * (0.7f + 0.8f * Hash(i * 29 + round)), c);
    }
}

} // namespace ring

template <class Canvas> void DrawRing(Canvas &canvas, float cx, float cy, float radius, const RingLook &look)
{
    using namespace ring;
    const float s = look.scale, a = look.alpha, full = 2.0f * kPi;
    const float thick = 4.5f * s;
    const float fill = std::clamp(look.fill, 0.0f, 1.0f);
    const float left = std::clamp(look.left, 0.0f, 1.0f);
    if (!look.red)
    {
        const float on = std::clamp(look.attended, 0.0f, 1.0f);
        canvas.Circle(cx, cy, radius, {0, 0, 0, 125 * a}, thick + 2.5f * s);
        if (on > 0.01f)
        {
            Tongues(canvas, cx, cy, radius, 25 * s * on, 9 * s, 30, kTop, full, look.time, 1, {255, 140, 20, 90 * a * on},
                    {255, 90, 0, 10 * a * on});
            Tongues(canvas, cx, cy, radius, 17 * s * on, 6.5f * s, 28, kTop, full, look.time * 1.2f, 2,
                    {255, 205, 70, 150 * a * on}, {255, 170, 30, 30 * a * on});
        }
        // Unlit gold: old metal. Lit, what is filled shines.
        canvas.Circle(cx, cy, radius, {150 + 40 * on, 118 + 30 * on, 52, (150 + 40 * on) * a}, thick);
        if (fill > 0.005f)
        {
            canvas.Arc(cx, cy, radius, kTop, kTop + full * fill, {255, 214, 110, 240 * a}, thick);
            canvas.Arc(cx, cy, radius, kTop, kTop + full * fill, {255, 250, 220, (90 + 150 * on) * a}, thick * 0.4f);
        }
        if (on > 0.01f)
            Sparks(canvas, cx, cy, radius, s, look.time, on, 12, true, {255, 244, 190, 255 * a});
        return;
    }
    // Red: what burns is the time left, and it dies down as they are helped.
    const float fire = 1.0f - fill;
    const float hurry = left < 0.25f && look.attended < 0.5f ? 0.5f + 0.5f * std::sin(look.time * 9.0f) : 0.0f;
    const float span = full * left;
    canvas.Circle(cx, cy, radius, {0, 0, 0, 205 * a}, thick + 5.0f * s);
    if (span > 0.02f && fire > 0.02f)
    {
        const float h = (0.45f + 0.55f * fire) * (1.0f + 0.25f * hurry) * s;
        Tongues(canvas, cx, cy, radius, 33 * h, 13 * s, 26, kTop, span, look.time * 0.9f, 5, {10, 0, 0, 190 * a * fire},
                {0, 0, 0, 90 * a * fire});
        Tongues(canvas, cx, cy, radius, 26 * h, 9.5f * s, 28, kTop, span, look.time, 6, {190, 8, 4, 205 * a * fire},
                {120, 0, 0, 70 * a * fire});
        Tongues(canvas, cx, cy, radius, 16 * h, 6 * s, 28, kTop, span, look.time * 1.3f, 7, {255, 70, 14, 215 * a * fire},
                {220, 20, 0, 50 * a * fire});
        Sparks(canvas, cx, cy, radius, s, look.time, fire * left, 9, false, {255, 90, 30, 230 * a});
    }
    canvas.Circle(cx, cy, radius, {58, 8, 8, 220 * a}, thick);
    if (span > 0.02f)
    {
        const float dim = 0.45f + 0.55f * fire;
        canvas.Arc(cx, cy, radius, kTop, kTop + span, {(205 + 50 * hurry) * dim, 24 * dim, 16 * dim, 245 * a}, thick);
        canvas.Arc(cx, cy, radius, kTop, kTop + span, {255, 120, 70, 150 * a * fire}, thick * 0.35f);
    }
    // The rescue: a thin gold arc inside.
    if (fill > 0.005f)
        canvas.Arc(cx, cy, radius - thick * 1.25f, kTop, kTop + full * fill, {255, 222, 130, 245 * a}, 2.4f * s);
}

} // namespace fhu
