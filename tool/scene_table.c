#include "scene_table.h"

#include <string.h>

// ---------------------------------------------------------------------------------------------------------------------------
static void fmt_num(char* buf, size_t n, float v)
{
    char text[48];
    int len = snprintf(text, sizeof(text), "%.9g", (double)v);
    bool plain = true;
    for (int i = 0; i < len; i++)
    {
        if (text[i] == '.' || text[i] == 'e' || text[i] == 'E')
        {
            plain = false;
            break;
        }
    }
    if (plain)
    {
        text[len++] = '.';
        text[len++] = '0';
    }
    text[len++] = 'f';
    text[len] = '\0';
    snprintf(buf, n, "%s", text);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void fmt_coord(char* buf, size_t n, const odscene_bbox* b, float v, int axis)
{
    char num[48], min[48];
    fmt_num(num, sizeof(num), v);
    fmt_num(min, sizeof(min), axis ? b->min_y : b->min_x);
    snprintf(buf, n, "((%s-%s)*scale+%s)", num, min, axis ? "y" : "x");
}

// ---------------------------------------------------------------------------------------------------------------------------
static void fmt_dist(char* buf, size_t n, float v)
{
    char num[48];
    fmt_num(num, sizeof(num), v);
    snprintf(buf, n, "(%s*scale)", num);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_c_string(FILE* f, const char* s, uint32_t len)
{
    fputc('"', f);
    for (uint32_t i = 0; i < len; i++)
    {
        unsigned char c = (unsigned char)s[i];
        switch (c)
        {
        case '"':  fputs("\\\"", f); break;
        case '\\': fputs("\\\\", f); break;
        case '\b': fputs("\\b", f); break;
        case '\f': fputs("\\f", f); break;
        case '\n': fputs("\\n", f); break;
        case '\r': fputs("\\r", f); break;
        case '\t': fputs("\\t", f); break;
        default:
            if (c < 0x20)
                fprintf(f, "\\%03o", c);
            else
                fputc(c, f);
        }
    }
    fputc('"', f);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_font(FILE* f, const char* name, uint32_t len)
{
    static const char* enums[] = { "od_font_regular", "od_font_bold", "od_font_italic", "od_font_mono" };
    // the parser rejects unknown fonts, so the fallback is unreachable : it only keeps a bad
    // call from reading an uninitialized enum
    od_font font = od_font_regular;
    odscene_font_from_name(name, len, &font);
    fputs(enums[font], f);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_box(struct onedraw* r, const odscene_args* a)
{
    od_draw_box(r, a->nums[0], a->nums[1], a->nums[2], a->nums[3], a->nums[4], a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_disc(struct onedraw* r, const odscene_args* a)
{
    od_draw_disc(r, a->nums[0], a->nums[1], a->nums[2], a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_ring(struct onedraw* r, const odscene_args* a)
{
    od_draw_ring(r, a->nums[0], a->nums[1], a->nums[2], a->nums[3], a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_disc_gradient(struct onedraw* r, const odscene_args* a)
{
    od_draw_disc_gradient(r, a->nums[0], a->nums[1], a->nums[2], a->colors[0], a->colors[1]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_line(struct onedraw* r, const odscene_args* a)
{
    od_draw_line(r, a->nums[0], a->nums[1], a->nums[2], a->nums[3], a->nums[4], a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_capsule(struct onedraw* r, const odscene_args* a)
{
    od_draw_capsule(r, a->nums[0], a->nums[1], a->nums[2], a->nums[3], a->nums[4], a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_capsule_gradient(struct onedraw* r, const odscene_args* a)
{
    od_draw_capsule_gradient(r, a->nums[0], a->nums[1], a->nums[2], a->nums[3], a->nums[4], a->colors[0], a->colors[1]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_oriented_box(struct onedraw* r, const odscene_args* a)
{
    od_draw_oriented_box(r, a->nums[0], a->nums[1], a->nums[2], a->nums[3], a->nums[4], a->nums[5], a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_oriented_rect(struct onedraw* r, const odscene_args* a)
{
    od_draw_oriented_rect(r, a->nums[0], a->nums[1], a->nums[2], a->nums[3], a->nums[4], a->nums[5], a->nums[6], a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_triangle(struct onedraw* r, const odscene_args* a)
{
    od_draw_triangle(r, a->nums, a->nums[6], a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_triangle_ring(struct onedraw* r, const odscene_args* a)
{
    od_draw_triangle_ring(r, a->nums, a->nums[6], a->nums[7], a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_polygon(struct onedraw* r, const odscene_args* a)
{
    od_draw_polygon(r, a->nums, (a->num_count - 1) / 2, a->nums[a->num_count - 1], a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_ellipse(struct onedraw* r, const odscene_args* a)
{
    od_draw_ellipse(r, a->nums[0], a->nums[1], a->nums[2], a->nums[3], a->nums[4], a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_ellipse_ring(struct onedraw* r, const odscene_args* a)
{
    od_draw_ellipse_ring(r, a->nums[0], a->nums[1], a->nums[2], a->nums[3], a->nums[4], a->nums[5], a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_sector(struct onedraw* r, const odscene_args* a)
{
    od_draw_sector(r, a->nums[0], a->nums[1], a->nums[2], a->nums[3], a->nums[4], a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_sector_ring(struct onedraw* r, const odscene_args* a)
{
    od_draw_sector_ring(r, a->nums[0], a->nums[1], a->nums[2], a->nums[3], a->nums[4], a->nums[5], a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_arc(struct onedraw* r, const odscene_args* a)
{
    od_draw_arc(r, a->nums[0], a->nums[1], a->nums[2], a->nums[3], a->nums[4], a->nums[5], a->nums[6], a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_quadratic_bezier(struct onedraw* r, const odscene_args* a)
{
    od_draw_quadratic_bezier(r, a->nums, a->nums[6], a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_cubic_bezier(struct onedraw* r, const odscene_args* a)
{
    od_draw_cubic_bezier(r, a->nums, a->nums[8], a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_text(struct onedraw* r, const odscene_args* a)
{
    od_font font;
    odscene_font_from_name(a->strings[1], a->string_lens[1], &font);
    od_draw_text(r, a->nums[0], a->nums[1], a->strings[0], font, a->nums[2], a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_group_begin(struct onedraw* r, const odscene_args* a)
{
    od_begin_group(r, a->bools[0], a->nums[0], a->nums[1]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_group_end(struct onedraw* r, const odscene_args* a)
{
    od_end_group(r, a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_clip_rect(struct onedraw* r, const odscene_args* a)
{
    od_canvas_cliprect(r, a->nums[0], a->nums[1], a->nums[2], a->nums[3]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_clip_rect_rounded(struct onedraw* r, const odscene_args* a)
{
    od_canvas_cliprect_rounded(r, a->nums[0], a->nums[1], a->nums[2], a->nums[3], a->nums[4]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_clip_disc(struct onedraw* r, const odscene_args* a)
{
    od_canvas_clipdisc(r, a->nums[0], a->nums[1], a->nums[2]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void dispatch_clip_pop(struct onedraw* r, const odscene_args* a)
{
    (void)a;
    od_pop_clip(r);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_box(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    char s0[64], s1[64], s2[64], s3[64], s4[64];
    fmt_coord(s0, sizeof(s0), b, a->nums[0], 0);
    fmt_coord(s1, sizeof(s1), b, a->nums[1], 1);
    fmt_coord(s2, sizeof(s2), b, a->nums[2], 0);
    fmt_coord(s3, sizeof(s3), b, a->nums[3], 1);
    fmt_dist(s4, sizeof(s4), a->nums[4]);
    fprintf(f, "\tod_draw_box(r, %s, %s, %s, %s, %s, 0x%08x);\n", s0, s1, s2, s3, s4, a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_disc(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    char s0[64], s1[64], s2[64];
    fmt_coord(s0, sizeof(s0), b, a->nums[0], 0);
    fmt_coord(s1, sizeof(s1), b, a->nums[1], 1);
    fmt_dist(s2, sizeof(s2), a->nums[2]);
    fprintf(f, "\tod_draw_disc(r, %s, %s, %s, 0x%08x);\n", s0, s1, s2, a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_ring(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    char s0[64], s1[64], s2[64], s3[64];
    fmt_coord(s0, sizeof(s0), b, a->nums[0], 0);
    fmt_coord(s1, sizeof(s1), b, a->nums[1], 1);
    fmt_dist(s2, sizeof(s2), a->nums[2]);
    fmt_dist(s3, sizeof(s3), a->nums[3]);
    fprintf(f, "\tod_draw_ring(r, %s, %s, %s, %s, 0x%08x);\n", s0, s1, s2, s3, a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_disc_gradient(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    char s0[64], s1[64], s2[64];
    fmt_coord(s0, sizeof(s0), b, a->nums[0], 0);
    fmt_coord(s1, sizeof(s1), b, a->nums[1], 1);
    fmt_dist(s2, sizeof(s2), a->nums[2]);
    fprintf(f, "\tod_draw_disc_gradient(r, %s, %s, %s, 0x%08x, 0x%08x);\n", s0, s1, s2, a->colors[0], a->colors[1]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_line(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    char s0[64], s1[64], s2[64], s3[64], s4[64];
    fmt_coord(s0, sizeof(s0), b, a->nums[0], 0);
    fmt_coord(s1, sizeof(s1), b, a->nums[1], 1);
    fmt_coord(s2, sizeof(s2), b, a->nums[2], 0);
    fmt_coord(s3, sizeof(s3), b, a->nums[3], 1);
    fmt_dist(s4, sizeof(s4), a->nums[4]);
    fprintf(f, "\tod_draw_line(r, %s, %s, %s, %s, %s, 0x%08x);\n", s0, s1, s2, s3, s4, a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_capsule(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    char s0[64], s1[64], s2[64], s3[64], s4[64];
    fmt_coord(s0, sizeof(s0), b, a->nums[0], 0);
    fmt_coord(s1, sizeof(s1), b, a->nums[1], 1);
    fmt_coord(s2, sizeof(s2), b, a->nums[2], 0);
    fmt_coord(s3, sizeof(s3), b, a->nums[3], 1);
    fmt_dist(s4, sizeof(s4), a->nums[4]);
    fprintf(f, "\tod_draw_capsule(r, %s, %s, %s, %s, %s, 0x%08x);\n", s0, s1, s2, s3, s4, a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_capsule_gradient(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    char s0[64], s1[64], s2[64], s3[64], s4[64];
    fmt_coord(s0, sizeof(s0), b, a->nums[0], 0);
    fmt_coord(s1, sizeof(s1), b, a->nums[1], 1);
    fmt_coord(s2, sizeof(s2), b, a->nums[2], 0);
    fmt_coord(s3, sizeof(s3), b, a->nums[3], 1);
    fmt_dist(s4, sizeof(s4), a->nums[4]);
    fprintf(f, "\tod_draw_capsule_gradient(r, %s, %s, %s, %s, %s, 0x%08x, 0x%08x);\n", s0, s1, s2, s3, s4, a->colors[0], a->colors[1]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_oriented_box(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    char s0[64], s1[64], s2[64], s3[64], s4[64], s5[64];
    fmt_coord(s0, sizeof(s0), b, a->nums[0], 0);
    fmt_coord(s1, sizeof(s1), b, a->nums[1], 1);
    fmt_coord(s2, sizeof(s2), b, a->nums[2], 0);
    fmt_coord(s3, sizeof(s3), b, a->nums[3], 1);
    fmt_dist(s4, sizeof(s4), a->nums[4]);
    fmt_dist(s5, sizeof(s5), a->nums[5]);
    fprintf(f, "\tod_draw_oriented_box(r, %s, %s, %s, %s, %s, %s, 0x%08x);\n", s0, s1, s2, s3, s4, s5, a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_oriented_rect(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    char s0[64], s1[64], s2[64], s3[64], s4[64], s5[64], s6[64];
    fmt_coord(s0, sizeof(s0), b, a->nums[0], 0);
    fmt_coord(s1, sizeof(s1), b, a->nums[1], 1);
    fmt_coord(s2, sizeof(s2), b, a->nums[2], 0);
    fmt_coord(s3, sizeof(s3), b, a->nums[3], 1);
    fmt_dist(s4, sizeof(s4), a->nums[4]);
    fmt_dist(s5, sizeof(s5), a->nums[5]);
    fmt_dist(s6, sizeof(s6), a->nums[6]);
    fprintf(f, "\tod_draw_oriented_rect(r, %s, %s, %s, %s, %s, %s, %s, 0x%08x);\n", s0, s1, s2, s3, s4, s5, s6, a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
// own scope : the generated function may hold several array commands ; num_vertices is 0 for the
// APIs that do not take one (triangle, bezier), polygon needs it between the array and the dists
static void emit_array_call(FILE* f, const char* fn, const char* array_name, const float* coords, uint32_t coord_count,
                            const odscene_bbox* b, uint32_t num_vertices, const float* dists, uint32_t dist_count,
                            const odscene_args* a)
{
    char buf[8][64];
    fprintf(f, "\t{\n\t\tconst float %s[] = { ", array_name);
    for (uint32_t i = 0; i < coord_count; i++)
    {
        fmt_coord(buf[i % 8], sizeof(buf[0]), b, coords[i], (int)(i % 2));
        fprintf(f, "%s%s", i ? ", " : "", buf[i % 8]);
    }
    fputs(" };\n", f);
    fprintf(f, "\t\t%s(r, %s", fn, array_name);
    if (num_vertices > 0)
        fprintf(f, ", %u", num_vertices);
    fputs(", ", f);
    for (uint32_t i = 0; i < dist_count; i++)
    {
        fmt_dist(buf[i % 8], sizeof(buf[0]), dists[i]);
        fprintf(f, "%s%s", i ? ", " : "", buf[i % 8]);
    }
    fprintf(f, ", 0x%08x);\n\t}\n", a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_triangle(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    float dists[1] = { a->nums[6] };
    emit_array_call(f, "od_draw_triangle", "vertices", a->nums, 6, b, 0, dists, 1, a);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_triangle_ring(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    float dists[2] = { a->nums[6], a->nums[7] };
    emit_array_call(f, "od_draw_triangle_ring", "vertices", a->nums, 6, b, 0, dists, 2, a);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_polygon(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    float dists[1] = { a->nums[a->num_count - 1] };
    emit_array_call(f, "od_draw_polygon", "vertices", a->nums, a->num_count - 1, b, (a->num_count - 1) / 2, dists, 1, a);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_ellipse(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    char s0[64], s1[64], s2[64], s3[64], s4[64];
    fmt_coord(s0, sizeof(s0), b, a->nums[0], 0);
    fmt_coord(s1, sizeof(s1), b, a->nums[1], 1);
    fmt_coord(s2, sizeof(s2), b, a->nums[2], 0);
    fmt_coord(s3, sizeof(s3), b, a->nums[3], 1);
    fmt_dist(s4, sizeof(s4), a->nums[4]);
    fprintf(f, "\tod_draw_ellipse(r, %s, %s, %s, %s, %s, 0x%08x);\n", s0, s1, s2, s3, s4, a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_ellipse_ring(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    char s0[64], s1[64], s2[64], s3[64], s4[64], s5[64];
    fmt_coord(s0, sizeof(s0), b, a->nums[0], 0);
    fmt_coord(s1, sizeof(s1), b, a->nums[1], 1);
    fmt_coord(s2, sizeof(s2), b, a->nums[2], 0);
    fmt_coord(s3, sizeof(s3), b, a->nums[3], 1);
    fmt_dist(s4, sizeof(s4), a->nums[4]);
    fmt_dist(s5, sizeof(s5), a->nums[5]);
    fprintf(f, "\tod_draw_ellipse_ring(r, %s, %s, %s, %s, %s, %s, 0x%08x);\n", s0, s1, s2, s3, s4, s5, a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_sector(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    char s0[64], s1[64], s2[64], s3[64], s4[64];
    fmt_coord(s0, sizeof(s0), b, a->nums[0], 0);
    fmt_coord(s1, sizeof(s1), b, a->nums[1], 1);
    fmt_dist(s2, sizeof(s2), a->nums[2]);
    fmt_num(s3, sizeof(s3), a->nums[3]);
    fmt_num(s4, sizeof(s4), a->nums[4]);
    fprintf(f, "\tod_draw_sector(r, %s, %s, %s, %s, %s, 0x%08x);\n", s0, s1, s2, s3, s4, a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_sector_ring(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    char s0[64], s1[64], s2[64], s3[64], s4[64], s5[64];
    fmt_coord(s0, sizeof(s0), b, a->nums[0], 0);
    fmt_coord(s1, sizeof(s1), b, a->nums[1], 1);
    fmt_dist(s2, sizeof(s2), a->nums[2]);
    fmt_num(s3, sizeof(s3), a->nums[3]);
    fmt_num(s4, sizeof(s4), a->nums[4]);
    fmt_dist(s5, sizeof(s5), a->nums[5]);
    fprintf(f, "\tod_draw_sector_ring(r, %s, %s, %s, %s, %s, %s, 0x%08x);\n", s0, s1, s2, s3, s4, s5, a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_arc(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    char s0[64], s1[64], s2[64], s3[64], s4[64], s5[64], s6[64];
    fmt_coord(s0, sizeof(s0), b, a->nums[0], 0);
    fmt_coord(s1, sizeof(s1), b, a->nums[1], 1);
    fmt_num(s2, sizeof(s2), a->nums[2]);
    fmt_num(s3, sizeof(s3), a->nums[3]);
    fmt_num(s4, sizeof(s4), a->nums[4]);
    fmt_dist(s5, sizeof(s5), a->nums[5]);
    fmt_dist(s6, sizeof(s6), a->nums[6]);
    fprintf(f, "\tod_draw_arc(r, %s, %s, %s, %s, %s, %s, %s, 0x%08x);\n", s0, s1, s2, s3, s4, s5, s6, a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_quadratic_bezier(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    float dists[1] = { a->nums[6] };
    emit_array_call(f, "od_draw_quadratic_bezier", "control_points", a->nums, 6, b, 0, dists, 1, a);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_cubic_bezier(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    float dists[1] = { a->nums[8] };
    emit_array_call(f, "od_draw_cubic_bezier", "control_points", a->nums, 8, b, 0, dists, 1, a);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_text(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    char s0[64], s1[64], s2[64];
    fmt_coord(s0, sizeof(s0), b, a->nums[0], 0);
    fmt_coord(s1, sizeof(s1), b, a->nums[1], 1);
    fmt_dist(s2, sizeof(s2), a->nums[2]);
    fprintf(f, "\tod_draw_text(r, %s, %s, ", s0, s1);
    emit_c_string(f, a->strings[0], a->string_lens[0]);
    fprintf(f, ", ");
    emit_font(f, a->strings[1], a->string_lens[1]);
    fprintf(f, ", %s, 0x%08x);\n", s2, a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_group_begin(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    (void)b;
    char s0[64], s1[64];
    fmt_dist(s0, sizeof(s0), a->nums[0]);
    fmt_dist(s1, sizeof(s1), a->nums[1]);
    fprintf(f, "\tod_begin_group(r, %s, %s, %s);\n", a->bools[0] ? "true" : "false", s0, s1);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_group_end(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    (void)b;
    fprintf(f, "\tod_end_group(r, 0x%08x);\n", a->colors[0]);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_clip_rect(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    char s0[64], s1[64], s2[64], s3[64];
    fmt_coord(s0, sizeof(s0), b, a->nums[0], 0);
    fmt_coord(s1, sizeof(s1), b, a->nums[1], 1);
    fmt_coord(s2, sizeof(s2), b, a->nums[2], 0);
    fmt_coord(s3, sizeof(s3), b, a->nums[3], 1);
    fprintf(f, "\tod_canvas_cliprect(r, %s, %s, %s, %s);\n", s0, s1, s2, s3);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_clip_rect_rounded(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    char s0[64], s1[64], s2[64], s3[64], s4[64];
    fmt_coord(s0, sizeof(s0), b, a->nums[0], 0);
    fmt_coord(s1, sizeof(s1), b, a->nums[1], 1);
    fmt_coord(s2, sizeof(s2), b, a->nums[2], 0);
    fmt_coord(s3, sizeof(s3), b, a->nums[3], 1);
    fmt_dist(s4, sizeof(s4), a->nums[4]);
    fprintf(f, "\tod_canvas_cliprect_rounded(r, %s, %s, %s, %s, %s);\n", s0, s1, s2, s3, s4);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_clip_disc(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    char s0[64], s1[64], s2[64];
    fmt_coord(s0, sizeof(s0), b, a->nums[0], 0);
    fmt_coord(s1, sizeof(s1), b, a->nums[1], 1);
    fmt_dist(s2, sizeof(s2), a->nums[2]);
    fprintf(f, "\tod_canvas_clipdisc(r, %s, %s, %s);\n", s0, s1, s2);
}

// ---------------------------------------------------------------------------------------------------------------------------
static void emit_clip_pop(FILE* f, const odscene_args* a, const odscene_bbox* b)
{
    (void)a;
    (void)b;
    fputs("\tod_pop_clip(r);\n", f);
}

const odscene_cmddef odscene_cmds[] = {
    { "box", "nnnnnc", dispatch_box, emit_box, "x0 y0 x1 y1 radius col", "filled rounded box" },
    { "disc", "nnnc", dispatch_disc, emit_disc, "cx cy radius col", "filled disc" },
    { "ring", "nnnnc", dispatch_ring, emit_ring, "cx cy radius thickness col", "ring (circle outline)" },
    { "disc_gradient", "nnncc", dispatch_disc_gradient, emit_disc_gradient, "cx cy radius outer inner", "radial gradient disc" },
    { "line", "nnnnnc", dispatch_line, emit_line, "ax ay bx by width col", "line, sharp endpoints" },
    { "capsule", "nnnnnc", dispatch_capsule, emit_capsule, "ax ay bx by radius col", "capsule, rounded endpoints" },
    { "capsule_gradient", "nnnnncc", dispatch_capsule_gradient, emit_capsule_gradient, "ax ay bx by radius c1 c2", "capsule with a gradient" },
    { "oriented_box", "nnnnnnc", dispatch_oriented_box, emit_oriented_box, "ax ay bx by width roundness col", "oriented box (square segment)" },
    { "oriented_rect", "nnnnnnnc", dispatch_oriented_rect, emit_oriented_rect, "ax ay bx by width roundness thickness col", "oriented rectangle outline" },
    { "triangle", "nnnnnnnc", dispatch_triangle, emit_triangle, "x0 y0 x1 y1 x2 y2 roundness col", "filled triangle" },
    { "triangle_ring", "nnnnnnnnc", dispatch_triangle_ring, emit_triangle_ring, "x0 y0 x1 y1 x2 y2 roundness thickness col", "triangle outline" },
    { "polygon", "Vnc", dispatch_polygon, emit_polygon, "x0 y0 ... roundness col", "filled polygon, 3..255 vertices" },
    { "ellipse", "nnnnnc", dispatch_ellipse, emit_ellipse, "ax ay bx by width col", "filled oriented ellipse" },
    { "ellipse_ring", "nnnnnnc", dispatch_ellipse_ring, emit_ellipse_ring, "ax ay bx by width thickness col", "oriented ellipse outline" },
    { "sector", "nnnnnc", dispatch_sector, emit_sector, "cx cy radius start sweep col", "filled sector, angles in radians" },
    { "sector_ring", "nnnnnnc", dispatch_sector_ring, emit_sector_ring, "cx cy radius start sweep thickness col", "sector outline, radians" },
    { "arc", "nnnnnnnc", dispatch_arc, emit_arc, "cx cy dx dy aperture radius thickness col", "arc, dx dy normalized direction" },
    { "quadratic_bezier", "nnnnnnnc", dispatch_quadratic_bezier, emit_quadratic_bezier, "x0 y0 cx cy x1 y1 width col", "quadratic bezier curve" },
    { "cubic_bezier", "nnnnnnnnnc", dispatch_cubic_bezier, emit_cubic_bezier, "x0 y0 c1x c1y c2x c2y x1 y1 width col", "cubic bezier curve" },
    { "text", "nnsfnc", dispatch_text, emit_text, "x y text font size col", "single line, x y is the top-left" },
    { "group_begin", "bnn", dispatch_group_begin, emit_group_begin, "smoothblend smooth_value outline_width", "merges the shapes that follow (smoothmin)" },
    { "group_end", "c", dispatch_group_end, emit_group_end, "outline_color", "closes the group, outlines it" },
    { "clip_rect", "nnnn", dispatch_clip_rect, emit_clip_rect, "minx miny maxx maxy", "canvas-space clip rectangle" },
    { "clip_rect_rounded", "nnnnn", dispatch_clip_rect_rounded, emit_clip_rect_rounded, "minx miny maxx maxy radius", "canvas-space rounded clip rectangle" },
    { "clip_disc", "nnn", dispatch_clip_disc, emit_clip_disc, "cx cy radius", "canvas-space clip disc" },
    { "clip_pop", "", dispatch_clip_pop, emit_clip_pop, "", "restore the previous clip" },
};

const uint32_t odscene_cmd_count = sizeof(odscene_cmds) / sizeof(odscene_cmds[0]);

// ---------------------------------------------------------------------------------------------------------------------------
const odscene_cmddef* odscene_find_cmd(const char* name, uint32_t len)
{
    for (uint32_t i = 0; i < odscene_cmd_count; i++)
    {
        if (strlen(odscene_cmds[i].name) == len && !memcmp(odscene_cmds[i].name, name, len))
            return &odscene_cmds[i];
    }
    return NULL;
}

// ---------------------------------------------------------------------------------------------------------------------------
bool odscene_font_from_name(const char* name, uint32_t len, od_font* font)
{
    static const char* names[] = { "regular", "bold", "italic", "mono" };
    for (int i = 0; i < 4; i++)
    {
        if (strlen(names[i]) == len && !memcmp(names[i], name, len))
        {
            *font = (od_font)i;
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------------------------------------------------------
void odscene_print_schema(FILE* f)
{
    fputs(
        "odscene scene JSON reference\n"
        "\n"
        "{\n"
        "  \"canvas\":   { \"width\": W, \"height\": H },   logical drawing space, origin 0,0\n"
        "  \"output\":   { \"width\": W, \"height\": H },   framebuffer / png resolution, max 4096x4096\n"
        "  \"clear\":    \"#rrggbb\",                       background color\n"
        "  \"commands\": [ ... ]                          executed in order\n"
        "}\n"
        "\n"
        "canvas and output must have the same aspect ratio.\n"
        "colors : \"#rrggbb\" (alpha 255) or \"#rrggbbaa\", sRGB\n"
        "fonts  : regular | bold | italic | mono\n"
        "angles : radians\n"
        "text   : one command per line, x y is the top-left of the line\n"
        "polygon: [\"polygon\", x0, y0, x1, y1, ..., roundness, col] : the last number is the\n"
        "         roundness, the vertex count must be even and in 3..255\n"
        "group  : [\"group_begin\", smoothblend, smooth_value, outline_width] merges the shapes\n"
        "         that follow it (smoothmin); [\"group_end\", col] closes it and draws the outline.\n"
        "         one group at a time (no nesting), smooth_value >= 0\n"
        "clip   : clip_rect / clip_rect_rounded / clip_disc / clip_pop, canvas units,\n"
        "         balanced by the end of the scene, nesting limited to 15\n"
        "\n"
        "commands :\n",
        f);
    for (uint32_t i = 0; i < odscene_cmd_count; i++)
        fprintf(f, "  [%-18s %-42s %s\n", odscene_cmds[i].name, odscene_cmds[i].args_doc, odscene_cmds[i].schema);
    fputs("]\n", f);
}
