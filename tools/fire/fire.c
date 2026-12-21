// Una llama de verdad alrededor de un aro: fluido 2D con calor, humo,
// flotabilidad y vorticidad. Escribe los fotogramas en bruto (T y humo, 8 bits).
// gcc -O3 -march=native -ffast-math -fopenmp fire.c -lm -o fire && ./fire salida.raw semilla alto enfriado
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { W = 512, H = 576, N = W * H, FR = 88, WARM = 70, SUB = 3 };
#define I(x, y) ((y) * W + (x))
static float u[N], v[N], T[N], S[N], a[N], b[N], c[N], p[N], q[N], w[N], dv[N];
static float cl(float x, float l, float h) { return x < l ? l : x > h ? h : x; }
static float hash(int x, int y, int z) { unsigned h = x * 374761393u + y * 668265263u + z * 2147483647u; h = (h ^ (h >> 13)) * 1274126177u; return ((h ^ (h >> 16)) & 0xffffff) / 16777215.f; }
static float noise(float x, float y, float z)
{
    int X = floorf(x), Y = floorf(y), Z = floorf(z); float f = x - X, g = y - Y, h = z - Z;
    f = f * f * (3 - 2 * f); g = g * g * (3 - 2 * g); h = h * h * (3 - 2 * h); float r = 0;
    for (int k = 0; k < 8; k++) r += hash(X + (k & 1), Y + ((k >> 1) & 1), Z + (k >> 2)) * ((k & 1) ? f : 1 - f) * ((k & 2) ? g : 1 - g) * ((k & 4) ? h : 1 - h);
    return r;
}
static float smp(const float *f, float x, float y)
{
    x = cl(x, .5f, W - 1.5f); y = cl(y, .5f, H - 1.5f); int X = x, Y = y; float s = x - X, t = y - Y; int i = I(X, Y);
    return (f[i] * (1 - s) + f[i + 1] * s) * (1 - t) + (f[i + W] * (1 - s) + f[i + W + 1] * s) * t;
}
// MacCormack con límites: conserva las lenguas finas.
static void adv(float *f, const float *U, const float *V, float dt)
{
#pragma omp parallel for
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) a[I(x, y)] = smp(f, x - dt * U[I(x, y)], y - dt * V[I(x, y)]);
#pragma omp parallel for
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++)
    {
        int i = I(x, y); float bx = x - dt * U[i], by = y - dt * V[i];
        float back = smp(a, x + dt * U[i], y + dt * V[i]), r = a[i] + .28f * (f[i] - back);
        int X = cl(bx, 0, W - 2), Y = cl(by, 0, H - 2), j = I(X, Y);
        float lo = fminf(fminf(f[j], f[j + 1]), fminf(f[j + W], f[j + W + 1])), hi = fmaxf(fmaxf(f[j], f[j + 1]), fmaxf(f[j + W], f[j + W + 1]));
        b[i] = cl(r, lo, hi);
    }
    memcpy(f, b, sizeof b);
}
int main(int n, char **g)
{
    FILE *o = fopen(g[1], "wb"); int seed = atoi(g[2]); float lift = atof(g[3]), cool = atof(g[4]);
    const float cx = W * .5f, cy = H * .64f, R = 128, dt = 1.f / (30 * SUB); float tm = 0;
    for (int fr = -WARM; fr < FR; fr++)
    {
        for (int s = 0; s < SUB; s++, tm += dt)
        {
#pragma omp parallel for
            for (int y = 1; y < H - 1; y++) for (int x = 1; x < W - 1; x++)
            {
                int i = I(x, y); float dx = x - cx, dy = y - cy, r = sqrtf(dx * dx + dy * dy), d = fabsf(r - R), nx = dx / (r + 1e-3f), ny = dy / (r + 1e-3f);
                if (d < 9)
                {
                    float k = noise(nx * 5 + 9 + seed * 7, ny * 5 + 9, tm * 2.2f) * .6f + noise(nx * 15 + 40, ny * 15 + 40 + seed * 3, tm * 5) * .4f;
                    float on = cl((k - .33f) * 3.4f, 0, 1) * cl((9 - d) / 4, 0, 1);
                    T[i] = fmaxf(T[i], on); S[i] = fmaxf(S[i], on);
                    u[i] += nx * on * 900 * dt; v[i] += ny * on * 900 * dt;
                }
                v[i] -= lift * T[i] * dt;
                float z = noise(x * .03f, y * .03f + tm * 4, tm * 3 + seed) - .5f; u[i] += z * 900 * T[i] * dt;
                float in = cl((R - 8 - r) / 22, 0, 1), top = cl((r - R - 95) / 60, 0, 1); // el centro queda libre
                T[i] = fmaxf(0, T[i] - dt * (cool * (.45f + T[i]) + 7 * in + 5 * top)); S[i] *= 1 - dt * 5 * in;
                if (d < 40 && r < R) { u[i] += nx * 700 * dt; v[i] += ny * 700 * dt; }
                S[i] *= 1 - dt * 1.5f; u[i] *= 1 - dt * .6f; v[i] *= 1 - dt * .6f;
            }
#pragma omp parallel for
            for (int y = 1; y < H - 1; y++) for (int x = 1; x < W - 1; x++) w[I(x, y)] = .5f * (v[I(x + 1, y)] - v[I(x - 1, y)] - u[I(x, y + 1)] + u[I(x, y - 1)]);
#pragma omp parallel for
            for (int y = 2; y < H - 2; y++) for (int x = 2; x < W - 2; x++)
            {
                int i = I(x, y); float gx = fabsf(w[i + 1]) - fabsf(w[i - 1]), gy = fabsf(w[i + W]) - fabsf(w[i - W]), l = sqrtf(gx * gx + gy * gy) + 1e-3f;
                u[i] += dt * 7 * gy / l * w[i]; v[i] -= dt * 7 * gx / l * w[i];
            }
            // Expansión de los gases donde arde.
#pragma omp parallel for
            for (int y = 1; y < H - 1; y++) for (int x = 1; x < W - 1; x++) dv[I(x, y)] = .5f * (u[I(x + 1, y)] - u[I(x - 1, y)] + v[I(x, y + 1)] - v[I(x, y - 1)]) - 1.6f * T[I(x, y)];
            for (int k = 0; k < 70; k++)
            {
                for (int c0 = 0; c0 < 2; c0++)
#pragma omp parallel for
                    for (int y = 1; y < H - 1; y++) for (int x = 1 + ((y + c0) & 1); x < W - 1; x += 2)
                    { int i = I(x, y); p[i] += 1.75f * (.25f * (p[i - 1] + p[i + 1] + p[i - W] + p[i + W] - dv[i]) - p[i]); }
            }
#pragma omp parallel for
            for (int y = 1; y < H - 1; y++) for (int x = 1; x < W - 1; x++) { int i = I(x, y); u[i] -= .5f * (p[i + 1] - p[i - 1]); v[i] -= .5f * (p[i + W] - p[i - W]); }
            memcpy(c, u, sizeof u); memcpy(q, v, sizeof v);
            adv(u, c, q, dt); adv(v, c, q, dt); adv(T, c, q, dt); adv(S, c, q, dt);
        }
        if (fr < 0) continue;
        static unsigned char z[N * 2]; for (int i = 0; i < N; i++) { z[2 * i] = cl(T[i], 0, 1) * 255 + .5f; z[2 * i + 1] = cl(S[i], 0, 1) * 255 + .5f; }
        fwrite(z, 1, sizeof z, o);
    }
}
