// clang-format off
#include "pi_draw3d.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_opengl.h>
#include <SDL2/SDL_ttf.h>

#include "pi_builtin.h"
#include "pi_draw.h"
#include "pi_font.h"
#include "draw3d/generated_shaders.h"
#include "../pi_func.h"
#include "../pi_object.h"

// OpenGL function loading
#define GL_FUNCS(X)                                      \
    X(CreateShader, CREATESHADER)                        \
    X(ShaderSource, SHADERSOURCE)                        \
    X(CompileShader, COMPILESHADER)                      \
    X(GetShaderiv, GETSHADERIV)                          \
    X(GetShaderInfoLog, GETSHADERINFOLOG)                \
    X(DeleteShader, DELETESHADER)                        \
    X(CreateProgram, CREATEPROGRAM)                      \
    X(AttachShader, ATTACHSHADER)                        \
    X(LinkProgram, LINKPROGRAM)                          \
    X(GetProgramiv, GETPROGRAMIV)                        \
    X(GetProgramInfoLog, GETPROGRAMINFOLOG)              \
    X(UseProgram, USEPROGRAM)                            \
    X(DeleteProgram, DELETEPROGRAM)                      \
    X(GenVertexArrays, GENVERTEXARRAYS)                  \
    X(BindVertexArray, BINDVERTEXARRAY)                  \
    X(DeleteVertexArrays, DELETEVERTEXARRAYS)            \
    X(GenBuffers, GENBUFFERS)                            \
    X(BindBuffer, BINDBUFFER)                            \
    X(BufferData, BUFFERDATA)                            \
    X(DeleteBuffers, DELETEBUFFERS)                      \
    X(VertexAttribPointer, VERTEXATTRIBPOINTER)          \
    X(EnableVertexAttribArray, ENABLEVERTEXATTRIBARRAY)  \
    X(GetUniformLocation, GETUNIFORMLOCATION)            \
    X(UniformMatrix4fv, UNIFORMMATRIX4FV)                \
    X(Uniform1i, UNIFORM1I)                              \
    X(Uniform1f, UNIFORM1F)                              \
    X(Uniform3f, UNIFORM3F)

typedef struct
{
#define X(name, upper) PFNGL##upper##PROC name;
    GL_FUNCS(X)
#undef X
} GLFuncs;

/* Returns 1 when every function was found, 0 otherwise. */
static int _load_gl(GLFuncs *gl)
{
#define X(name, upper)                                                \
    gl->name = (PFNGL##upper##PROC)SDL_GL_GetProcAddress("gl" #name); \
    if (!gl->name)                                                    \
        return 0;
    GL_FUNCS(X)
#undef X
    return 1;
}


typedef struct
{
    float x, y, z;
} Vec3;

typedef struct
{
    float m[16];
} Mat4;

static Mat4 _mat4_identity(void)
{
    Mat4 r = {{0}};
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
    return r;
}

/* Returns a * b: "do b first, then a". */
static Mat4 _mat4_mul(Mat4 a, Mat4 b)
{
    Mat4 r;
    for (int col = 0; col < 4; col++)
        for (int row = 0; row < 4; row++)
        {
            float sum = 0.0f;
            for (int k = 0; k < 4; k++)
                sum += a.m[k * 4 + row] * b.m[col * 4 + k];
            r.m[col * 4 + row] = sum;
        }
    return r;
}

static Mat4 _mat4_translate(float x, float y, float z)
{
    Mat4 r = _mat4_identity();
    r.m[12] = x;
    r.m[13] = y;
    r.m[14] = z;
    return r;
}

static Mat4 _mat4_scale(float k)
{
    Mat4 r = _mat4_identity();
    r.m[0] = r.m[5] = r.m[10] = k;
    return r;
}

/* Turns things around the vertical (y) axis by `angle` radians. */
static Mat4 _mat4_rotateY(float angle)
{
    Mat4 r = _mat4_identity();
    float c = cosf(angle), s = sinf(angle);
    r.m[0] = c;
    r.m[2] = -s;
    r.m[8] = s;
    r.m[10] = c;
    return r;
}

/* Turns things around the horizontal (x) axis by `angle` radians. */
static Mat4 _mat4_rotateX(float angle)
{
    Mat4 r = _mat4_identity();
    float c = cosf(angle), s = sinf(angle);
    r.m[5] = c;
    r.m[6] = s;
    r.m[9] = -s;
    r.m[10] = c;
    return r;
}

/* Turns things around the depth (z) axis by `angle` radians. */
static Mat4 _mat4_rotateZ(float angle)
{
    Mat4 r = _mat4_identity();
    float c = cosf(angle), s = sinf(angle);
    r.m[0] = c;
    r.m[1] = s;
    r.m[4] = -s;
    r.m[5] = c;
    return r;
}

/* Builds the matrix that places an object in the world:
 * scale it, rotate it (around x, then y, then z), then move it. */
static Mat4 _mat4_model(Vec3 position, Vec3 rotation, float scale)
{
    Mat4 m = _mat4_scale(scale);
    m = _mat4_mul(_mat4_rotateX(rotation.x), m);
    m = _mat4_mul(_mat4_rotateY(rotation.y), m);
    m = _mat4_mul(_mat4_rotateZ(rotation.z), m);
    
    return _mat4_mul(_mat4_translate(position.x, position.y, position.z), m);
}

/* Makes far things look smaller. `fov` is the vertical view angle in radians. */
static Mat4 _mat4_perspective(float fov, float aspect, float znear, float zfar)
{
    Mat4 r = {{0}};
    float zoom = 1.0f / tanf(fov / 2.0f);
    r.m[0] = zoom / aspect;
    r.m[5] = zoom;
    r.m[10] = (zfar + znear) / (znear - zfar);
    r.m[11] = -1.0f;
    r.m[14] = (2.0f * zfar * znear) / (znear - zfar);
    return r;
}

#define CAMERA_DISTANCE 4.0f
#define FIELD_OF_VIEW 0.7854f
#define NEAR_PLANE 0.1f
#define FAR_PLANE 100.0f
#define MAX_VERTICES 1000000

typedef struct
{
    float position[3];
    float color[3];
    float normal[3];
    float uv[2];
} Vertex;

typedef struct
{
    GLuint vao, vbo, ebo, texture;
    GLsizei index_count;
    GLenum primitive;
    int overlay;
} Mesh;

typedef struct MeshNode
{
    Mesh mesh;
    struct MeshNode *next;
} MeshNode;

static void _mesh_destroy(const GLFuncs *gl, Mesh *mesh)
{
    if (mesh->texture) glDeleteTextures(1, &mesh->texture);
    if (mesh->ebo) gl->DeleteBuffers(1, &mesh->ebo);
    if (mesh->vbo) gl->DeleteBuffers(1, &mesh->vbo);
    if (mesh->vao) gl->DeleteVertexArrays(1, &mesh->vao);
    *mesh = (Mesh){0};
}

static void _attribute(const GLFuncs *gl, GLuint slot, GLint size, size_t offset)
{
    gl->VertexAttribPointer(slot, size, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void *)offset);
    gl->EnableVertexAttribArray(slot);
}

static int _mesh_create(const GLFuncs *gl, Mesh *mesh,
                        const Vertex *vertices, size_t vertex_count,
                        const GLuint *indices, size_t index_count)
{
    gl->GenVertexArrays(1, &mesh->vao);
    gl->GenBuffers(1, &mesh->vbo);
    gl->GenBuffers(1, &mesh->ebo);
    if (!mesh->vao || !mesh->vbo || !mesh->ebo)
    {
        _mesh_destroy(gl, mesh);
        return 0;
    }

    gl->BindVertexArray(mesh->vao);
    gl->BindBuffer(GL_ARRAY_BUFFER, mesh->vbo);
    gl->BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(vertex_count * sizeof(Vertex)),
                   vertices, GL_STATIC_DRAW);
    gl->BindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh->ebo);
    gl->BufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(index_count * sizeof(GLuint)),
                   indices, GL_STATIC_DRAW);

    _attribute(gl, 0, 3, offsetof(Vertex, position));
    _attribute(gl, 1, 3, offsetof(Vertex, color));
    _attribute(gl, 2, 3, offsetof(Vertex, normal));
    _attribute(gl, 3, 2, offsetof(Vertex, uv));

    mesh->index_count = (GLsizei)index_count;
    return 1;
}

typedef struct
{
    GLFuncs gl;
    GLuint program;
    GLint mvp_location, model_location, lit_location, textured_location;
    GLint light_location, ambient_location;
    Mat4 camera;
    Vec3 eye, look, light_dir;
    float fov, aspect, ambient;
    int lit;
    GLuint bound_vao;
    MeshNode *meshes;
    GLuint text_program, text_vao, text_vbo, text_texture;
    TTF_Font *text_font16, *text_font20;
} Renderer;

static GLuint _compile_shader(const GLFuncs *gl, GLenum type, const char *source)
{
    GLuint shader = gl->CreateShader(type);
    gl->ShaderSource(shader, 1, &source, NULL);
    gl->CompileShader(shader);

    GLint ok = GL_FALSE;
    gl->GetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok)
    {
        char log[512] = {0};
        gl->GetShaderInfoLog(shader, sizeof(log), NULL, log);
        fprintf(stderr, "draw3d shader error: %s\n", log);
        gl->DeleteShader(shader);
        return 0;
    }
    return shader;
}

static GLuint _build_program(const GLFuncs *gl, const char *vs_source, const char *fs_source)
{
    GLuint vs = _compile_shader(gl, GL_VERTEX_SHADER, vs_source);
    GLuint fs = _compile_shader(gl, GL_FRAGMENT_SHADER, fs_source);
    GLuint program = 0;

    if (vs && fs)
    {
        program = gl->CreateProgram();
        gl->AttachShader(program, vs);
        gl->AttachShader(program, fs);
        gl->LinkProgram(program);

        GLint ok = GL_FALSE;
        gl->GetProgramiv(program, GL_LINK_STATUS, &ok);
        if (!ok)
        {
            char log[512] = {0};
            gl->GetProgramInfoLog(program, sizeof(log), NULL, log);
            fprintf(stderr, "draw3d link error: %s\n", log);
            gl->DeleteProgram(program);
            program = 0;
        }
    }
    if (vs) gl->DeleteShader(vs);
    if (fs) gl->DeleteShader(fs);
    return program;
}

static void _update_camera(Renderer *r)
{
    Mat4 view = _mat4_translate(-r->eye.x, -r->eye.y, -r->eye.z);
    view = _mat4_mul(_mat4_rotateZ(-r->look.z), view);
    view = _mat4_mul(_mat4_rotateY(-r->look.y), view);
    view = _mat4_mul(_mat4_rotateX(-r->look.x), view);
    r->camera = _mat4_mul(
        _mat4_perspective(r->fov, r->aspect, NEAR_PLANE, FAR_PLANE), view);
}

static void _renderer_resize(Renderer *r, int width, int height)
{
    r->aspect = (float)width / (float)(height > 0 ? height : 1);
    _update_camera(r);
    glViewport(0, 0, width, height);
}

static void _renderer_destroy(Renderer *r)
{
    if (!r)
        return;
    MeshNode *node = r->meshes;
    while (node)
    {
        MeshNode *next = node->next;
        _mesh_destroy(&r->gl, &node->mesh);
        free(node);
        node = next;
    }
    if (r->program) r->gl.DeleteProgram(r->program);
    if (r->text_program) r->gl.DeleteProgram(r->text_program);
    if (r->text_vao) r->gl.DeleteVertexArrays(1, &r->text_vao);
    if (r->text_vbo) r->gl.DeleteBuffers(1, &r->text_vbo);
    if (r->text_texture) glDeleteTextures(1, &r->text_texture);
    if (r->text_font16) TTF_CloseFont(r->text_font16);
    if (r->text_font20) TTF_CloseFont(r->text_font20);
    free(r);
}

static Renderer *_renderer_create(int width, int height)
{
    Renderer *r = calloc(1, sizeof(*r));
    if (!r)
        return NULL;
    if (!_load_gl(&r->gl) || !(r->program = _build_program(&r->gl, DRAW3D_MESH_VERTEX_SOURCE, DRAW3D_MESH_FRAGMENT_SOURCE)))
    {
        free(r);
        return NULL;
    }

    GLFuncs *gl = &r->gl;
    r->mvp_location = gl->GetUniformLocation(r->program, "mvp");
    r->model_location = gl->GetUniformLocation(r->program, "model");
    r->lit_location = gl->GetUniformLocation(r->program, "lit");
    r->textured_location = gl->GetUniformLocation(r->program, "textured");
    r->light_location = gl->GetUniformLocation(r->program, "light_dir");
    r->ambient_location = gl->GetUniformLocation(r->program, "ambient");
    gl->UseProgram(r->program);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);

    r->eye = (Vec3){0, 0, CAMERA_DISTANCE};
    r->fov = FIELD_OF_VIEW;
    _renderer_resize(r, width, height);
    return r;
}

static void _renderer_draw(Renderer *r, const Mesh *mesh, Mat4 model)
{
    GLFuncs *gl = &r->gl;
    Mat4 mvp = _mat4_mul(r->camera, model);
    gl->UniformMatrix4fv(r->mvp_location, 1, GL_FALSE, mvp.m);
    gl->UniformMatrix4fv(r->model_location, 1, GL_FALSE, model.m);
    gl->Uniform1i(r->lit_location, r->lit && mesh->primitive == GL_TRIANGLES);
    gl->Uniform1i(r->textured_location, mesh->texture != 0);
    gl->Uniform3f(r->light_location, r->light_dir.x, r->light_dir.y, r->light_dir.z);
    gl->Uniform1f(r->ambient_location, r->ambient);
    if (mesh->texture) glBindTexture(GL_TEXTURE_2D, mesh->texture);

    if (r->bound_vao != mesh->vao)
    {
        gl->BindVertexArray(mesh->vao);
        r->bound_vao = mesh->vao;
    }
    if (mesh->overlay) glDisable(GL_DEPTH_TEST);
    glDrawElements(mesh->primitive, mesh->index_count, GL_UNSIGNED_INT, (void *)0);
    if (mesh->overlay) glEnable(GL_DEPTH_TEST);
}

static PiContext *_context(Value value)
{
    if (!IS_CONTEXT(value))
        return NULL;
    PiContext *ctx = AS_CONTEXT(value);
    return ctx->gl_context ? ctx : NULL;
}

/* Checks that argv[0] is a live draw3d canvas and makes its OpenGL context
 * current, so the GL calls that follow go to the right window. */
static PiContext *_require_canvas(VM *vm, int argc, Value *argv, const char *message)
{
    PiContext *ctx = argc ? _context(argv[0]) : NULL;
    if (!ctx)
        vm_error(vm, message);
    SDL_GL_MakeCurrent(ctx->window, ctx->gl_context);
    return ctx;
}

Value d3_canvas(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_NUM(argv[0]) || !IS_NUM(argv[1]))
        vm_error(vm, "canvas() takes width and height numbers");
    int width = (int)as_number(argv[0]), height = (int)as_number(argv[1]);
    if (width <= 0 || height <= 0)
        vm_error(vm, "canvas() width and height must be positive");
    const char *title = argc > 2 && IS_STRING(argv[2]) ? AS_CSTRING(argv[2]) : "PiLang 3D";

    SDL_Window *window = NULL;
    SDL_GLContext gl_context = NULL;
    Renderer *renderer = NULL;
    char error[256] = "";

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);

    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

    /* Everything that can fail is created first; the Pilang object only once
     * nothing can fail anymore, so an error never leaves a half-made object. */
    window = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                              width, height, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);
    if (!window)
    {
        snprintf(error, sizeof(error), "Failed to create OpenGL window: %s", SDL_GetError());
        goto fail;
    }

    dw_setWindowIcon(window);

    gl_context = SDL_GL_CreateContext(window);
    if (!gl_context)
    {
        snprintf(error, sizeof(error), "Failed to create OpenGL context: %s", SDL_GetError());
        goto fail;
    }

    SDL_GL_MakeCurrent(window, gl_context);
    SDL_GL_SetSwapInterval(1);

    renderer = _renderer_create(width, height);
    if (!renderer)
    {
        snprintf(error, sizeof(error), "OpenGL 3.3 is required for draw3d");
        goto fail;
    }

    PiContext *ctx = (PiContext *)new_context();
    memset(ctx->handlers, 0, sizeof(ctx->handlers));
    ctx->window = window;
    ctx->gl_context = gl_context;
    ctx->userdata = renderer;
    ctx->width = width;
    ctx->height = height;
    ctx->running = TRUE;
    ctx->cleaned = FALSE;
    ctx->frame_callback = NEW_NIL();
    return NEW_OBJ(add_obj(vm, (Object *)ctx));

fail:
    if (gl_context)
        SDL_GL_DeleteContext(gl_context);
    if (window)
        SDL_DestroyWindow(window);
    vm_errorf(vm, "%s", error);
    return NEW_NIL();
}

Value d3_animate(VM *vm, int argc, Value *argv)
{
    PiContext *ctx = _require_canvas(vm, argc, argv, "animate() takes a canvas and callback");
    if (argc < 2 || !IS_FUN(argv[1]))
        vm_error(vm, "animate() takes a canvas and callback");
    ctx->frame_callback = argv[1];
    return NEW_NIL();
}

Value d3_key(VM *vm, int argc, Value *argv)
{
    PiContext *ctx = _require_canvas(vm, argc, argv, "key() takes a canvas and a key code");
    if (argc != 2 || !IS_NUM(argv[1]))
        vm_error(vm, "key() takes a canvas and a key code");
    SDL_Scancode code = SDL_GetScancodeFromKey((SDL_Keycode)as_number(argv[1]));
    const Uint8 *state = SDL_GetKeyboardState(NULL);
    return NEW_BOOL(SDL_GetKeyboardFocus() == ctx->window &&
                    code != SDL_SCANCODE_UNKNOWN && state[code]);
}

Value d3_close(VM *vm, int argc, Value *argv)
{
    PiContext *ctx = argc ? _context(argv[0]) : NULL;
    if (ctx)
        ctx->running = FALSE;
    return NEW_NIL();
}

#define ITEM(list, i) (*(Value *)_list_getAt(AS_LIST(list)->items, (i)))

/* These readers never raise, so callers can free memory first. */
static int _read_floats(Value v, float *out, int n)
{
    if (!IS_LIST(v) || PILIST_SIZE(v) != n)
        return 0;
    for (int i = 0; i < n; i++)
    {
        Value item = ITEM(v, i);
        if (!IS_NUM(item))
            return 0;
        out[i] = (float)as_number(item);
    }
    return 1;
}

/* Accepts 0xRRGGBB or [r, g, b] with 0..1 channels. */
static int _read_color(Value v, float out[3])
{
    if (!IS_NUM(v))
        return _read_floats(v, out, 3);
    int c = (int)as_number(v);
    out[0] = ((c >> 16) & 255) / 255.0f;
    out[1] = ((c >> 8) & 255) / 255.0f;
    out[2] = (c & 255) / 255.0f;
    return 1;
}

static void _color_arg(VM *vm, int argc, Value *argv, int i, float out[3])
{
    if (argc > i && !IS_NIL(argv[i]) && !_read_color(argv[i], out))
        vm_error(vm, "color must be 0xRRGGBB or [r, g, b]");
}

static Vec3 _option_vec3(VM *vm, PiMap *map, const char *name, Vec3 fallback)
{
    if (!map)
        return fallback;
    Value v = map_getValueByKey(map, name);
    if (IS_NIL(v))
        return fallback;
    float f[3];
    if (!_read_floats(v, f, 3))
        vm_errorf(vm, "'%s' must be a three-number list", name);
    return (Vec3){f[0], f[1], f[2]};
}

static float _option_num(VM *vm, PiMap *map, const char *name, float fallback)
{
    if (!map)
        return fallback;
    Value v = map_getValueByKey(map, name);
    if (IS_NIL(v))
        return fallback;
    if (!IS_NUM(v))
        vm_errorf(vm, "'%s' must be a number", name);
    return (float)as_number(v);
}

static Mesh *_require_model(VM *vm, PiContext *ctx, int argc, Value *argv)
{
    if (argc < 2 || !IS_MODEL3D(argv[1]))
        vm_error(vm, "expected a canvas and a draw3d model");
    ObjModel3D *model = AS_MODEL3D(argv[1]);
    if (model->ctx != ctx || !model->native)
        vm_error(vm, "model was freed or belongs to another canvas");
    return &((MeshNode *)model->native)->mesh;
}

/* Takes ownership of both arrays. */
static Value _add_mesh(VM *vm, PiContext *ctx, Vertex *vertices, size_t vertex_count,
                       GLuint *indices, size_t index_count, GLenum primitive, int overlay)
{
    Renderer *r = ctx->userdata;
    MeshNode *node = calloc(1, sizeof(*node));
    int ok = node && vertices && indices &&
             _mesh_create(&r->gl, &node->mesh, vertices, vertex_count, indices, index_count);
    free(vertices);
    free(indices);
    if (!ok)
    {
        free(node);
        vm_error(vm, "failed to create mesh");
    }
    node->mesh.primitive = primitive;
    node->mesh.overlay = overlay;
    r->bound_vao = 0;
    node->next = r->meshes;
    r->meshes = node;
    return NEW_OBJ(add_obj(vm, (Object *)new_model3d(ctx, node)));
}

/* Smooth normals: average of the faces touching each vertex. */
static void _compute_normals(Vertex *v, size_t count, const GLuint *idx, size_t index_count)
{
    for (size_t i = 0; i + 2 < index_count; i += 3)
    {
        float *a = v[idx[i]].position, *b = v[idx[i + 1]].position, *c = v[idx[i + 2]].position;
        float e[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        float f[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        float n[3] = {e[1] * f[2] - e[2] * f[1],
                      e[2] * f[0] - e[0] * f[2],
                      e[0] * f[1] - e[1] * f[0]};
        for (int k = 0; k < 3; k++)
            for (int j = 0; j < 3; j++)
                v[idx[i + k]].normal[j] += n[j];
    }
    for (size_t i = 0; i < count; i++)
    {
        float *n = v[i].normal;
        float len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (len > 0)
            for (int j = 0; j < 3; j++)
                n[j] /= len;
    }
}

Value d3_clear(VM *vm, int argc, Value *argv)
{
    _require_canvas(vm, argc, argv, "clear() takes a draw3d canvas");
    float c[3] = {0, 0, 0};
    _color_arg(vm, argc, argv, 1, c);
    glClearColor(c[0], c[1], c[2], 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    return NEW_NIL();
}

Value d3_mesh(VM *vm, int argc, Value *argv)
{
    PiContext *ctx = _require_canvas(vm, argc, argv, "mesh() takes a canvas and data map");
    if (argc != 2 || !IS_MAP(argv[1]))
        vm_error(vm, "mesh() takes a canvas and data map");

    PiMap *data = AS_MAP(argv[1]);
    Value positions = map_getValueByKey(data, "position");
    Value indices = map_getValueByKey(data, "indices");
    Value colors = map_getValueByKey(data, "color");
    Value normals = map_getValueByKey(data, "normal");
    Value uvs = map_getValueByKey(data, "uv");
    Value mode = map_getValueByKey(data, "mode");
    Value overlay_value = map_getValueByKey(data, "overlay");

    if (!IS_LIST(positions) || !IS_LIST(indices))
        vm_error(vm, "mesh() needs 'position' and 'indices' lists");
    int lines = (IS_NUM(mode) && as_number(mode) == GL_LINES) ||
                (IS_STRING(mode) && strcmp(AS_CSTRING(mode), "lines") == 0);
    int triangles = IS_NIL(mode) ||
                    (IS_NUM(mode) && as_number(mode) == GL_TRIANGLES) ||
                    (IS_STRING(mode) && strcmp(AS_CSTRING(mode), "triangles") == 0);
    if (!lines && !triangles)
        vm_error(vm, "mesh() mode must be draw3d.TRIANGLES or draw3d.WIREFRAME");
    int overlay = IS_BOOL(overlay_value) && AS_BOOL(overlay_value);

    int vertex_count = PILIST_SIZE(positions);
    int index_count = PILIST_SIZE(indices);
    if (vertex_count <= 0 || vertex_count > MAX_VERTICES)
        vm_error(vm, "mesh() has an invalid vertex count");
    if (index_count <= 0 || index_count % (lines ? 2 : 3) != 0)
        vm_error(vm, "mesh() indices must contain complete primitives");
    if (IS_LIST(colors) && PILIST_SIZE(colors) != vertex_count)
        vm_error(vm, "mesh() needs one color per vertex");
    if (!IS_NIL(normals) && (!IS_LIST(normals) || PILIST_SIZE(normals) != vertex_count))
        vm_error(vm, "mesh() needs one normal per vertex");
    if (!IS_NIL(uvs) && (!IS_LIST(uvs) || PILIST_SIZE(uvs) != vertex_count))
        vm_error(vm, "mesh() needs one uv per vertex");

    float shared[3] = {1, 1, 1};
    if (!IS_NIL(colors) && !IS_LIST(colors) && !_read_color(colors, shared))
        vm_error(vm, "mesh() color is invalid");

    Vertex *vertices = calloc((size_t)vertex_count, sizeof(*vertices));
    GLuint *index_data = malloc((size_t)index_count * sizeof(*index_data));
    int ok = vertices && index_data;

    for (int i = 0; ok && i < vertex_count; i++)
    {
        Vertex *v = &vertices[i];
        ok = _read_floats(ITEM(positions, i), v->position, 3);
        memcpy(v->color, shared, sizeof(shared));
        if (ok && IS_LIST(colors)) ok = _read_color(ITEM(colors, i), v->color);
        if (ok && IS_LIST(normals)) ok = _read_floats(ITEM(normals, i), v->normal, 3);
        if (ok && IS_LIST(uvs)) ok = _read_floats(ITEM(uvs, i), v->uv, 2);
    }
    for (int i = 0; ok && i < index_count; i++)
    {
        Value item = ITEM(indices, i);
        double n = IS_NUM(item) ? as_number(item) : -1;
        ok = n >= 0 && n < vertex_count && floor(n) == n;
        if (ok) index_data[i] = (GLuint)n;
    }
    if (!ok)
    {
        free(vertices);
        free(index_data);
        vm_error(vm, "mesh() has invalid vertex data or indices");
    }

    if (!lines && IS_NIL(normals))
        _compute_normals(vertices, (size_t)vertex_count, index_data, (size_t)index_count);

    return _add_mesh(vm, ctx, vertices, (size_t)vertex_count, index_data,
                     (size_t)index_count, lines ? GL_LINES : GL_TRIANGLES, overlay);
}

/* A 1x1 quad with normal n; u x v must equal n. */
static void _face(Vertex *vertices, GLuint *indices, int face, Vec3 n, Vec3 u, Vec3 v,
                  float offset, const float color[3])
{
    static const float corner[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    static const int order[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 4; i++)
    {
        float s = corner[i][0] - 0.5f, t = corner[i][1] - 0.5f;
        vertices[face * 4 + i] = (Vertex){
            {n.x * offset + u.x * s + v.x * t,
             n.y * offset + u.y * s + v.y * t,
             n.z * offset + u.z * s + v.z * t},
            {color[0], color[1], color[2]},
            {n.x, n.y, n.z},
            {corner[i][0], corner[i][1]}};
    }
    for (int i = 0; i < 6; i++)
        indices[face * 6 + i] = (GLuint)(face * 4 + order[i]);
}

Value d3_cube(VM *vm, int argc, Value *argv)
{
    PiContext *ctx = _require_canvas(vm, argc, argv, "cube() takes a canvas and color");
    float color[3] = {1, 1, 1};
    _color_arg(vm, argc, argv, 1, color);
    static const Vec3 f[6][3] = {
        {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}}, {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
        {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}}, {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
        {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},  {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}}};
    Vertex *vertices = malloc(24 * sizeof(*vertices));
    GLuint *indices = malloc(36 * sizeof(*indices));
    if (vertices && indices)
        for (int i = 0; i < 6; i++)
            _face(vertices, indices, i, f[i][0], f[i][1], f[i][2], 0.5f, color);
    return _add_mesh(vm, ctx, vertices, 24, indices, 36, GL_TRIANGLES, 0);
}

Value d3_plane(VM *vm, int argc, Value *argv)
{
    PiContext *ctx = _require_canvas(vm, argc, argv, "plane() takes a canvas and color");
    float color[3] = {1, 1, 1};
    _color_arg(vm, argc, argv, 1, color);
    Vertex *vertices = malloc(4 * sizeof(*vertices));
    GLuint *indices = malloc(6 * sizeof(*indices));
    if (vertices && indices)
        _face(vertices, indices, 0, (Vec3){0, 1, 0}, (Vec3){1, 0, 0},
              (Vec3){0, 0, -1}, 0.0f, color);
    return _add_mesh(vm, ctx, vertices, 4, indices, 6, GL_TRIANGLES, 0);
}

Value d3_sphere(VM *vm, int argc, Value *argv)
{
    enum { RINGS = 16, SEGS = 32, VERTS = (RINGS + 1) * (SEGS + 1), IDX = RINGS * SEGS * 6 };
    PiContext *ctx = _require_canvas(vm, argc, argv, "sphere() takes a canvas and color");
    float color[3] = {1, 1, 1};
    _color_arg(vm, argc, argv, 1, color);
    Vertex *vertices = malloc(VERTS * sizeof(*vertices));
    GLuint *indices = malloc(IDX * sizeof(*indices));
    if (vertices && indices)
    {
        const float pi = 3.14159265f;
        for (int i = 0; i <= RINGS; i++)
            for (int j = 0; j <= SEGS; j++)
            {
                float lat = pi * i / RINGS - pi / 2, lon = 2 * pi * j / SEGS;
                float x = cosf(lat) * sinf(lon), y = sinf(lat), z = cosf(lat) * cosf(lon);
                vertices[i * (SEGS + 1) + j] = (Vertex){
                    {x / 2, y / 2, z / 2},
                    {color[0], color[1], color[2]},
                    {x, y, z},
                    {(float)j / SEGS, (float)i / RINGS}};
            }
        int k = 0;
        for (int i = 0; i < RINGS; i++)
            for (int j = 0; j < SEGS; j++)
            {
                GLuint a = i * (SEGS + 1) + j, b = a + 1, d = a + SEGS + 1, c = d + 1;
                GLuint quad[6] = {a, b, c, a, c, d};
                memcpy(&indices[k], quad, sizeof(quad));
                k += 6;
            }
    }
    return _add_mesh(vm, ctx, vertices, VERTS, indices, IDX, GL_TRIANGLES, 0);
}

typedef struct
{
    float *data;
    size_t count, capacity;
} Floats;

static int _push(Floats *a, const float *values, size_t n)
{
    if (a->count + n > a->capacity)
    {
        size_t capacity = (a->capacity + n) * 2;
        float *data = realloc(a->data, capacity * sizeof(float));
        if (!data)
            return 0;
        a->data = data;
        a->capacity = capacity;
    }
    memcpy(a->data + a->count, values, n * sizeof(float));
    a->count += n;
    return 1;
}

/* OBJ indices are 1-based; negative ones count back from the end. */
static const float *_obj_item(const Floats *a, long index, int width)
{
    long total = (long)(a->count / width);
    long i = index < 0 ? total + index : index - 1;
    return i >= 0 && i < total ? a->data + i * width : NULL;
}

static int _obj_corner(char *token, const Floats *p, const Floats *t, const Floats *n,
                       const float color[3], Vertex *out)
{
    *out = (Vertex){0};
    memcpy(out->color, color, sizeof(out->color));

    char *end;
    const float *src = _obj_item(p, strtol(token, &end, 10), 3);
    if (!src)
        return 0;
    memcpy(out->position, src, sizeof(out->position));
    if (*end != '/')
        return 1;
    token = end + 1;
    long index = strtol(token, &end, 10);
    if (end != token && (src = _obj_item(t, index, 2)))
        memcpy(out->uv, src, sizeof(out->uv));
    if (*end == '/' && (src = _obj_item(n, strtol(end + 1, NULL, 10), 3)))
        memcpy(out->normal, src, sizeof(out->normal));
    return 1;
}

Value d3_loadObj(VM *vm, int argc, Value *argv)
{
    PiContext *ctx = _require_canvas(vm, argc, argv, "load_obj() takes a canvas and path");
    if (argc < 2 || !IS_STRING(argv[1]))
        vm_error(vm, "load_obj() takes a canvas and path");
    float color[3] = {1, 1, 1};
    _color_arg(vm, argc, argv, 2, color);

    FILE *file = fopen(AS_CSTRING(argv[1]), "r");
    if (!file)
        vm_errorf(vm, "load_obj() cannot open '%s'", AS_CSTRING(argv[1]));

    Floats p = {0}, t = {0}, n = {0}, out = {0};
    const size_t stride = sizeof(Vertex) / sizeof(float);
    char line[4096];
    int ok = 1;

    while (ok && fgets(line, sizeof(line), file))
    {
        float v[3];
        if (sscanf(line, "v %f %f %f", &v[0], &v[1], &v[2]) == 3)
            ok = _push(&p, v, 3);
        else if (sscanf(line, "vt %f %f", &v[0], &v[1]) == 2)
            ok = _push(&t, v, 2);
        else if (sscanf(line, "vn %f %f %f", &v[0], &v[1], &v[2]) == 3)
            ok = _push(&n, v, 3);
        else if (strncmp(line, "f ", 2) == 0)
        {
            Vertex first, previous, current;
            int corners = 0;
            for (char *token = strtok(line + 2, " \t\r\n"); ok && token;
                 token = strtok(NULL, " \t\r\n"))
            {
                ok = _obj_corner(token, &p, &t, &n, color, &current);
                if (!ok)
                    break;
                if (corners == 0)
                    first = current;
                else if (corners >= 2) /* fan triangulation */
                {
                    Vertex tri[3] = {first, previous, current};
                    Vertex flat[3] = {first, previous, current};
                    GLuint order[3] = {0, 1, 2};
                    for (int i = 0; i < 3; i++)
                        memset(flat[i].normal, 0, sizeof(flat[i].normal));
                    _compute_normals(flat, 3, order, 3);
                    for (int i = 0; i < 3; i++)
                        if (!tri[i].normal[0] && !tri[i].normal[1] && !tri[i].normal[2])
                            memcpy(tri[i].normal, flat[i].normal, sizeof(flat[i].normal));
                    ok = out.count / stride + 3 <= MAX_VERTICES &&
                         _push(&out, (const float *)tri, 3 * stride);
                }
                previous = current;
                corners++;
            }
        }
    }
    fclose(file);
    free(p.data);
    free(t.data);
    free(n.data);

    size_t count = out.count / stride;
    GLuint *indices = ok && count ? malloc(count * sizeof(*indices)) : NULL;
    if (!indices)
    {
        free(out.data);
        vm_error(vm, "load_obj() failed: bad, empty or oversized file");
    }
    for (size_t i = 0; i < count; i++)
        indices[i] = (GLuint)i;
    return _add_mesh(vm, ctx, (Vertex *)out.data, count, indices, count, GL_TRIANGLES, 0);
}

Value d3_setTexture(VM *vm, int argc, Value *argv)
{
    PiContext *ctx = _require_canvas(vm, argc, argv, "set_texture() takes a canvas, model and path");
    Mesh *mesh = _require_model(vm, ctx, argc, argv);
    if (argc != 3 || !IS_STRING(argv[2]))
        vm_error(vm, "set_texture() takes a canvas, model and BMP path");

    SDL_Surface *loaded = SDL_LoadBMP(AS_CSTRING(argv[2]));
    if (!loaded)
        vm_errorf(vm, "set_texture() failed: %s", SDL_GetError());
    SDL_Surface *s = SDL_ConvertSurfaceFormat(loaded, SDL_PIXELFORMAT_RGBA32, 0);
    SDL_FreeSurface(loaded);
    if (!s)
        vm_error(vm, "set_texture() could not convert the image");

    if (!mesh->texture)
        glGenTextures(1, &mesh->texture);
    glBindTexture(GL_TEXTURE_2D, mesh->texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, s->w, s->h, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, s->pixels);
    SDL_FreeSurface(s);
    return NEW_NIL();
}

Value d3_freeMesh(VM *vm, int argc, Value *argv)
{
    PiContext *ctx = _require_canvas(vm, argc, argv, "free_mesh() takes a canvas and model");
    _require_model(vm, ctx, argc, argv);
    ObjModel3D *model = AS_MODEL3D(argv[1]);
    Renderer *r = ctx->userdata;
    for (MeshNode **link = &r->meshes; *link; link = &(*link)->next)
        if (*link == (MeshNode *)model->native)
        {
            MeshNode *node = *link;
            *link = node->next;
            _mesh_destroy(&r->gl, &node->mesh);
            free(node);
            break;
        }
    model->native = NULL;
    r->bound_vao = 0;
    return NEW_NIL();
}

Value d3_draw(VM *vm, int argc, Value *argv)
{
    PiContext *ctx = _require_canvas(vm, argc, argv, "draw() takes a canvas and model");
    Mesh *mesh = _require_model(vm, ctx, argc, argv);
    if (argc > 3 || (argc == 3 && !IS_MAP(argv[2])))
        vm_error(vm, "draw() transform must be a map");
    PiMap *transform = argc == 3 ? AS_MAP(argv[2]) : NULL;

    Vec3 zero = {0, 0, 0};
    Mat4 model = _mat4_model(_option_vec3(vm, transform, "position", zero),
                             _option_vec3(vm, transform, "rotation", zero),
                             _option_num(vm, transform, "scale", 1.0f));
    _renderer_draw(ctx->userdata, mesh, model);
    return NEW_NIL();
}

Value d3_camera(VM *vm, int argc, Value *argv)
{
    PiContext *ctx = _require_canvas(vm, argc, argv, "camera() takes a canvas and map");
    if (argc != 2 || !IS_MAP(argv[1]))
        vm_error(vm, "camera() takes a canvas and map");
    PiMap *map = AS_MAP(argv[1]);
    Renderer *r = ctx->userdata;
    float fov = _option_num(vm, map, "fov", r->fov);
    if (fov <= 0 || fov >= 3.14f)
        vm_error(vm, "camera() fov must be between 0 and 3.14 radians");
    r->eye = _option_vec3(vm, map, "position", r->eye);
    r->look = _option_vec3(vm, map, "rotation", r->look);
    r->fov = fov;
    _update_camera(r);
    return NEW_NIL();
}

/* light(c, [x, y, z], ambient) turns lighting on; light(c) turns it off. */
Value d3_light(VM *vm, int argc, Value *argv)
{
    PiContext *ctx = _require_canvas(vm, argc, argv, "light() takes a canvas");
    Renderer *r = ctx->userdata;
    if (argc < 2 || IS_NIL(argv[1]))
    {
        r->lit = 0;
        return NEW_NIL();
    }
    float d[3];
    if (!_read_floats(argv[1], d, 3))
        vm_error(vm, "light() direction must be [x, y, z]");
    float len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len == 0)
        vm_error(vm, "light() direction cannot be zero");
    r->light_dir = (Vec3){d[0] / len, d[1] / len, d[2] / len};
    r->ambient = argc > 2 && IS_NUM(argv[2]) ? (float)as_number(argv[2]) : 0.25f;
    r->lit = 1;
    return NEW_NIL();
}

Value d3_mouseX(VM *vm, int argc, Value *argv)
{
    _require_canvas(vm, argc, argv, "mouse_x() takes a canvas");
    int x;
    SDL_GetMouseState(&x, NULL);
    return NEW_NUM(x);
}

Value d3_mouseY(VM *vm, int argc, Value *argv)
{
    _require_canvas(vm, argc, argv, "mouse_y() takes a canvas");
    int y;
    SDL_GetMouseState(NULL, &y);
    return NEW_NUM(y);
}

/* button: 1 = left (default), 2 = middle, 3 = right */
Value d3_mouseDown(VM *vm, int argc, Value *argv)
{
    PiContext *ctx = _require_canvas(vm, argc, argv, "mouse_down() takes a canvas");
    int button = argc > 1 && IS_NUM(argv[1]) ? (int)as_number(argv[1]) : 1;
    if (button < 1 || button > 3)
        vm_error(vm, "mouse_down() button must be 1, 2 or 3");
    Uint32 state = SDL_GetMouseState(NULL, NULL);
    return NEW_BOOL(SDL_GetMouseFocus() == ctx->window && (state & SDL_BUTTON(button)));
}

Value d3_text(VM *vm, int argc, Value *argv)
{
    PiContext *ctx = _require_canvas(vm, argc, argv, "text() takes a canvas, x, y and string");
    if (argc < 4 || !IS_NUM(argv[1]) || !IS_NUM(argv[2]) || !IS_STRING(argv[3]))
        vm_error(vm, "text() takes a canvas, x, y and string");
    if (!*AS_CSTRING(argv[3]))
        return NEW_NIL();
    int size = argc > 4 && IS_NUM(argv[4]) ? (int)as_number(argv[4]) : 16;
    if (size != 16 && size != 20)
        vm_error(vm, "text() size must be 16 or 20");
    float color[3] = {1, 1, 1};
    _color_arg(vm, argc, argv, 5, color);

    Renderer *r = ctx->userdata;
    GLFuncs *gl = &r->gl;
    if (!TTF_WasInit() && TTF_Init() != 0)
        vm_error(vm, "text() could not initialize fonts");
    TTF_Font **font = size == 20 ? &r->text_font20 : &r->text_font16;
    if (!*font) *font = pi_openDefaultFont(size);
    if (!*font) vm_error(vm, "text() could not load the default font");
    TTF_SetFontStyle(*font, size == 20 ? TTF_STYLE_BOLD : TTF_STYLE_NORMAL);

    if (!r->text_program)
    {
        r->text_program = _build_program(gl,
            "#version 330 core\nlayout(location=0) in vec3 p; layout(location=3) in vec2 t;"
            " out vec2 uv; void main(){ gl_Position=vec4(p,1); uv=t; }",
            "#version 330 core\nin vec2 uv; out vec4 color; uniform sampler2D image;"
            " void main(){ color=texture(image,uv); }");
        if (!r->text_program)
            vm_error(vm, "text() shader failed");
        gl->GenVertexArrays(1, &r->text_vao);
        gl->GenBuffers(1, &r->text_vbo);
        glGenTextures(1, &r->text_texture);
    }

    SDL_Color fg = {(Uint8)(color[0] * 255), (Uint8)(color[1] * 255),
                    (Uint8)(color[2] * 255), 255};
    SDL_Surface *rendered = TTF_RenderUTF8_Blended(*font, AS_CSTRING(argv[3]), fg);
    if (!rendered) vm_error(vm, "text() could not render text");
    SDL_Surface *surface = SDL_ConvertSurfaceFormat(rendered, SDL_PIXELFORMAT_RGBA32, 0);
    SDL_FreeSurface(rendered);
    if (!surface) vm_error(vm, "text() could not convert text surface");

    float x = (float)as_number(argv[1]), y = (float)as_number(argv[2]);
    float left = 2 * x / ctx->width - 1, right = 2 * (x + surface->w) / ctx->width - 1;
    float top = 1 - 2 * y / ctx->height, bottom = 1 - 2 * (y + surface->h) / ctx->height;
    Vertex vertices[6] = {
        {.position = {left, top, 0}, .uv = {0, 0}},
        {.position = {left, bottom, 0}, .uv = {0, 1}},
        {.position = {right, bottom, 0}, .uv = {1, 1}},
        {.position = {left, top, 0}, .uv = {0, 0}},
        {.position = {right, bottom, 0}, .uv = {1, 1}},
        {.position = {right, top, 0}, .uv = {1, 0}}};

    gl->UseProgram(r->text_program);
    gl->BindVertexArray(r->text_vao);
    gl->BindBuffer(GL_ARRAY_BUFFER, r->text_vbo);
    gl->BufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STREAM_DRAW);
    _attribute(gl, 0, 3, offsetof(Vertex, position));
    _attribute(gl, 3, 2, offsetof(Vertex, uv));
    glBindTexture(GL_TEXTURE_2D, r->text_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, surface->w, surface->h, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, surface->pixels);
    SDL_FreeSurface(surface);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    gl->UseProgram(r->program);
    r->bound_vao = 0;
    return NEW_NIL();
}

void d3_cleanupContext(PiContext *ctx)
{
    if (!ctx || ctx->cleaned)
        return;
    ctx->cleaned = TRUE;
    ctx->running = FALSE;

    if (ctx->gl_context && ctx->window)
        SDL_GL_MakeCurrent(ctx->window, ctx->gl_context);
    _renderer_destroy(ctx->userdata);
    ctx->userdata = NULL;

    if (ctx->gl_context)
    {
        SDL_GL_DeleteContext(ctx->gl_context);
        ctx->gl_context = NULL;
    }
    if (ctx->window)
    {
        SDL_DestroyWindow(ctx->window);
        ctx->window = NULL;
    }
    ctx->frame_callback = NEW_NIL();
}

static void _handle_events(PiContext *ctx)
{
    SDL_Event event;
    Uint32 window_id = SDL_GetWindowID((SDL_Window *)ctx->window);
    while (SDL_PollEvent(&event))
    {
        if (event.type == SDL_QUIT ||
            (event.type == SDL_KEYDOWN && event.key.windowID == window_id &&
             event.key.keysym.sym == SDLK_ESCAPE))
            ctx->running = FALSE;

        if (event.type == SDL_WINDOWEVENT && event.window.windowID == window_id)
        {
            if (event.window.event == SDL_WINDOWEVENT_CLOSE)
                ctx->running = FALSE;
            if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED)
            {
                ctx->width = event.window.data1;
                ctx->height = event.window.data2;
                _renderer_resize(ctx->userdata, ctx->width, ctx->height);
            }
        }
    }
}

Value d3_run(VM *vm, int argc, Value *argv)
{
    PiContext *ctx = _require_canvas(vm, argc, argv, "run() takes a draw3d canvas");
    Uint64 last = SDL_GetPerformanceCounter();

    while (ctx->running)
    {
        SDL_GL_MakeCurrent(ctx->window, ctx->gl_context);
        _handle_events(ctx);
        if (!ctx->running)
            break;

        Uint64 now = SDL_GetPerformanceCounter();
        double dt = (double)(now - last) / (double)SDL_GetPerformanceFrequency();
        last = now;

        if (!IS_NIL(ctx->frame_callback))
        {
            Value args[] = {NEW_OBJ((Object *)ctx), NEW_NUM(dt)};
            call_func(vm, AS_FUN(ctx->frame_callback), 2, args, NEW_NIL());
        }
        if (!ctx->running)
            break;
        SDL_GL_MakeCurrent(ctx->window, ctx->gl_context);
        SDL_GL_SwapWindow(ctx->window);
    }

    d3_cleanupContext(ctx);
    return NEW_NIL();
}

static BuiltinFunc draw3d_funcs[] = {
    {"canvas", d3_canvas},       {"run", d3_run},
    {"clear", d3_clear},         {"mesh", d3_mesh},
    {"draw", d3_draw},           {"animate", d3_animate},
    {"key", d3_key},             {"text", d3_text},
    {"close", d3_close},         {"camera", d3_camera},
    {"light", d3_light},         {"cube", d3_cube},
    {"sphere", d3_sphere},       {"plane", d3_plane},
    {"load_obj", d3_loadObj},   {"set_texture", d3_setTexture},
    {"free_mesh", d3_freeMesh}, {"mouse_x", d3_mouseX},
    {"mouse_y", d3_mouseY},     {"mouse_down", d3_mouseDown},
};
static BuiltinConst draw3d_consts[] = {
    {"TRIANGLES", NEW_NUM(GL_TRIANGLES)},
    {"WIREFRAME", NEW_NUM(GL_LINES)},
    {"COLOR_BLACK", NEW_NUM(0x000000)},
    {"COLOR_WHITE", NEW_NUM(0xffffff)},
    {"KEY_UP", NEW_NUM(SDLK_UP)},
    {"KEY_DOWN", NEW_NUM(SDLK_DOWN)},
    {"KEY_LEFT", NEW_NUM(SDLK_LEFT)},
    {"KEY_RIGHT", NEW_NUM(SDLK_RIGHT)},
    {"KEY_SPACE", NEW_NUM(SDLK_SPACE)},
};
DEFINE_BUILTIN_MODULE(module_draw3d, "draw3d", draw3d_funcs, draw3d_consts);
