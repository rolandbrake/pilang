#ifndef PI_PLOT_H
#define PI_PLOT_H

#include "../pi_vm.h"
#include "../pi_value.h"
#include "../pi_object.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#include "pi_font.h"
#include "pi_kwargs.h"

typedef struct
{
    double first, step;
    int count;
} AxisTicks;

static inline AxisTicks pi_plot_AxisTicks(double min, double max, int target)
{
    AxisTicks ticks = {0, 0, 0};
    double span = max - min;
    if (!(span > 0) || !isfinite(span) || target <= 0)
        return ticks;
    double raw = span / target;
    double magnitude = pow(10.0, floor(log10(raw)));
    if (!(magnitude > 0) || !isfinite(magnitude))
        return ticks;
    double fraction = raw / magnitude;
    ticks.step = (fraction <= 1 ? 1 : fraction <= 2 ? 2 : fraction <= 5 ? 5 : 10) * magnitude;
    ticks.first = ceil(min / ticks.step - 1e-10) * ticks.step;
    if (!isfinite(ticks.first) || !(ticks.step > 0))
        return (AxisTicks){0, 0, 0};
    for (int i = 0; i < 16; i++)
    {
        double value = ticks.first + i * ticks.step;
        if (value > max + ticks.step * 1e-10)
            break;
        ticks.count++;
    }
    return ticks;
}

void pi_view_Forget(PiContext *ctx, int rows, int cols, int index);

/* Plot styles are shared by every chart on a draw context. */
static inline Value *_plot_styleValue(PiContext *ctx, const char *name)
{
    return ctx && IS_MAP(ctx->style) ? _ht_get(AS_MAP(ctx->style)->table, name) : NULL;
}

static inline bool _plot_validateStyle(VM *vm, Value style)
{
    if (IS_NIL(style))
        return true;
    if (!IS_MAP(style))
    {
        vm_error(vm, "style must be a map.");
        return false;
    }
    HT_Iterator it = _ht_iterator(AS_MAP(style)->table);
    while (_ht_next(&it))
    {
        Value v = *(Value *)it.value;
        if (!strcmp(it.key, "font"))
        {
            if (!IS_STRING(v))
            {
                vm_error(vm, "style.font must be a font path string.");
                return false;
            }
        }
        else if (!strcmp(it.key, "font_size"))
        {
            if (!IS_NUM(v) || !isfinite(AS_NUM(v)) || AS_NUM(v) < 1 ||
                AS_NUM(v) > 256 || floor(AS_NUM(v)) != AS_NUM(v))
            {
                vm_error(vm, "style.font_size must be an integer between 1 and 256.");
                return false;
            }
        }
        else if (!strcmp(it.key, "background") || !strcmp(it.key, "plot_background") ||
                 !strcmp(it.key, "grid_color") || !strcmp(it.key, "axis_color")      ||
                 !strcmp(it.key, "text_color"))
        {
            if (!IS_NUM(v) || !isfinite(AS_NUM(v)) || AS_NUM(v) < 0 ||
                AS_NUM(v) > 0xffffff || floor(AS_NUM(v)) != AS_NUM(v))
            {
                vm_errorf(vm, "style.%s must be an RGB integer from 0x000000 to 0xffffff.", it.key);
                return false;
            }
        }
        else
        {
            vm_errorf(vm, "Unknown style option '%s'.", it.key);
            return false;
        }
    }
    return true;
}

static inline int _plot_styleInt(PiContext *ctx, const char *name, int fallback)
{
    Value *v = _plot_styleValue(ctx, name);
    return v ? (int)AS_NUM(*v) : fallback;
}

#define PLOT_FONT_SLOTS 8

/* Returns a cached font, so fonts are not reopened on every draw.
   The cache owns the font: callers must NOT close it. */
static inline TTF_Font *_plot_styleFont(VM *vm, PiContext *ctx, int size)
{
    static struct
    {
        TTF_Font *font;
        PiContext *ctx;
        PiMap *style;
        uint64_t version, used;
        int size;
    } slots[PLOT_FONT_SLOTS];
    static uint64_t clock;

    PiMap *style = ctx && IS_MAP(ctx->style) ? AS_MAP(ctx->style) : NULL;
    uint64_t version = style ? style->table->version : 0;
    size = _plot_styleInt(ctx, "font_size", size);

    int oldest = 0;
    for (int i = 0; i < PLOT_FONT_SLOTS; i++)
    {
        if (slots[i].font && slots[i].ctx == ctx && slots[i].style == style &&
            slots[i].version == version && slots[i].size == size)
        {
            slots[i].used = ++clock;
            return slots[i].font;
        }
        if (slots[i].used < slots[oldest].used)
            oldest = i;
    }

    Value *path = _plot_styleValue(ctx, "font");
    TTF_Font *font = path ? TTF_OpenFont(AS_CSTRING(*path), size) : pi_openDefaultFont(size);
    if (!font)
    {
        if (path)
            vm_errorf(vm, "Could not open style font '%s': %s", AS_CSTRING(*path), TTF_GetError());
        return NULL;
    }

    /* Replace the least recently used font, never one just handed out. */
    if (slots[oldest].font)
        TTF_CloseFont(slots[oldest].font);
    slots[oldest].font = font;
    slots[oldest].ctx = ctx;
    slots[oldest].style = style;
    slots[oldest].version = version;
    slots[oldest].size = size;
    slots[oldest].used = ++clock;
    return font;
}

typedef struct
{
    SDL_Renderer *r;
    PiChart *chart;
    int W, H, margin, ymargin;
    int col; /* palette colour for this series */
} DrawContext;

Value pt_chart(VM *vm, int argc, Value *argv);

Value pt_func(VM *vm, int argc, Value *argv);
// returning Chart object
Value pt_scatter(VM *vm, int argc, Value *argv);
Value pt_bar(VM *vm, int argc, Value *argv);
Value pt_line(VM *vm, int argc, Value *argv);
Value pt_hist(VM *vm, int argc, Value *argv);
Value pt_step(VM *vm, int argc, Value *argv);
Value pt_imshow(VM *vm, int argc, Value *argv);
Value pt_heatmap(VM *vm, int argc, Value *argv);
Value pt_contour(VM *vm, int argc, Value *argv);
Value pt_quiver(VM *vm, int argc, Value *argv);
Value pt_streamplot(VM *vm, int argc, Value *argv);

// Chart functions
Value pt_show(VM *vm, int argc, Value *argv);
Value pt_title(VM *vm, int argc, Value *argv);
Value pt_xlabel(VM *vm, int argc, Value *argv);
Value pt_ylabel(VM *vm, int argc, Value *argv);
Value pt_tick(VM *vm, int argc, Value *argv);
Value pt_grid(VM *vm, int argc, Value *argv);
Value pt_axes(VM *vm, int argc, Value *argv);
Value pt_legend(VM *vm, int argc, Value *argv);
Value pt_subplot(VM *vm, int argc, Value *argv);

/* ---- Interactive view (defined in pi_plot.c) ----
   State is kept per subplot cell, so it survives charts being recreated. */
#define PLOT_STATUS_H 18

typedef struct
{
    PiContext *ctx;
    int rows, cols, index;
    double zoom, pan_x, pan_y;
    double home_az, home_el;
    int has_home;
    SDL_Rect cell, plot; /* canvas coordinates, set on each draw */
} PiView;

PiView *pi_view_Cell(PiContext *ctx, int rows, int cols, int index);
void pi_view_Scroll(PiContext *ctx, int x, int y, double steps);
/* Handles Ctrl+drag, Ctrl+O and the cursor. Returns a change counter. */
unsigned pi_view_Update(PiContext *ctx);
void pi_view_Status(SDL_Renderer *r, int y, const char *text);
void pi_plot_Redraw(PiChart *chart);
void pt3d_Remember(PiContext *ctx, Value chart);

#define PLOT_OPTS_TAG "\x01opts"
#define PLOT_COLORBAR_SPACE 64

enum
{
    OPT_COLOR,
    OPT_HIGH_COLOR,
    OPT_WIDTH,
    OPT_SIZE,
    OPT_ALPHA,
    OPT_VMIN,
    OPT_VMAX,
    OPT_SCALE,
    OPT_MARKER,
    OPT_CMAP,
    OPT_COLORBAR,
    OPT_BINS,
    OPT_LEVELS,
    OPT_COUNT
};

/* NAN means "not given". */
typedef struct
{
    double v[OPT_COUNT];
    char label[64];
    int given;
} PlotOpts;

/* Copies everything out of the keyword map, so it is safe to call back into
   Pilang (func sampling) afterwards. */
static inline PlotOpts _read_opts(VM *vm, const char *func, const char *allowed)
{
    static const char *names[OPT_COUNT] = {
        "color", "high_color", "width", "size", "alpha", "vmin", "vmax",
        "scale", "marker", "cmap", "colorbar", "bins", "levels"};
    static const char *cmaps[] = {"viridis", "plasma", "inferno", "magma", "gray", "jet"};

    PlotOpts o;
    o.label[0] = '\0';
    o.given = 0;
    for (int i = 0; i < OPT_COUNT; i++)
        o.v[i] = NAN;

    _kw_check(vm, func, allowed);
    if (!_kw_map(vm))
        return o;
    o.given = 1;

    for (int i = 0; i < OPT_COUNT; i++)
    {
        if (i == OPT_MARKER)
        {
            const char *m = _kw_string(vm, names[i]);
            if (m)
            {
                if (strlen(m) != 1 || !strchr("osx", m[0]))
                    vm_error(vm, "marker must be \"o\", \"s\" or \"x\".");
                o.v[i] = m[0];
            }
        }
        else if (i == OPT_CMAP)
        {
            const char *c = _kw_string(vm, names[i]);
            if (c)
            {
                for (int k = 0; k < (int)(sizeof(cmaps) / sizeof(cmaps[0])); k++)
                    if (!strcmp(c, cmaps[k]))
                        o.v[i] = k;
                if (isnan(o.v[i]))
                    vm_error(vm, "cmap must be viridis, plasma, inferno, magma, gray or jet.");
            }
        }
        else
            _kw_number(vm, names[i], &o.v[i]);
    }

    const char *label = _kw_string(vm, "label");
    if (label)
        snprintf(o.label, sizeof(o.label), "%s", label);
    return o;
}

static inline double _opt(const PlotOpts *o, int key, double fallback)
{
    return isnan(o->v[key]) ? fallback : o->v[key];
}

/* Stores the options as one trailing list item of a series. */
static inline void _opts_append(VM *vm, List *tail, const PlotOpts *o)
{
    if (!o->given)
        return;

    List *parts = list_create(VALUE_SIZE);
    Value tag = NEW_OBJ(add_obj(vm, new_pistring(strdup(PLOT_OPTS_TAG))));
    _list_add(parts, &tag);
    for (int i = 0; i < OPT_COUNT; i++)
    {
        Value n = NEW_NUM(o->v[i]);
        _list_add(parts, &n);
    }
    Value label = NEW_OBJ(add_obj(vm, new_pistring(strdup(o->label))));
    _list_add(parts, &label);

    Value packed = NEW_OBJ(add_obj(vm, new_list(parts)));
    _list_add(tail, &packed);
}

static inline PlotOpts _opts_of(List *items)
{
    PlotOpts o;
    o.label[0] = '\0';
    o.given = 0;
    for (int i = 0; i < OPT_COUNT; i++)
        o.v[i] = NAN;

    int n = LIST_SIZE(items);
    if (n < 2)
        return o;
    Value *last = (Value *)_list_getAt(items, n - 1);
    if (!IS_LIST(*last))
        return o;
    List *parts = AS_LIST(*last)->items;
    if (LIST_SIZE(parts) != OPT_COUNT + 2)
        return o;
    Value *tag = (Value *)_list_getAt(parts, 0);
    if (!IS_STRING(*tag) || strcmp(AS_CSTRING(*tag), PLOT_OPTS_TAG))
        return o;

    o.given = 1;
    for (int i = 0; i < OPT_COUNT; i++)
        o.v[i] = AS_NUM(*(Value *)_list_getAt(parts, i + 1));
    snprintf(o.label, sizeof(o.label), "%s",
             AS_CSTRING(*(Value *)_list_getAt(parts, OPT_COUNT + 1)));
    return o;
}

static inline void _cmap_rgb(int cmap, double t, Uint8 *R, Uint8 *G, Uint8 *B)
{
    static const int stops[6][5] = {
        {0x440154, 0x3b528b, 0x21918c, 0x5ec962, 0xfde725}, /* viridis */
        {0x0d0887, 0x7e03a8, 0xcc4778, 0xf89540, 0xf0f921}, /* plasma  */
        {0x000004, 0x57106e, 0xbc3754, 0xf98e09, 0xfcffa4}, /* inferno */
        {0x000004, 0x51127c, 0xb73779, 0xfc8961, 0xfcfdbf}, /* magma   */
        {0x111111, 0x4d4d4d, 0x888888, 0xc3c3c3, 0xfafafa}, /* gray    */
        {0x000080, 0x0080ff, 0x80ff80, 0xff8000, 0x800000}, /* jet     */
    };
    if (!(t > 0.0))
        t = 0.0;
    if (t > 1.0)
        t = 1.0;
    if (cmap < 0 || cmap >= (int)(sizeof(stops) / sizeof(stops[0])))
        cmap = 0;

    double s = t * 4.0;
    int i = s >= 3.0 ? 3 : (int)s;
    double f = s - i;
    int a = stops[cmap][i], b = stops[cmap][i + 1];

    *R = (Uint8)(((a >> 16) & 255) * (1 - f) + ((b >> 16) & 255) * f);
    *G = (Uint8)(((a >> 8) & 255) * (1 - f) + ((b >> 8) & 255) * f);
    *B = (Uint8)((a & 255) * (1 - f) + (b & 255) * f);
}

static inline void _bar_text(SDL_Renderer *r, TTF_Font *font, const char *text,
                             int x, int y, int center_x, int max_right, int color)
{
    SDL_Color c = {(color >> 16) & 255, (color >> 8) & 255, color & 255, 255};
    SDL_Surface *s = TTF_RenderUTF8_Blended(font, text, c);
    if (!s)
        return;
    SDL_Texture *t = SDL_CreateTextureFromSurface(r, s);
    if (t)
    {
        SDL_Rect dst = {center_x ? x - s->w / 2 : x, y - s->h / 2, s->w, s->h};
        if (dst.x + dst.w > max_right)
            dst.x = max_right - dst.w;
        SDL_RenderCopy(r, t, NULL, &dst);
        SDL_DestroyTexture(t);
    }
    SDL_FreeSurface(s);
}

/* Slim rectangular gradient with black border and equally spaced ticks.
   `low`/`high` >= 0 select a two color blend instead of the colormap. */
static inline void _plot_colorbar(SDL_Renderer *r, PiContext *ctx, int x, int y, int height,
                                  double zmin, double zmax, int cmap,
                                  int low, int high, const char *label, int max_right)
{
    const int w = 8;
    const int tick_length = 4;
    const int tick_gap = 3;
    const int intervals = height < 120 ? 3 : 5;

    if (height < 16 || !(zmax > zmin))
        return;

    /* Interpolate the existing color stops using one geometry submission. */
    SDL_Vertex vertices[10];
    int order[24];
    int custom = low >= 0 && high >= 0;
    int segments = custom ? 1 : 4;
    for (int i = 0; i <= segments; i++)
    {
        Uint8 R, G, B;
        if (custom)
        {
            int c = i == 0 ? high : low;
            R = (c >> 16) & 255;
            G = (c >> 8) & 255;
            B = c & 255;
        }
        else
            _cmap_rgb(cmap, 1.0 - (double)i / segments, &R, &G, &B);
        float py = y + (float)i * height / segments;
        SDL_Color c = {R, G, B, 255};
        vertices[2 * i] = (SDL_Vertex){{x, py}, c, {0, 0}};
        vertices[2 * i + 1] = (SDL_Vertex){{x + w, py}, c, {0, 0}};
    }
    for (int i = 0; i < segments; i++)
    {
        int v = 2 * i, k = 6 * i;
        order[k] = v;
        order[k + 1] = v + 1;
        order[k + 2] = v + 2;
        order[k + 3] = v + 1;
        order[k + 4] = v + 3;
        order[k + 5] = v + 2;
    }
    if (SDL_RenderGeometry(r, NULL, vertices, 2 * (segments + 1),
                           order, 6 * segments) != 0)
    {
        /* Draw gradient. */
        for (int i = 0; i < height; i++)
        {
            double t = 1.0 - (double)i / (height - 1);
            Uint8 R, G, B;

            if (low >= 0 && high >= 0)
            {
                R = (Uint8)(((low >> 16) & 255) * (1 - t) + ((high >> 16) & 255) * t);
                G = (Uint8)(((low >> 8) & 255) * (1 - t) + ((high >> 8) & 255) * t);
                B = (Uint8)((low & 255) * (1 - t) + (high & 255) * t);
            }
            else
                _cmap_rgb(cmap, t, &R, &G, &B);

            SDL_SetRenderDrawColor(r, R, G, B, 255);
            SDL_RenderDrawLine(r, x, y + i, x + w - 1, y + i);
        }
    }

    /* Draw black border. */
    int axis_color = _plot_styleInt(ctx, "axis_color", 0x000000);
    int text_color = _plot_styleInt(ctx, "text_color", 0x6b7280);
    SDL_SetRenderDrawColor(r, (axis_color >> 16) & 255, (axis_color >> 8) & 255, axis_color & 255, 255);
    SDL_Rect border = {x - 1, y - 1, w + 2, height + 2};
    SDL_RenderDrawRect(r, &border);

    TTF_Font *font = _plot_styleFont(ctx->vm, ctx, 10);

    /* Draw equally spaced ticks, including both endpoints. */
    for (int i = 0; i <= intervals; i++)
    {
        double t = (double)i / intervals;
        double value = zmax * (1.0 - t) + zmin * t;

        int ty = y - 1 + (int)lrint(t * (height + 1));

        SDL_SetRenderDrawColor(r, (axis_color >> 16) & 255, (axis_color >> 8) & 255, axis_color & 255, 255);
        SDL_RenderDrawLine(r, x + w, ty, x + w + tick_length, ty);

        if (font)
        {
            char text[32];
            snprintf(text, sizeof(text), "%.4g", value);
            _bar_text(r, font, text, x + w + tick_length + tick_gap,
                      ty, 0, max_right, text_color);
        }
    }

    if (font)
    {
        if (label && label[0])
            _bar_text(r, font, label, x + w / 2, y - 12, 1, max_right, text_color);
    }
}

#endif // PI_PLOT_H
