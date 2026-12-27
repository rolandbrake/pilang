#include "pi_plot3d.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <float.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include "pi_font.h"

#include "../pi_func.h"
#include "../pi_object.h"

#include "pi_builtin.h"
#include "pi_plot.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/*
    pi_plot3d.c
    ------------
    A small 3D plotting backend for Pilang.

    Main design decision:
    - Use a stable orthographic camera by default.
    - Normalize x, y, z into the same logical cube before projection.
    - Project axes, grid, surface, mesh, and wireframe through the same function.

    This avoids the old visual bug where the apparent 3D perspective looked skewed
    and the axes did not feel like they belonged to the same coordinate system.

    Grid placement:
    - The XY base grid lives at z = zmin (the floor).
    - The XZ grid lives at y = rows-1 (the front wall), matching the front X axis.
    - The YZ grid lives at x = 0 (the back-left wall), so it sits behind the
      surface instead of cutting through the front of it.
*/

static const int PLOT3D_MARGIN = 18;
static const int PLOT3D_X_AXIS = 0x222222;
static const int PLOT3D_GRID = 0xe2e2e2;
static const int PLOT3D_TEXT = 0x111111;
static const double PLOT3D_DATA_INSET = 0.86;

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

static void _set_drawColor(SDL_Renderer *r, int rgb, Uint8 a)
{
    SDL_SetRenderDrawColor(r,
                           (Uint8)((rgb >> 16) & 255),
                           (Uint8)((rgb >> 8) & 255),
                           (Uint8)(rgb & 255),
                           a);
}

static TTF_Font *_get_openFont(PiContext *ctx, int size)
{
    static int ttf_ready = 0;

    if (!ttf_ready)
    {
        if (TTF_Init() == 0)
            ttf_ready = 1;
        else
            return NULL;
    }

    return _plot_styleFont(ctx->vm, ctx, size);
}

static void _draw_TextAngle(SDL_Renderer *r, TTF_Font *font, const char *text,
                            int x, int y, int rgb, int center_x, int center_y,
                            double angle)
{
    if (!font || !text || !text[0])
        return;

    int old_style = TTF_GetFontStyle(font);
    TTF_SetFontStyle(font, old_style | TTF_STYLE_BOLD);

    SDL_Color color = {
        (Uint8)((rgb >> 16) & 255),
        (Uint8)((rgb >> 8) & 255),
        (Uint8)(rgb & 255),
        255};

    SDL_Surface *surface = TTF_RenderUTF8_Blended(font, text, color);

    TTF_SetFontStyle(font, old_style);

    if (!surface)
        return;

    SDL_Texture *texture = SDL_CreateTextureFromSurface(r, surface);

    int tw = surface->w, th = surface->h;

    SDL_FreeSurface(surface);

    if (!texture)
        return;

    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(texture, SDL_ScaleModeLinear);

    SDL_Rect dst = {x, y, tw, th};

    if (center_x)
        dst.x -= tw / 2;

    if (center_y)
        dst.y -= th / 2;

    if (angle == 0.0)
        SDL_RenderCopy(r, texture, NULL, &dst);
    else
        SDL_RenderCopyEx(r, texture, NULL, &dst,
                         angle, NULL, SDL_FLIP_NONE);

    SDL_DestroyTexture(texture);
}

static void _draw_TextAt(SDL_Renderer *r, TTF_Font *font, const char *text,
                         int x, int y, int rgb, int center_x, int center_y)
{
    _draw_TextAngle(r, font, text, x, y, rgb, center_x, center_y, 0.0);
}

static int _clamp_int(int value, int lo, int hi);

static void _format_tick(char *buffer, size_t size, double value, double step)
{
    if (value == 0.0 || fabs(value) < fabs(step) * 1e-8)
        snprintf(buffer, size, "0");
    else
    {
        int precision = 4;
        if (step != 0.0 && isfinite(step) && isfinite(value))
            precision = _clamp_int((int)ceil(log10(fabs(value)) - log10(fabs(step))) + 2, 4, 15);
        snprintf(buffer, size, "%.*g", precision, value);
    }
}

static int _heat_color(int cmap, double t)
{
    Uint8 R, G, B;
    _cmap_rgb(cmap, t, &R, &G, &B);
    return ((int)R << 16) | ((int)G << 8) | (int)B;
}

static int _blend_rgb(int a, int b, double t)
{
    if (t < 0.0)
        t = 0.0;
    if (t > 1.0)
        t = 1.0;

    int ar = (a >> 16) & 255;
    int ag = (a >> 8) & 255;
    int ab = a & 255;
    int br = (b >> 16) & 255;
    int bg = (b >> 8) & 255;
    int bb = b & 255;

    int rr = (int)(ar + (br - ar) * t);
    int rg = (int)(ag + (bg - ag) * t);
    int rb = (int)(ab + (bb - ab) * t);

    return (rr << 16) | (rg << 8) | rb;
}

static int _clamp_int(int value, int lo, int hi)
{
    if (value < lo)
        return lo;
    if (value > hi)
        return hi;
    return value;
}

static void _draw_ThickLine(SDL_Renderer *r, int x0, int y0, int x1, int y1, int thickness)
{
    if (thickness <= 1)
    {
        _clipped_line(r, x0, y0, x1, y1);
        return;
    }

    double dx = (double)x1 - x0;
    double dy = (double)y1 - y0;
    double len = sqrt(dx * dx + dy * dy);
    if (len < 1e-9)
        return;

    double nx = -dy / len;
    double ny = dx / len;
    /* One filled quad: offset copies of a line leave gaps on diagonals. */
    nx *= thickness / 2.0;
    ny *= thickness / 2.0;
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

static Value _make_plot3dSeries(VM *vm, PiChart3D *chart, const char *kind, List *tail)
{
    List *parts = list_create(VALUE_SIZE);
    Value kind_value = NEW_OBJ(add_obj(vm, new_pistring(strdup(kind))));
    _list_add(parts, &kind_value);

    for (int i = 0; i < LIST_SIZE(tail); i++)
    {
        Value *item = (Value *)_list_getAt(tail, i);
        _list_add(parts, item);
    }

    Object *series = new_list(parts);
    add_obj(vm, series);

    Value series_value = NEW_OBJ(series);
    _list_add(chart->series, &series_value);

    list_free(tail);
    return NEW_OBJ((Object *)chart);
}

static Value _make_plot3dTensorSeries(VM *vm, int argc, Value *argv,
                                      const char *kind,
                                      const char *chart_error,
                                      const char *tensor_error)
{
    if (argc < 1 || !IS_CHART3D(argv[0]))
    {
        vm_error(vm, chart_error);
        return NIL_VAL;
    }

    if (argc < 2 || !IS_TENSOR(argv[1]) || AS_TENSOR(argv[1])->ndim != 2)
    {
        vm_error(vm, tensor_error);
        return NIL_VAL;
    }

    PiChart3D *chart = AS_CHART3D(argv[0]);
    PlotOpts o = _read_opts(vm, kind,
                            !strcmp(kind, "surface") ? " color high_color cmap colorbar label "
                            : !strcmp(kind, "mesh")  ? " color high_color cmap colorbar label width "
                                                     : " color width ");
    List *tail = list_create(VALUE_SIZE);
    _list_add(tail, &argv[1]);

    for (int i = 2; i < argc; i++)
    {
        if (IS_NUM(argv[i]) || IS_BOOL(argv[i]))
        {
            Value option = argv[i];
            _list_add(tail, &option);
        }
    }

    _opts_append(vm, tail, &o);
    return _make_plot3dSeries(vm, chart, kind, tail);
}

Value pt3d_chart(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_CONTEXT(argv[0]))
    {
        vm_error(vm, "plot3d.chart() takes a draw context");
        return NIL_VAL;
    }

    _kw_check(vm, "chart", " title xlabel ylabel zlabel grid azimuth elevation distance ");
    PiChart3D *chart = (PiChart3D *)new_chart3d(AS_CONTEXT(argv[0]));
    Value result = NEW_OBJ(add_obj(vm, (Object *)chart));
    _kw_setText(vm, "title", &chart->title);
    _kw_setText(vm, "xlabel", &chart->xlabel);
    _kw_setText(vm, "ylabel", &chart->ylabel);
    _kw_setText(vm, "zlabel", &chart->zlabel);
    double flag;
    if (_kw_number(vm, "grid", &flag))
        chart->show_grid = flag != 0.0;
    _kw_number(vm, "azimuth", &chart->azimuth);
    _kw_number(vm, "elevation", &chart->elevation);
    _kw_number(vm, "distance", &chart->distance);
    return result;
}

Value pt3d_surface(VM *vm, int argc, Value *argv)
{
    return _make_plot3dTensorSeries(vm, argc, argv, "surface",
                                    "surface() takes a plot3d chart as first argument",
                                    "surface requires a 2d tensor as second argument");
}

Value pt3d_mesh(VM *vm, int argc, Value *argv)
{
    return _make_plot3dTensorSeries(vm, argc, argv, "mesh",
                                    "mesh() takes a plot3d chart as first argument",
                                    "mesh requires a 2d tensor as second argument");
}

Value pt3d_wireframe(VM *vm, int argc, Value *argv)
{
    return _make_plot3dTensorSeries(vm, argc, argv, "wireframe",
                                    "wireframe() takes a plot3d chart as first argument",
                                    "wireframe requires a 2d tensor as second argument");
}

Value pt3d_scatter(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_CHART3D(argv[0]))
    {
        vm_error(vm, "scatter() takes a plot3d chart as first argument");
        return NIL_VAL;
    }

    int valid_lists = argc >= 4 && IS_LIST(argv[1]) && IS_LIST(argv[2]) && IS_LIST(argv[3]);
    int valid_tensor = argc >= 2 && IS_TENSOR(argv[1]) && AS_TENSOR(argv[1])->ndim == 2 && TENSOR_COLS(AS_TENSOR(argv[1])) >= 3;

    if (!valid_lists && !valid_tensor)
    {
        vm_error(vm, "scatter requires x, y, z lists or an Nx3 tensor");
        return NIL_VAL;
    }

    PiChart3D *chart = AS_CHART3D(argv[0]);
    PlotOpts o = _read_opts(vm, "scatter", " color size alpha ");
    List *tail = list_create(VALUE_SIZE);

    int option_start = 0;
    if (valid_lists)
    {
        _list_add(tail, &argv[1]);
        _list_add(tail, &argv[2]);
        _list_add(tail, &argv[3]);
        option_start = 4;
    }
    else
    {
        _list_add(tail, &argv[1]);
        option_start = 2;
    }

    for (int i = option_start; i < argc; i++)
    {
        if (IS_NUM(argv[i]))
        {
            Value option = argv[i];
            _list_add(tail, &option);
        }
    }

    _opts_append(vm, tail, &o);
    return _make_plot3dSeries(vm, chart, "scatter", tail);
}

static Value _chart3d_label(VM *vm, int argc, Value *argv, const char *func, int which)
{
    if (argc < 1 || !IS_CHART3D(argv[0]))
    {
        vm_errorf(vm, "%s() takes a plot3d chart", func);
        return NIL_VAL;
    }
    _kw_check(vm, func, " text ");
    const char *text = argc > 1 && IS_STRING(argv[1]) ? AS_CSTRING(argv[1]) : _kw_string(vm, "text");
    if (!text)
    {
        vm_errorf(vm, "%s() takes a string", func);
        return NIL_VAL;
    }
    PiChart3D *chart = AS_CHART3D(argv[0]);
    char **slots[] = {&chart->title, &chart->xlabel, &chart->ylabel, &chart->zlabel};
    free(*slots[which]);
    *slots[which] = strdup(text);
    return argv[0];
}

Value pt3d_title(VM *vm, int argc, Value *argv)
{
    return _chart3d_label(vm, argc, argv, "title", 0);
}

Value pt3d_xlabel(VM *vm, int argc, Value *argv)
{
    return _chart3d_label(vm, argc, argv, "xlabel", 1);
}

Value pt3d_ylabel(VM *vm, int argc, Value *argv)
{
    return _chart3d_label(vm, argc, argv, "ylabel", 2);
}

Value pt3d_zlabel(VM *vm, int argc, Value *argv)
{
    return _chart3d_label(vm, argc, argv, "zlabel", 3);
}

Value pt3d_grid(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_CHART3D(argv[0]))
    {
        vm_error(vm, "grid() takes a plot3d chart");
        return NIL_VAL;
    }
    _kw_check(vm, "grid", " enabled ");
    double flag = 1.0;
    if (argc > 1)
        flag = IS_BOOL(argv[1]) ? AS_BOOL(argv[1]) : (IS_NUM(argv[1]) && AS_NUM(argv[1]) != 0.0);
    else
        _kw_number(vm, "enabled", &flag);
    AS_CHART3D(argv[0])->show_grid = flag != 0.0;
    return argv[0];
}

Value pt3d_view(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_CHART3D(argv[0]))
    {
        vm_error(vm, "view() takes a plot3d chart");
        return NIL_VAL;
    }
    _kw_check(vm, "view", " azimuth elevation distance ");
    PiChart3D *chart = AS_CHART3D(argv[0]);

    if (argc > 1 && IS_NUM(argv[1]))
        chart->azimuth = AS_NUM(argv[1]);
    if (argc > 2 && IS_NUM(argv[2]))
        chart->elevation = AS_NUM(argv[2]);
    if (argc > 3 && IS_NUM(argv[3]))
        chart->distance = AS_NUM(argv[3]);

    _kw_number(vm, "azimuth", &chart->azimuth);
    _kw_number(vm, "elevation", &chart->elevation);
    _kw_number(vm, "distance", &chart->distance);
    return argv[0];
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

static int _chart3d_HasSubplot(PiChart3D *chart)
{
    return chart && (chart->subplot_rows > 1 || chart->subplot_cols > 1);
}

void pt3d_HandleScroll(PiContext *ctx, int x, int y, double steps)
{
    pi_view_Scroll(ctx, x, y, steps);
}

Value pt3d_subplot(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_CHART3D(argv[0]))
    {
        vm_error(vm, "subplot() takes a plot3d chart as first argument");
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

    PiChart3D *chart = AS_CHART3D(argv[0]);
    chart->subplot_rows = rows;
    chart->subplot_cols = cols;
    chart->subplot_index = index;
    return argv[0];
}

typedef struct
{
    double x, y, z;
} Vec3;

typedef struct
{
    double x, y;
    double depth;
} Point2D;

typedef struct
{
    double azimuth;
    double elevation;
    double ca, sa, ce, se;
    double sx, sy, sz;
    int cx, cy;
    double scale;
} Projector3D;

typedef struct
{
    PiTensor *M;
    double zmin, zmax;
    double xmin, xmax;
    double ymin, ymax;
    double rows, cols;
} SurfaceData;

static Vec3 _makeVec3(double x, double y, double z)
{
    Vec3 v;
    v.x = x;
    v.y = y;
    v.z = z;
    return v;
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

    if (!isfinite(*zmin) || !isfinite(*zmax))
    {
        *zmin = 0.0;
        *zmax = 1.0;
    }

    if (*zmax <= *zmin)
        *zmax = *zmin + 1e-9;
}

static double _tensor_at(PiTensor *M, int row, int col)
{
    int idx[2] = {row, col};
    return tensor_get(M, idx);
}

static Vec3 _normalize_DataPoint(SurfaceData *data, double x, double y, double z)
{
    double nx = 0.0;
    double ny = 0.0;
    double nz = 0.0;

    if (data->xmax > data->xmin)
        nx = ((x - data->xmin) / (data->xmax - data->xmin)) * 2.0 - 1.0;

    if (data->ymax > data->ymin)
        ny = ((y - data->ymin) / (data->ymax - data->ymin)) * 2.0 - 1.0;

    nz = ((z - data->zmin) / (data->zmax - data->zmin)) * 2.0 - 1.0;

    /* z is visually compressed a little so labels and axes do not explode. */
    nz *= 0.72;

    return _makeVec3(nx, ny, nz);
}

static Point2D _project_vec(Projector3D *p, Vec3 v)
{
    /*
        Explicit 3D-to-2D orthographic projection.

        This replaces the previous rotate_z + rotate_x path because it was hard
        to reason about and made the z-axis appear flipped for some views.

        Screen convention:
        - larger screen y goes downward
        - larger data z must always move upward on screen
        - x and y rotate around z by azimuth
        - elevation tilts the ground plane down
    */
    double ca = p->ca, sa = p->sa;
    double ce = p->ce, se = p->se;

    double sx = v.x * ca - v.y * sa;
    double sy = v.x * sa * se + v.y * ca * se - v.z * ce;
    double depth = v.x * sa * ce + v.y * ca * ce + v.z * se;

    Point2D out;
    out.x = p->cx + sx * p->scale;
    out.y = p->cy + sy * p->scale;
    out.depth = depth;
    return out;
}

static Point2D _project_data(Projector3D *p, SurfaceData *data, double x, double y, double z)
{
    return _project_vec(p, _normalize_DataPoint(data, x, y, z));
}

static Point2D _project_PlotData(Projector3D *p, SurfaceData *data, double x, double y, double z)
{
    Vec3 v = _normalize_DataPoint(data, x, y, z);
    v.x *= PLOT3D_DATA_INSET;
    v.y *= PLOT3D_DATA_INSET;
    v.z *= PLOT3D_DATA_INSET;
    return _project_vec(p, v);
}

/* Data point under the mouse (viewport coordinates): nearest one, front first. */
static struct
{
    int mx, my, found;
    double depth, x, y, z;
} pick;

static void _pick_point(Point2D p, double x, double y, double z)
{
    double dx = p.x - pick.mx, dy = p.y - pick.my;
    if (dx * dx + dy * dy > 100.0 || (pick.found && p.depth <= pick.depth))
        return;
    pick.found = 1;
    pick.depth = p.depth;
    pick.x = x;
    pick.y = y;
    pick.z = z;
}

/* If the mouse is inside this triangle, interpolates the data point under it.
   Each q is {x, y, z}. */
static void _pick_triangle(Point2D a, Point2D b, Point2D c,
                           const double *qa, const double *qb, const double *qc)
{
    double area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (fabs(area) < 1e-9)
        return;
    double wb = ((pick.mx - a.x) * (c.y - a.y) - (pick.my - a.y) * (c.x - a.x)) / area;
    double wc = ((b.x - a.x) * (pick.my - a.y) - (b.y - a.y) * (pick.mx - a.x)) / area;
    double wa = 1.0 - wb - wc;
    if (wa < -1e-9 || wb < -1e-9 || wc < -1e-9)
        return;
    double depth = wa * a.depth + wb * b.depth + wc * c.depth;
    if (pick.found && depth <= pick.depth)
        return;
    pick.found = 1;
    pick.depth = depth;
    pick.x = wa * qa[0] + wb * qb[0] + wc * qc[0];
    pick.y = wa * qa[1] + wb * qb[1] + wc * qc[1];
    pick.z = wa * qa[2] + wb * qb[2] + wc * qc[2];
}

static Projector3D _make_projector(PiChart3D *chart, SDL_Rect plot)
{
    Projector3D p;

    /*
        Defaults are intentionally isometric-like.
        The user may override with plot3d.view(chart, azimuth, elevation).
    */
    double az = chart->azimuth;
    double el = chart->elevation;

    if (fabs(az) < 1e-9 && fabs(el) < 1e-9)
    {
        az = -45.0;
        el = 32.0;
    }

    p.azimuth = az * M_PI / 180.0;
    p.elevation = el * M_PI / 180.0;
    p.ca = cos(p.azimuth);
    p.sa = sin(p.azimuth);
    p.ce = cos(p.elevation);
    p.se = sin(p.elevation);

    p.cx = plot.x + plot.w / 2;
    /* True visual center. Keep enough bottom margin for Y/X ticks and labels. */
    p.cy = plot.y + (int)(plot.h * 0.50);
    p.scale = fmin(plot.w * 0.30, plot.h * 0.35) * chart->zoom;

    p.sx = 1.0;
    p.sy = 1.0;
    p.sz = 1.0;

    return p;
}

typedef struct
{
    Point2D p[4];
    double zavg;
    double depth;
    int color;
} Face3D;

static void _fill_triangle(SDL_Renderer *r, int x0, int y0, int x1, int y1, int x2, int y2)
{
    SDL_Color c;
    SDL_GetRenderDrawColor(r, &c.r, &c.g, &c.b, &c.a);
    SDL_Vertex v[3] = {
        {{(float)x0, (float)y0}, c, {0, 0}},
        {{(float)x1, (float)y1}, c, {0, 0}},
        {{(float)x2, (float)y2}, c, {0, 0}}};
    SDL_RenderGeometry(r, NULL, v, 3, NULL, 0);
}

static double _edge_value(Point2D a, Point2D b, double x, double y)
{
    return (x - a.x) * (b.y - a.y) - (y - a.y) * (b.x - a.x);
}

static void _draw_DepthTriangle(Uint32 *pix, double *zbuf, int W, int H,
                                Point2D a, Point2D b, Point2D c, int color)
{
    double area = _edge_value(a, b, c.x, c.y);
    if (fabs(area) < 1e-9)
        return;

    int min_x = (int)floor(fmin(a.x, fmin(b.x, c.x)));
    int max_x = (int)ceil(fmax(a.x, fmax(b.x, c.x)));
    int min_y = (int)floor(fmin(a.y, fmin(b.y, c.y)));
    int max_y = (int)ceil(fmax(a.y, fmax(b.y, c.y)));

    if (min_x < 0)
        min_x = 0;
    if (min_y < 0)
        min_y = 0;
    if (max_x >= W)
        max_x = W - 1;
    if (max_y >= H)
        max_y = H - 1;

    double inv_area = 1.0 / area;
    Uint32 argb = 0xFF000000u | ((Uint32)color & 0xFFFFFFu);

    for (int y = min_y; y <= max_y; y++)
    {
        for (int x = min_x; x <= max_x; x++)
        {
            double px = x + 0.5;
            double py = y + 0.5;
            double w0 = _edge_value(b, c, px, py) * inv_area;
            double w1 = _edge_value(c, a, px, py) * inv_area;
            double w2 = _edge_value(a, b, px, py) * inv_area;

            if (w0 < -1e-9 || w1 < -1e-9 || w2 < -1e-9)
                continue;

            double depth = a.depth * w0 + b.depth * w1 + c.depth * w2;
            int zi = y * W + x;
            if (depth <= zbuf[zi])
                continue;

            zbuf[zi] = depth;
            pix[zi] = argb;
        }
    }
}

static void _draw_DepthFace(Uint32 *pix, double *zbuf, int W, int H, Face3D *f)
{
    _draw_DepthTriangle(pix, zbuf, W, H, f->p[0], f->p[1], f->p[2], f->color);
    _draw_DepthTriangle(pix, zbuf, W, H, f->p[0], f->p[2], f->p[3], f->color);
}

static void _draw_AxisLine(SDL_Renderer *r, Point2D a, Point2D b, int color, int thickness)
{
    _set_drawColor(r, color, 255);
    _draw_ThickLine(r,
                    (int)lrint(a.x), (int)lrint(a.y),
                    (int)lrint(b.x), (int)lrint(b.y),
                    thickness);
}

static void _fill_quad(SDL_Renderer *r, Point2D a, Point2D b, Point2D c, Point2D d)
{
    _fill_triangle(r,
                   (int)lrint(a.x), (int)lrint(a.y),
                   (int)lrint(b.x), (int)lrint(b.y),
                   (int)lrint(c.x), (int)lrint(c.y));

    _fill_triangle(r,
                   (int)lrint(a.x), (int)lrint(a.y),
                   (int)lrint(c.x), (int)lrint(c.y),
                   (int)lrint(d.x), (int)lrint(d.y));
}

static void _draw_AxisGrid(SDL_Renderer *r, PiChart3D *chart,
                           Projector3D *proj, SurfaceData *data)
{
    if (!chart->show_grid)
        return;

    const int tick_count = 6;

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);

    /*
        Draw the three axis planes that surround the surface. The two side
        panes sit on the walls at y = 0 (XZ) and x = cols - 1 (YZ), sharing
        the corner (x = cols - 1, y = 0).

        - XY base plane at z = zmin (the floor under the surface)
        - XZ side plane at y = 0
        - YZ side plane at x = cols - 1, shared by the Y and Z axes, with
          Y to the right of Z.

        Each plane is first filled with a very light gray pane, then a
        slightly darker gray grid is drawn on top so the panels read as
        soft, filled reference panels (like matplotlib's pane fill) rather
        than a bare set of gray strokes on white.
    */
    Point2D xy_a = _project_data(proj, data, data->xmin, data->ymin, data->zmin);
    Point2D xy_b = _project_data(proj, data, data->xmax, data->ymin, data->zmin);
    Point2D xy_c = _project_data(proj, data, data->xmax, data->ymax, data->zmin);
    Point2D xy_d = _project_data(proj, data, data->xmin, data->ymax, data->zmin);

    Point2D xz_a = _project_data(proj, data, data->xmin, data->ymin, data->zmin);
    Point2D xz_b = _project_data(proj, data, data->xmax, data->ymin, data->zmin);
    Point2D xz_c = _project_data(proj, data, data->xmax, data->ymin, data->zmax);
    Point2D xz_d = _project_data(proj, data, data->xmin, data->ymin, data->zmax);

    Point2D yz_a = _project_data(proj, data, data->xmax, data->ymin, data->zmin);
    Point2D yz_b = _project_data(proj, data, data->xmax, data->ymax, data->zmin);
    Point2D yz_c = _project_data(proj, data, data->xmax, data->ymax, data->zmax);
    Point2D yz_d = _project_data(proj, data, data->xmax, data->ymin, data->zmax);

    _set_drawColor(r, _plot_styleInt(chart->ctx, "plot_background", 0xf2f2f2), 255);
    _fill_quad(r, xy_a, xy_b, xy_c, xy_d);
    _fill_quad(r, xz_a, xz_b, xz_c, xz_d);
    _fill_quad(r, yz_a, yz_b, yz_c, yz_d);

    _set_drawColor(r, _plot_styleInt(chart->ctx, "grid_color", PLOT3D_GRID), 255);

    for (int i = 0; i <= tick_count; i++)
    {
        double t = (double)i / (double)tick_count;
        double x = data->xmin + (data->xmax - data->xmin) * t;
        double y = data->ymin + (data->ymax - data->ymin) * t;
        double z = data->zmin + (data->zmax - data->zmin) * t;

        /* XY base grid (floor) */
        Point2D xy_x0 = _project_data(proj, data, x, data->ymin, data->zmin);
        Point2D xy_x1 = _project_data(proj, data, x, data->ymax, data->zmin);
        Point2D xy_y0 = _project_data(proj, data, data->xmin, y, data->zmin);
        Point2D xy_y1 = _project_data(proj, data, data->xmax, y, data->zmin);

        _clipped_line(r, (int)lrint(xy_x0.x), (int)lrint(xy_x0.y),
                      (int)lrint(xy_x1.x), (int)lrint(xy_x1.y));
        _clipped_line(r, (int)lrint(xy_y0.x), (int)lrint(xy_y0.y),
                      (int)lrint(xy_y1.x), (int)lrint(xy_y1.y));

        /* XZ side grid, at y = 0. */
        Point2D xz_x0 = _project_data(proj, data, x, data->ymin, data->zmin);
        Point2D xz_x1 = _project_data(proj, data, x, data->ymin, data->zmax);
        Point2D xz_z0 = _project_data(proj, data, data->xmin, data->ymin, z);
        Point2D xz_z1 = _project_data(proj, data, data->xmax, data->ymin, z);

        _clipped_line(r, (int)lrint(xz_x0.x), (int)lrint(xz_x0.y),
                      (int)lrint(xz_x1.x), (int)lrint(xz_x1.y));
        _clipped_line(r, (int)lrint(xz_z0.x), (int)lrint(xz_z0.y),
                      (int)lrint(xz_z1.x), (int)lrint(xz_z1.y));

        /* YZ side grid, at x = cols - 1. Shared by Y and Z axes, with Y to
           the right of Z. */
        Point2D yz_y0 = _project_data(proj, data, data->xmax, y, data->zmin);
        Point2D yz_y1 = _project_data(proj, data, data->xmax, y, data->zmax);
        Point2D yz_z0 = _project_data(proj, data, data->xmax, data->ymin, z);
        Point2D yz_z1 = _project_data(proj, data, data->xmax, data->ymax, z);

        _clipped_line(r, (int)lrint(yz_y0.x), (int)lrint(yz_y0.y),
                      (int)lrint(yz_y1.x), (int)lrint(yz_y1.y));
        _clipped_line(r, (int)lrint(yz_z0.x), (int)lrint(yz_z0.y),
                      (int)lrint(yz_z1.x), (int)lrint(yz_z1.y));
    }

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
}

static void _draw_AxisPlain(SDL_Renderer *r, Point2D a, Point2D b, int color)
{
    /* Thin neutral axes, no arrowheads. */
    _draw_AxisLine(r, a, b, color, 1);
}

static void _draw_AxisTickLabel(SDL_Renderer *r, TTF_Font *font,
                                Point2D p, double nx, double ny,
                                const char *text, int color, int text_color,
                                SDL_Rect *occupied, int *occupied_count, SDL_Rect view)
{
    /*
        nx, ny is a fixed, pre-computed outward screen-space direction for
        this axis (NOT derived from the local tangent of the axis line at
        p). Using a fixed outward direction keeps every tick mark and label
        pointing the same way along an axis, regardless of where the tick
        sits, and keeps them perpendicular-looking and outside the plot
        area instead of drifting back toward the data.
    */
    _set_drawColor(r, color, 255);
    _clipped_line(r,
                  (int)lrint(p.x - nx * 4.0),
                  (int)lrint(p.y - ny * 4.0),
                  (int)lrint(p.x + nx * 4.0),
                  (int)lrint(p.y + ny * 4.0));

    if (font && text)
    {
        int lx = (int)lrint(p.x + nx * 18.0);
        int ly = (int)lrint(p.y + ny * 18.0);
        int w, h;
        if (TTF_SizeUTF8(font, text, &w, &h) != 0)
            return;
        SDL_Rect box = {lx - w / 2 - 3, ly - h / 2 - 3, w + 6, h + 6};
        if (box.x < 0 || box.y < 0 || box.x + box.w > view.w || box.y + box.h > view.h)
            return;
        for (int i = 0; i < *occupied_count; i++)
            if (SDL_HasIntersection(&box, &occupied[i]))
                return;
        occupied[(*occupied_count)++] = box;
        _draw_TextAt(r, font, text, lx, ly, text_color, 1, 1);
    }
}

static void _draw_AxesTicksLabels(SDL_Renderer *r, TTF_Font *font,
                                  PiChart3D *chart, Projector3D *proj,
                                  SurfaceData *data)
{
    /*
        X is drawn on the front floor edge (high y). Y is drawn on the
        back floor edge (x = 0), and Z is drawn on the back-left vertical
        edge (x = 0, y = 0), matching the YZ grid plane drawn at x = 0 in
        draw_axis_grid().

        All ticks are projected from real 3D positions on those axes.
        This keeps tick labels, tick marks, and axis lines consistent.

        Tick marks and axis-name labels use a FIXED outward screen-space
        direction per axis (computed once, below) rather than a per-point
        tangent normal. This keeps every tick perpendicular-looking and
        keeps every label outside the plot area, regardless of where along
        the axis it sits.
    */
    Point2D O = _project_data(proj, data, data->xmin, data->ymin, data->zmin);
    Point2D X0 = _project_data(proj, data, data->xmin, data->ymax, data->zmin);
    Point2D X = _project_data(proj, data, data->xmax, data->ymax, data->zmin);
    Point2D Y = _project_data(proj, data, data->xmin, data->ymax, data->zmin);
    Point2D Z = _project_data(proj, data, data->xmin, data->ymin, data->zmax);

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);

    int axis_color = _plot_styleInt(chart->ctx, "axis_color", PLOT3D_X_AXIS);
    int text_color = _plot_styleInt(chart->ctx, "text_color", PLOT3D_X_AXIS);
    _draw_AxisPlain(r, X0, X, axis_color);
    _draw_AxisPlain(r, O, Y, axis_color);
    _draw_AxisPlain(r, O, Z, axis_color);

    /*
        Fixed outward directions, derived from the screen-space center of
        the plotted cube. "Outward" means away from the cube's screen
        center, so ticks/labels always point away from the data toward
        the empty margin.
    */
    Point2D center = _project_data(proj, data,
                                   (data->xmin + data->xmax) * 0.5,
                                   (data->ymin + data->ymax) * 0.5,
                                   (data->zmin + data->zmax) * 0.5);

    double xnx, xny, ynx, yny, znx, zny;

    /* X axis direction (X0 -> X); outward = perpendicular, away from center. */
    {
        double dx = X.x - X0.x, dy = X.y - X0.y;
        double len = sqrt(dx * dx + dy * dy);
        if (len < 1e-9) len = 1.0;
        dx /= len;
        dy /= len;
        double n1x = -dy, n1y = dx;
        double mx = (X0.x + X.x) * 0.5, my = (X0.y + X.y) * 0.5;
        double toward = (mx - center.x) * n1x + (my - center.y) * n1y;
        if (toward < 0)
        {
            n1x = -n1x;
            n1y = -n1y;
        }
        xnx = n1x;
        xny = n1y;
    }

    /* Y axis direction (O -> Y); outward = perpendicular, away from center. */
    {
        double dx = Y.x - O.x, dy = Y.y - O.y;
        double len = sqrt(dx * dx + dy * dy);
        if (len < 1e-9) len = 1.0;
        dx /= len;
        dy /= len;
        double n1x = -dy, n1y = dx;
        double mx = (O.x + Y.x) * 0.5, my = (O.y + Y.y) * 0.5;
        double toward = (mx - center.x) * n1x + (my - center.y) * n1y;
        if (toward < 0)
        {
            n1x = -n1x;
            n1y = -n1y;
        }
        ynx = n1x;
        yny = n1y;
    }

    /* Z axis direction (O -> Z); outward = perpendicular, away from center. */
    {
        double dx = Z.x - O.x, dy = Z.y - O.y;
        double len = sqrt(dx * dx + dy * dy);
        if (len < 1e-9) len = 1.0;
        dx /= len;
        dy /= len;
        double n1x = -dy, n1y = dx;
        double mx = (O.x + Z.x) * 0.5, my = (O.y + Z.y) * 0.5;
        double toward = (mx - center.x) * n1x + (my - center.y) * n1y;
        if (toward < 0)
        {
            n1x = -n1x;
            n1y = -n1y;
        }
        znx = n1x;
        zny = n1y;
    }

    char label[64];
    const int tick_count = 4;
    SDL_Rect view;
    SDL_RenderGetViewport(r, &view);
    SDL_Rect occupied[18];
    int occupied_count = 0;
    if (font)
    {
        const char *names[] = {chart->xlabel ? chart->xlabel : "X", chart->ylabel ? chart->ylabel : "Y", chart->zlabel ? chart->zlabel : "Z"};
        Point2D mids[] = {
            _project_data(proj, data, (data->xmin + data->xmax) * 0.5, data->ymax, data->zmin),
            _project_data(proj, data, data->xmin, (data->ymin + data->ymax) * 0.5, data->zmin),
            _project_data(proj, data, data->xmin, data->ymin, (data->zmin + data->zmax) * 0.5)};
        double nx[] = {xnx, ynx, znx}, ny[] = {xny, yny, zny};
        for (int i = 0; i < 3; i++)
        {
            int w, h;
            if (TTF_SizeUTF8(font, names[i], &w, &h) != 0) continue;
            if (i == 2) { int tmp = w; w = h; h = tmp; }
            double distance = i == 2 ? 46.0 : 40.0;
            occupied[occupied_count++] = (SDL_Rect){(int)lrint(mids[i].x + nx[i] * distance) - w / 2 - 3,
                                                    (int)lrint(mids[i].y + ny[i] * distance) - h / 2 - 3, w + 6, h + 6};
        }
    }

    for (int i = 0; i <= tick_count; i++)
    {
        double t = (double)i / (double)tick_count;

        double xv = data->xmin + (data->xmax - data->xmin) * t;
        Point2D px = _project_data(proj, data, xv, data->ymax, data->zmin);
        _format_tick(label, sizeof(label), xv, (data->xmax - data->xmin) / tick_count);
        _draw_AxisTickLabel(r, font, px, xnx, xny, label, axis_color, text_color, occupied, &occupied_count, view);

        double yv = data->ymin + (data->ymax - data->ymin) * t;
        Point2D py = _project_data(proj, data, data->xmin, yv, data->zmin);
        _format_tick(label, sizeof(label), yv, (data->ymax - data->ymin) / tick_count);
        _draw_AxisTickLabel(r, font, py, ynx, yny, label, axis_color, text_color, occupied, &occupied_count, view);

        double zv = data->zmin + (data->zmax - data->zmin) * t;
        Point2D pz = _project_data(proj, data, data->xmin, data->ymin, zv);
        _format_tick(label, sizeof(label), zv, (data->zmax - data->zmin) / tick_count);
        _draw_AxisTickLabel(r, font, pz, znx, zny, label, axis_color, text_color, occupied, &occupied_count, view);
    }

    if (font)
    {
        const char *xl = chart->xlabel ? chart->xlabel : "X";
        const char *yl = chart->ylabel ? chart->ylabel : "Y";
        const char *zl = chart->zlabel ? chart->zlabel : "Z";

        /* Midpoints of each axis, in data space, pushed further outward
           than ticks (using the same fixed outward directions) so the
           axis name clears the tick labels. */
        double midx = (data->xmin + data->xmax) * 0.5;
        double midy = (data->ymin + data->ymax) * 0.5;
        double midz = data->zmin + (data->zmax - data->zmin) * 0.5;

        Point2D Xm = _project_data(proj, data, midx, data->ymax, data->zmin);
        Point2D Ym = _project_data(proj, data, data->xmin, midy, data->zmin);
        Point2D Zm = _project_data(proj, data, data->xmin, data->ymin, midz);

        _draw_TextAt(r, font, xl,
                     (int)lrint(Xm.x + xnx * 40.0),
                     (int)lrint(Xm.y + xny * 40.0),
                     text_color, 1, 1);

        _draw_TextAt(r, font, yl,
                     (int)lrint(Ym.x + ynx * 40.0),
                     (int)lrint(Ym.y + yny * 40.0),
                     text_color, 1, 1);

        _draw_TextAngle(r, font, zl,
                        (int)lrint(Zm.x + znx * 46.0),
                        (int)lrint(Zm.y + zny * 46.0),
                        text_color, 1, 1, -90.0);
    }

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
}

typedef struct
{
    int line_color;
    int low_color;
    int high_color;
    int custom_heatmap;
    int show_colorbar;
    int cmap;
    int width;
    char label[64];
} Plot3DSeriesStyle;

static Plot3DSeriesStyle _series_style(List *items, int fallback)
{
    Plot3DSeriesStyle style;
    style.line_color = fallback;
    PlotOpts o = _opts_of(items);
    style.cmap = (int)_opt(&o, OPT_CMAP, 0);
    style.width = _clamp_int((int)_opt(&o, OPT_WIDTH, 1), 1, 64);
    snprintf(style.label, sizeof(style.label), "%s", o.label);
    style.low_color = _heat_color(style.cmap, 0.0);
    style.high_color = _heat_color(style.cmap, 1.0);
    style.custom_heatmap = 0;
    style.show_colorbar = 0;

    int color_count = 0;
    for (int i = 2; i < LIST_SIZE(items); i++)
    {
        Value *cv = (Value *)_list_getAt(items, i);
        if (cv && IS_NUM(*cv))
        {
            int color = (int)AS_NUM(*cv);
            if (color_count == 0)
            {
                style.line_color = color;
                style.low_color = color;
            }
            else if (color_count == 1)
            {
                style.high_color = color;
                style.custom_heatmap = 1;
            }
            color_count++;
        }
        else if (cv && IS_BOOL(*cv))
        {
            style.show_colorbar = AS_BOOL(*cv);
        }
    }

    if (!isnan(o.v[OPT_COLOR]))
    {
        style.line_color = (int)o.v[OPT_COLOR];
        style.low_color = style.line_color;
    }
    if (!isnan(o.v[OPT_HIGH_COLOR]))
    {
        style.high_color = (int)o.v[OPT_HIGH_COLOR];
        style.custom_heatmap = 1;
    }
    style.show_colorbar = _opt(&o, OPT_COLORBAR, style.show_colorbar) != 0.0;

    return style;
}

static int _heatmap_StyleColor(Plot3DSeriesStyle *style, double t)
{
    if (style->custom_heatmap)
        return _blend_rgb(style->low_color, style->high_color, t);
    return _heat_color(style->cmap, t);
}

static void _draw_colorbar(SDL_Renderer *r, PiContext *ctx, SurfaceData *data, Plot3DSeriesStyle *style)
{
    SDL_Rect view;
    SDL_RenderGetViewport(r, &view); /* stays inside the subplot cell */

    int height = (int)lrint(view.h * 0.55);
    _plot_colorbar(r, ctx, view.w - PLOT_COLORBAR_SPACE, (view.h - height) / 2, height,
                   data->zmin, data->zmax, style->cmap,
                   style->custom_heatmap ? style->low_color : -1,
                   style->custom_heatmap ? style->high_color : -1,
                   style->label, view.w - 2);
}

typedef struct
{
    double x, y, z;
    Point2D p;
    int color;
    int radius;
    Uint8 alpha;
} ScatterPoint3D;

static int _compare_ScatterBackToFront(const void *a, const void *b)
{
    const ScatterPoint3D *pa = (const ScatterPoint3D *)a;
    const ScatterPoint3D *pb = (const ScatterPoint3D *)b;

    if (pa->p.depth < pb->p.depth)
        return -1;
    if (pa->p.depth > pb->p.depth)
        return 1;
    return 0;
}

static void _draw_FilledCircle(SDL_Renderer *r, int cx, int cy, int radius, int fill, Uint8 alpha, int border)
{
    if (radius < 1)
        radius = 1;

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    _set_drawColor(r, fill, alpha);
    for (int dy = -radius; dy <= radius; dy++)
    {
        int dx = (int)floor(sqrt((double)(radius * radius - dy * dy)));
        _clipped_line(r, cx - dx, cy + dy, cx + dx, cy + dy);
    }

    _set_drawColor(r, border, 180);
    for (int a = 0; a < 360; a += 12)
    {
        double rad = (double)a * M_PI / 180.0;
        int x = cx + (int)lrint(cos(rad) * radius);
        int y = cy + (int)lrint(sin(rad) * radius);
        SDL_RenderDrawPoint(r, x, y);
    }
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
}

static int _scatter_count(List *items)
{
    if (LIST_SIZE(items) >= 4 &&
        IS_LIST(*(Value *)_list_getAt(items, 1)) &&
        IS_LIST(*(Value *)_list_getAt(items, 2)) &&
        IS_LIST(*(Value *)_list_getAt(items, 3)))
    {
        PiList *xl = AS_LIST(*(Value *)_list_getAt(items, 1));
        PiList *yl = AS_LIST(*(Value *)_list_getAt(items, 2));
        PiList *zl = AS_LIST(*(Value *)_list_getAt(items, 3));
        int n = LIST_SIZE(xl->items);
        if (LIST_SIZE(yl->items) < n)
            n = LIST_SIZE(yl->items);
        if (LIST_SIZE(zl->items) < n)
            n = LIST_SIZE(zl->items);
        return n;
    }

    if (LIST_SIZE(items) >= 2 && IS_TENSOR(*(Value *)_list_getAt(items, 1)))
    {
        PiTensor *T = AS_TENSOR(*(Value *)_list_getAt(items, 1));
        if (T->ndim == 2 && TENSOR_COLS(T) >= 3)
            return TENSOR_ROWS(T);
    }

    return 0;
}

static int _scatter_PointAt(List *items, int i, double *x, double *y, double *z)
{
    if (LIST_SIZE(items) >= 4 &&
        IS_LIST(*(Value *)_list_getAt(items, 1)) &&
        IS_LIST(*(Value *)_list_getAt(items, 2)) &&
        IS_LIST(*(Value *)_list_getAt(items, 3)))
    {
        PiList *xl = AS_LIST(*(Value *)_list_getAt(items, 1));
        PiList *yl = AS_LIST(*(Value *)_list_getAt(items, 2));
        PiList *zl = AS_LIST(*(Value *)_list_getAt(items, 3));
        Value *vx = (Value *)_list_getAt(xl->items, i);
        Value *vy = (Value *)_list_getAt(yl->items, i);
        Value *vz = (Value *)_list_getAt(zl->items, i);

        if (!vx || !vy || !vz || !IS_NUM(*vx) || !IS_NUM(*vy) || !IS_NUM(*vz))
            return 0;

        *x = AS_NUM(*vx);
        *y = AS_NUM(*vy);
        *z = AS_NUM(*vz);
        return isfinite(*x) && isfinite(*y) && isfinite(*z);
    }

    if (LIST_SIZE(items) >= 2 && IS_TENSOR(*(Value *)_list_getAt(items, 1)))
    {
        PiTensor *T = AS_TENSOR(*(Value *)_list_getAt(items, 1));
        if (T->ndim != 2 || TENSOR_COLS(T) < 3)
            return 0;

        *x = tensor_get(T, (int[]){i, 0});
        *y = tensor_get(T, (int[]){i, 1});
        *z = tensor_get(T, (int[]){i, 2});
        return isfinite(*x) && isfinite(*y) && isfinite(*z);
    }

    return 0;
}

static int _scatter_OptionStart(List *items)
{
    if (LIST_SIZE(items) >= 4 && IS_LIST(*(Value *)_list_getAt(items, 1)))
        return 4;
    return 2;
}

static int _scatter_color(List *items, int fallback)
{
    PlotOpts o = _opts_of(items);
    if (!isnan(o.v[OPT_COLOR]))
        return (int)o.v[OPT_COLOR];
    int start = _scatter_OptionStart(items);
    if (LIST_SIZE(items) > start)
    {
        Value *cv = (Value *)_list_getAt(items, start);
        if (cv && IS_NUM(*cv))
            return (int)AS_NUM(*cv);
    }
    return fallback;
}

static int _scatter_radius(List *items, int fallback)
{
    PlotOpts o = _opts_of(items);
    if (o.v[OPT_SIZE] >= 1)
        return _clamp_int((int)o.v[OPT_SIZE], 1, 100);
    int start = _scatter_OptionStart(items);
    if (LIST_SIZE(items) > start + 1)
    {
        Value *sv = (Value *)_list_getAt(items, start + 1);
        if (sv && IS_NUM(*sv))
        {
            int radius = (int)lrint(AS_NUM(*sv));
            if (radius > 0)
                return radius;
        }
    }
    return fallback;
}

static int _plot3d_PaletteColor(int index)
{
    static const int colors[] = {
        0x2563eb,
        0xdc2626,
        0x16a34a,
        0xf59e0b,
        0x7c3aed,
        0x0891b2,
        0xdb2777,
        0x4b5563,
    };
    return colors[index % (int)(sizeof(colors) / sizeof(colors[0]))];
}

static int _collect_ScatterBounds(PiChart3D *chart, SurfaceData *data)
{
    data->M = NULL;
    data->rows = 2.0;
    data->cols = 2.0;
    data->xmin = INFINITY;
    data->xmax = -INFINITY;
    data->ymin = INFINITY;
    data->ymax = -INFINITY;
    data->zmin = INFINITY;
    data->zmax = -INFINITY;

    int found = 0;
    for (int si = 0; si < LIST_SIZE(chart->series); si++)
    {
        Value *series_val = (Value *)_list_getAt(chart->series, si);
        if (!series_val || !IS_LIST(*series_val))
            continue;

        List *items = AS_LIST(*series_val)->items;
        if (LIST_SIZE(items) < 1)
            continue;

        Value *kind_val = (Value *)_list_getAt(items, 0);
        if (!kind_val || !IS_STRING(*kind_val) || strcmp(AS_CSTRING(*kind_val), "scatter") != 0)
            continue;

        int n = _scatter_count(items);
        for (int i = 0; i < n; i++)
        {
            double x, y, z;
            if (!_scatter_PointAt(items, i, &x, &y, &z))
                continue;

            if (x < data->xmin)
                data->xmin = x;
            if (x > data->xmax)
                data->xmax = x;
            if (y < data->ymin)
                data->ymin = y;
            if (y > data->ymax)
                data->ymax = y;
            if (z < data->zmin)
                data->zmin = z;
            if (z > data->zmax)
                data->zmax = z;
            found = 1;
        }
    }

    if (!found || !isfinite(data->xmin) || !isfinite(data->xmax) ||
        !isfinite(data->ymin) || !isfinite(data->ymax) ||
        !isfinite(data->zmin) || !isfinite(data->zmax))
        return 0;

    if (data->xmax <= data->xmin)
        data->xmax = data->xmin + 1e-9;
    if (data->ymax <= data->ymin)
        data->ymax = data->ymin + 1e-9;
    if (data->zmax <= data->zmin)
        data->zmax = data->zmin + 1e-9;

    return 1;
}

static void _draw_AllScatter3d(SDL_Renderer *r, TTF_Font *font,
                               PiChart3D *chart, Projector3D *proj)
{
    SurfaceData data;
    if (!_collect_ScatterBounds(chart, &data))
        return;

    int total = 0;
    for (int si = 0; si < LIST_SIZE(chart->series); si++)
    {
        Value *series_val = (Value *)_list_getAt(chart->series, si);
        if (!series_val || !IS_LIST(*series_val))
            continue;
        List *items = AS_LIST(*series_val)->items;
        if (LIST_SIZE(items) < 1)
            continue;
        Value *kind_val = (Value *)_list_getAt(items, 0);
        if (kind_val && IS_STRING(*kind_val) && strcmp(AS_CSTRING(*kind_val), "scatter") == 0)
            total += _scatter_count(items);
    }

    if (total <= 0)
        return;

    ScatterPoint3D *points = (ScatterPoint3D *)malloc(sizeof(ScatterPoint3D) * (size_t)total);
    if (!points)
        return;

    int count = 0;
    int scatter_series_index = 0;
    for (int si = 0; si < LIST_SIZE(chart->series); si++)
    {
        Value *series_val = (Value *)_list_getAt(chart->series, si);
        if (!series_val || !IS_LIST(*series_val))
            continue;

        List *items = AS_LIST(*series_val)->items;
        if (LIST_SIZE(items) < 1)
            continue;

        Value *kind_val = (Value *)_list_getAt(items, 0);
        if (!kind_val || !IS_STRING(*kind_val) || strcmp(AS_CSTRING(*kind_val), "scatter") != 0)
            continue;

        int color = _scatter_color(items, _plot3d_PaletteColor(scatter_series_index));
        int radius = _scatter_radius(items, 5);
        int n = _scatter_count(items);
        PlotOpts o = _opts_of(items);
        Uint8 alpha = (Uint8)(fmax(0.0, fmin(1.0, _opt(&o, OPT_ALPHA, 230 / 255.0))) * 255);

        for (int i = 0; i < n; i++)
        {
            double x, y, z;
            if (!_scatter_PointAt(items, i, &x, &y, &z))
                continue;

            points[count].x = x;
            points[count].y = y;
            points[count].z = z;
            points[count].p = _project_PlotData(proj, &data, x, y, z);
            _pick_point(points[count].p, x, y, z);
            points[count].color = color;
            points[count].radius = radius;
            points[count].alpha = alpha;
            count++;
        }

        scatter_series_index++;
    }

    qsort(points, (size_t)count, sizeof(ScatterPoint3D), _compare_ScatterBackToFront);

    _draw_AxisGrid(r, chart, proj, &data);

    for (int i = 0; i < count; i++)
    {
        double t = (points[i].z - data.zmin) / (data.zmax - data.zmin);
        int shaded = _blend_rgb(points[i].color, 0xffffff, 0.10 + 0.24 * t);
        _draw_FilledCircle(r,
                           (int)lrint(points[i].p.x),
                           (int)lrint(points[i].p.y),
                           points[i].radius,
                           shaded,
                           points[i].alpha,
                           0x111111);
    }

    _draw_AxesTicksLabels(r, font, chart, proj, &data);
    free(points);
}

static void _draw_surface(SDL_Renderer *r, PiChart3D *chart, Projector3D *proj,
                          SurfaceData *data, Plot3DSeriesStyle *style)
{
    int face_count = (TENSOR_ROWS(data->M) - 1) * (TENSOR_COLS(data->M) - 1);
    if (face_count <= 0)
        return;

    SDL_Rect view;
    SDL_RenderGetViewport(r, &view);
    int W = view.w, H = view.h;
    if (W <= 0 || H <= 0)
        return;

    size_t pixels = (size_t)W * (size_t)H;
    if (pixels > SIZE_MAX / sizeof(double))
        return;

    if (chart->depth_buffer_capacity < pixels)
    {
        double *buffer = realloc(chart->depth_buffer, sizeof(double) * pixels);
        if (!buffer)
            return;
        chart->depth_buffer = buffer;
        chart->depth_buffer_capacity = pixels;
    }

    double *zbuf = chart->depth_buffer;

    static Uint32 *pix = NULL;
    static size_t pix_capacity = 0;
    if (pix_capacity < pixels)
    {
        Uint32 *buffer = realloc(pix, sizeof(Uint32) * pixels);
        if (!buffer)
            return;
        pix = buffer;
        pix_capacity = pixels;
    }
    memset(pix, 0, sizeof(Uint32) * pixels);

    for (size_t i = 0; i < pixels; i++)
        zbuf[i] = -DBL_MAX;

    for (int row = 0; row < TENSOR_ROWS(data->M) - 1; row++)
    {
        for (int col = 0; col < TENSOR_COLS(data->M) - 1; col++)
        {
            double z00 = _tensor_at(data->M, row, col);
            double z10 = _tensor_at(data->M, row, col + 1);
            double z11 = _tensor_at(data->M, row + 1, col + 1);
            double z01 = _tensor_at(data->M, row + 1, col);

            if (!isfinite(z00) || !isfinite(z10) || !isfinite(z11) || !isfinite(z01))
                continue;

            Face3D f;
            f.p[0] = _project_PlotData(proj, data, col, row, z00);
            f.p[1] = _project_PlotData(proj, data, col + 1, row, z10);
            f.p[2] = _project_PlotData(proj, data, col + 1, row + 1, z11);
            f.p[3] = _project_PlotData(proj, data, col, row + 1, z01);
            f.zavg = (z00 + z10 + z11 + z01) * 0.25;
            f.depth = (f.p[0].depth + f.p[1].depth + f.p[2].depth + f.p[3].depth) * 0.25;

            double t = (f.zavg - data->zmin) / (data->zmax - data->zmin);
            f.color = _heatmap_StyleColor(style, t);

            _draw_DepthFace(pix, zbuf, W, H, &f);
        }
    }

    /* One upload and one copy instead of one draw call per pixel. */
    SDL_Texture *texture = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888,
                                             SDL_TEXTUREACCESS_STATIC, W, H);
    if (!texture)
        return;
    SDL_UpdateTexture(texture, NULL, pix, W * (int)sizeof(Uint32));
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    SDL_Rect dst = {0, 0, W, H};
    SDL_RenderCopy(r, texture, NULL, &dst);
    SDL_DestroyTexture(texture);
}

static void _draw_WireGrid(SDL_Renderer *r, Projector3D *proj, SurfaceData *data,
                           Plot3DSeriesStyle *style, int colored_by_height,
                           int thickness)
{
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);

    for (int row = 0; row < TENSOR_ROWS(data->M); row++)
    {
        for (int col = 0; col < TENSOR_COLS(data->M) - 1; col++)
        {
            double z0 = _tensor_at(data->M, row, col);
            double z1 = _tensor_at(data->M, row, col + 1);
            if (!isfinite(z0) || !isfinite(z1))
                continue;

            if (colored_by_height)
            {
                double t = (((z0 + z1) * 0.5) - data->zmin) / (data->zmax - data->zmin);
                _set_drawColor(r, _heatmap_StyleColor(style, t), 245);
            }
            else
            {
                double t = (((z0 + z1) * 0.5) - data->zmin) / (data->zmax - data->zmin);
                int shaded = _blend_rgb(style->line_color, 0xffffff, 0.18 + 0.20 * t);
                _set_drawColor(r, shaded, 255);
            }

            Point2D p0 = _project_PlotData(proj, data, col, row, z0);
            Point2D p1 = _project_PlotData(proj, data, col + 1, row, z1);
            _draw_ThickLine(r, (int)p0.x, (int)p0.y, (int)p1.x, (int)p1.y, thickness);
        }
    }

    for (int col = 0; col < TENSOR_COLS(data->M); col++)
    {
        for (int row = 0; row < TENSOR_ROWS(data->M) - 1; row++)
        {
            double z0 = _tensor_at(data->M, row, col);
            double z1 = _tensor_at(data->M, row + 1, col);
            if (!isfinite(z0) || !isfinite(z1))
                continue;

            if (colored_by_height)
            {
                double t = (((z0 + z1) * 0.5) - data->zmin) / (data->zmax - data->zmin);
                _set_drawColor(r, _heatmap_StyleColor(style, t), 245);
            }
            else
            {
                double t = (((z0 + z1) * 0.5) - data->zmin) / (data->zmax - data->zmin);
                int shaded = _blend_rgb(style->line_color, 0xffffff, 0.18 + 0.20 * t);
                _set_drawColor(r, shaded, 255);
            }

            Point2D p0 = _project_PlotData(proj, data, col, row, z0);
            Point2D p1 = _project_PlotData(proj, data, col, row + 1, z1);
            _draw_ThickLine(r, (int)p0.x, (int)p0.y, (int)p1.x, (int)p1.y, thickness);
        }
    }

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
}

static void _draw_SurfaceLike(SDL_Renderer *r, TTF_Font *font,
                              PiChart3D *chart, Projector3D *proj,
                              List *items, int mode)
{
    if (LIST_SIZE(items) < 2)
        return;

    Value *mv = (Value *)_list_getAt(items, 1);
    if (!IS_TENSOR(*mv) || AS_TENSOR(*mv)->ndim != 2)
        return;

    PiTensor *M = AS_TENSOR(*mv);
    if (TENSOR_ROWS(M) < 2 || TENSOR_COLS(M) < 2)
        return;

    SurfaceData data;
    data.M = M;
    data.rows = (double)TENSOR_ROWS(M);
    data.cols = (double)TENSOR_COLS(M);
    data.xmin = 0.0;
    data.xmax = data.cols - 1.0;
    data.ymin = 0.0;
    data.ymax = data.rows - 1.0;
    _tensor_minmax(M, &data.zmin, &data.zmax);

    Plot3DSeriesStyle style = _series_style(items, 0x2e86ab);

    for (int row = 0; row < TENSOR_ROWS(M) - 1; row++)
        for (int col = 0; col < TENSOR_COLS(M) - 1; col++)
        {
            double q[4][3] = {
                {col, row, _tensor_at(M, row, col)},
                {col + 1, row, _tensor_at(M, row, col + 1)},
                {col + 1, row + 1, _tensor_at(M, row + 1, col + 1)},
                {col, row + 1, _tensor_at(M, row + 1, col)}};
            if (!isfinite(q[0][2]) || !isfinite(q[1][2]) || !isfinite(q[2][2]) || !isfinite(q[3][2]))
                continue;

            Point2D p[4];
            for (int k = 0; k < 4; k++)
                p[k] = _project_PlotData(proj, &data, q[k][0], q[k][1], q[k][2]);
            _pick_triangle(p[0], p[1], p[2], q[0], q[1], q[2]);
            _pick_triangle(p[0], p[2], p[3], q[0], q[2], q[3]);
        }

    _draw_AxisGrid(r, chart, proj, &data);

    /*
        mode 0: surface  -> filled, shaded quads with depth-tested visibility
        mode 1: mesh     -> wireframe colored by height (heatmap-style)
        mode 2: wireframe -> wireframe in a single base color, shaded by height
    */
    if (mode == 0)
    {
        _draw_surface(r, chart, proj, &data, &style);
    }
    else if (mode == 1)
    {
        _draw_WireGrid(r, proj, &data, &style, 1, style.width);
    }
    else
    {
        _draw_WireGrid(r, proj, &data, &style, 0, style.width);
    }

    _draw_AxesTicksLabels(r, font, chart, proj, &data);

    if (style.show_colorbar && mode != 2)
        _draw_colorbar(r, chart->ctx, &data, &style);
}

/*
    Interactive 3D view control
    ---------------------------
    Hold the left mouse button and move the mouse to rotate the 3D plot.

    This version intentionally uses SDL_GetMouseState() instead of SDL_PollEvent()
    so plot3d.show() does not consume SDL events that the rest of the engine/editor
    may still need to process.

    draw.run() redraws shown charts so interaction also works after a single
    plot3d.show(chart) call.
*/
static void _plot3d_HandleMouse(PiChart3D *chart, SDL_Rect viewport)
{
    static PiChart3D *active_chart = NULL;
    static int dragging = 0;
    static int last_x = 0;
    static int last_y = 0;

    if (!chart)
        return;

    int x = 0;
    int y = 0;
    Uint32 buttons = SDL_GetMouseState(&x, &y);
    int left_down = (buttons & SDL_BUTTON(SDL_BUTTON_LEFT)) != 0;
    int inside = x >= viewport.x && x < viewport.x + viewport.w &&
                 y >= viewport.y && y < viewport.y + viewport.h;

    if (SDL_GetModState() & KMOD_CTRL)
        left_down = 0; /* Ctrl+drag pans instead */

    if (left_down && inside && (!dragging || active_chart != chart))
    {
        dragging = 1;
        active_chart = chart;
        last_x = x;
        last_y = y;

        /*
            The renderer treats azimuth=0 and elevation=0 as "use default view".
            When the user starts dragging from that default state, make the default
            concrete so rotation continues naturally from the visible angle.
        */
        if (fabs(chart->azimuth) < 1e-9 && fabs(chart->elevation) < 1e-9)
        {
            chart->azimuth = -45.0;
            chart->elevation = 32.0;
        }

        return;
    }

    if (!left_down)
    {
        if (active_chart == chart)
            active_chart = NULL;
        dragging = 0;
        return;
    }

    if (dragging && active_chart == chart)
    {
        int dx = x - last_x;
        int dy = y - last_y;

        const double sensitivity = 0.6;

        chart->azimuth -= (double)dx * sensitivity;
        chart->elevation += (double)dy * sensitivity;

        if (chart->elevation > 89.0)
            chart->elevation = 89.0;
        if (chart->elevation < -89.0)
            chart->elevation = -89.0;

        last_x = x;
        last_y = y;
    }
}

static void _plot3d_render(PiChart3D *chart, int present)
{
    PiContext *ctx = chart->ctx;
    SDL_Renderer *r = ctx ? (SDL_Renderer *)ctx->renderer : NULL;

    if (!ctx || !r || ctx->width <= 0 || ctx->height <= 0)
        return;

    if (!_plot_validateStyle(ctx->vm, ctx->style))
        return;

    SDL_Rect old_viewport;
    SDL_RenderGetViewport(r, &old_viewport);

    SDL_Rect viewport;
    if (!_subplot_rect(ctx->width, ctx->height,
                       chart->subplot_rows, chart->subplot_cols, chart->subplot_index,
                       &viewport))
        return;

    PiView *view = pi_view_Cell(ctx, chart->subplot_rows, chart->subplot_cols, chart->subplot_index);
    if (view->has_home == 2)
    {
        chart->azimuth = view->home_az;
        chart->elevation = view->home_el;
        view->has_home = 0;
    }
    if (!view->has_home)
    {
        view->home_az = chart->azimuth;
        view->home_el = chart->elevation;
    }
    double az = chart->azimuth, el = chart->elevation;
    _plot3d_HandleMouse(chart, viewport);
    if (az != chart->azimuth || el != chart->elevation)
        view->has_home = 1;

    int is_subplot = _chart3d_HasSubplot(chart);
    if (is_subplot && chart->subplot_index == 1)
    {
        SDL_RenderSetViewport(r, NULL);
        _set_drawColor(r, _plot_styleInt(ctx, "background", 0xffffff), 255);
        SDL_RenderClear(r);
    }

    SDL_RenderSetViewport(r, &viewport);

    int W = viewport.w;
    int H = viewport.h - PLOT_STATUS_H;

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

    int min_side = W < H ? W : H;
    int margin = _clamp_int((int)lrint((double)min_side * 0.06), PLOT3D_MARGIN, 60);
    if (W - 2 * margin < 120 || H - 2 * margin < 120)
        margin = _clamp_int(min_side / 14, 12, 34);

    SDL_Rect plot = {
        margin,
        margin,
        W - 2 * margin,
        H - 2 * margin,
    };

    /* No gray plot rectangle and no plot border. The 3D scene is drawn directly on the white canvas. */

    for (int si = 0; si < LIST_SIZE(chart->series); si++)
    {
        List *items = AS_LIST(*(Value *)_list_getAt(chart->series, si))->items;
        const char *kind = AS_CSTRING(*(Value *)_list_getAt(items, 0));
        if ((!strcmp(kind, "surface") || !strcmp(kind, "mesh")) && _series_style(items, 0).show_colorbar)
        {
            plot.w -= PLOT_COLORBAR_SPACE;
            break;
        }
    }

    Projector3D projector = _make_projector(chart, plot);
    view->cell = viewport;
    view->plot = (SDL_Rect){viewport.x + plot.x, viewport.y + plot.y, plot.w, plot.h};
    projector.scale *= view->zoom;
    projector.cx += (int)lrint(view->pan_x);
    projector.cy += (int)lrint(view->pan_y);
    SDL_GetMouseState(&pick.mx, &pick.my);
    pick.mx -= viewport.x;
    pick.my -= viewport.y;
    pick.found = 0;
    int tick_size = _clamp_int(min_side / 34, 8, 11);
    int title_size = _clamp_int(min_side / 22, 11, 18);
    TTF_Font *tick_font = _get_openFont(ctx, tick_size);

    int has_scatter = 0;
    for (int si = 0; si < LIST_SIZE(chart->series); si++)
    {
        Value *series_val = (Value *)_list_getAt(chart->series, si);
        if (!series_val || !IS_LIST(*series_val))
            continue;

        List *items = AS_LIST(*series_val)->items;
        if (LIST_SIZE(items) < 1)
            continue;

        Value *kind_val = (Value *)_list_getAt(items, 0);
        if (!kind_val || !IS_STRING(*kind_val))
            continue;

        const char *kind = AS_CSTRING(*kind_val);

        if (!strcmp(kind, "surface"))
            _draw_SurfaceLike(r, tick_font, chart, &projector, items, 0);
        else if (!strcmp(kind, "mesh"))
            _draw_SurfaceLike(r, tick_font, chart, &projector, items, 1);
        else if (!strcmp(kind, "wireframe"))
            _draw_SurfaceLike(r, tick_font, chart, &projector, items, 2);
        else if (!strcmp(kind, "scatter"))
            has_scatter = 1;
    }

    if (has_scatter)
        _draw_AllScatter3d(r, tick_font, chart, &projector);

    TTF_Font *title_font = _get_openFont(ctx, title_size);
    if (chart->title && title_font)
        _draw_TextAt(r, title_font, chart->title, W / 2, margin > 36 ? 24 : 12, _plot_styleInt(ctx, "text_color", PLOT3D_TEXT), 1, 1);

    char status[128] = "x: -   y: -   z: -";
    if (pick.found)
        snprintf(status, sizeof(status), "x: %.5g   y: %.5g   z: %.5g", pick.x, pick.y, pick.z);
    pi_view_Status(r, H, status);

    SDL_RenderSetViewport(r, &old_viewport);

    if (present)
        SDL_RenderPresent(r);
}

/* Set when a frame callback has just drawn its own charts. */
static PiContext *drawn_by_callback = NULL;

static void _cell_of(Value v, int cell[3])
{
    if (IS_CHART3D(v))
    {
        PiChart3D *c = AS_CHART3D(v);
        cell[0] = c->subplot_rows, cell[1] = c->subplot_cols, cell[2] = c->subplot_index;
    }
    else
    {
        PiChart *c = AS_CHART(v);
        cell[0] = c->subplot_rows, cell[1] = c->subplot_cols, cell[2] = c->subplot_index;
    }
}

/* Remembers a shown 2D or 3D chart. It replaces whatever used the same subplot
   cell, and charts left over from a different grid layout. */
void pt3d_Remember(PiContext *ctx, Value value)
{
    List *old = ctx->plot3d_charts;
    List *kept = list_create(VALUE_SIZE);
    int mine[3], other[3];
    _cell_of(value, mine);

    for (int i = 0; old && i < LIST_SIZE(old); i++)
    {
        Value *v = (Value *)_list_getAt(old, i);
        _cell_of(*v, other);
        if (other[0] == mine[0] && other[1] == mine[1] && other[2] != mine[2])
            _list_add(kept, v);
    }

    _list_add(kept, &value);

    if (old)
        list_free(old);
    ctx->plot3d_charts = kept;
}

/* Called by the draw loop before it presents a frame. */
void pt3d_RedrawContext(PiContext *ctx)
{
    if (!ctx || !ctx->plot3d_charts)
        return;

    if (drawn_by_callback == ctx)
    {
        drawn_by_callback = NULL;
        return;
    }

    ctx->plot_subplots_cleared = FALSE;

    /* Cell 1 clears the whole canvas, so it has to be drawn first. */
    for (int first = 1; first >= 0; first--)
        for (int i = 0; i < LIST_SIZE(ctx->plot3d_charts); i++)
        {
            Value v = *(Value *)_list_getAt(ctx->plot3d_charts, i);
            int cell[3];
            _cell_of(v, cell);
            if ((cell[2] == 1) != first)
                continue;
            if (IS_CHART3D(v))
                _plot3d_render(AS_CHART3D(v), 0);
            else
                pi_plot_Redraw(AS_CHART(v));
        }
}

static uint64_t _mix(uint64_t h, const void *data, size_t n)
{
    const unsigned char *p = data;
    while (n--)
        h = (h ^ *p++) * 1099511628211ULL;
    return h;
}
#define MIX(h, v) ((h) = _mix((h), &(v), sizeof(v)))

static uint64_t drawn_signature = 0;

/* Forces the next frame to be drawn (window exposed, resized, moved). */
void pt3d_Invalidate(void)
{
    drawn_signature = 0;
}

/* Also processes plot input. False when the charts would look as they did. */
bool pt3d_NeedsRedraw(PiContext *ctx)
{
    if (!ctx || !ctx->plot3d_charts || LIST_SIZE(ctx->plot3d_charts) == 0)
    {
        if (ctx)
            pi_view_Update(ctx);
        return TRUE;
    }
    unsigned changes = pi_view_Update(ctx);
    if (!IS_NIL(ctx->frame_callback))
        return TRUE;

    uint64_t h = 14695981039346656037ULL;
    int x, y;
    Uint32 buttons = SDL_GetMouseState(&x, &y);
    MIX(h, changes);
    MIX(h, buttons);
    MIX(h, x);
    MIX(h, y);
    MIX(h, ctx->width);
    MIX(h, ctx->height);
    PiMap *style = IS_MAP(ctx->style) ? AS_MAP(ctx->style) : NULL;
    MIX(h, style);
    if (style)
        MIX(h, style->table->version);

    for (int i = 0; i < LIST_SIZE(ctx->plot3d_charts); i++)
    {
        Value v = *(Value *)_list_getAt(ctx->plot3d_charts, i);
        if (IS_CHART3D(v))
        {
            PiChart3D *chart = AS_CHART3D(v);
            int series = LIST_SIZE(chart->series);
            MIX(h, chart);
            MIX(h, series);
            MIX(h, chart->azimuth);
            MIX(h, chart->elevation);
            MIX(h, chart->title);
        }
        else
        {
            PiChart *chart = AS_CHART(v);
            int series = LIST_SIZE(chart->series);
            MIX(h, chart);
            MIX(h, series);
            MIX(h, chart->title);
        }
    }

    if (h == drawn_signature)
        return FALSE;
    drawn_signature = h;
    return TRUE;
}

Value pt3d_show(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_CHART3D(argv[0]))
    {
        vm_error(vm, "show() takes a plot3d chart");
        return NIL_VAL;
    }

    PiChart3D *chart = AS_CHART3D(argv[0]);
    _kw_check(vm, "show", "");

    /* With a frame callback the draw loop presents once, after every chart is
       drawn. Presenting here would put half finished frames on screen. */
    int animated = chart->ctx && !IS_NIL(chart->ctx->frame_callback);
    if (chart->ctx)
    {
        pt3d_Remember(chart->ctx, argv[0]);
        if (animated)
            drawn_by_callback = chart->ctx;
    }

    _plot3d_render(chart, !animated);
    return argv[0];
}

static BuiltinFunc plot3d_funcs[] = {
    {"chart", pt3d_chart},
    {"surface", pt3d_surface},
    {"mesh", pt3d_mesh},
    {"wireframe", pt3d_wireframe},
    {"scatter", pt3d_scatter},
    {"show", pt3d_show},
    {"title", pt3d_title},
    {"xlabel", pt3d_xlabel},
    {"ylabel", pt3d_ylabel},
    {"zlabel", pt3d_zlabel},
    {"grid", pt3d_grid},
    {"view", pt3d_view},
    {"subplot", pt3d_subplot},
};

static BuiltinConst plot3d_consts[] = {};

DEFINE_BUILTIN_MODULE(module_plot3d, "plot3d", plot3d_funcs, plot3d_consts);
