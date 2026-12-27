#include "pi_plot.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <float.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include "pi_font.h"

#include "../common.h"
#include "../pi_func.h"

#include "pi_builtin.h"
#include "pi_kwargs.h"

static TTF_Font *_get_openFont(VM *vm, PiContext *ctx, int size)
{
    static int ttf_ready;
    if (!ttf_ready)
    {
        if (TTF_Init() == 0)
            ttf_ready = 1;
        else
            return NULL;
    }
    return _plot_styleFont(vm, ctx, size);
}

/* SDL can build one vertex per pixel of a line, even off screen, and never
   shrinks that buffer. So lines are clipped before SDL sees them. */
static void _clipped_line(SDL_Renderer *r, int x0, int y0, int x1, int y1)
{
    SDL_Rect view;
    SDL_RenderGetViewport(r, &view);
    SDL_Rect area = {-2, -2, view.w + 4, view.h + 4};
    if (SDL_IntersectRectAndLine(&area, &x0, &y0, &x1, &y1))
        SDL_RenderDrawLine(r, x0, y0, x1, y1);
}

static void _set_drawColor(SDL_Renderer *r, int rgb, Uint8 a);

#define PI_VIEW_SLOTS 32
static PiView views[PI_VIEW_SLOTS];
static unsigned view_changes = 1;
static SDL_Rect g_frame; /* visible plot area of the chart being drawn */

void pi_view_Forget(PiContext *ctx, int rows, int cols, int index)
{
    for (int i = 0; i < PI_VIEW_SLOTS; i++)
        if (views[i].ctx == ctx && views[i].rows == rows && views[i].cols == cols && views[i].index == index)
            views[i].ctx = NULL;
}

PiView *pi_view_Cell(PiContext *ctx, int rows, int cols, int index)
{
    static int next;
    PiView *found = NULL, *empty = NULL;
    for (int i = 0; i < PI_VIEW_SLOTS; i++)
    {
        PiView *v = &views[i];
        if (v->ctx == ctx && v->rows == rows && v->cols == cols && v->index == index)
            found = v;
        else if (!v->ctx && !empty)
            empty = v;
    }
    if (found)
        return found;
    PiView *v = empty ? empty : &views[next++ % PI_VIEW_SLOTS];
    memset(v, 0, sizeof(*v));
    v->ctx = ctx;
    v->rows = rows;
    v->cols = cols;
    v->index = index;
    v->zoom = 1.0;
    return v;
}

static PiView *_view_at(PiContext *ctx, int x, int y)
{
    SDL_Point p = {x, y};
    for (int i = 0; i < PI_VIEW_SLOTS; i++)
        if (views[i].ctx == ctx && SDL_PointInRect(&p, &views[i].cell))
            return &views[i];
    return NULL;
}

/* Zooms around the mouse position. */
void pi_view_Scroll(PiContext *ctx, int x, int y, double steps)
{
    PiView *v = _view_at(ctx, x, y);
    if (!v || !isfinite(steps) || steps == 0)
        return;
    double zoom = v->zoom * pow(1.15, fmax(-20.0, fmin(20.0, steps)));
    zoom = fmax(0.1, fmin(200.0, zoom));
    double f = zoom / v->zoom;
    double mx = x - (v->plot.x + v->plot.w / 2.0);
    double my = y - (v->plot.y + v->plot.h / 2.0);
    v->pan_x = mx - f * (mx - v->pan_x);
    v->pan_y = my - f * (my - v->pan_y);
    v->zoom = zoom;
    view_changes++;
}

unsigned pi_view_Update(PiContext *ctx)
{
    static PiView *drag = NULL;
    static int last_x, last_y;
    static SDL_Cursor *cross = NULL;
    static int is_cross = 0;

    int x, y;
    Uint32 buttons = SDL_GetMouseState(&x, &y);
    int ctrl = (SDL_GetModState() & KMOD_CTRL) != 0;
    PiView *over = _view_at(ctx, x, y);

    if (ctrl && (buttons & SDL_BUTTON(SDL_BUTTON_LEFT)))
    {
        if (drag && (x != last_x || y != last_y))
        {
            drag->pan_x += x - last_x;
            drag->pan_y += y - last_y;
            view_changes++;
        }
        else if (!drag)
            drag = over;
        last_x = x;
        last_y = y;
    }
    else
        drag = NULL;

    const Uint8 *keys = SDL_GetKeyboardState(NULL);
    if (ctrl && keys[SDL_GetScancodeFromKey(SDLK_o)])
        for (int i = 0; i < PI_VIEW_SLOTS; i++)
        {
            PiView *v = &views[i];
            if (v->ctx != ctx || (v->zoom == 1.0 && !v->pan_x && !v->pan_y && !v->has_home))
                continue;
            v->zoom = 1.0;
            v->pan_x = v->pan_y = 0.0;
            if (v->has_home)
                v->has_home = 2; /* 3D: restore the angles on next draw */
            view_changes++;
        }

    int want = over != NULL;
    if (want != is_cross)
    {
        if (!cross)
            cross = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_CROSSHAIR);
        SDL_SetCursor(want ? cross : SDL_GetDefaultCursor());
        is_cross = want;
    }
    return view_changes;
}

static void _set_drawColor(SDL_Renderer *r, int rgb, Uint8 a)
{
    Uint8 R = (Uint8)((rgb >> 16) & 255);
    Uint8 G = (Uint8)((rgb >> 8) & 255);
    Uint8 B = (Uint8)(rgb & 255);
    SDL_SetRenderDrawColor(r, R, G, B, a);
}

static int _palette_color(int series_index)
{
    static int pal[] = {
        0x2e86ab,
        0xa23b72,
        0xf18f01,
        0xc73e1d,
        0x6a994e,
        0xbc4749,
        0x7209b7,
        0x4cc9f0,
    };
    return pal[series_index % (int)(sizeof(pal) / sizeof(pal[0]))];
}

static const int plot_left_margin = 100;
static const int plot_margin = 80;

static int _clamp_int(int value, int lo, int hi)
{
    if (value < lo)
        return lo;
    if (value > hi)
        return hi;
    return value;
}

/* The renderer stores line data as lists; accept 1D tensors at the API edge. */
static Value _plot_numericList(VM *vm, Value value)
{
    if (IS_LIST(value))
        return value;
    if (!IS_TENSOR(value) || AS_TENSOR(value)->ndim != 1)
        return NEW_NIL();

    PiTensor *tensor = AS_TENSOR(value);
    List *items = list_create(VALUE_SIZE);
    for (int i = 0; i < tensor->size; i++)
    {
        Value item = NEW_NUM(tensor_getFlat(tensor, i));
        _list_add(items, &item);
    }
    return NEW_OBJ(add_obj(vm, new_list(items)));
}

static Value _plot_lineValues(VM *vm, Value value)
{
    if (IS_TENSOR(value) && AS_TENSOR(value)->ndim == 1)
    {
        PiTensor *tensor = AS_TENSOR(value);
        for (int i = 0; i < tensor->size; i++)
            if (!isfinite(tensor_getFlat(tensor, i)))
            {
                vm_error(vm, "plot data must contain finite numbers or scalar tensors");
                return NIL_VAL;
            }
        return _plot_numericList(vm, value);
    }
    if (!IS_LIST(value))
    {
        vm_error(vm, "plot data must be a list or 1D tensor");
        return NIL_VAL;
    }
    List *source = AS_LIST(value)->items;
    List *items = list_create(VALUE_SIZE);
    for (int i = 0; i < LIST_SIZE(source); i++)
    {
        Value item = *(Value *)_list_getAt(source, i);
        if (IS_TENSOR(item) && AS_TENSOR(item)->ndim == 0)
            item = NEW_NUM(tensor_getFlat(AS_TENSOR(item), 0));
        if (!IS_NUM(item) || !isfinite(AS_NUM(item)))
        {
            list_free(items);
            vm_error(vm, "plot data must contain finite numbers or scalar tensors");
            return NIL_VAL;
        }
        _list_add(items, &item);
    }
    return NEW_OBJ(add_obj(vm, new_list(items)));
}

static double _list_min(List *lst)
{
    double m = INFINITY;
    int n = LIST_SIZE(lst);
    for (int i = 0; i < n; i++)
    {
        double v = AS_NUM(*(Value *)_list_getAt(lst, i));
        if (v < m)
            m = v;
    }
    return m;
}

static double _list_max(List *lst)
{
    double m = -INFINITY;
    int n = LIST_SIZE(lst);
    for (int i = 0; i < n; i++)
    {
        double v = AS_NUM(*(Value *)_list_getAt(lst, i));
        if (v > m)
            m = v;
    }
    return m;
}

static void _map_xy(PiChart *chart, double x, double y, int W, int H, int xmargin, int ymargin, int *px, int *py)
{
    double x0 = chart->xmin, x1 = chart->xmax, y0 = chart->ymin, y1 = chart->ymax;
    if (x1 <= x0)
        x1 = x0 + 1e-9;
    if (y1 <= y0)
        y1 = y0 + 1e-9;
    *px = xmargin + (int)((x - x0) / (x1 - x0) * (W - xmargin - ymargin));
    *py = H - ymargin - (int)((y - y0) / (y1 - y0) * (H - 2 * ymargin));
}

static Value _make_kindSeries(VM *vm, PiChart *chart, const char *kind, List *tail)
{
    List *parts = list_create(VALUE_SIZE);
    Value vk = NEW_OBJ(add_obj(vm, new_pistring(strdup(kind))));
    _list_add(parts, &vk);
    int n = LIST_SIZE(tail);
    for (int i = 0; i < n; i++)
    {
        Value *c = (Value *)_list_getAt(tail, i);
        _list_add(parts, c);
    }

    // wrap in a list and add to chart->series
    Object *lo = new_list(parts);
    add_obj(vm, lo);
    Value v = NEW_OBJ(lo);
    _list_add(chart->series, &v);

    list_free(tail);
    return NEW_OBJ((Object *)chart);
}

enum TextFlags
{
    TEXT_NONE = 0,
    TEXT_CENTER_X = 1 << 0,
    TEXT_CENTER_Y = 1 << 1,
    TEXT_BOLD = 1 << 2,
    TEXT_VERTICAL = 1 << 3
};

static void _draw_text(SDL_Renderer *r, TTF_Font *font, const char *text,
                       int x, int y, int rgb, int flags)
{
    if (!font || !text || !text[0])
        return;

    int old_style = TTF_GetFontStyle(font);

    if (flags & TEXT_BOLD)
        TTF_SetFontStyle(font, old_style | TTF_STYLE_BOLD);

    SDL_Color fg = {
        (Uint8)((rgb >> 16) & 255),
        (Uint8)((rgb >> 8) & 255),
        (Uint8)(rgb & 255),
        255};

    SDL_Surface *surf = TTF_RenderUTF8_Blended(font, text, fg);

    TTF_SetFontStyle(font, old_style);

    if (!surf)
        return;

    SDL_Texture *tex = SDL_CreateTextureFromSurface(r, surf);

    int tw = surf->w, th = surf->h;

    SDL_FreeSurface(surf);

    if (!tex)
        return;

    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(tex, SDL_ScaleModeLinear);

    if (flags & TEXT_VERTICAL)
    {
        int vx = x;
        int vy = y;

        if (flags & TEXT_CENTER_X)
            vx -= th / 2;

        if (flags & TEXT_CENTER_Y)
            vy -= tw / 2;

        SDL_Rect dst = {
            vx + (th - tw) / 2,
            vy + (tw - th) / 2,
            tw,
            th};

        SDL_RenderCopyEx(r, tex, NULL, &dst,
                         -90.0, NULL, SDL_FLIP_NONE);
    }
    else
    {
        SDL_Rect dst = {x, y, tw, th};

        if (flags & TEXT_CENTER_X)
            dst.x -= tw / 2;

        if (flags & TEXT_CENTER_Y)
            dst.y -= th / 2;

        SDL_RenderCopy(r, tex, NULL, &dst);
    }

    SDL_DestroyTexture(tex);
}

/* A white ribbon with black text. It uses its own font and fixed colors, so
   the plot style never changes it. */
void pi_view_Status(SDL_Renderer *r, int y, const char *text)
{
    static TTF_Font *font = NULL;
    if (!font && (TTF_WasInit() || TTF_Init() == 0))
        font = pi_openDefaultFont(11);

    SDL_Rect view;
    SDL_RenderGetViewport(r, &view);
    SDL_Rect ribbon = {0, y, view.w, PLOT_STATUS_H};
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
    _set_drawColor(r, 0xffffff, 255);
    SDL_RenderFillRect(r, &ribbon);
    _set_drawColor(r, 0xc0c0c0, 255);
    _clipped_line(r, 0, y, view.w, y);
    _draw_text(r, font, text, 8, y + PLOT_STATUS_H / 2, 0x000000, TEXT_CENTER_Y);
}

static void _measure_text(TTF_Font *font, const char *text, int flags, int *w, int *h)
{
    if (w)
        *w = 0;
    if (h)
        *h = 0;
    if (!font || !text)
        return;

    int old_style = TTF_GetFontStyle(font);
    if (flags & TEXT_BOLD)
        TTF_SetFontStyle(font, old_style | TTF_STYLE_BOLD);

    TTF_SizeUTF8(font, text, w, h);
    TTF_SetFontStyle(font, old_style);
}

static void _chart_computeBounds(PiChart *c)
{
    if (c->has_bounds)
        return;

    double xmin = INFINITY, xmax = -INFINITY, ymin = INFINITY, ymax = -INFINITY;
    int ns = LIST_SIZE(c->series);

    for (int si = 0; si < ns; si++)
    {
        Value *series_val = (Value *)_list_getAt(c->series, si);
        if (!series_val || !IS_LIST(*series_val))
            continue;
        PiList *sl = AS_LIST(*series_val);
        List *items = sl->items;
        if (LIST_SIZE(items) < 1)
            continue;
        Value *k0 = (Value *)_list_getAt(items, 0);
        if (!k0 || !IS_STRING(*k0))
            continue;
        const char *kind = AS_CSTRING(*k0);

        if (!strcmp(kind, "scatter") || !strcmp(kind, "line") || !strcmp(kind, "step"))
        {
            if (LIST_SIZE(items) < 3)
                continue;
            PiList *xl = AS_LIST(*(Value *)_list_getAt(items, 1));
            PiList *yl = AS_LIST(*(Value *)_list_getAt(items, 2));
            int n = LIST_SIZE(xl->items);
            if (n != LIST_SIZE(yl->items))
                continue;
            for (int i = 0; i < n; i++)
            {
                Value *vx = (Value *)_list_getAt(xl->items, i);
                Value *vy = (Value *)_list_getAt(yl->items, i);
                if (!IS_NUM(*vx) || !IS_NUM(*vy))
                    continue;
                double x = AS_NUM(*vx), y = AS_NUM(*vy);
                if (x < xmin)
                    xmin = x;
                if (x > xmax)
                    xmax = x;
                if (y < ymin)
                    ymin = y;
                if (y > ymax)
                    ymax = y;
            }
        }
        else if (!strcmp(kind, "bar"))
        {
            if (LIST_SIZE(items) < 3)
                continue;
            PiList *yl = AS_LIST(*(Value *)_list_getAt(items, 2));
            int n = LIST_SIZE(yl->items);
            if (n == 0)
                continue;
            xmin = fmin(xmin, 0.0);
            xmax = fmax(xmax, (double)(n - 1));
            ymin = fmin(ymin, 0.0);
            for (int i = 0; i < n; i++)
            {
                Value *vy = (Value *)_list_getAt(yl->items, i);
                if (!IS_NUM(*vy))
                    continue;
                double y = AS_NUM(*vy);
                ymin = fmin(ymin, y);
                ymax = fmax(ymax, y);
            }
        }
        else if (!strcmp(kind, "hist"))
        {
            if (LIST_SIZE(items) < 2)
                continue;
            PiList *dl = AS_LIST(*(Value *)_list_getAt(items, 1));
            int bins = 10;
            if (LIST_SIZE(items) > 2)
            {
                Value *vb = (Value *)_list_getAt(items, 2);
                if (IS_NUM(*vb))
                    bins = (int)AS_NUM(*vb);
            }
            PlotOpts o = _opts_of(items);
            bins = (int)_opt(&o, OPT_BINS, bins);
            if (bins < 1)
                bins = 1;
            int nd = LIST_SIZE(dl->items);
            if (nd < 1)
                continue;
            double lo = _list_min(dl->items);
            double hi = _list_max(dl->items);
            if (hi <= lo)
                hi = lo + 1e-9;
            double *counts = (double *)calloc((size_t)bins, sizeof(double));
            if (!counts)
                continue;
            for (int i = 0; i < nd; i++)
            {
                Value *v = (Value *)_list_getAt(dl->items, i);
                if (!IS_NUM(*v))
                    continue;
                double x = AS_NUM(*v);
                int b = (int)((x - lo) / (hi - lo) * bins);
                if (b < 0)
                    b = 0;
                if (b >= bins)
                    b = bins - 1;
                counts[b] += 1.0;
            }
            double cmax = 1.0;
            for (int b = 0; b < bins; b++)
                if (counts[b] > cmax)
                    cmax = counts[b];
            free(counts);
            xmin = fmin(xmin, lo);
            xmax = fmax(xmax, hi);
            ymin = fmin(ymin, 0.0);
            ymax = fmax(ymax, cmax);
        }
        else if (!strcmp(kind, "quiver") || !strcmp(kind, "streamplot"))
        {
            if (LIST_SIZE(items) >= 5 && IS_LIST(*(Value *)_list_getAt(items, 1)))
            {
                PiList *xl = AS_LIST(*(Value *)_list_getAt(items, 1));
                PiList *yl = AS_LIST(*(Value *)_list_getAt(items, 2));
                int n = LIST_SIZE(xl->items);
                if (LIST_SIZE(yl->items) < n)
                    n = LIST_SIZE(yl->items);
                for (int i = 0; i < n; i++)
                {
                    Value *vx = (Value *)_list_getAt(xl->items, i);
                    Value *vy = (Value *)_list_getAt(yl->items, i);
                    if (!IS_NUM(*vx) || !IS_NUM(*vy))
                        continue;
                    double x = AS_NUM(*vx), y = AS_NUM(*vy);
                    xmin = fmin(xmin, x);
                    xmax = fmax(xmax, x);
                    ymin = fmin(ymin, y);
                    ymax = fmax(ymax, y);
                }
            }
            else if (LIST_SIZE(items) >= 3 &&
                     IS_TENSOR(*(Value *)_list_getAt(items, 1)) &&
                     IS_TENSOR(*(Value *)_list_getAt(items, 2)))
            {
                PiTensor *U = AS_TENSOR(*(Value *)_list_getAt(items, 1));
                PiTensor *V = AS_TENSOR(*(Value *)_list_getAt(items, 2));
                int rows = TENSOR_ROWS(U) < TENSOR_ROWS(V) ? TENSOR_ROWS(U) : TENSOR_ROWS(V);
                int cols = TENSOR_COLS(U) < TENSOR_COLS(V) ? TENSOR_COLS(U) : TENSOR_COLS(V);
                xmin = fmin(xmin, 0.0);
                xmax = fmax(xmax, cols > 1 ? (double)(cols - 1) : 1.0);
                ymin = fmin(ymin, 0.0);
                ymax = fmax(ymax, rows > 1 ? (double)(rows - 1) : 1.0);
            }
        }
        else if (!strcmp(kind, "heatmap") || !strcmp(kind, "contour"))
        {
            if (LIST_SIZE(items) < 2)
                continue;
            Value *mv = (Value *)_list_getAt(items, 1);
            if (!IS_TENSOR(*mv) || AS_TENSOR(*mv)->ndim != 2)
                continue;
            PiTensor *M = AS_TENSOR(*mv);
            xmin = 0;
            xmax = TENSOR_COLS(M) > 0 ? TENSOR_COLS(M) : 1;
            ymin = 0;
            ymax = TENSOR_ROWS(M) > 0 ? TENSOR_ROWS(M) : 1;
        }
        else if (!strcmp(kind, "imshow"))
        {
            if (LIST_SIZE(items) < 2)
                continue;
            Value *mv = (Value *)_list_getAt(items, 1);
            if (IS_TENSOR(*mv))
            {
                PiTensor *M = AS_TENSOR(*mv);
                if (M->ndim == 2)
                {
                    xmin = 0;
                    xmax = TENSOR_COLS(M) > 0 ? TENSOR_COLS(M) : 1;
                    ymin = 0;
                    ymax = TENSOR_ROWS(M) > 0 ? TENSOR_ROWS(M) : 1;
                }
                else if (M->ndim == 3 && M->shape[2] >= 1 && M->shape[2] <= 4)
                {
                    xmin = 0;
                    xmax = M->shape[1] > 0 ? M->shape[1] : 1;
                    ymin = 0;
                    ymax = M->shape[0] > 0 ? M->shape[0] : 1;
                }
            }
            else if (IS_IMAGE(*mv))
            {
                ObjImage *img = AS_IMAGE(*mv);
                xmin = 0;
                xmax = img->surface && img->surface->w > 0 ? img->surface->w : 1;
                ymin = 0;
                ymax = img->surface && img->surface->h > 0 ? img->surface->h : 1;
            }
        }
    }

    if (xmin <= xmax && ymin <= ymax && isfinite(xmin) && isfinite(xmax) && isfinite(ymin) && isfinite(ymax))
    {
        double dx = (xmax - xmin) * 0.05 + 1e-9;
        double dy = (ymax - ymin) * 0.05 + 1e-9;
        c->xmin = xmin - dx;
        c->xmax = xmax + dx;
        c->ymin = ymin - dy;
        c->ymax = ymax + dy;
    }
    else
    {
        c->xmin = 0;
        c->xmax = 1;
        c->ymin = 0;
        c->ymax = 1;
    }
}

static void _format_axisLabel(char *buffer, size_t size, double value, double step)
{
    if (value == 0.0 || fabs(value) < fabs(step) * 1e-8)
    {
        snprintf(buffer, size, "0");
        return;
    }

    int precision = 4;
    if (step != 0.0 && isfinite(step) && isfinite(value) && value != 0.0)
        precision = _clamp_int((int)ceil(log10(fabs(value)) - log10(fabs(step))) + 2, 4, 15);
    snprintf(buffer, size, "%.*g", precision, value);
}

static int _adaptive_tickCount(int plot_span)
{
    if (plot_span < 110)
        return 2;
    if (plot_span < 180)
        return 3;
    if (plot_span < 260)
        return 4;
    return 6;
}

static void _draw_axisTicks(SDL_Renderer *r, PiChart *chart, TTF_Font *font, int W, int H, int xmargin, int ymargin)
{
    if (!font)
        return;

    _set_drawColor(r, _plot_styleInt(chart->ctx, "axis_color", 0x000000), 255);

    AxisTicks x_ticks = pi_plot_AxisTicks(chart->xmin, chart->xmax, _adaptive_tickCount(W - xmargin - ymargin));
    AxisTicks y_ticks = pi_plot_AxisTicks(chart->ymin, chart->ymax, _adaptive_tickCount(H - 2 * ymargin));
    int label_gap = ymargin < 56 ? 5 : 8;
    int y_label_gap = xmargin < 70 ? 8 : 16;

    for (int i = 0; i < x_ticks.count; i++)
    {
        double x_val = x_ticks.first + i * x_ticks.step;
        int px, py0, py1;
        _map_xy(chart, x_val, chart->ymin, W, H, xmargin, ymargin, &px, &py0);
        _map_xy(chart, x_val, chart->ymin - (chart->ymax - chart->ymin) * 0.02, W, H, xmargin, ymargin, &px, &py1);
        _clipped_line(r, px, py0, px, py0 + 4);

        char label[32];
        _format_axisLabel(label, sizeof(label), x_val, x_ticks.step);
        int tw, th;
        _measure_text(font, label, TEXT_BOLD, &tw, &th);
        int lx = _clamp_int(px - tw / 2, 0, W - tw);
        _draw_text(r, font, label, lx, py0 + label_gap, _plot_styleInt(chart->ctx, "text_color", 0x555555), TEXT_BOLD);
    }

    for (int i = 0; i < y_ticks.count; i++)
    {
        double y_val = y_ticks.first + i * y_ticks.step;
        int px0, py, px1;
        _map_xy(chart, chart->xmin, y_val, W, H, xmargin, ymargin, &px0, &py);
        _map_xy(chart, chart->xmin - (chart->xmax - chart->xmin) * 0.02, y_val, W, H, xmargin, ymargin, &px1, &py);
        _clipped_line(r, px0 - 4, py, px0, py);

        char label[32];
        _format_axisLabel(label, sizeof(label), y_val, y_ticks.step);
        int tw, th;
        _measure_text(font, label, TEXT_BOLD, &tw, &th);
        _draw_text(r, font, label, px0 - tw - y_label_gap, py, _plot_styleInt(chart->ctx, "text_color", 0x555555), TEXT_CENTER_Y | TEXT_BOLD);
    }
}

static void _draw_filledBorderedCircle(SDL_Renderer *r,
                                       int cx, int cy,
                                       int radius,
                                       int fill_color,
                                       Uint8 fill_alpha,
                                       int border_color)
{
    // ------------------------
    // FILLED CIRCLE (SPAN FILL)
    // ------------------------
    _set_drawColor(r, fill_color, fill_alpha);

    int x = 0;
    int y = radius;
    int d = 1 - radius;

    while (x <= y)
    {
        // draw horizontal spans instead of relying on sqrt()
        _clipped_line(r, cx - x, cy + y, cx + x, cy + y);
        _clipped_line(r, cx - x, cy - y, cx + x, cy - y);
        _clipped_line(r, cx - y, cy + x, cx + y, cy + x);
        _clipped_line(r, cx - y, cy - x, cx + y, cy - x);

        x++;

        if (d < 0)
        {
            d += 2 * x + 1;
        }
        else
        {
            y--;
            d += 2 * (x - y) + 1;
        }
    }

    // ------------------------
    // BORDER (MIDPOINT CIRCLE)
    // ------------------------
    _set_drawColor(r, border_color, 255);

    x = 0;
    y = radius;
    d = 1 - radius;

    while (x <= y)
    {
        SDL_RenderDrawPoint(r, cx + x, cy + y);
        SDL_RenderDrawPoint(r, cx - x, cy + y);
        SDL_RenderDrawPoint(r, cx + x, cy - y);
        SDL_RenderDrawPoint(r, cx - x, cy - y);
        SDL_RenderDrawPoint(r, cx + y, cy + x);
        SDL_RenderDrawPoint(r, cx - y, cy + x);
        SDL_RenderDrawPoint(r, cx + y, cy - x);
        SDL_RenderDrawPoint(r, cx - y, cy - x);

        if (d < 0)
        {
            d += 2 * x + 3;
        }
        else
        {
            d += 2 * (x - y) + 5;
            y--;
        }

        x++;
    }
}

Value pt_chart(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 1);
    if (argc < 1 || !IS_CONTEXT(argv[0]))
        return NIL_VAL;
    PiContext *ctx = AS_CONTEXT(argv[0]);
    _kw_check(vm, "chart", " title xlabel ylabel grid axes ticks ");
    PiChart *chart = (PiChart *)new_chart(ctx);
    Value result = NEW_OBJ(add_obj(vm, (Object *)chart));
    _kw_setText(vm, "title", &chart->title);
    _kw_setText(vm, "xlabel", &chart->xlabel);
    _kw_setText(vm, "ylabel", &chart->ylabel);
    double flag;
    if (_kw_number(vm, "grid", &flag))
        chart->show_grid = flag != 0.0;
    if (_kw_number(vm, "axes", &flag))
        chart->show_axes = flag != 0.0;
    if (_kw_number(vm, "ticks", &flag))
        chart->show_ticks = flag != 0.0;
    return result;
}

Value pt_func(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 1);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "func() takes a chart as first argument");
        return NIL_VAL;
    }
    if (argc < 3 || !IS_FUN(argv[2]))
        return NIL_VAL;
    Value x_values = _plot_numericList(vm, argv[1]);
    if (IS_NIL(x_values))
        return NIL_VAL;
    PiChart *chart = AS_CHART(argv[0]);

    PiList *x_list = AS_LIST(x_values);
    int num_points = LIST_SIZE(x_list->items);

    if (num_points < 1)
        return NIL_VAL;

    PlotOpts o = _read_opts(vm, "func", " color width alpha ");
    List *y_list = list_create(VALUE_SIZE);

    for (int i = 0; i < num_points; i++)
    {
        Value *vx = (Value *)_list_getAt(x_list->items, i);
        if (!IS_NUM(*vx))
            continue;

        double x = AS_NUM(*vx);
        Value args[1] = {NEW_NUM(x)};
        Value result = call_func(vm, AS_FUN(argv[2]), 1, args, NEW_NIL());

        result = _plain_scalar(result);
        if (IS_NUM(result))
        {
            _list_add(y_list, &result);
        }
        else
        {
            Value nan_val = NEW_NAN();
            _list_add(y_list, &nan_val);
        }
    }

    Object *y_obj = new_list(y_list);
    add_obj(vm, y_obj);
    Value vy_list = NEW_OBJ(y_obj);

    List *tail = list_create(VALUE_SIZE);
    _list_add(tail, &x_values);
    _list_add(tail, &vy_list);

    if (argc > 3 && IS_NUM(argv[3]))
    {
        Value vcolor = argv[3];
        _list_add(tail, &vcolor);
    }
    _opts_append(vm, tail, &o);
    return _make_kindSeries(vm, chart, "line", tail);
}

Value pt_scatter(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 0);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "scatter() takes a chart as first argument");
        return NIL_VAL;
    }
    if (argc < 3)
        vm_error(vm, "scatter() requires x and y data");
    Value xs = _plot_lineValues(vm, argv[1]);
    Value ys = _plot_lineValues(vm, argv[2]);
    if (LIST_SIZE(AS_LIST(xs)->items) != LIST_SIZE(AS_LIST(ys)->items))
        vm_error(vm, "scatter() x and y data must have the same length");
    PiChart *chart = AS_CHART(argv[0]);
    PlotOpts o = _read_opts(vm, "scatter", " color marker size alpha ");
    List *tail = list_create(VALUE_SIZE);
    _list_add(tail, &xs);
    _list_add(tail, &ys);
    if (argc > 3)
    {
        if (IS_NUM(argv[3]))
        {
            Value vcolor = argv[3];
            _list_add(tail, &vcolor);
        }
        else if (IS_STRING(argv[3]))
        {
            Value vshape = argv[3];
            _list_add(tail, &vshape);
        }
    }
    if (argc > 4 && IS_STRING(argv[4]))
    {
        Value vshape = argv[4];
        _list_add(tail, &vshape);
    }
    _opts_append(vm, tail, &o);
    return _make_kindSeries(vm, chart, "scatter", tail);
}

Value pt_line(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 0);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "line() takes a chart as first argument");
        return NIL_VAL;
    }

    // A function is sampled for every x value, matching plot.func().
    if (argc >= 3 && IS_FUN(argv[2]))
        return pt_func(vm, argc, argv);

    if (argc < 3)
    {
        vm_error(vm, "line() requires x and y data");
        return NIL_VAL;
    }
    Value x_values = _plot_lineValues(vm, argv[1]);
    Value y_values = _plot_lineValues(vm, argv[2]);
    if (LIST_SIZE(AS_LIST(x_values)->items) != LIST_SIZE(AS_LIST(y_values)->items))
    {
        vm_error(vm, "line() x and y data must have the same length");
        return NIL_VAL;
    }
    PiChart *chart = AS_CHART(argv[0]);
    PlotOpts o = _read_opts(vm, "line", " color width alpha ");
    List *tail = list_create(VALUE_SIZE);
    _list_add(tail, &x_values);
    _list_add(tail, &y_values);
    if (argc > 3 && IS_NUM(argv[3]))
    {
        Value vcolor = argv[3];
        _list_add(tail, &vcolor);
    }
    _opts_append(vm, tail, &o);
    return _make_kindSeries(vm, chart, "line", tail);
}

Value pt_bar(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 1);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "bar() takes a chart as first argument");
        return NIL_VAL;
    }
    if (argc < 3 || !IS_LIST(argv[1]) || !IS_LIST(argv[2]))
        return NIL_VAL;
    PiChart *chart = AS_CHART(argv[0]);
    PlotOpts o = _read_opts(vm, "bar", " color width alpha ");
    List *tail = list_create(VALUE_SIZE);
    _list_add(tail, &argv[1]);
    _list_add(tail, &argv[2]);
    if (argc > 3 && IS_NUM(argv[3]))
    {
        Value vcolor = argv[3];
        _list_add(tail, &vcolor);
    }
    _opts_append(vm, tail, &o);
    return _make_kindSeries(vm, chart, "bar", tail);
}

Value pt_hist(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 0);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "hist() takes a chart as first argument");
        return NIL_VAL;
    }
    if (argc < 2)
        vm_error(vm, "hist() requires data");
    Value values = _plot_lineValues(vm, argv[1]);
    PiChart *chart = AS_CHART(argv[0]);
    PlotOpts o = _read_opts(vm, "hist", " bins color alpha ");
    List *tail = list_create(VALUE_SIZE);
    _list_add(tail, &values);
    if (argc > 2 && IS_NUM(argv[2]))
    {
        Value vb = argv[2];
        _list_add(tail, &vb);
    }
    if (argc > 3 && IS_NUM(argv[3]))
    {
        Value vcolor = argv[3];
        _list_add(tail, &vcolor);
    }
    _opts_append(vm, tail, &o);
    return _make_kindSeries(vm, chart, "hist", tail);
}

Value pt_step(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 0);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "step() takes a chart as first argument");
        return NIL_VAL;
    }
    if (argc < 3)
        vm_error(vm, "step() requires x and y data");
    Value xs = _plot_lineValues(vm, argv[1]);
    Value ys = _plot_lineValues(vm, argv[2]);
    if (LIST_SIZE(AS_LIST(xs)->items) != LIST_SIZE(AS_LIST(ys)->items))
        vm_error(vm, "step() x and y data must have the same length");
    PiChart *chart = AS_CHART(argv[0]);
    PlotOpts o = _read_opts(vm, "step", " color width alpha ");
    List *tail = list_create(VALUE_SIZE);
    _list_add(tail, &xs);
    _list_add(tail, &ys);
    if (argc > 3 && IS_NUM(argv[3]))
    {
        Value vcolor = argv[3];
        _list_add(tail, &vcolor);
    }
    _opts_append(vm, tail, &o);
    return _make_kindSeries(vm, chart, "step", tail);
}

Value pt_imshow(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 1);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "imshow() takes a chart as first argument");
        return NIL_VAL;
    }
    if (argc < 2)
    {
        vm_error(vm, "imshow() expects an image or tensor as second argument");
        return NIL_VAL;
    }

    if (IS_TENSOR(argv[1]))
    {
        PiTensor *tensor = AS_TENSOR(argv[1]);
        if (!(tensor->ndim == 2 ||
              (tensor->ndim == 3 && tensor->shape[2] >= 1 && tensor->shape[2] <= 4)))
        {
            vm_error(vm, "imshow() tensor must be [height,width] or [height,width,channels] with channels 1..4");
            return NIL_VAL;
        }
    }
    else if (!IS_IMAGE(argv[1]))
    {
        vm_error(vm, "imshow() expects an image or tensor as second argument");
        return NIL_VAL;
    }

    PiChart *chart = AS_CHART(argv[0]);
    PlotOpts o = _read_opts(vm, "imshow", " cmap colorbar label vmin vmax ");
    List *tail = list_create(VALUE_SIZE);
    _list_add(tail, &argv[1]);
    _opts_append(vm, tail, &o);
    return _make_kindSeries(vm, chart, "imshow", tail);
}

Value pt_heatmap(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 1);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "heatmap() takes a chart as first argument");
        return NIL_VAL;
    }
    if (argc < 2 || !IS_TENSOR(argv[1]) || AS_TENSOR(argv[1])->ndim != 2)
    {
        vm_error(vm, "heatmap requires a 2d tensor as second argument");
        return NIL_VAL;
    }
    PiChart *chart = AS_CHART(argv[0]);
    PlotOpts o = _read_opts(vm, "heatmap", " cmap colorbar label vmin vmax ");
    List *tail = list_create(VALUE_SIZE);
    _list_add(tail, &argv[1]);
    _opts_append(vm, tail, &o);
    return _make_kindSeries(vm, chart, "heatmap", tail);
}

Value pt_contour(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 1);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "contour() takes a chart as first argument");
        return NIL_VAL;
    }
    if (argc < 2 || !IS_TENSOR(argv[1]) || AS_TENSOR(argv[1])->ndim != 2)
    {
        vm_error(vm, "contour requires a 2d tensor as second argument");
        return NIL_VAL;
    }
    PiChart *chart = AS_CHART(argv[0]);
    PlotOpts o = _read_opts(vm, "contour", " levels color cmap width ");
    List *tail = list_create(VALUE_SIZE);
    _list_add(tail, &argv[1]);
    if (argc > 2 && IS_NUM(argv[2]))
    {
        Value levels = argv[2];
        _list_add(tail, &levels);
    }
    if (argc > 3 && IS_NUM(argv[3]))
    {
        Value color = argv[3];
        _list_add(tail, &color);
    }
    _opts_append(vm, tail, &o);
    return _make_kindSeries(vm, chart, "contour", tail);
}

Value pt_quiver(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 1);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "quiver() takes a chart as first argument");
        return NIL_VAL;
    }

    /* Supported forms:
       quiver(chart, x_list, y_list, u_list, v_list [, color])
       quiver(chart, u_tensor2d, v_tensor2d [, color]) */
    if (!((argc >= 5 && IS_LIST(argv[1]) && IS_LIST(argv[2]) && IS_LIST(argv[3]) && IS_LIST(argv[4])) ||
          (argc >= 3 && IS_TENSOR(argv[1]) && AS_TENSOR(argv[1])->ndim == 2 && IS_TENSOR(argv[2]) && AS_TENSOR(argv[2])->ndim == 2)))
    {
        vm_error(vm, "quiver requires either x,y,u,v lists or u,v 2d tensors");
        return NIL_VAL;
    }

    PiChart *chart = AS_CHART(argv[0]);
    PlotOpts o = _read_opts(vm, "quiver", " color width alpha scale ");
    List *tail = list_create(VALUE_SIZE);
    int max_arg = argc;
    if (max_arg > 6)
        max_arg = 6;
    for (int i = 1; i < max_arg; i++)
        _list_add(tail, &argv[i]);
    _opts_append(vm, tail, &o);
    return _make_kindSeries(vm, chart, "quiver", tail);
}

Value pt_streamplot(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 1);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "streamplot() takes a chart as first argument");
        return NIL_VAL;
    }

    /* Same accepted data layout as quiver for now. Rendering connects short
       direction-following strokes instead of just arrows. */
    if (!((argc >= 5 && IS_LIST(argv[1]) && IS_LIST(argv[2]) && IS_LIST(argv[3]) && IS_LIST(argv[4])) ||
          (argc >= 3 && IS_TENSOR(argv[1]) && AS_TENSOR(argv[1])->ndim == 2 && IS_TENSOR(argv[2]) && AS_TENSOR(argv[2])->ndim == 2)))
    {
        vm_error(vm, "streamplot requires either x,y,u,v lists or u,v 2d tensors");
        return NIL_VAL;
    }

    PiChart *chart = AS_CHART(argv[0]);
    PlotOpts o = _read_opts(vm, "streamplot", " color width alpha scale ");
    List *tail = list_create(VALUE_SIZE);
    int max_arg = argc;
    if (max_arg > 6)
        max_arg = 6;
    for (int i = 1; i < max_arg; i++)
        _list_add(tail, &argv[i]);
    _opts_append(vm, tail, &o);
    return _make_kindSeries(vm, chart, "streamplot", tail);
}

Value pt_title(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 1);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "title() takes a chart as first argument");
        return NIL_VAL;
    }
    _kw_check(vm, "title", " text ");
    const char *text = argc > 1 && IS_STRING(argv[1]) ? AS_CSTRING(argv[1]) : _kw_string(vm, "text");
    if (!text)
        return NIL_VAL;
    PiChart *chart = AS_CHART(argv[0]);
    free(chart->title);
    chart->title = strdup(text);
    return argv[0];
}

Value pt_xlabel(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 1);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "xlabel() takes a chart as first argument");
        return NIL_VAL;
    }
    _kw_check(vm, "xlabel", " text ");
    const char *text = argc > 1 && IS_STRING(argv[1]) ? AS_CSTRING(argv[1]) : _kw_string(vm, "text");
    if (!text)
        return NIL_VAL;
    PiChart *chart = AS_CHART(argv[0]);
    free(chart->xlabel);
    chart->xlabel = strdup(text);
    return argv[0];
}

Value pt_ylabel(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 1);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "ylabel() takes a chart as first argument");
        return NIL_VAL;
    }
    _kw_check(vm, "ylabel", " text ");
    const char *text = argc > 1 && IS_STRING(argv[1]) ? AS_CSTRING(argv[1]) : _kw_string(vm, "text");
    if (!text)
        return NIL_VAL;
    PiChart *chart = AS_CHART(argv[0]);
    free(chart->ylabel);
    chart->ylabel = strdup(text);
    return argv[0];
}

Value pt_grid(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 1);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "grid() takes a chart as first argument");
        return NIL_VAL;
    }
    _kw_check(vm, "grid", " enabled ");
    double flag = 1.0; /* grid(chart) turns it on */
    if (argc > 1)
        flag = IS_BOOL(argv[1]) ? AS_BOOL(argv[1]) : (IS_NUM(argv[1]) && AS_NUM(argv[1]) != 0.0);
    else
        _kw_number(vm, "enabled", &flag);
    AS_CHART(argv[0])->show_grid = flag != 0.0;
    return argv[0];
}

Value pt_axes(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 1);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "axes() takes a chart as first argument");
        return NIL_VAL;
    }
    _kw_check(vm, "axes", " enabled ");
    double flag = 1.0; /* axes(chart) turns it on */
    if (argc > 1)
        flag = IS_BOOL(argv[1]) ? AS_BOOL(argv[1]) : (IS_NUM(argv[1]) && AS_NUM(argv[1]) != 0.0);
    else
        _kw_number(vm, "enabled", &flag);
    AS_CHART(argv[0])->show_axes = flag != 0.0;
    return argv[0];
}

Value pt_tick(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 1);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "tick() takes a chart as first argument");
        return NIL_VAL;
    }
    _kw_check(vm, "tick", " enabled ");
    double flag = 1.0; /* tick(chart) turns it on */
    if (argc > 1)
        flag = IS_BOOL(argv[1]) ? AS_BOOL(argv[1]) : (IS_NUM(argv[1]) && AS_NUM(argv[1]) != 0.0);
    else
        _kw_number(vm, "enabled", &flag);
    AS_CHART(argv[0])->show_ticks = flag != 0.0;
    return argv[0];
}

Value pt_legend(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 1);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "legend() takes a chart as first argument");
        return NIL_VAL;
    }
    if (argc < 2 || !IS_LIST(argv[1]))
        return NIL_VAL;

    PiChart *chart = AS_CHART(argv[0]);
    List *tail = list_create(VALUE_SIZE);
    _list_add(tail, &argv[1]);
    _kw_check(vm, "legend", " x y ");

    double legend_x = -1.0;
    double legend_y = -1.0;

    if (argc >= 3 && IS_NUM(argv[2]))
        legend_x = AS_NUM(argv[2]);
    if (argc >= 4 && IS_NUM(argv[3]))
        legend_y = AS_NUM(argv[3]);
    _kw_number(vm, "x", &legend_x);
    _kw_number(vm, "y", &legend_y);

    List *pos_list = list_create(VALUE_SIZE);
    Value vx = NEW_NUM(legend_x);
    Value vy = NEW_NUM(legend_y);
    _list_add(pos_list, &vx);
    _list_add(pos_list, &vy);

    Object *pos_obj = new_list(pos_list);
    add_obj(vm, pos_obj);
    Value pos_val = NEW_OBJ(pos_obj);

    _list_add(tail, &pos_val);

    return _make_kindSeries(vm, chart, "legend", tail);
}

static int _subplot_rect(int canvas_w, int canvas_h, int rows, int cols, int index, SDL_Rect *out)
{
    if (!out || rows <= 0 || cols <= 0 || index < 1 || index > rows * cols)
        return 0;

    int idx = index - 1;
    int row = idx / cols;
    int col = idx % cols;
    int min_side = canvas_w < canvas_h ? canvas_w : canvas_h;
    int gap = (rows > 1 || cols > 1) ? _clamp_int(min_side / 160, 2, 6) : 0;

    int cell_w = (canvas_w - gap * (cols + 1)) / cols;
    int cell_h = (canvas_h - gap * (rows + 1)) / rows;
    if (cell_w <= 0 || cell_h <= 0)
        return 0;

    out->x = gap + col * (cell_w + gap);
    out->y = gap + row * (cell_h + gap);
    out->w = cell_w;
    out->h = cell_h;
    return 1;
}

static int _chart_HasSubplot(PiChart *chart)
{
    return chart && (chart->subplot_rows > 1 || chart->subplot_cols > 1);
}

Value pt_subplot(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 1);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "subplot() takes a chart as first argument");
        return NIL_VAL;
    }
    _kw_check(vm, "subplot", " rows cols index ");
    double grid[3] = {1, 1, 1};
    for (int i = 0; i < 3; i++)
        if (argc > i + 1 && IS_NUM(argv[i + 1]))
            grid[i] = AS_NUM(argv[i + 1]);
    _kw_number(vm, "rows", &grid[0]);
    _kw_number(vm, "cols", &grid[1]);
    _kw_number(vm, "index", &grid[2]);

    int rows = (int)grid[0];
    int cols = (int)grid[1];
    int index = (int)grid[2];

    if (rows < 1 || cols < 1 || index < 1 || index > rows * cols)
    {
        vm_error(vm, "subplot() index must be inside rows * columns");
        return NIL_VAL;
    }

    PiChart *chart = AS_CHART(argv[0]);
    chart->subplot_rows = rows;
    chart->subplot_cols = cols;
    chart->subplot_index = index;
    return argv[0];
}

static int _series_color(List *items, int default_color);

static int _is_legendDrawableKind(const char *kind)
{
    return !strcmp(kind, "scatter") ||
           !strcmp(kind, "line") ||
           !strcmp(kind, "step") ||
           !strcmp(kind, "bar") ||
           !strcmp(kind, "hist") ||
           !strcmp(kind, "imshow") ||
           !strcmp(kind, "heatmap") ||
           !strcmp(kind, "contour") ||
           !strcmp(kind, "quiver") ||
           !strcmp(kind, "streamplot");
}

static int _legend_seriesColor(PiChart *chart, int legend_index)
{
    int plotted_index = 0;
    int ns = LIST_SIZE(chart->series);

    for (int si = 0; si < ns; si++)
    {
        Value *series_val = (Value *)_list_getAt(chart->series, si);
        if (!series_val || !IS_LIST(*series_val))
            continue;

        List *items = AS_LIST(*series_val)->items;
        if (LIST_SIZE(items) < 1)
            continue;

        Value *k0 = (Value *)_list_getAt(items, 0);
        if (!k0 || !IS_STRING(*k0))
            continue;

        const char *kind = AS_CSTRING(*k0);
        if (!_is_legendDrawableKind(kind))
            continue;

        if (plotted_index == legend_index)
            return _series_color(items, _palette_color(plotted_index));

        plotted_index++;
    }

    return _palette_color(legend_index);
}

static void _draw_legend(DrawContext *dc, List *items,
                         int border_left, int border_top,
                         int border_right, int border_bottom,
                         int has_heatmap, PiTensor *heatmap_matrix,
                         double cell_size, TTF_Font *legend_font)
{
    if (LIST_SIZE(items) < 2)
        return;
    SDL_Renderer *r = dc->r;

    PiList *leg = AS_LIST(*(Value *)_list_getAt(items, 1));
    int ln = LIST_SIZE(leg->items);

    const int swatch_size = 10;
    const int swatch_gap = 8;
    const int pad = 6;
    int row_height = legend_font ? TTF_FontLineSkip(legend_font) : 16;
    if (row_height < swatch_size + 4)
        row_height = swatch_size + 4;

    int max_label_width = 0;
    for (int li = 0; li < ln; li++)
    {
        Value *lv = (Value *)_list_getAt(leg->items, li);
        if (!lv || !IS_STRING(*lv))
            continue;

        int tw, th;
        _measure_text(legend_font, AS_CSTRING(*lv), TEXT_NONE, &tw, &th);
        if (tw > max_label_width)
            max_label_width = tw;
    }

    double legend_x = -1.0, legend_y = -1.0;
    if (LIST_SIZE(items) >= 3)
    {
        PiList *pos = AS_LIST(*(Value *)_list_getAt(items, 2));
        if (LIST_SIZE(pos->items) >= 2)
        {
            Value *px = (Value *)_list_getAt(pos->items, 0);
            Value *py = (Value *)_list_getAt(pos->items, 1);
            if (IS_NUM(*px))
                legend_x = AS_NUM(*px);
            if (IS_NUM(*py))
                legend_y = AS_NUM(*py);
        }
    }

    int legend_width = swatch_size + swatch_gap + max_label_width + pad * 2;
    if (legend_width < 96)
        legend_width = 96;
    int legend_height = ln * row_height + pad * 2;
    int legend_x_pos, legend_y_pos;

    if (legend_x >= 0 && legend_y >= 0)
    {
        if (has_heatmap && heatmap_matrix)
        {
            legend_x_pos = border_left + (int)(legend_x * cell_size);
            legend_y_pos = border_top + (int)(legend_y * cell_size);
        }
        else
        {
            int px_tmp, py_tmp;
            _map_xy(dc->chart, legend_x, legend_y, dc->W, dc->H, dc->margin, dc->ymargin, &px_tmp, &py_tmp);
            legend_x_pos = px_tmp;
            legend_y_pos = py_tmp - legend_height / 2;
        }
    }
    else if (legend_x >= 0 && legend_y < 0)
    {
        if (has_heatmap && heatmap_matrix)
        {
            legend_x_pos = border_left + (int)(legend_x * cell_size);
            legend_y_pos = border_top + 10;
        }
        else
        {
            int px_tmp, py_tmp;
            _map_xy(dc->chart, legend_x, dc->chart->ymax, dc->W, dc->H, dc->margin, dc->ymargin, &px_tmp, &py_tmp);
            legend_x_pos = px_tmp;
            legend_y_pos = py_tmp + 10;
        }
    }
    else if (legend_x < 0 && legend_y >= 0)
    {
        if (has_heatmap && heatmap_matrix)
        {
            legend_x_pos = border_right - legend_width - 10;
            legend_y_pos = border_top + (int)(legend_y * cell_size);
        }
        else
        {
            int px_tmp, py_tmp;
            _map_xy(dc->chart, dc->chart->xmax, legend_y, dc->W, dc->H, dc->margin, dc->ymargin, &px_tmp, &py_tmp);
            legend_x_pos = px_tmp - legend_width - 10;
            legend_y_pos = py_tmp - legend_height / 2;
        }
    }
    else
    {
        legend_x_pos = border_right - legend_width - 10;
        legend_y_pos = border_top + 10;
    }

    if (legend_x_pos < border_left + 10)
        legend_x_pos = border_left + 10;
    if (legend_x_pos + legend_width > border_right - 10)
        legend_x_pos = border_right - legend_width - 10;
    if (legend_y_pos < border_top + 10)
        legend_y_pos = border_top + 10;
    if (legend_y_pos + legend_height > border_bottom - 10)
        legend_y_pos = border_bottom - legend_height - 10;

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    _set_drawColor(r, _plot_styleInt(dc->chart->ctx, "plot_background", 0xffffff), 220);
    SDL_Rect legend_bg = {legend_x_pos, legend_y_pos, legend_width, legend_height};
    SDL_RenderFillRect(r, &legend_bg);
    _set_drawColor(r, _plot_styleInt(dc->chart->ctx, "axis_color", 0x000000), 255);
    SDL_RenderDrawRect(r, &legend_bg);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);

    for (int li = 0; li < ln; li++)
    {
        Value *lv = (Value *)_list_getAt(leg->items, li);
        if (!IS_STRING(*lv))
            continue;

        int row_y = legend_y_pos + pad + li * row_height;
        int c = _legend_seriesColor(dc->chart, li);
        _set_drawColor(r, c, 255);
        SDL_Rect sq = {legend_x_pos + pad, row_y + (row_height - swatch_size) / 2, swatch_size, swatch_size};
        SDL_RenderFillRect(r, &sq);
        _set_drawColor(r, 0x000000, 255);
        SDL_RenderDrawRect(r, &sq);
        if (legend_font)
            _draw_text(r, legend_font, AS_CSTRING(*lv),
                       legend_x_pos + pad + swatch_size + swatch_gap, row_y + row_height / 2, _plot_styleInt(dc->chart->ctx, "text_color", 0x333333), TEXT_CENTER_Y);
    }
}

static int _series_color(List *items, int default_color)
{
    PlotOpts o = _opts_of(items);
    if (!isnan(o.v[OPT_COLOR]))
        return (int)o.v[OPT_COLOR];
    if (LIST_SIZE(items) >= 4)
    {
        Value *vc = (Value *)_list_getAt(items, 3);
        if (vc && IS_NUM(*vc))
            return (int)AS_NUM(*vc);
    }
    return default_color;
}

static char _series_shape(List *items)
{
    PlotOpts o = _opts_of(items);
    if (!isnan(o.v[OPT_MARKER]))
        return (char)o.v[OPT_MARKER];
    if (LIST_SIZE(items) >= 5)
    {
        Value *vs = (Value *)_list_getAt(items, 4);
        if (vs && IS_STRING(*vs))
        {
            const char *s = AS_CSTRING(*vs);
            return s[0];
        }
    }
    if (LIST_SIZE(items) >= 4)
    {
        Value *vs = (Value *)_list_getAt(items, 3);
        if (vs && IS_STRING(*vs))
        {
            const char *s = AS_CSTRING(*vs);
            return s[0];
        }
    }
    return 'o';
}

/* Sets the draw color and blend mode from a series' alpha (0..1). */
static void _series_pen(SDL_Renderer *r, int col, const PlotOpts *o, int fallback_alpha)
{
    double a = _opt(o, OPT_ALPHA, fallback_alpha / 255.0);
    a = a < 0.0 ? 0.0 : (a > 1.0 ? 1.0 : a);
    SDL_SetRenderDrawBlendMode(r, isnan(o->v[OPT_ALPHA]) ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
    _set_drawColor(r, col, (Uint8)(a * 255));
}

static void _series_segment(SDL_Renderer *r, int x0, int y0, int x1, int y1, int width)
{
    double dx = x1 - x0, dy = y1 - y0, len = sqrt(dx * dx + dy * dy);
    if (len < 1e-9)
        return;
    if (width <= 1)
    {
        _clipped_line(r, x0, y0, x1, y1);
        return;
    }

    /* One filled quad, so translucent pixels are blended only once. */
    double nx = -dy / len * width / 2.0, ny = dx / len * width / 2.0;
    SDL_Color c;
    SDL_GetRenderDrawColor(r, &c.r, &c.g, &c.b, &c.a);
    SDL_Vertex v[4] = {
        {{(float)(x0 + nx), (float)(y0 + ny)}, c, {0, 0}},
        {{(float)(x1 + nx), (float)(y1 + ny)}, c, {0, 0}},
        {{(float)(x1 - nx), (float)(y1 - ny)}, c, {0, 0}},
        {{(float)(x0 - nx), (float)(y0 - ny)}, c, {0, 0}}};
    const int order[6] = {0, 1, 2, 0, 2, 3};
    SDL_RenderGeometry(r, NULL, v, 4, order, 6);
}

static void _draw_scatter(DrawContext *dc, List *items)
{
    if (LIST_SIZE(items) < 3)
        return;

    PiList *xl = AS_LIST(*(Value *)_list_getAt(items, 1));
    PiList *yl = AS_LIST(*(Value *)_list_getAt(items, 2));
    int n = LIST_SIZE(xl->items);

    int col = _series_color(items, dc->col);
    char shape = _series_shape(items);
    PlotOpts o = _opts_of(items);
    int size = (int)_clamp_int((int)_opt(&o, OPT_SIZE, 5), 1, 100);
    Uint8 alpha = (Uint8)(fmax(0.0, fmin(1.0, _opt(&o, OPT_ALPHA, 220 / 255.0))) * 255);
    SDL_SetRenderDrawBlendMode(dc->r, isnan(o.v[OPT_ALPHA]) ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);

    for (int i = 0; i < n; i++)
    {
        Value *vx = (Value *)_list_getAt(xl->items, i);
        Value *vy = (Value *)_list_getAt(yl->items, i);

        if (!IS_NUM(*vx) || !IS_NUM(*vy))
            continue;

        int px, py;
        _map_xy(dc->chart,
                AS_NUM(*vx),
                AS_NUM(*vy),
                dc->W, dc->H,
                dc->margin,
                dc->ymargin,
                &px, &py);

        if (shape == 'x')
        {
            _set_drawColor(dc->r, col, isnan(o.v[OPT_ALPHA]) ? 255 : alpha);

            int len = isnan(o.v[OPT_SIZE]) ? 3 : size;
            int w = 1; // thin stroke

            // "\" diagonal
            for (int i = -w; i <= w; i++)
            {
                _clipped_line(dc->r,
                              px - len, py - len + i,
                              px + len, py + len + i);
            }

            // "/" diagonal
            for (int i = -w; i <= w; i++)
            {
                _clipped_line(dc->r,
                              px - len, py + len + i,
                              px + len, py - len + i);
            }
        }
        else if (shape == 's')
        {
            _set_drawColor(dc->r, col, alpha);
            SDL_Rect rect = {px - size, py - size, 2 * size, 2 * size};
            SDL_RenderFillRect(dc->r, &rect);
            _set_drawColor(dc->r, 0x000000, 255);
            SDL_RenderDrawRect(dc->r, &rect);
        }
        else
        {
            _draw_filledBorderedCircle(dc->r, px, py, size, col, alpha, 0x000000);
        }
    }
}

static void _draw_line(DrawContext *dc, List *items)
{
    if (LIST_SIZE(items) < 3)
        return;
    PiList *xl = AS_LIST(*(Value *)_list_getAt(items, 1));
    PiList *yl = AS_LIST(*(Value *)_list_getAt(items, 2));
    int n = LIST_SIZE(xl->items);
    if (LIST_SIZE(yl->items) < n)
        n = LIST_SIZE(yl->items);
    PlotOpts o = _opts_of(items);
    _series_pen(dc->r, _series_color(items, dc->col), &o, 255);
    for (int i = 0; i < n - 1; i++)
    {
        Value *vx0 = (Value *)_list_getAt(xl->items, i);
        Value *vy0 = (Value *)_list_getAt(yl->items, i);
        Value *vx1 = (Value *)_list_getAt(xl->items, i + 1);
        Value *vy1 = (Value *)_list_getAt(yl->items, i + 1);
        if (!IS_NUM(*vx0) || !IS_NUM(*vy0) || !IS_NUM(*vx1) || !IS_NUM(*vy1))
            continue;
        int p0x, p0y, p1x, p1y;
        _map_xy(dc->chart, AS_NUM(*vx0), AS_NUM(*vy0), dc->W, dc->H, dc->margin, dc->ymargin, &p0x, &p0y);
        _map_xy(dc->chart, AS_NUM(*vx1), AS_NUM(*vy1), dc->W, dc->H, dc->margin, dc->ymargin, &p1x, &p1y);

        if (!isnan(o.v[OPT_WIDTH]))
            _series_segment(dc->r, p0x, p0y, p1x, p1y, _clamp_int((int)o.v[OPT_WIDTH], 1, 64));
        else
        {
            // Draw three slightly offset lines to create thickness = 2
            _clipped_line(dc->r, p0x, p0y, p1x, p1y);
            _clipped_line(dc->r, p0x + 1, p0y, p1x + 1, p1y);
            _clipped_line(dc->r, p0x, p0y + 1, p1x, p1y + 1);
        }
    }
}

static void _draw_step(DrawContext *dc, List *items)
{
    if (LIST_SIZE(items) < 3)
        return;
    PiList *xl = AS_LIST(*(Value *)_list_getAt(items, 1));
    PiList *yl = AS_LIST(*(Value *)_list_getAt(items, 2));
    int n = LIST_SIZE(xl->items);
    if (LIST_SIZE(yl->items) < n)
        n = LIST_SIZE(yl->items);
    PlotOpts o = _opts_of(items);
    _series_pen(dc->r, _series_color(items, dc->col), &o, 255);
    for (int i = 0; i < n - 1; i++)
    {
        Value *vx0 = (Value *)_list_getAt(xl->items, i);
        Value *vy0 = (Value *)_list_getAt(yl->items, i);
        Value *vx1 = (Value *)_list_getAt(xl->items, i + 1);
        Value *vy1 = (Value *)_list_getAt(yl->items, i + 1);
        if (!IS_NUM(*vx0) || !IS_NUM(*vy0) || !IS_NUM(*vx1) || !IS_NUM(*vy1))
            continue;
        int p0x, p0y, p1x, p1y, p2x, p2y;
        _map_xy(dc->chart, AS_NUM(*vx0), AS_NUM(*vy0), dc->W, dc->H, dc->margin, dc->ymargin, &p0x, &p0y);
        _map_xy(dc->chart, AS_NUM(*vx1), AS_NUM(*vy0), dc->W, dc->H, dc->margin, dc->ymargin, &p1x, &p1y);
        _map_xy(dc->chart, AS_NUM(*vx1), AS_NUM(*vy1), dc->W, dc->H, dc->margin, dc->ymargin, &p2x, &p2y);

        if (!isnan(o.v[OPT_WIDTH]))
        {
            int width = _clamp_int((int)o.v[OPT_WIDTH], 1, 64);
            _series_segment(dc->r, p0x, p0y, p1x, p1y, width);
            _series_segment(dc->r, p1x, p1y, p2x, p2y, width);
            continue;
        }

        // Horizontal segment
        _clipped_line(dc->r, p0x, p0y, p1x, p1y);
        _clipped_line(dc->r, p0x + 1, p0y, p1x + 1, p1y);
        _clipped_line(dc->r, p0x, p0y + 1, p1x, p1y + 1);

        // Vertical segment
        _clipped_line(dc->r, p1x, p1y, p2x, p2y);
        _clipped_line(dc->r, p1x + 1, p1y, p2x + 1, p2y);
        _clipped_line(dc->r, p1x, p1y + 1, p2x, p2y + 1);
    }
}

static void _draw_bar(DrawContext *dc, List *items)
{
    if (LIST_SIZE(items) < 3)
        return;
    PiList *xl = AS_LIST(*(Value *)_list_getAt(items, 1));
    PiList *yl = AS_LIST(*(Value *)_list_getAt(items, 2));
    int n = LIST_SIZE(yl->items);
    (void)xl;
    for (int i = 0; i < n; i++)
    {
        Value *vy = (Value *)_list_getAt(yl->items, i);
        if (!IS_NUM(*vy))
            continue;
        double yi = AS_NUM(*vy);
        PlotOpts o = _opts_of(items);
        double half = _opt(&o, OPT_WIDTH, 0.8) / 2.0;
        double xleft = (double)i - half;
        double xright = (double)i + half;
        int ax0, ay0, ax1, ay1, bx0, ay1b;
        _map_xy(dc->chart, xleft, 0, dc->W, dc->H, dc->margin, dc->ymargin, &ax0, &ay0);
        _map_xy(dc->chart, xright, 0, dc->W, dc->H, dc->margin, dc->ymargin, &ax1, &ay1);
        _map_xy(dc->chart, xleft, yi, dc->W, dc->H, dc->margin, dc->ymargin, &bx0, &ay1b);
        SDL_Rect rect = {ax0, ay1b, ax1 - ax0, ay0 - ay1b};
        if (rect.w < 1)
            rect.w = 1;
        if (rect.h < 1)
            rect.h = 1;
        int col = _series_color(items, dc->col);
        _series_pen(dc->r, col, &o, 220);
        SDL_RenderFillRect(dc->r, &rect);
        _set_drawColor(dc->r, 0x000000, 255);
        SDL_RenderDrawRect(dc->r, &rect);
    }
}

static void _draw_hist(DrawContext *dc, List *items)
{
    if (LIST_SIZE(items) < 2)
        return;
    PiList *dl = AS_LIST(*(Value *)_list_getAt(items, 1));
    int bins = 10;
    if (LIST_SIZE(items) > 2)
    {
        Value *vb = (Value *)_list_getAt(items, 2);
        if (IS_NUM(*vb))
            bins = (int)AS_NUM(*vb);
    }
    PlotOpts o = _opts_of(items);
    bins = (int)_opt(&o, OPT_BINS, bins);
    if (bins < 1)
        bins = 1;
    int nd = LIST_SIZE(dl->items);
    if (nd < 1)
        return;

    double lo = _list_min(dl->items);
    double hi = _list_max(dl->items);
    if (hi <= lo)
        hi = lo + 1e-9;

    double *counts = (double *)calloc((size_t)bins, sizeof(double));
    if (!counts)
        return;
    for (int i = 0; i < nd; i++)
    {
        Value *v = (Value *)_list_getAt(dl->items, i);
        if (!IS_NUM(*v))
            continue;
        double x = AS_NUM(*v);
        int b = (int)((x - lo) / (hi - lo) * bins);
        if (b < 0)
            b = 0;
        if (b >= bins)
            b = bins - 1;
        counts[b] += 1.0;
    }

    for (int b = 0; b < bins; b++)
    {
        double x0 = lo + (hi - lo) * b / bins;
        double x1 = lo + (hi - lo) * (b + 1) / bins;
        double h = counts[b];
        int ax0, ay0, ax1, bx0, by1;
        _map_xy(dc->chart, x0, 0, dc->W, dc->H, dc->margin, dc->ymargin, &ax0, &ay0);
        _map_xy(dc->chart, x1, 0, dc->W, dc->H, dc->margin, dc->ymargin, &ax1, &ay0);
        _map_xy(dc->chart, x0, h, dc->W, dc->H, dc->margin, dc->ymargin, &bx0, &by1);
        SDL_Rect rect = {ax0, by1, ax1 - ax0, ay0 - by1};
        if (rect.w < 1)
            rect.w = 1;
        if (rect.h < 1)
            rect.h = 1;
        int col = _series_color(items, dc->col);
        _series_pen(dc->r, col, &o, 220);
        SDL_RenderFillRect(dc->r, &rect);
        _set_drawColor(dc->r, 0x000000, 255);
        SDL_RenderDrawRect(dc->r, &rect);
    }
    free(counts);
}

static void _draw_heatmap(DrawContext *dc, List *items,
                          int heatmap_start_x, int heatmap_start_y,
                          int heatmap_width, int heatmap_height,
                          double cell_size,
                          int border_right, int border_top, int border_bottom)
{
    if (LIST_SIZE(items) < 2)
        return;
    Value *mv = (Value *)_list_getAt(items, 1);
    if (!IS_TENSOR(*mv) || AS_TENSOR(*mv)->ndim != 2)
        return;
    PiTensor *M = AS_TENSOR(*mv);

    double zmin = INFINITY, zmax = -INFINITY;
    int indices[2];
    for (int row = 0; row < TENSOR_ROWS(M); row++)
    {
        indices[0] = row;
        for (int col = 0; col < TENSOR_COLS(M); col++)
        {
            indices[1] = col;
            double z = tensor_get(M, indices);
            if (z < zmin)
                zmin = z;
            if (z > zmax)
                zmax = z;
        }
    }
    PlotOpts o = _opts_of(items);
    zmin = _opt(&o, OPT_VMIN, zmin);
    zmax = _opt(&o, OPT_VMAX, zmax);
    int cmap = (int)_opt(&o, OPT_CMAP, 0);
    if (zmax <= zmin)
        zmax = zmin + 1e-9;

    for (int row = 0; row < TENSOR_ROWS(M); row++)
    {
        indices[0] = row;
        for (int col = 0; col < TENSOR_COLS(M); col++)
        {
            indices[1] = col;
            double z = tensor_get(M, indices);
            double t = (z - zmin) / (zmax - zmin);
            if (t < 0)
                t = 0;
            if (t > 1)
                t = 1;
            Uint8 Rc, Gc, Bc;
            _cmap_rgb(cmap, t, &Rc, &Gc, &Bc);
            SDL_SetRenderDrawColor(dc->r, Rc, Gc, Bc, 255);
            SDL_Rect rect = {
                heatmap_start_x + (int)(col * cell_size),
                heatmap_start_y + (int)(row * cell_size),
                (int)ceil(cell_size),
                (int)ceil(cell_size)};
            SDL_RenderFillRect(dc->r, &rect);
        }
    }

    if (dc->chart->show_grid && cell_size > 10)
    {
        _set_drawColor(dc->r, 0xffffff, 180);
        for (int col = 1; col < TENSOR_COLS(M); col++)
        {
            int x = heatmap_start_x + (int)(col * cell_size);
            _clipped_line(dc->r, x, heatmap_start_y, x, heatmap_start_y + heatmap_height);
        }
        for (int row = 1; row < TENSOR_ROWS(M); row++)
        {
            int y = heatmap_start_y + (int)(row * cell_size);
            _clipped_line(dc->r, heatmap_start_x, y, heatmap_start_x + heatmap_width, y);
        }
    }

    SDL_RenderSetClipRect(dc->r, NULL);
    if (_opt(&o, OPT_COLORBAR, 1) != 0.0)
        _plot_colorbar(dc->r, dc->chart->ctx, border_right + 14, border_top, border_bottom - border_top,
                       zmin, zmax, cmap, -1, -1, o.label, dc->W - 2);
}

static void _tensor_minmax(PiTensor *M, double *zmin, double *zmax);

static Uint8 _imshow_channel(double value, double scale)
{
    double v = value * scale;
    if (v < 0.0)
        v = 0.0;
    if (v > 255.0)
        v = 255.0;
    return (Uint8)lrint(v);
}

static double _tensor_imageScale(PiTensor *M)
{
    double max_abs = 0.0;
    for (int i = 0; i < M->size; i++)
    {
        double v = fabs(tensor_getFlat(M, i));
        if (v > max_abs)
            max_abs = v;
    }
    return max_abs <= 1.0 ? 255.0 : 1.0;
}

static void _draw_imshowTensor2D(DrawContext *dc, PiTensor *M, const PlotOpts *o,
                                 int start_x, int start_y, int width, int height)
{
    double zmin, zmax;
    _tensor_minmax(M, &zmin, &zmax);
    zmin = _opt(o, OPT_VMIN, zmin);
    zmax = _opt(o, OPT_VMAX, zmax);
    if (zmax <= zmin)
        zmax = zmin + 1e-9;
    int cmap = (int)_opt(o, OPT_CMAP, 0);

    int idx[2];
    for (int row = 0; row < TENSOR_ROWS(M); row++)
    {
        idx[0] = row;
        int y0 = start_y + (int)((double)row * height / TENSOR_ROWS(M));
        int y1 = start_y + (int)((double)(row + 1) * height / TENSOR_ROWS(M));
        if (y1 <= y0)
            y1 = y0 + 1;

        for (int col = 0; col < TENSOR_COLS(M); col++)
        {
            idx[1] = col;
            double z = tensor_get(M, idx);
            double t = (z - zmin) / (zmax - zmin);
            if (t < 0.0)
                t = 0.0;
            if (t > 1.0)
                t = 1.0;

            Uint8 R, G, B;
            _cmap_rgb(cmap, t, &R, &G, &B);
            SDL_SetRenderDrawColor(dc->r, R, G, B, 255);

            int x0 = start_x + (int)((double)col * width / TENSOR_COLS(M));
            int x1 = start_x + (int)((double)(col + 1) * width / TENSOR_COLS(M));
            if (x1 <= x0)
                x1 = x0 + 1;

            SDL_Rect rect = {x0, y0, x1 - x0, y1 - y0};
            SDL_RenderFillRect(dc->r, &rect);
        }
    }

    if (dc->chart->show_grid && TENSOR_ROWS(M) <= 80 && TENSOR_COLS(M) <= 80 && width / TENSOR_COLS(M) > 4 && height / TENSOR_ROWS(M) > 4)
    {
        SDL_SetRenderDrawBlendMode(dc->r, SDL_BLENDMODE_BLEND);
        _set_drawColor(dc->r, 0xffffff, 95);
        for (int col = 1; col < TENSOR_COLS(M); col++)
        {
            int x = start_x + (int)((double)col * width / TENSOR_COLS(M));
            _clipped_line(dc->r, x, start_y, x, start_y + height);
        }
        for (int row = 1; row < TENSOR_ROWS(M); row++)
        {
            int y = start_y + (int)((double)row * height / TENSOR_ROWS(M));
            _clipped_line(dc->r, start_x, y, start_x + width, y);
        }
        SDL_SetRenderDrawBlendMode(dc->r, SDL_BLENDMODE_NONE);
    }

    SDL_RenderSetClipRect(dc->r, NULL);
    if (_opt(o, OPT_COLORBAR, 0) != 0.0)
        _plot_colorbar(dc->r, dc->chart->ctx, g_frame.x + g_frame.w + 14, g_frame.y, g_frame.h,
                       zmin, zmax, cmap, -1, -1, o->label, dc->W - 2);
}

static void _draw_imshowTensorImage(DrawContext *dc, PiTensor *M,
                                    int start_x, int start_y, int width, int height)
{
    int rows = M->shape[0];
    int cols = M->shape[1];
    int channels = M->shape[2];
    if (rows <= 0 || cols <= 0 || channels <= 0)
        return;

    double scale = _tensor_imageScale(M);
    int idx[3];
    for (int row = 0; row < rows; row++)
    {
        idx[0] = row;
        int y0 = start_y + (int)((double)row * height / rows);
        int y1 = start_y + (int)((double)(row + 1) * height / rows);
        if (y1 <= y0)
            y1 = y0 + 1;

        for (int col = 0; col < cols; col++)
        {
            idx[1] = col;
            Uint8 R = 0, G = 0, B = 0, A = 255;

            idx[2] = 0;
            R = _imshow_channel(tensor_get(M, idx), scale);
            if (channels == 1)
            {
                G = R;
                B = R;
            }
            else
            {
                idx[2] = 1;
                G = _imshow_channel(tensor_get(M, idx), scale);
                idx[2] = 2;
                B = channels >= 3 ? _imshow_channel(tensor_get(M, idx), scale) : 0;
                if (channels >= 4)
                {
                    idx[2] = 3;
                    A = _imshow_channel(tensor_get(M, idx), scale);
                }
            }

            SDL_SetRenderDrawBlendMode(dc->r, A < 255 ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(dc->r, R, G, B, A);

            int x0 = start_x + (int)((double)col * width / cols);
            int x1 = start_x + (int)((double)(col + 1) * width / cols);
            if (x1 <= x0)
                x1 = x0 + 1;

            SDL_Rect rect = {x0, y0, x1 - x0, y1 - y0};
            SDL_RenderFillRect(dc->r, &rect);
        }
    }
    SDL_SetRenderDrawBlendMode(dc->r, SDL_BLENDMODE_NONE);
}

static void _draw_imshowImage(DrawContext *dc, ObjImage *img,
                              int start_x, int start_y, int width, int height)
{
    if (!img || !img->surface)
        return;

    SDL_Texture *tex = SDL_CreateTextureFromSurface(dc->r, img->surface);
    if (!tex)
        return;

    SDL_Rect dst = {start_x, start_y, width, height};
    SDL_RenderCopy(dc->r, tex, NULL, &dst);
    SDL_DestroyTexture(tex);
}

static void _draw_imshow(DrawContext *dc, List *items,
                         int start_x, int start_y, int width, int height)
{
    if (LIST_SIZE(items) < 2 || width <= 0 || height <= 0)
        return;

    Value *mv = (Value *)_list_getAt(items, 1);
    if (IS_TENSOR(*mv))
    {
        PiTensor *M = AS_TENSOR(*mv);
        if (M->ndim == 2)
        {
            PlotOpts o = _opts_of(items);
            _draw_imshowTensor2D(dc, M, &o, start_x, start_y, width, height);
        }
        else if (M->ndim == 3)
            _draw_imshowTensorImage(dc, M, start_x, start_y, width, height);
    }
    else if (IS_IMAGE(*mv))
        _draw_imshowImage(dc, AS_IMAGE(*mv), start_x, start_y, width, height);
}

static void _draw_gridAxisTicks(SDL_Renderer *r, TTF_Font *font, PiContext *ctx,
                                int border_left, int border_top,
                                int border_right, int border_bottom,
                                int rows, int cols,
                                double cell_width, double cell_height,
                                int data_left, int data_top, double zoom)
{
    if (rows <= 0 || cols <= 0 || cell_width <= 0.0 || cell_height <= 0.0)
        return;

    int x_count = _adaptive_tickCount(border_right - border_left);
    int y_count = _adaptive_tickCount(border_bottom - border_top);
    if (x_count > 5)
        x_count = 5;
    if (y_count > 5)
        y_count = 5;
    int x_step = (int)ceil(cols / zoom / x_count);
    int y_step = (int)ceil(rows / zoom / y_count);
    if (x_step < 1)
        x_step = 1;
    if (y_step < 1)
        y_step = 1;

    _set_drawColor(r, _plot_styleInt(ctx, "background", 0xffffff), 255);
    SDL_Rect bottom_band = {
        border_left - 1,
        border_bottom + 1,
        border_right - border_left + 2,
        28};
    SDL_RenderFillRect(r, &bottom_band);

    SDL_Rect left_band = {
        0,
        border_top - 1,
        border_left - 1,
        border_bottom - border_top + 2};
    if (left_band.w > 0)
        SDL_RenderFillRect(r, &left_band);

    _set_drawColor(r, _plot_styleInt(ctx, "axis_color", 0x333333), 255);

    for (int col = 0; col < cols; col += x_step)
    {
        int x = data_left + (int)lrint((col + 0.5) * cell_width);
        if (x < border_left || x > border_right)
            continue;
        _clipped_line(r, x, border_bottom + 1, x, border_bottom + 4);

        char label[32];
        snprintf(label, sizeof(label), "%d", col);
        if (font)
        {
            int tw, th;
            _measure_text(font, label, TEXT_NONE, &tw, &th);
            int lx = x - tw / 2;
            if (lx < border_left)
                lx = border_left;
            if (lx + tw > border_right)
                lx = border_right - tw;
            _draw_text(r, font, label, lx, border_bottom + 8, _plot_styleInt(ctx, "text_color", 0x111111), TEXT_NONE);
        }
    }

    int last_col = cols - 1;
    if (zoom == 1.0 && last_col >= 0 && last_col % x_step != 0)
    {
        int x = data_left + (int)lrint((last_col + 0.5) * cell_width);
        _clipped_line(r, x, border_bottom + 1, x, border_bottom + 4);
        char label[32];
        snprintf(label, sizeof(label), "%d", last_col);
        if (font)
        {
            int tw, th;
            _measure_text(font, label, TEXT_NONE, &tw, &th);
            int lx = x - tw / 2;
            if (lx < border_left)
                lx = border_left;
            if (lx + tw > border_right)
                lx = border_right - tw;
            _draw_text(r, font, label, lx, border_bottom + 8, _plot_styleInt(ctx, "text_color", 0x111111), TEXT_NONE);
        }
    }

    for (int row = 0; row < rows; row += y_step)
    {
        int y = data_top + (int)lrint((row + 0.5) * cell_height);
        if (y < border_top || y > border_bottom)
            continue;
        _clipped_line(r, border_left - 4, y, border_left - 1, y);

        char label[32];
        snprintf(label, sizeof(label), "%d", row);
        if (font)
        {
            int tw, th;
            _measure_text(font, label, TEXT_NONE, &tw, &th);
            int lx = border_left - tw - 9;
            if (lx < 2)
                lx = 2;
            _draw_text(r, font, label, lx, y, _plot_styleInt(ctx, "text_color", 0x111111), TEXT_CENTER_Y);
        }
    }

    int last_row = rows - 1;
    if (zoom == 1.0 && last_row >= 0 && last_row % y_step != 0)
    {
        int y = data_top + (int)lrint((last_row + 0.5) * cell_height);
        _clipped_line(r, border_left - 4, y, border_left - 1, y);
        char label[32];
        snprintf(label, sizeof(label), "%d", last_row);
        if (font)
        {
            int tw, th;
            _measure_text(font, label, TEXT_NONE, &tw, &th);
            int lx = border_left - tw - 9;
            if (lx < 2)
                lx = 2;
            _draw_text(r, font, label, lx, y, _plot_styleInt(ctx, "text_color", 0x111111), TEXT_CENTER_Y);
        }
    }
}

static int _tensor_value(PiTensor *M, int row, int col, double *out)
{
    if (!M || row < 0 || col < 0 || row >= TENSOR_ROWS(M) || col >= TENSOR_COLS(M))
        return 0;
    int idx[2] = {row, col};
    *out = tensor_get(M, idx);
    return 1;
}

static void _tensor_minmax(PiTensor *M, double *zmin, double *zmax)
{
    *zmin = INFINITY;
    *zmax = -INFINITY;
    int idx[2];
    for (int r = 0; r < TENSOR_ROWS(M); r++)
    {
        idx[0] = r;
        for (int c = 0; c < TENSOR_COLS(M); c++)
        {
            idx[1] = c;
            double z = tensor_get(M, idx);
            if (!isfinite(z))
                continue;
            if (z < *zmin)
                *zmin = z;
            if (z > *zmax)
                *zmax = z;
        }
    }
    if (!isfinite(*zmin) || !isfinite(*zmax) || *zmax <= *zmin)
        *zmax = *zmin + 1e-9;
}

static int _contour_interp(double level, double a, double b, double *t)
{
    double d = b - a;
    if (fabs(d) < 1e-12)
        return 0;
    if ((level < a && level < b) || (level > a && level > b))
        return 0;
    *t = (level - a) / d;
    return *t >= 0.0 && *t <= 1.0;
}

static void _map_gridPoint(PiTensor *M, double x, double y,
                           int start_x, int start_y, int width, int height,
                           int *px, int *py)
{
    double max_x = TENSOR_COLS(M) > 1 ? (double)(TENSOR_COLS(M) - 1) : 1.0;
    double max_y = TENSOR_ROWS(M) > 1 ? (double)(TENSOR_ROWS(M) - 1) : 1.0;
    *px = start_x + (int)lrint((x / max_x) * width);
    *py = start_y + (int)lrint((y / max_y) * height);
}

static void _draw_softLine(SDL_Renderer *r, int x0, int y0, int x1, int y1)
{
    _clipped_line(r, x0, y0, x1, y1);
    _clipped_line(r, x0 + 1, y0, x1 + 1, y1);
    _clipped_line(r, x0, y0 + 1, x1, y1 + 1);
}

static void _draw_contour(DrawContext *dc, List *items,
                          int start_x, int start_y, int width, int height)
{
    if (LIST_SIZE(items) < 2)
        return;
    Value *mv = (Value *)_list_getAt(items, 1);
    if (!IS_TENSOR(*mv) || AS_TENSOR(*mv)->ndim != 2)
        return;
    PiTensor *M = AS_TENSOR(*mv);
    if (TENSOR_ROWS(M) < 2 || TENSOR_COLS(M) < 2)
        return;

    int levels = 16;
    if (LIST_SIZE(items) >= 3)
    {
        Value *lv = (Value *)_list_getAt(items, 2);
        if (lv && IS_NUM(*lv))
            levels = (int)AS_NUM(*lv);
    }
    PlotOpts o = _opts_of(items);
    levels = (int)_opt(&o, OPT_LEVELS, levels);
    if (levels < 1)
        levels = 1;

    int col = _series_color(items, dc->col);
    if (LIST_SIZE(items) >= 4)
    {
        Value *cv = (Value *)_list_getAt(items, 3);
        if (cv && IS_NUM(*cv))
            col = (int)AS_NUM(*cv);
    }
    /* A single color if one was given, otherwise one per level. */
    int single = !isnan(o.v[OPT_COLOR]) ||
                 (LIST_SIZE(items) >= 4 && IS_NUM(*(Value *)_list_getAt(items, 3)));
    int cmap = (int)_opt(&o, OPT_CMAP, 0);
    int line = _clamp_int((int)_opt(&o, OPT_WIDTH, 0), 0, 64);
    _set_drawColor(dc->r, col, 255);

    double zmin, zmax;
    _tensor_minmax(M, &zmin, &zmax);

    SDL_Rect clip = {start_x + 1, start_y + 1, width - 1, height - 1};
    if (clip.w <= 0 || clip.h <= 0 || !SDL_IntersectRect(&clip, &g_frame, &clip))
        return;

    SDL_RenderSetClipRect(dc->r, &clip);
    SDL_SetRenderDrawBlendMode(dc->r, SDL_BLENDMODE_BLEND);

    for (int li = 1; li <= levels; li++)
    {
        double level = zmin + (zmax - zmin) * li / (levels + 1.0);
        if (!single)
        {
            double color_t = (double)(li - 1) / (levels > 1 ? levels - 1 : 1);
            Uint8 R, G, B;
            _cmap_rgb(cmap, color_t, &R, &G, &B);
            SDL_SetRenderDrawColor(dc->r, R, G, B, 230);
        }
        else
        {
            _set_drawColor(dc->r, col, 230);
        }

        for (int row = 0; row < TENSOR_ROWS(M) - 1; row++)
        {
            for (int c = 0; c < TENSOR_COLS(M) - 1; c++)
            {
                double z00, z10, z11, z01;
                _tensor_value(M, row, c, &z00);
                _tensor_value(M, row, c + 1, &z10);
                _tensor_value(M, row + 1, c + 1, &z11);
                _tensor_value(M, row + 1, c, &z01);

                double xs[4], ys[4];
                int count = 0;
                double t;
                if (_contour_interp(level, z00, z10, &t))
                {
                    xs[count] = c + t;
                    ys[count++] = row;
                }
                if (_contour_interp(level, z10, z11, &t))
                {
                    xs[count] = c + 1;
                    ys[count++] = row + t;
                }
                if (_contour_interp(level, z01, z11, &t))
                {
                    xs[count] = c + t;
                    ys[count++] = row + 1;
                }
                if (_contour_interp(level, z00, z01, &t))
                {
                    xs[count] = c;
                    ys[count++] = row + t;
                }

                if (count >= 2)
                {
                    int p0x, p0y, p1x, p1y;
                    _map_gridPoint(M, xs[0], ys[0], start_x, start_y, width, height, &p0x, &p0y);
                    _map_gridPoint(M, xs[1], ys[1], start_x, start_y, width, height, &p1x, &p1y);
                    line ? _series_segment(dc->r, p0x, p0y, p1x, p1y, line)
                         : _draw_softLine(dc->r, p0x, p0y, p1x, p1y);
                }
                if (count == 4)
                {
                    int p0x, p0y, p1x, p1y;
                    _map_gridPoint(M, xs[2], ys[2], start_x, start_y, width, height, &p0x, &p0y);
                    _map_gridPoint(M, xs[3], ys[3], start_x, start_y, width, height, &p1x, &p1y);
                    line ? _series_segment(dc->r, p0x, p0y, p1x, p1y, line)
                         : _draw_softLine(dc->r, p0x, p0y, p1x, p1y);
                }
            }
        }
    }

    SDL_RenderSetClipRect(dc->r, NULL);
}

static void _draw_ArrowLine(SDL_Renderer *r, int x0, int y0, int x1, int y1, int width)
{
    _series_segment(r, x0, y0, x1, y1, width);
    double a = atan2((double)y1 - y0, (double)x1 - x0);
    double len = 6.0;
    int ax1 = x1 - (int)(cos(a - 0.55) * len);
    int ay1 = y1 - (int)(sin(a - 0.55) * len);
    int ax2 = x1 - (int)(cos(a + 0.55) * len);
    int ay2 = y1 - (int)(sin(a + 0.55) * len);
    _series_segment(r, x1, y1, ax1, ay1, width);
    _series_segment(r, x1, y1, ax2, ay2, width);
}

static int _vector_seriesColor(List *items, int default_color)
{
    PlotOpts o = _opts_of(items);
    if (!isnan(o.v[OPT_COLOR]))
        return (int)o.v[OPT_COLOR];
    if (LIST_SIZE(items) >= 6 && IS_LIST(*(Value *)_list_getAt(items, 1)))
    {
        Value *vc = (Value *)_list_getAt(items, 5);
        if (vc && IS_NUM(*vc))
            return (int)AS_NUM(*vc);
    }
    else if (LIST_SIZE(items) >= 4)
    {
        Value *vc = (Value *)_list_getAt(items, 3);
        if (vc && IS_NUM(*vc))
            return (int)AS_NUM(*vc);
    }
    return default_color;
}

static void _draw_vectorSegment(DrawContext *dc, double x, double y, double u, double v,
                                double max_mag, double base_len, int stream_mode, int width)
{
    double mag = sqrt(u * u + v * v);
    if (mag < 1e-12)
        return;

    int x0, y0, xdir, ydir;
    _map_xy(dc->chart, x, y, dc->W, dc->H, dc->margin, dc->ymargin, &x0, &y0);
    _map_xy(dc->chart, x + u / mag, y + v / mag, dc->W, dc->H, dc->margin, dc->ymargin, &xdir, &ydir);

    double dx = (double)xdir - x0;
    double dy = (double)ydir - y0;
    double d = sqrt(dx * dx + dy * dy);
    if (d < 1e-12)
        return;

    double rel = max_mag > 1e-12 ? mag / max_mag : 1.0;
    if (rel > 1.0)
        rel = 1.0;
    double len = stream_mode ? base_len * (0.55 + 0.65 * rel) : base_len * (0.45 + 0.75 * rel);
    int x1 = x0 + (int)lrint((dx / d) * len);
    int y1 = y0 + (int)lrint((dy / d) * len);

    if (stream_mode)
    {
        int xa = x0 - (int)lrint((dx / d) * len * 0.45);
        int ya = y0 - (int)lrint((dy / d) * len * 0.45);
        _series_segment(dc->r, xa, ya, x1, y1, width);
    }
    else
        _draw_ArrowLine(dc->r, x0, y0, x1, y1, width);
}

static void _draw_VectorField(DrawContext *dc, List *items, int stream_mode,
                              int border_left, int border_top, int border_right, int border_bottom)
{
    int col = _vector_seriesColor(items, dc->col);
    PlotOpts o = _opts_of(items);
    int width = _clamp_int((int)_opt(&o, OPT_WIDTH, 1), 1, 64);
    double scale = _opt(&o, OPT_SCALE, 1.0);
    _series_pen(dc->r, col, &o, 255);

    SDL_Rect clip = {border_left + 1, border_top + 1,
                     (border_right - border_left) - 2,
                     (border_bottom - border_top) - 2};
    if (clip.w <= 0 || clip.h <= 0)
        return;
    SDL_RenderSetClipRect(dc->r, &clip);

    double plot_w = (double)(border_right - border_left);
    double plot_h = (double)(border_bottom - border_top);

    if (LIST_SIZE(items) >= 5 && IS_LIST(*(Value *)_list_getAt(items, 1)))
    {
        PiList *xl = AS_LIST(*(Value *)_list_getAt(items, 1));
        PiList *yl = AS_LIST(*(Value *)_list_getAt(items, 2));
        PiList *ul = AS_LIST(*(Value *)_list_getAt(items, 3));
        PiList *vl = AS_LIST(*(Value *)_list_getAt(items, 4));
        int n = LIST_SIZE(xl->items);
        if (LIST_SIZE(yl->items) < n)
            n = LIST_SIZE(yl->items);
        if (LIST_SIZE(ul->items) < n)
            n = LIST_SIZE(ul->items);
        if (LIST_SIZE(vl->items) < n)
            n = LIST_SIZE(vl->items);

        double max_mag = 0.0;
        for (int i = 0; i < n; i++)
        {
            Value *vu = (Value *)_list_getAt(ul->items, i);
            Value *vv = (Value *)_list_getAt(vl->items, i);
            if (!IS_NUM(*vu) || !IS_NUM(*vv))
                continue;
            double u = AS_NUM(*vu), v = AS_NUM(*vv);
            double mag = sqrt(u * u + v * v);
            if (mag > max_mag)
                max_mag = mag;
        }

        double base_len = fmin(plot_w, plot_h) / (sqrt((double)(n > 0 ? n : 1)) + 8.0);
        if (base_len < 8.0)
            base_len = 8.0;
        if (base_len > 22.0)
            base_len = 22.0;
        base_len *= scale;

        for (int i = 0; i < n; i++)
        {
            Value *vx = (Value *)_list_getAt(xl->items, i);
            Value *vy = (Value *)_list_getAt(yl->items, i);
            Value *vu = (Value *)_list_getAt(ul->items, i);
            Value *vv = (Value *)_list_getAt(vl->items, i);
            if (!IS_NUM(*vx) || !IS_NUM(*vy) || !IS_NUM(*vu) || !IS_NUM(*vv))
                continue;
            double x = AS_NUM(*vx), y = AS_NUM(*vy), u = AS_NUM(*vu), v = AS_NUM(*vv);
            _draw_vectorSegment(dc, x, y, u, v, max_mag, base_len, stream_mode, width);
        }
        SDL_RenderSetClipRect(dc->r, NULL);
        return;
    }

    if (LIST_SIZE(items) >= 3)
    {
        Value *uv = (Value *)_list_getAt(items, 1);
        Value *vv = (Value *)_list_getAt(items, 2);
        if (!IS_TENSOR(*uv) || !IS_TENSOR(*vv))
        {
            SDL_RenderSetClipRect(dc->r, NULL);
            return;
        }
        PiTensor *U = AS_TENSOR(*uv);
        PiTensor *V = AS_TENSOR(*vv);
        int rows = TENSOR_ROWS(U) < TENSOR_ROWS(V) ? TENSOR_ROWS(U) : TENSOR_ROWS(V);
        int cols = TENSOR_COLS(U) < TENSOR_COLS(V) ? TENSOR_COLS(U) : TENSOR_COLS(V);
        if (rows <= 0 || cols <= 0)
        {
            SDL_RenderSetClipRect(dc->r, NULL);
            return;
        }
        int step = (rows > 30 || cols > 30) ? 2 : 1;
        int idx[2];
        double max_mag = 0.0;
        for (int row = 0; row < rows; row += step)
        {
            idx[0] = row;
            for (int c = 0; c < cols; c += step)
            {
                idx[1] = c;
                double u = tensor_get(U, idx);
                double v = tensor_get(V, idx);
                double mag = sqrt(u * u + v * v);
                if (mag > max_mag)
                    max_mag = mag;
            }
        }

        double base_len = fmin(plot_w / (cols + 2.0), plot_h / (rows + 2.0)) * 0.85;
        if (base_len < 7.0)
            base_len = 7.0;
        if (base_len > 22.0)
            base_len = 22.0;
        base_len *= scale;

        for (int row = 0; row < rows; row += step)
        {
            idx[0] = row;
            for (int c = 0; c < cols; c += step)
            {
                idx[1] = c;
                double u = tensor_get(U, idx);
                double v = tensor_get(V, idx);
                _draw_vectorSegment(dc, c, row, u, v, max_mag, base_len, stream_mode, width);
            }
        }
    }

    SDL_RenderSetClipRect(dc->r, NULL);
}

static void _plot2d_render(VM *vm, PiChart *chart)
{
    PiContext *ctx = chart->ctx;
    SDL_Renderer *r = ctx ? (SDL_Renderer *)ctx->renderer : NULL;

    if (!ctx || !r || ctx->width <= 0 || ctx->height <= 0)
        return;

    if (!_plot_validateStyle(vm, ctx->style))
        return;
    PiMap *style_map = IS_MAP(ctx->style) ? AS_MAP(ctx->style) : NULL;
    uint64_t style_version = style_map ? style_map->table->version : 0;
    if (ctx->plot_style_seen != style_map || ctx->plot_style_version != style_version)
    {
        ctx->plot_subplots_cleared = FALSE;
        ctx->plot_style_seen = style_map;
        ctx->plot_style_version = style_version;
    }

    SDL_Rect old_viewport;
    SDL_RenderGetViewport(r, &old_viewport);

    SDL_Rect viewport;
    if (!_subplot_rect(ctx->width, ctx->height,
                       chart->subplot_rows, chart->subplot_cols, chart->subplot_index,
                       &viewport))
        return;

    int is_subplot = _chart_HasSubplot(chart);
    if (is_subplot && !ctx->plot_subplots_cleared)
    {
        SDL_RenderSetViewport(r, NULL);
        _set_drawColor(r, _plot_styleInt(ctx, "background", 0xffffff), 255);
        SDL_RenderClear(r);
        ctx->plot_subplots_cleared = TRUE;
    }

    SDL_RenderSetViewport(r, &viewport);

    int W = viewport.w, H = viewport.h - PLOT_STATUS_H;
    int font_scale = W < H ? W : H;
    int tick_size = _clamp_int(font_scale / 34, 8, 11);
    int label_size = _clamp_int(font_scale / 24, 10, 16);
    int title_size = _clamp_int(font_scale / 22, 11, 18);
    int legend_size = _clamp_int(font_scale / 30, 9, 12);

    int left_margin = _clamp_int(W / 5, 38, plot_left_margin);
    int margin = _clamp_int(H / 7, 34, plot_margin);
    if (W - left_margin - margin < 90)
    {
        left_margin = _clamp_int(W / 6, 30, 58);
        margin = _clamp_int(W / 12, 24, 42);
    }
    if (H - 2 * margin < 80)
        margin = _clamp_int(H / 8, 22, 40);

    _chart_computeBounds(chart);

    PiView *view = pi_view_Cell(ctx, chart->subplot_rows, chart->subplot_cols, chart->subplot_index);
    double home[4] = {chart->xmin, chart->xmax, chart->ymin, chart->ymax};
    {
        int pw = W - left_margin - margin, ph = H - 2 * margin;
        double xs = (home[1] - home[0]) / view->zoom, ys = (home[3] - home[2]) / view->zoom;
        double xc = (home[0] + home[1]) / 2 - view->pan_x / (pw > 0 ? pw : 1) * xs;
        double yc = (home[2] + home[3]) / 2 + view->pan_y / (ph > 0 ? ph : 1) * ys;
        chart->xmin = xc - xs / 2;
        chart->xmax = xc + xs / 2;
        chart->ymin = yc - ys / 2;
        chart->ymax = yc + ys / 2;
    }

    _set_drawColor(r, _plot_styleInt(ctx, "background", 0xffffff), 255);
    if (is_subplot)
    {
        SDL_Rect clear_rect = {0, 0, W, viewport.h};
        SDL_RenderFillRect(r, &clear_rect);
    }
    else
    {
        SDL_RenderClear(r);
    }

    TTF_Font *title_font = _get_openFont(vm, ctx, title_size);
    TTF_Font *label_font = _get_openFont(vm, ctx, label_size);
    TTF_Font *tick_font = _get_openFont(vm, ctx, tick_size);
    TTF_Font *legend_font = _get_openFont(vm, ctx, legend_size);

    if (tick_font && chart->show_ticks)
    {
        char tick_label[32];
        int max_width = 0;
        AxisTicks ticks = pi_plot_AxisTicks(chart->ymin, chart->ymax, _adaptive_tickCount(H - 2 * margin));
        for (int i = 0; i < ticks.count; i++)
        {
            _format_axisLabel(tick_label, sizeof(tick_label), ticks.first + i * ticks.step, ticks.step);
            int width, height;
            _measure_text(tick_font, tick_label, TEXT_BOLD, &width, &height);
            if (width > max_width)
                max_width = width;
        }
        int needed = max_width + 16 + (chart->ylabel ? 40 : 0);
        if (needed > left_margin && needed < W - margin - 90)
            left_margin = needed;
    }

    if (chart->title && title_font)
        _draw_text(r, title_font, chart->title, W / 2, margin > 48 ? 15 : 6, _plot_styleInt(ctx, "text_color", 0x222222), TEXT_CENTER_X);
    if (chart->xlabel && label_font)
        _draw_text(r, label_font, chart->xlabel, W / 2, H - margin + (margin > 48 ? 35 : 22), _plot_styleInt(ctx, "text_color", 0x333333), TEXT_CENTER_X);
    if (chart->ylabel && label_font)
        _draw_text(r, label_font, chart->ylabel, left_margin > 70 ? 25 : 12, H / 2, _plot_styleInt(ctx, "text_color", 0x333333), TEXT_VERTICAL | TEXT_CENTER_Y);

    // detect grid plots
    int has_grid_plot = 0;
    int bar_space = 0;
    int grid_fill_plot = 0;
    PiTensor *grid_matrix = NULL;
    int grid_rows = 0, grid_cols = 0;

    for (int si = 0; si < LIST_SIZE(chart->series); si++)
    {
        Value *sv = (Value *)_list_getAt(chart->series, si);
        if (!sv || !IS_LIST(*sv))
            continue;
        List *items = AS_LIST(*sv)->items;
        if (LIST_SIZE(items) < 1)
            continue;
        Value *k0 = (Value *)_list_getAt(items, 0);
        if (!k0 || !IS_STRING(*k0))
            continue;
        const char *kind = AS_CSTRING(*k0);
        if (!strcmp(kind, "heatmap") || !strcmp(kind, "imshow"))
        {
            PlotOpts o = _opts_of(items);
            if (_opt(&o, OPT_COLORBAR, !strcmp(kind, "heatmap")) != 0.0 && margin < PLOT_COLORBAR_SPACE)
                bar_space = PLOT_COLORBAR_SPACE - margin;
        }
        if (!strcmp(kind, "heatmap") || !strcmp(kind, "contour"))
        {
            has_grid_plot = 1;
            if (LIST_SIZE(items) >= 2)
            {
                Value *mv = (Value *)_list_getAt(items, 1);
                if (IS_TENSOR(*mv) && AS_TENSOR(*mv)->ndim == 2)
                {
                    grid_matrix = AS_TENSOR(*mv);
                    grid_rows = TENSOR_ROWS(grid_matrix);
                    grid_cols = TENSOR_COLS(grid_matrix);
                }
            }
            break;
        }
        if (!strcmp(kind, "imshow"))
        {
            has_grid_plot = 1;
            grid_fill_plot = 1;
            if (LIST_SIZE(items) >= 2)
            {
                Value *mv = (Value *)_list_getAt(items, 1);
                if (IS_TENSOR(*mv))
                {
                    PiTensor *M = AS_TENSOR(*mv);
                    if (M->ndim == 2)
                    {
                        grid_matrix = M;
                        grid_rows = TENSOR_ROWS(M);
                        grid_cols = TENSOR_COLS(M);
                    }
                    else if (M->ndim == 3)
                    {
                        grid_rows = M->shape[0];
                        grid_cols = M->shape[1];
                    }
                }
                else if (IS_IMAGE(*mv))
                {
                    ObjImage *img = AS_IMAGE(*mv);
                    if (img->surface)
                    {
                        grid_rows = img->surface->h;
                        grid_cols = img->surface->w;
                    }
                }
            }
            break;
        }
    }

    // border / plot area
    int border_left, border_top, border_right, border_bottom;
    int heatmap_start_x = 0, heatmap_start_y = 0;
    int heatmap_width = 0, heatmap_height = 0;
    double cell_size = 0;
    double cell_width = 0;
    double cell_height = 0;

    if (has_grid_plot && grid_rows > 0 && grid_cols > 0)
    {
        int plot_width = W - left_margin - margin - bar_space;
        int plot_height = H - 2 * margin;
        if (grid_fill_plot)
        {
            heatmap_width = plot_width;
            heatmap_height = plot_height;
            heatmap_start_x = left_margin;
            heatmap_start_y = margin;
            cell_width = (double)heatmap_width / grid_cols;
            cell_height = (double)heatmap_height / grid_rows;
            cell_size = cell_width < cell_height ? cell_width : cell_height;
        }
        else
        {
            double cw = (double)plot_width / grid_cols;
            double ch = (double)plot_height / grid_rows;
            cell_size = fmin(cw, ch);
            cell_width = cell_size;
            cell_height = cell_size;
            heatmap_width = (int)(cell_size * grid_cols);
            heatmap_height = (int)(cell_size * grid_rows);
            heatmap_start_x = left_margin + (plot_width - heatmap_width) / 2;
            heatmap_start_y = margin + (plot_height - heatmap_height) / 2;
        }
        border_left = heatmap_start_x;
        border_top = heatmap_start_y;
        border_right = heatmap_start_x + heatmap_width;
        border_bottom = heatmap_start_y + heatmap_height;
    }
    else
    {
        _map_xy(chart, chart->xmin, chart->ymax, W, H, left_margin, margin, &border_left, &border_top);
        _map_xy(chart, chart->xmax, chart->ymin, W, H, left_margin, margin, &border_right, &border_bottom);
    }

    SDL_Rect border_rect = {border_left, border_top,
                            border_right - border_left,
                            border_bottom - border_top};

    g_frame = (SDL_Rect){border_left + 1, border_top + 1,
                         border_rect.w - 1, border_rect.h - 1};
    view->cell = viewport;
    view->plot = (SDL_Rect){viewport.x + border_left, viewport.y + border_top,
                            border_rect.w, border_rect.h};

    /* Grid plots zoom and pan the data rectangle inside a fixed frame. */
    if (has_grid_plot && grid_rows > 0 && grid_cols > 0)
    {
        double cx = border_left + border_rect.w / 2.0, cy = border_top + border_rect.h / 2.0;
        heatmap_start_x = (int)lrint(cx + (heatmap_start_x - cx) * view->zoom + view->pan_x);
        heatmap_start_y = (int)lrint(cy + (heatmap_start_y - cy) * view->zoom + view->pan_y);
        heatmap_width = (int)lrint(heatmap_width * view->zoom);
        heatmap_height = (int)lrint(heatmap_height * view->zoom);
        cell_width *= view->zoom;
        cell_height *= view->zoom;
        cell_size *= view->zoom;
    }

    // Lightly tint the plot area while keeping labels and margins white.
    _set_drawColor(r, _plot_styleInt(ctx, "plot_background", 0xf7f7f7), 255);
    SDL_RenderFillRect(r, &border_rect);

    // Draw border (single rectangle, all sides same thickness)
    if (!has_grid_plot)
    {
        _set_drawColor(r, _plot_styleInt(ctx, "axis_color", 0x333333), 255);
        SDL_RenderDrawRect(r, &border_rect);
    }

    // Removed duplicate axes lines â€“ only the rectangle above is used.

    // ticks
    if (tick_font)
    {
        if (!has_grid_plot && chart->show_ticks)
        {
            _draw_axisTicks(r, chart, tick_font, W, H, left_margin, margin);
        }
    }

    // grid â€“ clipped to the *interior* of the border (so it never crosses the border)
    if (chart->show_grid && !has_grid_plot)
    {
        // Clip to area exactly one pixel inside the border
        SDL_Rect inner_rect = {
            border_left + 1,
            border_top + 1,
            (border_right - border_left) - 2,
            (border_bottom - border_top) - 2};
        // Only enable clipping if the inner rectangle has positive size
        if (inner_rect.w > 0 && inner_rect.h > 0)
        {
            SDL_RenderSetClipRect(r, &inner_rect);
            _set_drawColor(r, _plot_styleInt(ctx, "grid_color", 0xe0e0e0), 200);
            AxisTicks xt = pi_plot_AxisTicks(chart->xmin, chart->xmax, _adaptive_tickCount(W - left_margin - margin));
            AxisTicks yt = pi_plot_AxisTicks(chart->ymin, chart->ymax, _adaptive_tickCount(H - 2 * margin));
            for (int g = 0; g < xt.count; g++)
            {
                double tx = xt.first + g * xt.step;
                int px0, py0, px1, py1;
                _map_xy(chart, tx, chart->ymin, W, H, left_margin, margin, &px0, &py0);
                _map_xy(chart, tx, chart->ymax, W, H, left_margin, margin, &px1, &py1);
                _clipped_line(r, px0, py0, px1, py1);
            }
            for (int g = 0; g < yt.count; g++)
            {
                double ty = yt.first + g * yt.step;
                int px0, py0, px1, py1;
                _map_xy(chart, chart->xmin, ty, W, H, left_margin, margin, &px0, &py0);
                _map_xy(chart, chart->xmax, ty, W, H, left_margin, margin, &px1, &py1);
                _clipped_line(r, px0, py0, px1, py1);
            }
            SDL_RenderSetClipRect(r, NULL);
        }
    }

    // series loop
    int series_index = 0;
    int ns = LIST_SIZE(chart->series);

    for (int si = 0; si < ns; si++)
    {
        Value *series_val = (Value *)_list_getAt(chart->series, si);
        if (!series_val || !IS_LIST(*series_val))
            continue;
        List *items = AS_LIST(*series_val)->items;
        if (LIST_SIZE(items) < 1)
            continue;
        Value *k0 = (Value *)_list_getAt(items, 0);
        if (!k0 || !IS_STRING(*k0))
            continue;
        const char *kind = AS_CSTRING(*k0);

        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
        DrawContext dc = {r, chart, W, H, left_margin, margin, _palette_color(series_index)};
        SDL_RenderSetClipRect(r, strcmp(kind, "legend") ? &g_frame : NULL);

        if (!strcmp(kind, "legend"))
        {
            _draw_legend(&dc, items,
                         border_left, border_top, border_right, border_bottom,
                         has_grid_plot, grid_matrix, cell_size, legend_font);
        }
        else if (!strcmp(kind, "scatter"))
        {
            _draw_scatter(&dc, items);
            series_index++;
        }
        else if (!strcmp(kind, "line"))
        {
            _draw_line(&dc, items);
            series_index++;
        }
        else if (!strcmp(kind, "step"))
        {
            _draw_step(&dc, items);
            series_index++;
        }
        else if (!strcmp(kind, "bar"))
        {
            _draw_bar(&dc, items);
            series_index++;
        }
        else if (!strcmp(kind, "hist"))
        {
            _draw_hist(&dc, items);
            series_index++;
        }
        else if (!strcmp(kind, "imshow"))
        {
            _draw_imshow(&dc, items,
                         heatmap_start_x, heatmap_start_y,
                         heatmap_width, heatmap_height);
            series_index++;
        }
        else if (!strcmp(kind, "heatmap"))
        {
            _draw_heatmap(&dc, items,
                          heatmap_start_x, heatmap_start_y,
                          heatmap_width, heatmap_height,
                          cell_size,
                          border_right, border_top, border_bottom);
            series_index++;
        }
        else if (!strcmp(kind, "contour"))
        {
            _draw_contour(&dc, items,
                          heatmap_start_x, heatmap_start_y,
                          heatmap_width, heatmap_height);
            series_index++;
        }
        else if (!strcmp(kind, "quiver"))
        {
            _draw_VectorField(&dc, items, 0,
                              border_left, border_top, border_right, border_bottom);
            series_index++;
        }
        else if (!strcmp(kind, "streamplot"))
        {
            _draw_VectorField(&dc, items, 1,
                              border_left, border_top, border_right, border_bottom);
            series_index++;
        }
    }

    SDL_RenderSetClipRect(r, NULL);

    if (has_grid_plot)
    {
        if (chart->show_axes)
        {
            _set_drawColor(r, _plot_styleInt(ctx, "axis_color", 0x666666), 255);
            SDL_RenderDrawRect(r, &border_rect);
        }
        if (chart->show_ticks)
            _draw_gridAxisTicks(r, tick_font, ctx,
                                border_left, border_top, border_right, border_bottom,
                                grid_rows, grid_cols, cell_width, cell_height,
                                heatmap_start_x, heatmap_start_y, view->zoom);
    }

    int mx, my;
    SDL_GetMouseState(&mx, &my);
    mx -= viewport.x;
    my -= viewport.y;
    SDL_Point mouse = {mx, my};
    char status[96] = "x: -   y: -";
    if (SDL_PointInRect(&mouse, &border_rect) && border_rect.w > 0 && border_rect.h > 0)
    {
        double x, y;
        if (has_grid_plot && cell_width > 0 && cell_height > 0)
        {
            x = (mx - heatmap_start_x) / cell_width;
            y = (my - heatmap_start_y) / cell_height;
        }
        else
        {
            x = chart->xmin + (double)(mx - left_margin) / (W - left_margin - margin) * (chart->xmax - chart->xmin);
            y = chart->ymin + (double)(H - margin - my) / (H - 2 * margin) * (chart->ymax - chart->ymin);
        }
        snprintf(status, sizeof(status), "x: %.5g   y: %.5g", x, y);
    }
    pi_view_Status(r, H, status);

    chart->xmin = home[0];
    chart->xmax = home[1];
    chart->ymin = home[2];
    chart->ymax = home[3];

    SDL_RenderSetViewport(r, &old_viewport);
}

Value pt_show(VM *vm, int argc, Value *argv)
{
    _plain_args(vm, argc, argv, 1);
    if (argc < 1 || !IS_CHART(argv[0]))
    {
        vm_error(vm, "show() takes a chart as first argument");
        return NIL_VAL;
    }
    PiChart *chart = AS_CHART(argv[0]);
    _kw_check(vm, "show", "");
    int animated = chart->ctx && !IS_NIL(chart->ctx->frame_callback);
    if (chart->ctx && !animated)
        pt3d_Remember(chart->ctx, argv[0]);
    _plot2d_render(vm, chart);
    /* The draw loop presents animated canvases itself. */
    if (!animated && chart->ctx && chart->ctx->renderer)
        SDL_RenderPresent((SDL_Renderer *)chart->ctx->renderer);
    return argv[0];
}

void pi_plot_Redraw(PiChart *chart)
{
    if (chart->ctx && chart->ctx->vm)
        _plot2d_render(chart->ctx->vm, chart);
}

static BuiltinFunc plot_funcs[] = {
    {"chart", pt_chart},
    {"func", pt_func},
    {"scatter", pt_scatter},
    {"bar", pt_bar},
    {"line", pt_line},
    {"hist", pt_hist},
    {"step", pt_step},
    {"imshow", pt_imshow},
    {"heatmap", pt_heatmap},
    {"contour", pt_contour},
    {"quiver", pt_quiver},
    {"streamplot", pt_streamplot},
    {"show", pt_show},
    {"title", pt_title},
    {"xlabel", pt_xlabel},
    {"ylabel", pt_ylabel},
    {"tick", pt_tick},
    {"grid", pt_grid},
    {"axes", pt_axes},
    {"legend", pt_legend},
    {"subplot", pt_subplot},
};

static BuiltinConst plot_consts[] = {};
DEFINE_BUILTIN_MODULE(module_plot, "plot", plot_funcs, plot_consts);
