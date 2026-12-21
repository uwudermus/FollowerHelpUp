// A picture of the rings as the game draws them (src/core/RingLook.h).
// g++ -std=c++20 -O2 -Isrc tools/ring_preview.cpp $(pkg-config --cflags --libs cairo) -o preview
#include "core/RingLook.h"
#include <cairo.h>
#include <cstdio>
#include <string>
struct Canvas
{
    cairo_t *c;
    void Ink(fhu::Rgba k) { cairo_set_source_rgba(c, k.r / 255, k.g / 255, k.b / 255, k.a / 255); }
    void Circle(float x, float y, float r, fhu::Rgba k, float t) { Arc(x, y, r, 0, 6.2831853f, k, t); }
    void Arc(float x, float y, float r, float a, float b, fhu::Rgba k, float t)
    {
        Ink(k); cairo_new_path(c); cairo_set_line_width(c, t); cairo_arc(c, x, y, r, a, b); cairo_stroke(c);
    }
    void Disc(float x, float y, float r, fhu::Rgba k) { Ink(k); cairo_new_path(c); cairo_arc(c, x, y, r, 0, 6.2831853); cairo_fill(c); }
    void Triangle(float a, float b, float d, float e, float f, float g, fhu::Rgba k)
    {
        Ink(k); cairo_new_path(c); cairo_move_to(c, a, b); cairo_line_to(c, d, e); cairo_line_to(c, f, g); cairo_fill(c);
    }
};
int main(int, char **argv)
{
    const int W = 1200, H = 380, N = 160;
    for (int f = 0; f < N; ++f)
    {
        const float t = f / 20.0f, u = f / float(N);
        auto *s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, W, H);
        auto *c = cairo_create(s);
        cairo_set_source_rgb(c, .17, .19, .21); cairo_paint(c);
        Canvas v{c};
        fhu::RingLook k[4];
        k[0].left = 1 - u;
        k[1].attended = 1; k[1].fill = u;
        k[2].red = true; k[2].left = 1 - u;
        k[3].red = true; k[3].left = .6f; k[3].attended = 1; k[3].fill = u;
        const char *name[] = {"Dorado: en espera", "Dorado: lo atienden", "Rojo: nadie llega", "Rojo: lo atienden"};
        for (int i = 0; i < 4; ++i)
        {
            k[i].time = t + i * 3; k[i].scale = 2.6f;
            const float x = 150 + 300 * i, y = 200;
            fhu::DrawRing(v, x, y, 24 * 2.6f, k[i]);
            cairo_select_font_face(c, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
            cairo_set_source_rgb(c, .93, .93, .93); cairo_set_font_size(c, 20);
            cairo_text_extents_t e; cairo_text_extents(c, name[i], &e);
            cairo_move_to(c, x - e.width / 2, 345); cairo_show_text(c, name[i]);
            if (i > 1)
            {
                const std::string n = std::to_string(int(std::ceil(k[i].left * 60)));
                cairo_set_font_size(c, 40); cairo_text_extents(c, n.c_str(), &e);
                cairo_move_to(c, x - e.width / 2 - e.x_bearing, y + e.height / 2); cairo_show_text(c, n.c_str());
            }
        }
        char p[300]; std::snprintf(p, sizeof p, "%s/%03d.png", argv[1], f);
        cairo_surface_write_to_png(s, p); cairo_destroy(c); cairo_surface_destroy(s);
    }
}
