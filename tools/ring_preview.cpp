// A film of the rings as the game draws them (src/core/RingFire.h), raw RGB on stdout.
// ring_preview <folder with FireGold.rgba FireRed.rgba Ring.rgba> <radius> | ffmpeg ...
#include "core/RingFire.h"
#include <cstdio>
#include <fstream>
#include <string>
struct Tex { int w, h; std::vector<std::vector<float>> mips; };
static Tex Load(const std::string &p, int w, int h)
{
    std::ifstream f(p, std::ios::binary); std::vector<unsigned char> b(size_t(w) * h * 4); f.read((char *)b.data(), b.size());
    Tex t{w, h, {}}; t.mips.emplace_back(b.begin(), b.end());
    for (int m = 1; m < 5; ++m)
    {
        const auto &q = t.mips.back(); const int W = w >> m, H = h >> m, Q = w >> (m - 1); std::vector<float> n(size_t(W) * H * 4);
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x)
        { float al = 0, c[3]{}; for (int k = 0; k < 4; ++k) { const float *s = &q[(size_t(2 * y + k / 2) * Q + 2 * x + k % 2) * 4]; al += s[3]; for (int j = 0; j < 3; ++j) c[j] += s[j] * s[3]; }
          float *d = &n[(size_t(y) * W + x) * 4]; for (int j = 0; j < 3; ++j) d[j] = al > 0 ? c[j] / al : 0; d[3] = al / 4; }
        t.mips.push_back(std::move(n));
    }
    return t;
}
constexpr int W = 1280, H = 420;
static float px[H][W][3];
struct Canvas
{
    Tex t[3];
    void Triangles(fhu::RingTexture which, const std::vector<fhu::RingVertex> &c)
    {
        const Tex &x = t[int(which)];
        for (size_t i = 0; i + 2 < c.size(); i += 3)
        {
            const auto &a = c[i], &b = c[i + 1], &d = c[i + 2]; const float area = (b.x - a.x) * (d.y - a.y) - (b.y - a.y) * (d.x - a.x); if (std::fabs(area) < 1e-4f) continue;
            const float texels = std::fabs((b.u - a.u) * (d.v - a.v) - (b.v - a.v) * (d.u - a.u)) * x.w * x.h; const int m = std::clamp(int(std::lround(.5f * std::log2(texels / std::fabs(area)))), 0, 3);
            const auto &q = x.mips[m]; const int tw = x.w >> m, th = x.h >> m;
            for (int y = std::max(0, int(std::min({a.y, b.y, d.y}))); y <= std::min(H - 1, int(std::max({a.y, b.y, d.y}))); ++y)
                for (int z = std::max(0, int(std::min({a.x, b.x, d.x}))); z <= std::min(W - 1, int(std::max({a.x, b.x, d.x}))); ++z)
                {
                    const float X = z + .5013f, Y = y + .5007f; const float v = ((X - a.x) * (d.y - a.y) - (Y - a.y) * (d.x - a.x)) / area, w = ((b.x - a.x) * (Y - a.y) - (b.y - a.y) * (X - a.x)) / area, u = 1 - v - w;
                    if (u < 0 || v < 0 || w < 0) continue;
                    const float U = std::clamp((u * a.u + v * b.u + w * d.u) * tw - .5f, 0.f, tw - 1.01f), V = std::clamp((u * a.v + v * b.v + w * d.v) * th - .5f, 0.f, th - 1.01f); const int I = int(U), J = int(V); const float s = U - I, r = V - J; float k[4];
                    for (int j = 0; j < 4; ++j) { const float *g = &q[(size_t(J) * tw + I) * 4 + j]; k[j] = ((g[0] * (1 - s) + g[4] * s) * (1 - r) + (g[size_t(tw) * 4] * (1 - s) + g[size_t(tw) * 4 + 4] * s) * r) / 255; }
                    const float al = k[3] * (u * a.colour.a + v * b.colour.a + w * d.colour.a) / 255; const float cc[3] = {u * a.colour.r + v * b.colour.r + w * d.colour.r, u * a.colour.g + v * b.colour.g + w * d.colour.g, u * a.colour.b + v * b.colour.b + w * d.colour.b};
                    for (int j = 0; j < 3; ++j) px[y][z][j] += (k[j] * cc[j] / 255 - px[y][z][j]) * std::clamp(al, 0.f, 1.f);
                }
        }
    }
};
int main(int, char **g)
{
    const std::string d = g[1]; const float R = std::stof(g[2]);
    static Canvas c{{Load(d + "/FireGold.rgba", 2048, 2304), Load(d + "/FireRed.rgba", 2048, 2304), Load(d + "/Ring.rgba", 1024, 1536)}};
    static unsigned char out[H][W][3];
    for (int f = 0; f < 240; ++f)
    {
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x)
        { const float n = fhu::ring::Noise(x * .012f + 7, y / 60) * .02f, v = .10f + .09f * y / H + n; px[y][x][0] = v * .92f; px[y][x][1] = v; px[y][x][2] = v * 1.12f; }
        const float t = f / 30.f, u = std::min(1.f, f / 200.f), b = f > 200 ? (f - 200) / 24.f : 0.f;
        fhu::RingLook k[4]; k[1].attended = std::min(1.f, f / 15.f); k[1].fill = u;
        k[2].red = true; k[2].left = 1 - u * .93f; k[3].red = true; k[3].left = .7f; k[3].attended = 1; k[3].fill = u;
        for (int i = 0; i < 4; ++i) { k[i].time = t + i * 5; if ((i & 1) == 0 || b < 1) fhu::DrawRingFire(c, 160 + 320 * i, 250, R, k[i], i & 1 ? b : 0); }
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) for (int j = 0; j < 3; ++j) out[y][x][j] = (unsigned char)(std::clamp(px[y][x][j], 0.f, 1.f) * 255 + .5f);
        fwrite(out, 1, sizeof out, stdout);
    }
}
