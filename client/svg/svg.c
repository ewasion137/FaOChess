/*
 * FaOChess - Minimal SVG path/shape rasterizer built on SolsticeSFG
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "svg/svg.h"

#define SVG_PI 3.14159265358979323846
#define SVG_MAX_DEPTH 32
#define SVG_MAX_GRADS 32
#define SVG_MAX_DEFS 64
#define SVG_DEFAULT_SCRATCH (512u * 1024u)
#define SVG_MAX_STOPS 8

typedef struct svg_mat {
    double a, b, c, d, e, f;
} svg_mat_t;

typedef struct svg_style {
    bool has_fill;
    sol_color_t fill;
    double fill_opacity;
    sol_fill_rule_t fill_rule;

    bool has_stroke;
    sol_color_t stroke;
    double stroke_opacity;
    double stroke_width;
    sol_line_cap_t line_cap;
    sol_line_join_t line_join;

    double opacity;
    svg_mat_t xform;
    int fill_grad_idx; /* -1 if solid */
} svg_style_t;

typedef struct svg_grad_stop {
    double offset;
    sol_color_t color;
} svg_grad_stop_t;

typedef struct svg_grad {
    char id[64];
    char href[64];
    bool is_radial;
    bool user_space;
    double x1, y1, x2, y2;
    double cx, cy, r;
    svg_mat_t xform;
    svg_grad_stop_t stops[SVG_MAX_STOPS];
    int stop_count;
    bool valid;
} svg_grad_t;

typedef struct svg_def {
    char id[64];
    const char *start;
    size_t len;
} svg_def_t;

typedef struct svg_ctx {
    const char *xml;
    size_t len;
    sol_surface_t *dst;
    sol_arena_t *scratch;

    double vb_x;
    double vb_y;
    double vb_w;
    double vb_h;
    double base_scale;
    double off_x;
    double off_y;

    svg_style_t stack[SVG_MAX_DEPTH];
    int depth;

    svg_grad_t grads[SVG_MAX_GRADS];
    int grad_count;

    svg_def_t defs[SVG_MAX_DEFS];
    int def_count;
} svg_ctx_t;

typedef struct svg_attr {
    const char *name;
    size_t name_len;
    const char *val;
    size_t val_len;
} svg_attr_t;

/* ============================================================================
 * ASCII / Lexer Helpers (strict C99, locale-independent)
 * ============================================================================
 */

static char svg_tolower(char ch) {
    if (ch >= 'A' && ch <= 'Z') {
        return (char)(ch + ('a' - 'A'));
    }
    return ch;
}

static bool svg_is_space(char ch) {
    return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f' ||
           ch == '\v';
}

static bool svg_is_digit(char ch) { return ch >= '0' && ch <= '9'; }

static bool svg_streq_ci(const char *a, size_t alen, const char *lit) {
    size_t i = 0u;
    while (i < alen && lit[i] != '\0') {
        if (svg_tolower(a[i]) != svg_tolower(lit[i])) {
            return false;
        }
        i++;
    }
    return (i == alen && lit[i] == '\0');
}

static void svg_copy_str(char *dst, size_t cap, const char *src, size_t len) {
    size_t n = (len < cap - 1u) ? len : (cap - 1u);
    if (n > 0u) {
        memcpy(dst, src, n);
    }
    dst[n] = '\0';
}

static void svg_skip_sep(const char **p, const char *end) {
    while (*p < end && (svg_is_space(**p) || **p == ',')) {
        (*p)++;
    }
}

static bool svg_parse_num(const char **p, const char *end, double *out) {
    const char *s;
    double sign = 1.0;
    double val = 0.0;
    bool has_digits = false;

    svg_skip_sep(p, end);
    s = *p;
    if (s >= end) {
        return false;
    }

    if (*s == '-') {
        sign = -1.0;
        s++;
    } else if (*s == '+') {
        s++;
    }

    while (s < end && svg_is_digit(*s)) {
        val = val * 10.0 + (double)(*s - '0');
        s++;
        has_digits = true;
    }

    if (s < end && *s == '.') {
        double frac = 0.1;
        s++;
        while (s < end && svg_is_digit(*s)) {
            val += (double)(*s - '0') * frac;
            frac *= 0.1;
            s++;
            has_digits = true;
        }
    }

    if (!has_digits) {
        return false;
    }

    if (s < end && (*s == 'e' || *s == 'E')) {
        const char *es = s + 1;
        int esign = 1;
        int eval = 0;
        bool edigits = false;
        if (es < end && *es == '-') {
            esign = -1;
            es++;
        } else if (es < end && *es == '+') {
            es++;
        }
        while (es < end && svg_is_digit(*es)) {
            if (eval < 300) {
                eval = eval * 10 + (*es - '0');
            }
            es++;
            edigits = true;
        }
        if (edigits) {
            val *= pow(10.0, (double)(esign * eval));
            s = es;
        }
    }

    *p = s;
    *out = sign * val;
    return true;
}

/* SVG compressed arc flags ("0110" -> 0, 1, 10) must consume exactly 1 char */
static bool svg_parse_flag(const char **p, const char *end, int *out) {
    svg_skip_sep(p, end);
    if (*p >= end || (**p != '0' && **p != '1')) {
        return false;
    }
    *out = (**p == '1') ? 1 : 0;
    (*p)++;
    return true;
}

static int svg_hex_nib(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + (c - 'a');
    }
    if (c >= 'A' && c <= 'F') {
        return 10 + (c - 'A');
    }
    return -1;
}

static uint8_t svg_clamp_u8(double v) {
    int iv = (int)(v + 0.5);
    if (iv < 0) {
        return 0u;
    }
    if (iv > 255) {
        return 255u;
    }
    return (uint8_t)iv;
}

static sol_color_t svg_apply_alpha(sol_color_t col, double opacity) {
    uint8_t a;
    if (opacity >= 0.999) {
        return col;
    }
    if (opacity <= 0.001) {
        return sol_color_with_alpha(col, 0u);
    }
    a = svg_clamp_u8((double)SOL_COLOR_A(col) * opacity);
    return sol_color_with_alpha(col, a);
}

/* ============================================================================
 * 2D Affine Matrices & Coordinate Mapping
 * ============================================================================
 */

static svg_mat_t svg_mat_ident(void) {
    svg_mat_t m = {1.0, 0.0, 0.0, 1.0, 0.0, 0.0};
    return m;
}

static svg_mat_t svg_mat_mul(svg_mat_t m1, svg_mat_t m2) {
    svg_mat_t r;
    r.a = m1.a * m2.a + m1.c * m2.b;
    r.b = m1.b * m2.a + m1.d * m2.b;
    r.c = m1.a * m2.c + m1.c * m2.d;
    r.d = m1.b * m2.c + m1.d * m2.d;
    r.e = m1.a * m2.e + m1.c * m2.f + m1.e;
    r.f = m1.b * m2.e + m1.d * m2.f + m1.f;
    return r;
}

static void svg_map_pt(const svg_ctx_t *ctx, double x, double y, int32_t *ox,
                       int32_t *oy) {
    const svg_mat_t *m = &ctx->stack[ctx->depth].xform;
    double tx = m->a * x + m->c * y + m->e;
    double ty = m->b * x + m->d * y + m->f;
    double sx = (tx - ctx->vb_x) * ctx->base_scale + ctx->off_x;
    double sy = (ty - ctx->vb_y) * ctx->base_scale + ctx->off_y;
    *ox = (int32_t)llround(sx);
    *oy = (int32_t)llround(sy);
}

static double svg_xform_scale(const svg_ctx_t *ctx) {
    const svg_mat_t *m = &ctx->stack[ctx->depth].xform;
    double sx = sqrt(m->a * m->a + m->b * m->b);
    double sy = sqrt(m->c * m->c + m->d * m->d);
    return 0.5 * (sx + sy) * ctx->base_scale;
}

static void svg_parse_transform(const char *val, size_t len, svg_mat_t *cur) {
    const char *p = val;
    const char *end = val + len;

    while (p < end) {
        const char *fn_start;
        size_t fn_len;
        const char *args_start;
        const char *args_end;
        double a[6];
        int argc = 0;

        while (p < end && (svg_is_space(*p) || *p == ',')) {
            p++;
        }
        if (p >= end) {
            break;
        }
        fn_start = p;
        while (p < end && *p != '(' && !svg_is_space(*p)) {
            p++;
        }
        fn_len = (size_t)(p - fn_start);
        while (p < end && *p != '(') {
            p++;
        }
        if (p >= end) {
            break;
        }
        p++;
        args_start = p;
        while (p < end && *p != ')') {
            p++;
        }
        args_end = p;
        if (p < end) {
            p++;
        }

        {
            const char *ap = args_start;
            while (argc < 6 && svg_parse_num(&ap, args_end, &a[argc])) {
                argc++;
            }
        }

        if (svg_streq_ci(fn_start, fn_len, "translate") && argc >= 1) {
            svg_mat_t t = {1.0, 0.0, 0.0, 1.0, a[0], (argc >= 2) ? a[1] : 0.0};
            *cur = svg_mat_mul(*cur, t);
        } else if (svg_streq_ci(fn_start, fn_len, "scale") && argc >= 1) {
            double sy = (argc >= 2) ? a[1] : a[0];
            svg_mat_t s = {a[0], 0.0, 0.0, sy, 0.0, 0.0};
            *cur = svg_mat_mul(*cur, s);
        } else if (svg_streq_ci(fn_start, fn_len, "rotate") && argc >= 1) {
            double rad = a[0] * (SVG_PI / 180.0);
            double cs = cos(rad);
            double sn = sin(rad);
            if (argc >= 3) {
                svg_mat_t t1 = {1.0, 0.0, 0.0, 1.0, a[1], a[2]};
                svg_mat_t r = {cs, sn, -sn, cs, 0.0, 0.0};
                svg_mat_t t2 = {1.0, 0.0, 0.0, 1.0, -a[1], -a[2]};
                *cur = svg_mat_mul(*cur, svg_mat_mul(t1, svg_mat_mul(r, t2)));
            } else {
                svg_mat_t r = {cs, sn, -sn, cs, 0.0, 0.0};
                *cur = svg_mat_mul(*cur, r);
            }
        } else if (svg_streq_ci(fn_start, fn_len, "matrix") && argc == 6) {
            svg_mat_t m = {a[0], a[1], a[2], a[3], a[4], a[5]};
            *cur = svg_mat_mul(*cur, m);
        } else if (svg_streq_ci(fn_start, fn_len, "skewx") && argc >= 1) {
            svg_mat_t m = {1.0, 0.0, tan(a[0] * (SVG_PI / 180.0)),
                           1.0, 0.0, 0.0};
            *cur = svg_mat_mul(*cur, m);
        } else if (svg_streq_ci(fn_start, fn_len, "skewy") && argc >= 1) {
            svg_mat_t m = {1.0, tan(a[0] * (SVG_PI / 180.0)), 0.0, 1.0, 0.0,
                           0.0};
            *cur = svg_mat_mul(*cur, m);
        }
    }
}

/* ============================================================================
 * Color & Style Parser
 * ============================================================================
 */

static bool svg_parse_color(const svg_ctx_t *ctx, const char *val, size_t len,
                            bool *is_none, sol_color_t *out_col) {
    while (len > 0u && svg_is_space(*val)) {
        val++;
        len--;
    }
    while (len > 0u && svg_is_space(val[len - 1u])) {
        len--;
    }
    if (len == 0u) {
        return false;
    }

    if (svg_streq_ci(val, len, "none") ||
        svg_streq_ci(val, len, "transparent")) {
        *is_none = true;
        *out_col = SOL_COLOR_TRANSPARENT;
        return true;
    }

    *is_none = false;

    if (val[0] == '#') {
        if (len == 4u) {
            int r = svg_hex_nib(val[1]);
            int g = svg_hex_nib(val[2]);
            int b = svg_hex_nib(val[3]);
            if (r >= 0 && g >= 0 && b >= 0) {
                *out_col = SOL_RGB((uint8_t)(r * 17), (uint8_t)(g * 17),
                                   (uint8_t)(b * 17));
                return true;
            }
        } else if (len == 7u || len == 9u) {
            int r1 = svg_hex_nib(val[1]);
            int r0 = svg_hex_nib(val[2]);
            int g1 = svg_hex_nib(val[3]);
            int g0 = svg_hex_nib(val[4]);
            int b1 = svg_hex_nib(val[5]);
            int b0 = svg_hex_nib(val[6]);
            if (r1 >= 0 && r0 >= 0 && g1 >= 0 && g0 >= 0 && b1 >= 0 &&
                b0 >= 0) {
                uint8_t r = (uint8_t)((r1 << 4) | r0);
                uint8_t g = (uint8_t)((g1 << 4) | g0);
                uint8_t b = (uint8_t)((b1 << 4) | b0);
                uint8_t a = 255u;
                if (len == 9u) {
                    int a1 = svg_hex_nib(val[7]);
                    int a0 = svg_hex_nib(val[8]);
                    if (a1 >= 0 && a0 >= 0) {
                        a = (uint8_t)((a1 << 4) | a0);
                    }
                }
                *out_col = SOL_ARGB(a, r, g, b);
                return true;
            }
        }
        return false;
    }

    if (len >= 5u && svg_streq_ci(val, 4u, "url(")) {
        const char *p = val + 4;
        const char *end = val + len;
        int i;
        while (p < end && (*p == ' ' || *p == '\'' || *p == '"' || *p == '#')) {
            p++;
        }
        {
            const char *id_start = p;
            size_t id_len = 0u;
            while (p < end && *p != ')' && *p != '\'' && *p != '"' &&
                   !svg_is_space(*p)) {
                p++;
                id_len++;
            }
            for (i = 0; i < ctx->grad_count; ++i) {
                if (ctx->grads[i].valid &&
                    svg_streq_ci(id_start, id_len, ctx->grads[i].id)) {
                    *out_col = (ctx->grads[i].stop_count > 0)
                                   ? ctx->grads[i].stops[0].color
                                   : SOL_RGB(200, 200, 200);
                    return true;
                }
            }
        }
        *out_col = SOL_RGB(190, 190, 190);
        return true;
    }

    if (len >= 4u && svg_streq_ci(val, 3u, "rgb")) {
        const char *lp = memchr(val, '(', len);
        if (lp != NULL) {
            const char *p = lp + 1;
            const char *end = val + len;
            double r = 0.0, g = 0.0, b = 0.0, a = 1.0;
            if (svg_parse_num(&p, end, &r) && svg_parse_num(&p, end, &g) &&
                svg_parse_num(&p, end, &b)) {
                uint8_t a8 = 255u;
                if (svg_parse_num(&p, end, &a)) {
                    a8 = svg_clamp_u8(a * 255.0);
                }
                *out_col = SOL_ARGB(a8, svg_clamp_u8(r), svg_clamp_u8(g),
                                    svg_clamp_u8(b));
                return true;
            }
        }
    }

    if (svg_streq_ci(val, len, "black") ||
        svg_streq_ci(val, len, "currentColor")) {
        *out_col = SOL_COLOR_BLACK;
        return true;
    }
    if (svg_streq_ci(val, len, "white")) {
        *out_col = SOL_COLOR_WHITE;
        return true;
    }
    if (svg_streq_ci(val, len, "gray") || svg_streq_ci(val, len, "grey")) {
        *out_col = SOL_COLOR_GRAY;
        return true;
    }
    if (svg_streq_ci(val, len, "silver")) {
        *out_col = SOL_RGB(192, 192, 192);
        return true;
    }
    if (svg_streq_ci(val, len, "red")) {
        *out_col = SOL_COLOR_RED;
        return true;
    }
    if (svg_streq_ci(val, len, "green")) {
        *out_col = SOL_RGB(0, 128, 0);
        return true;
    }
    if (svg_streq_ci(val, len, "blue")) {
        *out_col = SOL_COLOR_BLUE;
        return true;
    }
    if (svg_streq_ci(val, len, "yellow")) {
        *out_col = SOL_COLOR_YELLOW;
        return true;
    }
    if (svg_streq_ci(val, len, "gold")) {
        *out_col = SOL_RGB(255, 215, 0);
        return true;
    }
    return false;
}

static int svg_find_grad(const svg_ctx_t *ctx, const char *val, size_t len) {
    const char *p;
    const char *end;
    const char *id_start;
    size_t id_len = 0u;
    int i;
    if (len < 5u || !svg_streq_ci(val, 4u, "url(")) {
        return -1;
    }
    p = val + 4;
    end = val + len;
    while (p < end && (*p == ' ' || *p == '\'' || *p == '"' || *p == '#')) {
        p++;
    }
    id_start = p;
    while (p < end && *p != ')' && *p != '\'' && *p != '"' &&
           !svg_is_space(*p)) {
        p++;
        id_len++;
    }
    for (i = 0; i < ctx->grad_count; ++i) {
        if (ctx->grads[i].valid &&
            svg_streq_ci(id_start, id_len, ctx->grads[i].id)) {
            return i;
        }
    }
    return -1;
}

static void svg_apply_kv(svg_ctx_t *ctx, svg_style_t *st, const char *k,
                         size_t klen, const char *v, size_t vlen) {
    bool is_none = false;
    sol_color_t col = 0u;
    double num = 0.0;

    if (svg_streq_ci(k, klen, "fill")) {
        int gi = svg_find_grad(ctx, v, vlen);
        if (gi >= 0) {
            st->has_fill = true;
            st->fill_grad_idx = gi;
            st->fill = (ctx->grads[gi].stop_count > 0)
                           ? ctx->grads[gi].stops[0].color
                           : SOL_RGB(200, 200, 200);
        } else if (svg_parse_color(ctx, v, vlen, &is_none, &col)) {
            st->has_fill = !is_none;
            st->fill = col;
            st->fill_grad_idx = -1;
        }
    } else if (svg_streq_ci(k, klen, "stroke")) {
        if (svg_parse_color(ctx, v, vlen, &is_none, &col)) {
            st->has_stroke = !is_none;
            st->stroke = col;
        }
    } else if (svg_streq_ci(k, klen, "stroke-width")) {
        const char *p = v;
        if (svg_parse_num(&p, v + vlen, &num)) {
            st->stroke_width = (num > 0.0) ? num : 0.0;
        }
    } else if (svg_streq_ci(k, klen, "fill-opacity")) {
        const char *p = v;
        if (svg_parse_num(&p, v + vlen, &num)) {
            st->fill_opacity = num;
        }
    } else if (svg_streq_ci(k, klen, "stroke-opacity")) {
        const char *p = v;
        if (svg_parse_num(&p, v + vlen, &num)) {
            st->stroke_opacity = num;
        }
    } else if (svg_streq_ci(k, klen, "opacity")) {
        const char *p = v;
        if (svg_parse_num(&p, v + vlen, &num)) {
            st->opacity *= num;
        }
    } else if (svg_streq_ci(k, klen, "fill-rule")) {
        if (svg_streq_ci(v, vlen, "evenodd")) {
            st->fill_rule = SOL_FILL_EVEN_ODD;
        } else {
            st->fill_rule = SOL_FILL_NON_ZERO;
        }
    } else if (svg_streq_ci(k, klen, "stroke-linecap")) {
        if (svg_streq_ci(v, vlen, "round")) {
            st->line_cap = SOL_CAP_ROUND;
        } else if (svg_streq_ci(v, vlen, "square")) {
            st->line_cap = SOL_CAP_SQUARE;
        } else {
            st->line_cap = SOL_CAP_BUTT;
        }
    } else if (svg_streq_ci(k, klen, "stroke-linejoin")) {
        if (svg_streq_ci(v, vlen, "round")) {
            st->line_join = SOL_JOIN_ROUND;
        } else if (svg_streq_ci(v, vlen, "bevel")) {
            st->line_join = SOL_JOIN_BEVEL;
        } else {
            st->line_join = SOL_JOIN_MITER;
        }
    } else if (svg_streq_ci(k, klen, "transform")) {
        svg_parse_transform(v, vlen, &st->xform);
    }
}

static void svg_apply_css_style(svg_ctx_t *ctx, svg_style_t *st, const char *s,
                                size_t len) {
    const char *p = s;
    const char *end = s + len;

    while (p < end) {
        const char *k;
        size_t klen;
        const char *v;
        size_t vlen;

        while (p < end && (svg_is_space(*p) || *p == ';')) {
            p++;
        }
        if (p >= end) {
            break;
        }
        k = p;
        while (p < end && *p != ':' && *p != ';') {
            p++;
        }
        klen = (size_t)(p - k);
        while (klen > 0u && svg_is_space(k[klen - 1u])) {
            klen--;
        }
        if (p >= end || *p != ':') {
            while (p < end && *p != ';') {
                p++;
            }
            continue;
        }
        p++;
        while (p < end && svg_is_space(*p)) {
            p++;
        }
        v = p;
        while (p < end && *p != ';') {
            p++;
        }
        vlen = (size_t)(p - v);
        while (vlen > 0u && svg_is_space(v[vlen - 1u])) {
            vlen--;
        }
        svg_apply_kv(ctx, st, k, klen, v, vlen);
    }
}

static void svg_apply_attrs(svg_ctx_t *ctx, svg_style_t *st,
                            const svg_attr_t *attrs, int n_attrs) {
    int i;
    for (i = 0; i < n_attrs; ++i) {
        if (svg_streq_ci(attrs[i].name, attrs[i].name_len, "style")) {
            svg_apply_css_style(ctx, st, attrs[i].val, attrs[i].val_len);
        } else {
            svg_apply_kv(ctx, st, attrs[i].name, attrs[i].name_len,
                         attrs[i].val, attrs[i].val_len);
        }
    }
}

/* ============================================================================
 * SVG Arc-to-Cubic Converter (W3C SVG 1.1 Implementation Notes F.6.5)
 * ============================================================================
 */

static void svg_arc_to_cubics(const svg_ctx_t *ctx, sol_path_t *path, double x1,
                              double y1, double rx, double ry, double phi_deg,
                              int large_arc, int sweep, double x2, double y2) {
    double phi;
    double cphi;
    double sphi;
    double dx2;
    double dy2;
    double x1p;
    double y1p;
    double rx2;
    double ry2;
    double x1p2;
    double y1p2;
    double lam;
    double num;
    double den;
    double coef;
    double cxp;
    double cyp;
    double cx;
    double cy;
    double ux;
    double uy;
    double vx;
    double vy;
    double theta1;
    double dtheta;
    int segs;
    int s;

    if (fabs(x1 - x2) < 1e-6 && fabs(y1 - y2) < 1e-6) {
        return;
    }
    if (rx <= 1e-6 || ry <= 1e-6) {
        int32_t px, py;
        svg_map_pt(ctx, x2, y2, &px, &py);
        sol_path_line_to(path, px, py);
        return;
    }

    rx = fabs(rx);
    ry = fabs(ry);
    phi = phi_deg * (SVG_PI / 180.0);
    cphi = cos(phi);
    sphi = sin(phi);

    dx2 = 0.5 * (x1 - x2);
    dy2 = 0.5 * (y1 - y2);
    x1p = cphi * dx2 + sphi * dy2;
    y1p = -sphi * dx2 + cphi * dy2;

    rx2 = rx * rx;
    ry2 = ry * ry;
    x1p2 = x1p * x1p;
    y1p2 = y1p * y1p;

    lam = x1p2 / rx2 + y1p2 / ry2;
    if (lam > 1.0) {
        double s_lam = sqrt(lam);
        rx *= s_lam;
        ry *= s_lam;
        rx2 = rx * rx;
        ry2 = ry * ry;
    }

    num = rx2 * ry2 - rx2 * y1p2 - ry2 * x1p2;
    den = rx2 * y1p2 + ry2 * x1p2;
    coef = (den > 1e-12 && num > 0.0) ? sqrt(num / den) : 0.0;
    if (large_arc == sweep) {
        coef = -coef;
    }

    cxp = coef * (rx * y1p) / ry;
    cyp = -coef * (ry * x1p) / rx;
    cx = cphi * cxp - sphi * cyp + 0.5 * (x1 + x2);
    cy = sphi * cxp + cphi * cyp + 0.5 * (y1 + y2);

    ux = (x1p - cxp) / rx;
    uy = (y1p - cyp) / ry;
    vx = (-x1p - cxp) / rx;
    vy = (-y1p - cyp) / ry;

    theta1 = atan2(uy, ux);
    dtheta = atan2(ux * vy - uy * vx, ux * vx + uy * vy);
    if (!sweep && dtheta > 0.0) {
        dtheta -= 2.0 * SVG_PI;
    } else if (sweep && dtheta < 0.0) {
        dtheta += 2.0 * SVG_PI;
    }

    segs = (int)ceil(fabs(dtheta) / (SVG_PI * 0.5));
    if (segs < 1) {
        segs = 1;
    }

    for (s = 0; s < segs; ++s) {
        double t1 = theta1 + dtheta * ((double)s / (double)segs);
        double t2 = theta1 + dtheta * ((double)(s + 1) / (double)segs);
        double dt = t2 - t1;
        double alpha = (4.0 / 3.0) * tan(dt * 0.25);

        double ex1 = cos(t1);
        double ey1 = sin(t1);
        double ex2 = cos(t2);
        double ey2 = sin(t2);

        double p1x = ex1 - alpha * ey1;
        double p1y = ey1 + alpha * ex1;
        double p2x = ex2 + alpha * ey2;
        double p2y = ey2 - alpha * ex2;

        double c1x = cx + cphi * (rx * p1x) - sphi * (ry * p1y);
        double c1y = cy + sphi * (rx * p1x) + cphi * (ry * p1y);
        double c2x = cx + cphi * (rx * p2x) - sphi * (ry * p2y);
        double c2y = cy + sphi * (rx * p2x) + cphi * (ry * p2y);
        double qx = cx + cphi * (rx * ex2) - sphi * (ry * ey2);
        double qy = cy + sphi * (rx * ex2) + cphi * (ry * ey2);

        int32_t ic1x, ic1y, ic2x, ic2y, iqx, iqy;
        svg_map_pt(ctx, c1x, c1y, &ic1x, &ic1y);
        svg_map_pt(ctx, c2x, c2y, &ic2x, &ic2y);
        svg_map_pt(ctx, qx, qy, &iqx, &iqy);
        sol_path_cubic_to(path, ic1x, ic1y, ic2x, ic2y, iqx, iqy);
    }
}

/* ============================================================================
 * Path / Shape Rasterization
 * ============================================================================
 */

static sol_color_t svg_sample_grad(const svg_grad_t *gr, double t);

static void svg_flush_path(const svg_ctx_t *ctx, const sol_path_t *path) {
    const svg_style_t *st = &ctx->stack[ctx->depth];
    if (path->oom || path->subpaths == NULL) {
        return;
    }

    if (st->has_fill) {
        if (st->fill_grad_idx >= 0 && st->fill_grad_idx < ctx->grad_count &&
            ctx->grads[st->fill_grad_idx].stop_count > 0) {
            const svg_grad_t *gr = &ctx->grads[st->fill_grad_idx];
            int32_t w = ctx->dst->width;
            int32_t h = ctx->dst->height;
            uint32_t *mpx =
                (uint32_t *)calloc((size_t)w * (size_t)h, sizeof(uint32_t));
            if (mpx != NULL) {
                sol_surface_t mask_s;
                double gx1, gy1, gx2, gy2, dx, dy, len2;
                int32_t y, x;
                sol_surface_init(&mask_s, mpx, w, h, w);
                sol_fill_path(&mask_s, path, st->fill_rule, SOL_COLOR_WHITE,
                              ctx->scratch, true);

                if (gr->user_space) {
                    const svg_mat_t *gm = &gr->xform;
                    const svg_mat_t *em = &st->xform;
                    double tx1 = gm->a * gr->x1 + gm->c * gr->y1 + gm->e;
                    double ty1 = gm->b * gr->x1 + gm->d * gr->y1 + gm->f;
                    double tx2 = gm->a * gr->x2 + gm->c * gr->y2 + gm->e;
                    double ty2 = gm->b * gr->x2 + gm->d * gr->y2 + gm->f;
                    gx1 = ((em->a * tx1 + em->c * ty1 + em->e) - ctx->vb_x) *
                              ctx->base_scale +
                          ctx->off_x;
                    gy1 = ((em->b * tx1 + em->d * ty1 + em->f) - ctx->vb_y) *
                              ctx->base_scale +
                          ctx->off_y;
                    gx2 = ((em->a * tx2 + em->c * ty2 + em->e) - ctx->vb_x) *
                              ctx->base_scale +
                          ctx->off_x;
                    gy2 = ((em->b * tx2 + em->d * ty2 + em->f) - ctx->vb_y) *
                              ctx->base_scale +
                          ctx->off_y;
                } else {
                    gx1 = gr->x1 * (double)w;
                    gy1 = gr->y1 * (double)h;
                    gx2 = gr->x2 * (double)w;
                    gy2 = gr->y2 * (double)h;
                }
                dx = gx2 - gx1;
                dy = gy2 - gy1;
                len2 = dx * dx + dy * dy;

                for (y = 0; y < h; ++y) {
                    uint32_t *drow =
                        ctx->dst->pixels + (size_t)y * (size_t)ctx->dst->stride;
                    const uint32_t *mrow = mpx + (size_t)y * (size_t)w;
                    for (x = 0; x < w; ++x) {
                        uint8_t ma = SOL_COLOR_A(mrow[x]);
                        double t = 0.0;
                        sol_color_t gc;
                        if (ma == 0u) {
                            continue;
                        }
                        if (gr->is_radial) {
                            double rx =
                                (double)x -
                                (gr->user_space ? gx1 : gr->cx * (double)w);
                            double ry =
                                (double)y -
                                (gr->user_space ? gy1 : gr->cy * (double)h);
                            double rad =
                                gr->r *
                                (gr->user_space ? ctx->base_scale : (double)w);
                            t = (rad > 1e-4) ? (sqrt(rx * rx + ry * ry) / rad)
                                             : 0.0;
                        } else if (len2 > 1e-4) {
                            t = (((double)x - gx1) * dx +
                                 ((double)y - gy1) * dy) /
                                len2;
                        }
                        if (t < 0.0)
                            t = 0.0;
                        if (t > 1.0)
                            t = 1.0;
                        gc = svg_sample_grad(gr, t);
                        gc = svg_apply_alpha(gc, ((double)ma / 255.0) *
                                                     st->fill_opacity *
                                                     st->opacity);
                        drow[x] = sol_color_blend(drow[x], gc);
                    }
                }
                free(mpx);
            }
        } else {
            sol_color_t fc =
                svg_apply_alpha(st->fill, st->fill_opacity * st->opacity);
            if (SOL_COLOR_A(fc) > 0u) {
                sol_fill_path(ctx->dst, path, st->fill_rule, fc, ctx->scratch,
                              true);
            }
        }
    }

    if (st->has_stroke && st->stroke_width > 0.0) {
        sol_color_t sc =
            svg_apply_alpha(st->stroke, st->stroke_opacity * st->opacity);
        if (SOL_COLOR_A(sc) > 0u) {
            int32_t thick =
                (int32_t)llround(st->stroke_width * svg_xform_scale(ctx));
            if (thick < 1) {
                thick = 1;
            }
            sol_stroke_path(ctx->dst, path, thick, st->line_cap, st->line_join,
                            sc, ctx->scratch);
        }
    }
}

static sol_color_t svg_sample_grad(const svg_grad_t *gr, double t) {
    int i;
    if (gr->stop_count <= 0) {
        return SOL_RGB(200, 200, 200);
    }
    if (gr->stop_count == 1 || t <= gr->stops[0].offset) {
        return gr->stops[0].color;
    }
    if (t >= gr->stops[gr->stop_count - 1].offset) {
        return gr->stops[gr->stop_count - 1].color;
    }
    for (i = 0; i + 1 < gr->stop_count; ++i) {
        double o0 = gr->stops[i].offset;
        double o1 = gr->stops[i + 1].offset;
        if (t >= o0 && t <= o1) {
            double span = o1 - o0;
            uint8_t u =
                (span > 1e-6) ? svg_clamp_u8(((t - o0) / span) * 255.0) : 255u;
            return sol_color_lerp(gr->stops[i].color, gr->stops[i + 1].color,
                                  u);
        }
    }
    return gr->stops[gr->stop_count - 1].color;
}

static void svg_exec_path_data(const svg_ctx_t *ctx, const char *d,
                               size_t d_len) {
    size_t mark = sol_arena_mark(ctx->scratch);
    sol_path_t path;
    const char *p = d;
    const char *end = d + d_len;
    char cmd = 0;
    char prev_cmd = 0;
    double cur_x = 0.0, cur_y = 0.0;
    double sub_x = 0.0, sub_y = 0.0;
    double last_cx = 0.0, last_cy = 0.0;

    sol_path_init(&path, ctx->scratch);

    while (p < end) {
        svg_skip_sep(&p, end);
        if (p >= end) {
            break;
        }

        if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) {
            cmd = *p++;
            if (cmd == 'Z' || cmd == 'z') {
                sol_path_close(&path);
                cur_x = sub_x;
                cur_y = sub_y;
                prev_cmd = cmd;
                continue;
            }
        } else if (cmd == 0) {
            break;
        } else if (cmd == 'M') {
            cmd = 'L';
        } else if (cmd == 'm') {
            cmd = 'l';
        }

        {
            bool rel = (cmd >= 'a' && cmd <= 'z');
            char uc = (char)(rel ? (cmd - ('a' - 'A')) : cmd);

            if (uc == 'M') {
                double x, y;
                int32_t ix, iy;
                if (!svg_parse_num(&p, end, &x) ||
                    !svg_parse_num(&p, end, &y)) {
                    break;
                }
                if (rel) {
                    x += cur_x;
                    y += cur_y;
                }
                cur_x = sub_x = x;
                cur_y = sub_y = y;
                svg_map_pt(ctx, cur_x, cur_y, &ix, &iy);
                sol_path_move_to(&path, ix, iy);
                cmd = rel ? 'l' : 'L';
            } else if (uc == 'L') {
                double x, y;
                int32_t ix, iy;
                if (!svg_parse_num(&p, end, &x) ||
                    !svg_parse_num(&p, end, &y)) {
                    break;
                }
                if (rel) {
                    x += cur_x;
                    y += cur_y;
                }
                cur_x = x;
                cur_y = y;
                svg_map_pt(ctx, cur_x, cur_y, &ix, &iy);
                sol_path_line_to(&path, ix, iy);
            } else if (uc == 'H') {
                double x;
                int32_t ix, iy;
                if (!svg_parse_num(&p, end, &x)) {
                    break;
                }
                cur_x = rel ? (cur_x + x) : x;
                svg_map_pt(ctx, cur_x, cur_y, &ix, &iy);
                sol_path_line_to(&path, ix, iy);
            } else if (uc == 'V') {
                double y;
                int32_t ix, iy;
                if (!svg_parse_num(&p, end, &y)) {
                    break;
                }
                cur_y = rel ? (cur_y + y) : y;
                svg_map_pt(ctx, cur_x, cur_y, &ix, &iy);
                sol_path_line_to(&path, ix, iy);
            } else if (uc == 'C') {
                double x1, y1, x2, y2, x, y;
                int32_t ix1, iy1, ix2, iy2, ix, iy;
                if (!svg_parse_num(&p, end, &x1) ||
                    !svg_parse_num(&p, end, &y1) ||
                    !svg_parse_num(&p, end, &x2) ||
                    !svg_parse_num(&p, end, &y2) ||
                    !svg_parse_num(&p, end, &x) ||
                    !svg_parse_num(&p, end, &y)) {
                    break;
                }
                if (rel) {
                    x1 += cur_x;
                    y1 += cur_y;
                    x2 += cur_x;
                    y2 += cur_y;
                    x += cur_x;
                    y += cur_y;
                }
                svg_map_pt(ctx, x1, y1, &ix1, &iy1);
                svg_map_pt(ctx, x2, y2, &ix2, &iy2);
                svg_map_pt(ctx, x, y, &ix, &iy);
                sol_path_cubic_to(&path, ix1, iy1, ix2, iy2, ix, iy);
                last_cx = x2;
                last_cy = y2;
                cur_x = x;
                cur_y = y;
            } else if (uc == 'S') {
                double x2, y2, x, y, x1, y1;
                int32_t ix1, iy1, ix2, iy2, ix, iy;
                if (!svg_parse_num(&p, end, &x2) ||
                    !svg_parse_num(&p, end, &y2) ||
                    !svg_parse_num(&p, end, &x) ||
                    !svg_parse_num(&p, end, &y)) {
                    break;
                }
                if (rel) {
                    x2 += cur_x;
                    y2 += cur_y;
                    x += cur_x;
                    y += cur_y;
                }
                if (prev_cmd == 'C' || prev_cmd == 'c' || prev_cmd == 'S' ||
                    prev_cmd == 's') {
                    x1 = 2.0 * cur_x - last_cx;
                    y1 = 2.0 * cur_y - last_cy;
                } else {
                    x1 = cur_x;
                    y1 = cur_y;
                }
                svg_map_pt(ctx, x1, y1, &ix1, &iy1);
                svg_map_pt(ctx, x2, y2, &ix2, &iy2);
                svg_map_pt(ctx, x, y, &ix, &iy);
                sol_path_cubic_to(&path, ix1, iy1, ix2, iy2, ix, iy);
                last_cx = x2;
                last_cy = y2;
                cur_x = x;
                cur_y = y;
            } else if (uc == 'Q') {
                double x1, y1, x, y;
                int32_t ix1, iy1, ix, iy;
                if (!svg_parse_num(&p, end, &x1) ||
                    !svg_parse_num(&p, end, &y1) ||
                    !svg_parse_num(&p, end, &x) ||
                    !svg_parse_num(&p, end, &y)) {
                    break;
                }
                if (rel) {
                    x1 += cur_x;
                    y1 += cur_y;
                    x += cur_x;
                    y += cur_y;
                }
                svg_map_pt(ctx, x1, y1, &ix1, &iy1);
                svg_map_pt(ctx, x, y, &ix, &iy);
                sol_path_quad_to(&path, ix1, iy1, ix, iy);
                last_cx = x1;
                last_cy = y1;
                cur_x = x;
                cur_y = y;
            } else if (uc == 'T') {
                double x, y, x1, y1;
                int32_t ix1, iy1, ix, iy;
                if (!svg_parse_num(&p, end, &x) ||
                    !svg_parse_num(&p, end, &y)) {
                    break;
                }
                if (rel) {
                    x += cur_x;
                    y += cur_y;
                }
                if (prev_cmd == 'Q' || prev_cmd == 'q' || prev_cmd == 'T' ||
                    prev_cmd == 't') {
                    x1 = 2.0 * cur_x - last_cx;
                    y1 = 2.0 * cur_y - last_cy;
                } else {
                    x1 = cur_x;
                    y1 = cur_y;
                }
                svg_map_pt(ctx, x1, y1, &ix1, &iy1);
                svg_map_pt(ctx, x, y, &ix, &iy);
                sol_path_quad_to(&path, ix1, iy1, ix, iy);
                last_cx = x1;
                last_cy = y1;
                cur_x = x;
                cur_y = y;
            } else if (uc == 'A') {
                double rx, ry, xrot, x, y;
                int large_f, sweep_f;
                if (!svg_parse_num(&p, end, &rx) ||
                    !svg_parse_num(&p, end, &ry) ||
                    !svg_parse_num(&p, end, &xrot) ||
                    !svg_parse_flag(&p, end, &large_f) ||
                    !svg_parse_flag(&p, end, &sweep_f) ||
                    !svg_parse_num(&p, end, &x) ||
                    !svg_parse_num(&p, end, &y)) {
                    break;
                }
                if (rel) {
                    x += cur_x;
                    y += cur_y;
                }
                svg_arc_to_cubics(ctx, &path, cur_x, cur_y, rx, ry, xrot,
                                  large_f, sweep_f, x, y);
                cur_x = x;
                cur_y = y;
            } else {
                break;
            }

            prev_cmd = cmd;
        }
    }

    svg_flush_path(ctx, &path);
    sol_arena_rewind(ctx->scratch, mark);
}

static void svg_exec_points(const svg_ctx_t *ctx, const char *pts, size_t len,
                            bool closed) {
    size_t mark = sol_arena_mark(ctx->scratch);
    sol_path_t path;
    const char *p = pts;
    const char *end = pts + len;
    double x, y;
    bool first = true;

    sol_path_init(&path, ctx->scratch);
    while (svg_parse_num(&p, end, &x) && svg_parse_num(&p, end, &y)) {
        int32_t ix, iy;
        svg_map_pt(ctx, x, y, &ix, &iy);
        if (first) {
            sol_path_move_to(&path, ix, iy);
            first = false;
        } else {
            sol_path_line_to(&path, ix, iy);
        }
    }
    if (!first && closed) {
        sol_path_close(&path);
    }
    svg_flush_path(ctx, &path);
    sol_arena_rewind(ctx->scratch, mark);
}

static void svg_exec_ellipse_path(const svg_ctx_t *ctx, double cx, double cy,
                                  double rx, double ry) {
    /* 4-segment cubic Bezier approximation handles arbitrary affine transforms
     * cleanly */
    static const double k = 0.5522847498307936;
    size_t mark = sol_arena_mark(ctx->scratch);
    sol_path_t path;
    int32_t px[13], py[13];
    double kx = rx * k;
    double ky = ry * k;

    if (rx <= 0.0 || ry <= 0.0) {
        return;
    }

    svg_map_pt(ctx, cx + rx, cy, &px[0], &py[0]);
    svg_map_pt(ctx, cx + rx, cy + ky, &px[1], &py[1]);
    svg_map_pt(ctx, cx + kx, cy + ry, &px[2], &py[2]);
    svg_map_pt(ctx, cx, cy + ry, &px[3], &py[3]);
    svg_map_pt(ctx, cx - kx, cy + ry, &px[4], &py[4]);
    svg_map_pt(ctx, cx - rx, cy + ky, &px[5], &py[5]);
    svg_map_pt(ctx, cx - rx, cy, &px[6], &py[6]);
    svg_map_pt(ctx, cx - rx, cy - ky, &px[7], &py[7]);
    svg_map_pt(ctx, cx - kx, cy - ry, &px[8], &py[8]);
    svg_map_pt(ctx, cx, cy - ry, &px[9], &py[9]);
    svg_map_pt(ctx, cx + kx, cy - ry, &px[10], &py[10]);
    svg_map_pt(ctx, cx + rx, cy - ky, &px[11], &py[11]);
    svg_map_pt(ctx, cx + rx, cy, &px[12], &py[12]);

    sol_path_init(&path, ctx->scratch);
    sol_path_move_to(&path, px[0], py[0]);
    sol_path_cubic_to(&path, px[1], py[1], px[2], py[2], px[3], py[3]);
    sol_path_cubic_to(&path, px[4], py[4], px[5], py[5], px[6], py[6]);
    sol_path_cubic_to(&path, px[7], py[7], px[8], py[8], px[9], py[9]);
    sol_path_cubic_to(&path, px[10], py[10], px[11], py[11], px[12], py[12]);
    sol_path_close(&path);

    svg_flush_path(ctx, &path);
    sol_arena_rewind(ctx->scratch, mark);
}

static void svg_exec_rect(const svg_ctx_t *ctx, double x, double y, double w,
                          double h, double rx, double ry) {
    size_t mark = sol_arena_mark(ctx->scratch);
    sol_path_t path;
    int32_t ix, iy;

    if (w <= 0.0 || h <= 0.0) {
        return;
    }
    if (rx > 0.0 && ry <= 0.0) {
        ry = rx;
    } else if (ry > 0.0 && rx <= 0.0) {
        rx = ry;
    }
    if (rx > w * 0.5) {
        rx = w * 0.5;
    }
    if (ry > h * 0.5) {
        ry = h * 0.5;
    }

    sol_path_init(&path, ctx->scratch);

    if (rx <= 1e-4 && ry <= 1e-4) {
        svg_map_pt(ctx, x, y, &ix, &iy);
        sol_path_move_to(&path, ix, iy);
        svg_map_pt(ctx, x + w, y, &ix, &iy);
        sol_path_line_to(&path, ix, iy);
        svg_map_pt(ctx, x + w, y + h, &ix, &iy);
        sol_path_line_to(&path, ix, iy);
        svg_map_pt(ctx, x, y + h, &ix, &iy);
        sol_path_line_to(&path, ix, iy);
        sol_path_close(&path);
    } else {
        static const double k = 0.5522847498307936;
        double kx = rx * k;
        double ky = ry * k;
        int32_t c1x, c1y, c2x, c2y;

        svg_map_pt(ctx, x + rx, y, &ix, &iy);
        sol_path_move_to(&path, ix, iy);
        svg_map_pt(ctx, x + w - rx, y, &ix, &iy);
        sol_path_line_to(&path, ix, iy);

        svg_map_pt(ctx, x + w - rx + kx, y, &c1x, &c1y);
        svg_map_pt(ctx, x + w, y + ry - ky, &c2x, &c2y);
        svg_map_pt(ctx, x + w, y + ry, &ix, &iy);
        sol_path_cubic_to(&path, c1x, c1y, c2x, c2y, ix, iy);

        svg_map_pt(ctx, x + w, y + h - ry, &ix, &iy);
        sol_path_line_to(&path, ix, iy);

        svg_map_pt(ctx, x + w, y + h - ry + ky, &c1x, &c1y);
        svg_map_pt(ctx, x + w - rx + kx, y + h, &c2x, &c2y);
        svg_map_pt(ctx, x + w - rx, y + h, &ix, &iy);
        sol_path_cubic_to(&path, c1x, c1y, c2x, c2y, ix, iy);

        svg_map_pt(ctx, x + rx, y + h, &ix, &iy);
        sol_path_line_to(&path, ix, iy);

        svg_map_pt(ctx, x + rx - kx, y + h, &c1x, &c1y);
        svg_map_pt(ctx, x, y + h - ry + ky, &c2x, &c2y);
        svg_map_pt(ctx, x, y + h - ry, &ix, &iy);
        sol_path_cubic_to(&path, c1x, c1y, c2x, c2y, ix, iy);

        svg_map_pt(ctx, x, y + ry, &ix, &iy);
        sol_path_line_to(&path, ix, iy);

        svg_map_pt(ctx, x, y + ry - ky, &c1x, &c1y);
        svg_map_pt(ctx, x + rx - kx, y, &c2x, &c2y);
        svg_map_pt(ctx, x + rx, y, &ix, &iy);
        sol_path_cubic_to(&path, c1x, c1y, c2x, c2y, ix, iy);
        sol_path_close(&path);
    }

    svg_flush_path(ctx, &path);
    sol_arena_rewind(ctx->scratch, mark);
}

/* ============================================================================
 * Minimal XML Tokenizer & Tree Walker
 * ============================================================================
 */

static const svg_attr_t *svg_find_attr(const svg_attr_t *attrs, int n,
                                       const char *name) {
    int i;
    for (i = 0; i < n; ++i) {
        if (svg_streq_ci(attrs[i].name, attrs[i].name_len, name)) {
            return &attrs[i];
        }
    }
    return NULL;
}

static double svg_attr_num(const svg_attr_t *attrs, int n, const char *name,
                           double def) {
    const svg_attr_t *a = svg_find_attr(attrs, n, name);
    double v = def;
    if (a != NULL) {
        const char *p = a->val;
        svg_parse_num(&p, a->val + a->val_len, &v);
    }
    return v;
}

static int svg_parse_tag_attrs(const char *p, const char *tag_end,
                               svg_attr_t *attrs, int max_attrs) {
    int count = 0;
    while (p < tag_end && count < max_attrs) {
        const char *ns;
        size_t nl;
        char quote;
        const char *vs;
        size_t vl;

        while (p < tag_end && (svg_is_space(*p) || *p == '/')) {
            p++;
        }
        if (p >= tag_end) {
            break;
        }
        ns = p;
        while (p < tag_end && *p != '=' && !svg_is_space(*p) && *p != '/') {
            p++;
        }
        nl = (size_t)(p - ns);
        while (p < tag_end && svg_is_space(*p)) {
            p++;
        }
        if (p >= tag_end || *p != '=') {
            continue;
        }
        p++;
        while (p < tag_end && svg_is_space(*p)) {
            p++;
        }
        if (p >= tag_end || (*p != '"' && *p != '\'')) {
            continue;
        }
        quote = *p++;
        vs = p;
        while (p < tag_end && *p != quote) {
            p++;
        }
        vl = (size_t)(p - vs);
        if (p < tag_end) {
            p++;
        }

        attrs[count].name = ns;
        attrs[count].name_len = nl;
        attrs[count].val = vs;
        attrs[count].val_len = vl;
        count++;
    }
    return count;
}

static const char *svg_find_matching_end(const char *start, const char *end,
                                         const char *tag, size_t tag_len) {
    const char *p = start;
    int nested = 1;

    while (p < end) {
        const char *lt = memchr(p, '<', (size_t)(end - p));
        if (lt == NULL) {
            return end;
        }
        if (lt + 4 <= end && memcmp(lt, "<!--", 4u) == 0) {
            const char *ce = strstr(lt + 4, "-->");
            p = (ce != NULL && ce < end) ? (ce + 3) : end;
            continue;
        }
        if (lt + 2 <= end && (lt[1] == '?' || lt[1] == '!')) {
            const char *gt = memchr(lt + 2, '>', (size_t)(end - (lt + 2)));
            p = (gt != NULL) ? (gt + 1) : end;
            continue;
        }
        {
            const char *gt = memchr(lt + 1, '>', (size_t)(end - (lt + 1)));
            const char *np;
            bool is_close = false;
            bool self_close = false;
            size_t nl;

            if (gt == NULL) {
                return end;
            }
            np = lt + 1;
            if (np < gt && *np == '/') {
                is_close = true;
                np++;
            }
            while (np < gt && svg_is_space(*np)) {
                np++;
            }
            {
                const char *ns = np;
                while (np < gt && !svg_is_space(*np) && *np != '/') {
                    np++;
                }
                nl = (size_t)(np - ns);
                if (!is_close && gt > lt + 1 && gt[-1] == '/') {
                    self_close = true;
                }
                if (nl == tag_len && svg_streq_ci(ns, nl, tag)) {
                    if (is_close) {
                        nested--;
                        if (nested == 0) {
                            return gt + 1;
                        }
                    } else if (!self_close) {
                        nested++;
                    }
                }
            }
            p = gt + 1;
        }
    }
    return end;
}

static void svg_walk_range(svg_ctx_t *ctx, const char *p, const char *end,
                           bool in_defs, int rec_depth) {
    if (rec_depth > 16) {
        return;
    }

    while (p < end) {
        const char *lt = memchr(p, '<', (size_t)(end - p));
        const char *gt;
        const char *tp;
        const char *tag_name;
        size_t tag_len;
        bool is_close = false;
        bool self_close = false;
        svg_attr_t attrs[32];
        int n_attrs;

        if (lt == NULL) {
            break;
        }
        if (lt + 4 <= end && memcmp(lt, "<!--", 4u) == 0) {
            const char *ce = strstr(lt + 4, "-->");
            p = (ce != NULL && ce < end) ? (ce + 3) : end;
            continue;
        }
        if (lt + 2 <= end && (lt[1] == '?' || lt[1] == '!')) {
            gt = memchr(lt + 2, '>', (size_t)(end - (lt + 2)));
            p = (gt != NULL) ? (gt + 1) : end;
            continue;
        }

        gt = memchr(lt + 1, '>', (size_t)(end - (lt + 1)));
        if (gt == NULL) {
            break;
        }

        tp = lt + 1;
        if (tp < gt && *tp == '/') {
            is_close = true;
            tp++;
        }
        while (tp < gt && svg_is_space(*tp)) {
            tp++;
        }
        tag_name = tp;
        while (tp < gt && !svg_is_space(*tp) && *tp != '/') {
            tp++;
        }
        tag_len = (size_t)(tp - tag_name);
        self_close = (!is_close && gt > lt + 1 && gt[-1] == '/');

        if (is_close) {
            if (ctx->depth > 0 && (svg_streq_ci(tag_name, tag_len, "g") ||
                                   svg_streq_ci(tag_name, tag_len, "svg"))) {
                ctx->depth--;
            }
            p = gt + 1;
            continue;
        }

        n_attrs = svg_parse_tag_attrs(tp, gt, attrs, 32);

        if (svg_streq_ci(tag_name, tag_len, "defs")) {
            if (!self_close) {
                const char *close_p =
                    svg_find_matching_end(gt + 1, end, "defs", 4u);
                svg_walk_range(ctx, gt + 1, close_p, true, rec_depth + 1);
                p = close_p;
                continue;
            }
            p = gt + 1;
            continue;
        }

        if (svg_streq_ci(tag_name, tag_len, "clipPath") ||
            svg_streq_ci(tag_name, tag_len, "mask") ||
            svg_streq_ci(tag_name, tag_len, "metadata") ||
            svg_streq_ci(tag_name, tag_len, "title") ||
            svg_streq_ci(tag_name, tag_len, "desc")) {
            if (!self_close) {
                char tbuf[32];
                svg_copy_str(tbuf, sizeof(tbuf), tag_name, tag_len);
                p = svg_find_matching_end(gt + 1, end, tbuf, tag_len);
            } else {
                p = gt + 1;
            }
            continue;
        }

        if (svg_streq_ci(tag_name, tag_len, "linearGradient") ||
            svg_streq_ci(tag_name, tag_len, "radialGradient")) {
            const svg_attr_t *id_a = svg_find_attr(attrs, n_attrs, "id");
            const char *close_p = gt + 1;
            bool is_rad = svg_streq_ci(tag_name, tag_len, "radialGradient");
            if (!self_close) {
                char tbuf[32];
                svg_copy_str(tbuf, sizeof(tbuf), tag_name, tag_len);
                close_p = svg_find_matching_end(gt + 1, end, tbuf, tag_len);
            }
            if (id_a != NULL && ctx->grad_count < SVG_MAX_GRADS) {
                svg_grad_t *gr = &ctx->grads[ctx->grad_count];
                const svg_attr_t *href_a =
                    svg_find_attr(attrs, n_attrs, "href");
                const svg_attr_t *units_a =
                    svg_find_attr(attrs, n_attrs, "gradientUnits");
                const svg_attr_t *gt_a =
                    svg_find_attr(attrs, n_attrs, "gradientTransform");
                const char *sp = gt + 1;

                memset(gr, 0, sizeof(*gr));
                svg_copy_str(gr->id, sizeof(gr->id), id_a->val, id_a->val_len);
                gr->is_radial = is_rad;
                gr->user_space = (units_a != NULL &&
                                  svg_streq_ci(units_a->val, units_a->val_len,
                                               "userSpaceOnUse"));
                gr->x1 = svg_attr_num(attrs, n_attrs, "x1", 0.0);
                gr->y1 = svg_attr_num(attrs, n_attrs, "y1", 0.0);
                gr->x2 = svg_attr_num(attrs, n_attrs, "x2", 1.0);
                gr->y2 = svg_attr_num(attrs, n_attrs, "y2", 0.0);
                gr->cx = svg_attr_num(attrs, n_attrs, "cx", 0.5);
                gr->cy = svg_attr_num(attrs, n_attrs, "cy", 0.5);
                gr->r = svg_attr_num(attrs, n_attrs, "r", 0.5);
                gr->xform = svg_mat_ident();
                if (gt_a != NULL) {
                    svg_parse_transform(gt_a->val, gt_a->val_len, &gr->xform);
                }
                if (href_a == NULL) {
                    href_a = svg_find_attr(attrs, n_attrs, "xlink:href");
                }
                if (href_a != NULL && href_a->val_len > 1u &&
                    href_a->val[0] == '#') {
                    svg_copy_str(gr->href, sizeof(gr->href), href_a->val + 1,
                                 href_a->val_len - 1u);
                }
                gr->valid = true;

                while (sp < close_p && gr->stop_count < SVG_MAX_STOPS) {
                    const char *slt = memchr(sp, '<', (size_t)(close_p - sp));
                    const char *sgt;
                    if (slt == NULL) {
                        break;
                    }
                    sgt = memchr(slt + 1, '>', (size_t)(close_p - (slt + 1)));
                    if (sgt == NULL) {
                        break;
                    }
                    if (slt + 5 < sgt && svg_streq_ci(slt + 1, 4u, "stop")) {
                        svg_attr_t sat[12];
                        int sn = svg_parse_tag_attrs(slt + 5, sgt, sat, 12);
                        const svg_attr_t *off_a =
                            svg_find_attr(sat, sn, "offset");
                        const svg_attr_t *sc =
                            svg_find_attr(sat, sn, "stop-color");
                        const svg_attr_t *ss = svg_find_attr(sat, sn, "style");
                        double off_v = 0.0;
                        double op_v = 1.0;
                        sol_color_t col = SOL_COLOR_BLACK;
                        bool has_col = false;

                        if (off_a != NULL) {
                            const char *op = off_a->val;
                            if (svg_parse_num(&op, off_a->val + off_a->val_len,
                                              &off_v)) {
                                if (op < off_a->val + off_a->val_len &&
                                    *op == '%') {
                                    off_v *= 0.01;
                                }
                            }
                        }
                        if (sc != NULL) {
                            bool dummy = false;
                            has_col = svg_parse_color(ctx, sc->val, sc->val_len,
                                                      &dummy, &col) &&
                                      !dummy;
                        }
                        if (ss != NULL) {
                            const char *kp = ss->val;
                            const char *kend = ss->val + ss->val_len;
                            while (kp < kend) {
                                const char *col_p;
                                const char *semi;
                                size_t klen, vlen;
                                const char *vstart;
                                while (kp < kend &&
                                       (svg_is_space(*kp) || *kp == ';')) {
                                    kp++;
                                }
                                semi = memchr(kp, ';', (size_t)(kend - kp));
                                if (semi == NULL)
                                    semi = kend;
                                col_p = memchr(kp, ':', (size_t)(semi - kp));
                                if (col_p != NULL) {
                                    klen = (size_t)(col_p - kp);
                                    while (klen > 0u &&
                                           svg_is_space(kp[klen - 1u])) {
                                        klen--;
                                    }
                                    vstart = col_p + 1;
                                    while (vstart < semi &&
                                           svg_is_space(*vstart)) {
                                        vstart++;
                                    }
                                    vlen = (size_t)(semi - vstart);
                                    while (vlen > 0u &&
                                           svg_is_space(vstart[vlen - 1u])) {
                                        vlen--;
                                    }
                                    if (svg_streq_ci(kp, klen, "stop-color")) {
                                        bool dummy = false;
                                        has_col =
                                            svg_parse_color(ctx, vstart, vlen,
                                                            &dummy, &col) &&
                                            !dummy;
                                    } else if (svg_streq_ci(kp, klen,
                                                            "stop-opacity")) {
                                        const char *np = vstart;
                                        svg_parse_num(&np, vstart + vlen,
                                                      &op_v);
                                    }
                                }
                                kp = (semi < kend) ? (semi + 1) : kend;
                            }
                        }
                        if (has_col) {
                            gr->stops[gr->stop_count].offset = off_v;
                            gr->stops[gr->stop_count].color =
                                svg_apply_alpha(col, op_v);
                            gr->stop_count++;
                        }
                    }
                    sp = sgt + 1;
                }
                /* Follow xlink:href immediately if stops are empty */
                if (gr->stop_count == 0 && gr->href[0] != '\0') {
                    int k;
                    for (k = 0; k < ctx->grad_count; ++k) {
                        if (svg_streq_ci(gr->href, strlen(gr->href),
                                         ctx->grads[k].id) &&
                            ctx->grads[k].stop_count > 0) {
                            memcpy(gr->stops, ctx->grads[k].stops,
                                   sizeof(gr->stops));
                            gr->stop_count = ctx->grads[k].stop_count;
                            break;
                        }
                    }
                }
                ctx->grad_count++;
            }
            p = close_p;
            continue;
        }

        if (in_defs) {
            const svg_attr_t *id_a = svg_find_attr(attrs, n_attrs, "id");
            const char *elem_end = gt + 1;
            if (!self_close) {
                char tbuf[32];
                svg_copy_str(tbuf, sizeof(tbuf), tag_name, tag_len);
                elem_end = svg_find_matching_end(gt + 1, end, tbuf, tag_len);
            }
            if (id_a != NULL && ctx->def_count < SVG_MAX_DEFS) {
                svg_def_t *df = &ctx->defs[ctx->def_count++];
                svg_copy_str(df->id, sizeof(df->id), id_a->val, id_a->val_len);
                df->start = lt;
                df->len = (size_t)(elem_end - lt);
            }
            p = elem_end;
            continue;
        }

        /* Also index any non-def element with an id for <use> */
        {
            const svg_attr_t *id_a = svg_find_attr(attrs, n_attrs, "id");
            if (id_a != NULL && ctx->def_count < SVG_MAX_DEFS &&
                !svg_streq_ci(tag_name, tag_len, "svg")) {
                const char *elem_end = gt + 1;
                if (!self_close) {
                    char tbuf[32];
                    svg_copy_str(tbuf, sizeof(tbuf), tag_name, tag_len);
                    elem_end =
                        svg_find_matching_end(gt + 1, end, tbuf, tag_len);
                }
                {
                    svg_def_t *df = &ctx->defs[ctx->def_count++];
                    svg_copy_str(df->id, sizeof(df->id), id_a->val,
                                 id_a->val_len);
                    df->start = lt;
                    df->len = (size_t)(elem_end - lt);
                }
            }
        }

        if (svg_streq_ci(tag_name, tag_len, "svg")) {
            if (ctx->depth == 0) {
                const svg_attr_t *vb = svg_find_attr(attrs, n_attrs, "viewBox");
                double w_attr = svg_attr_num(attrs, n_attrs, "width", 45.0);
                double h_attr = svg_attr_num(attrs, n_attrs, "height", 45.0);
                ctx->vb_x = 0.0;
                ctx->vb_y = 0.0;
                ctx->vb_w = (w_attr > 0.0) ? w_attr : 45.0;
                ctx->vb_h = (h_attr > 0.0) ? h_attr : 45.0;
                if (vb != NULL) {
                    const char *vp = vb->val;
                    const char *vend = vb->val + vb->val_len;
                    double vx, vy, vw, vh;
                    if (svg_parse_num(&vp, vend, &vx) &&
                        svg_parse_num(&vp, vend, &vy) &&
                        svg_parse_num(&vp, vend, &vw) &&
                        svg_parse_num(&vp, vend, &vh) && vw > 0.0 && vh > 0.0) {
                        ctx->vb_x = vx;
                        ctx->vb_y = vy;
                        ctx->vb_w = vw;
                        ctx->vb_h = vh;
                    }
                }
                {
                    double sx = (double)ctx->dst->width / ctx->vb_w;
                    double sy = (double)ctx->dst->height / ctx->vb_h;
                    ctx->base_scale = (sx < sy) ? sx : sy;
                    ctx->off_x = 0.5 * ((double)ctx->dst->width -
                                        ctx->vb_w * ctx->base_scale);
                    ctx->off_y = 0.5 * ((double)ctx->dst->height -
                                        ctx->vb_h * ctx->base_scale);
                }
            }
            if (!self_close && ctx->depth + 1 < SVG_MAX_DEPTH) {
                ctx->stack[ctx->depth + 1] = ctx->stack[ctx->depth];
                ctx->depth++;
                svg_apply_attrs(ctx, &ctx->stack[ctx->depth], attrs, n_attrs);
            }
            p = gt + 1;
            continue;
        }

        if (svg_streq_ci(tag_name, tag_len, "g")) {
            if (!self_close && ctx->depth + 1 < SVG_MAX_DEPTH) {
                ctx->stack[ctx->depth + 1] = ctx->stack[ctx->depth];
                ctx->depth++;
                svg_apply_attrs(ctx, &ctx->stack[ctx->depth], attrs, n_attrs);
            }
            p = gt + 1;
            continue;
        }

        if (ctx->depth + 1 >= SVG_MAX_DEPTH) {
            p = gt + 1;
            continue;
        }

        /* Leaf graphic element: push temp style, render, pop */
        ctx->stack[ctx->depth + 1] = ctx->stack[ctx->depth];
        ctx->depth++;
        svg_apply_attrs(ctx, &ctx->stack[ctx->depth], attrs, n_attrs);

        if (svg_streq_ci(tag_name, tag_len, "path")) {
            const svg_attr_t *da = svg_find_attr(attrs, n_attrs, "d");
            if (da != NULL) {
                svg_exec_path_data(ctx, da->val, da->val_len);
            }
        } else if (svg_streq_ci(tag_name, tag_len, "circle")) {
            double cx = svg_attr_num(attrs, n_attrs, "cx", 0.0);
            double cy = svg_attr_num(attrs, n_attrs, "cy", 0.0);
            double r = svg_attr_num(attrs, n_attrs, "r", 0.0);
            svg_exec_ellipse_path(ctx, cx, cy, r, r);
        } else if (svg_streq_ci(tag_name, tag_len, "ellipse")) {
            double cx = svg_attr_num(attrs, n_attrs, "cx", 0.0);
            double cy = svg_attr_num(attrs, n_attrs, "cy", 0.0);
            double rx = svg_attr_num(attrs, n_attrs, "rx", 0.0);
            double ry = svg_attr_num(attrs, n_attrs, "ry", 0.0);
            svg_exec_ellipse_path(ctx, cx, cy, rx, ry);
        } else if (svg_streq_ci(tag_name, tag_len, "rect")) {
            double x = svg_attr_num(attrs, n_attrs, "x", 0.0);
            double y = svg_attr_num(attrs, n_attrs, "y", 0.0);
            double w = svg_attr_num(attrs, n_attrs, "width", 0.0);
            double h = svg_attr_num(attrs, n_attrs, "height", 0.0);
            double rx = svg_attr_num(attrs, n_attrs, "rx", 0.0);
            double ry = svg_attr_num(attrs, n_attrs, "ry", 0.0);
            svg_exec_rect(ctx, x, y, w, h, rx, ry);
        } else if (svg_streq_ci(tag_name, tag_len, "polygon")) {
            const svg_attr_t *pa = svg_find_attr(attrs, n_attrs, "points");
            if (pa != NULL) {
                svg_exec_points(ctx, pa->val, pa->val_len, true);
            }
        } else if (svg_streq_ci(tag_name, tag_len, "polyline")) {
            const svg_attr_t *pa = svg_find_attr(attrs, n_attrs, "points");
            if (pa != NULL) {
                svg_exec_points(ctx, pa->val, pa->val_len, false);
            }
        } else if (svg_streq_ci(tag_name, tag_len, "line")) {
            double x1 = svg_attr_num(attrs, n_attrs, "x1", 0.0);
            double y1 = svg_attr_num(attrs, n_attrs, "y1", 0.0);
            double x2 = svg_attr_num(attrs, n_attrs, "x2", 0.0);
            double y2 = svg_attr_num(attrs, n_attrs, "y2", 0.0);
            size_t mark = sol_arena_mark(ctx->scratch);
            sol_path_t path;
            int32_t ix1, iy1, ix2, iy2;
            sol_path_init(&path, ctx->scratch);
            svg_map_pt(ctx, x1, y1, &ix1, &iy1);
            svg_map_pt(ctx, x2, y2, &ix2, &iy2);
            sol_path_move_to(&path, ix1, iy1);
            sol_path_line_to(&path, ix2, iy2);
            svg_flush_path(ctx, &path);
            sol_arena_rewind(ctx->scratch, mark);
        } else if (svg_streq_ci(tag_name, tag_len, "use")) {
            const svg_attr_t *href = svg_find_attr(attrs, n_attrs, "href");
            double ux = svg_attr_num(attrs, n_attrs, "x", 0.0);
            double uy = svg_attr_num(attrs, n_attrs, "y", 0.0);
            if (href == NULL) {
                href = svg_find_attr(attrs, n_attrs, "xlink:href");
            }
            if (href != NULL && href->val_len > 1u && href->val[0] == '#') {
                int i;
                if (ux != 0.0 || uy != 0.0) {
                    svg_mat_t tm = {1.0, 0.0, 0.0, 1.0, ux, uy};
                    ctx->stack[ctx->depth].xform =
                        svg_mat_mul(ctx->stack[ctx->depth].xform, tm);
                }
                for (i = 0; i < ctx->def_count; ++i) {
                    if (svg_streq_ci(href->val + 1, href->val_len - 1u,
                                     ctx->defs[i].id)) {
                        svg_walk_range(ctx, ctx->defs[i].start,
                                       ctx->defs[i].start + ctx->defs[i].len,
                                       false, rec_depth + 1);
                        break;
                    }
                }
            }
        }

        ctx->depth--;
        p = gt + 1;
    }
}

/* ============================================================================
 * Public API
 * ============================================================================
 */

sol_status_t fao_svg_render_mem(const char *svg_xml, size_t xml_len,
                                sol_surface_t *dst_surf, sol_arena_t *scratch) {
    svg_ctx_t ctx;
    uint8_t *local_buf = NULL;
    sol_arena_t local_arena;
    sol_arena_t *use_arena = scratch;

    if (svg_xml == NULL || xml_len == 0u || dst_surf == NULL ||
        dst_surf->pixels == NULL || dst_surf->width <= 0 ||
        dst_surf->height <= 0) {
        return SOL_ERR_INVALID_ARG;
    }

    if (use_arena == NULL) {
        local_buf = (uint8_t *)malloc(SVG_DEFAULT_SCRATCH);
        if (local_buf == NULL) {
            return SOL_ERR_OUT_OF_BOUNDS;
        }
        sol_arena_init(&local_arena, local_buf, SVG_DEFAULT_SCRATCH);
        use_arena = &local_arena;
    }

    memset(&ctx, 0, sizeof(ctx));
    ctx.xml = svg_xml;
    ctx.len = xml_len;
    ctx.dst = dst_surf;
    ctx.scratch = use_arena;
    ctx.vb_w = 45.0;
    ctx.vb_h = 45.0;
    ctx.base_scale = (double)dst_surf->width / 45.0;

    ctx.stack[0].has_fill = true;
    ctx.stack[0].fill = SOL_COLOR_BLACK;
    ctx.stack[0].fill_opacity = 1.0;
    ctx.stack[0].fill_rule = SOL_FILL_NON_ZERO;
    ctx.stack[0].has_stroke = false;
    ctx.stack[0].stroke = SOL_COLOR_BLACK;
    ctx.stack[0].stroke_opacity = 1.0;
    ctx.stack[0].stroke_width = 1.0;
    ctx.stack[0].line_cap = SOL_CAP_BUTT;
    ctx.stack[0].line_join = SOL_JOIN_MITER;
    ctx.stack[0].opacity = 1.0;
    ctx.stack[0].xform = svg_mat_ident();
    ctx.stack[0].fill_grad_idx = -1;

    sol_clear(dst_surf, SOL_COLOR_TRANSPARENT);
    svg_walk_range(&ctx, svg_xml, svg_xml + xml_len, false, 0);

    free(local_buf);
    return SOL_OK;
}

sol_status_t fao_svg_load_file(sol_image_t *out_img, const char *path,
                               int32_t width, int32_t height) {
    FILE *fp;
    long fsz;
    char *xml_buf;
    size_t rd;
    uint32_t *px;
    sol_status_t st;

    if (out_img == NULL || path == NULL || width <= 0 || height <= 0) {
        return SOL_ERR_INVALID_ARG;
    }
    memset(out_img, 0, sizeof(*out_img));

    fp = fopen(path, "rb");
    if (fp == NULL) {
        return SOL_ERR_INVALID_ARG;
    }
    if (fseek(fp, 0L, SEEK_END) != 0) {
        fclose(fp);
        return SOL_ERR_INVALID_ARG;
    }
    fsz = ftell(fp);
    if (fsz <= 0 || fseek(fp, 0L, SEEK_SET) != 0) {
        fclose(fp);
        return SOL_ERR_INVALID_ARG;
    }

    xml_buf = (char *)malloc((size_t)fsz + 1u);
    if (xml_buf == NULL) {
        fclose(fp);
        return SOL_ERR_OUT_OF_BOUNDS;
    }
    rd = fread(xml_buf, 1u, (size_t)fsz, fp);
    fclose(fp);
    xml_buf[rd] = '\0';

    px = (uint32_t *)calloc((size_t)width * (size_t)height, sizeof(uint32_t));
    if (px == NULL) {
        free(xml_buf);
        return SOL_ERR_OUT_OF_BOUNDS;
    }

    out_img->pixels = px;
    out_img->owns_memory = true;
    sol_surface_init(&out_img->surface, px, width, height, width);

    st = fao_svg_render_mem(xml_buf, rd, &out_img->surface, NULL);
    free(xml_buf);
    if (st != SOL_OK) {
        sol_image_destroy(out_img);
    }
    return st;
}
