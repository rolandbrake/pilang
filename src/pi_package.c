
#ifndef _WIN32
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L /* strdup, fseeko, ftello under strict -std=c11 */
#endif
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64 /* 64-bit fseeko/ftello on 32-bit POSIX */
#endif
#endif

#include "pi_package.h"

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "builtin/pi_loon.h"

#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#endif

/* The trailer is written with a single fwrite, so it must have no padding. */
typedef char pi_trailer_size_must_be_56[sizeof(PiPackageTrailer) == 56 ? 1 : -1];

static void _bundle_errorf(char *error, size_t error_size, const char *format, ...)
{
    if (!error || !error_size)
        return;
    va_list args;
    va_start(args, format);
    vsnprintf(error, error_size, format, args);
    va_end(args);
}

static void _bundle_error(char *error, size_t error_size, const char *message)
{
    _bundle_errorf(error, error_size, "%s", message);
}

/* snprintf that reports truncation instead of silently cutting the string. */
static bool _format(char *buffer, size_t size, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    int written = vsnprintf(buffer, size, format, args);
    va_end(args);
    return written >= 0 && (size_t)written < size;
}

static int seek_(FILE *file, int64_t offset, int whence)
{
#ifdef _WIN32
    return _fseeki64(file, offset, whence);
#else
    return fseeko(file, (off_t)offset, whence);
#endif
}

static int64_t tell_(FILE *file)
{
#ifdef _WIN32
    return _ftelli64(file);
#else
    return (int64_t)ftello(file);
#endif
}

/* Size of the stream; leaves the position at the start. */
static bool _file_size(FILE *file, int64_t *size)
{
    if (seek_(file, 0, SEEK_END) != 0)
        return FALSE;
    int64_t length = tell_(file);
    if (length < 0 || seek_(file, 0, SEEK_SET) != 0)
        return FALSE;
    *size = length;
    return TRUE;
}

/* Reads the whole stream into a NUL-terminated heap buffer. */
static char *_read_stream(FILE *file, size_t *length_out)
{
    int64_t length;
    if (!_file_size(file, &length) || (uint64_t)length >= SIZE_MAX)
        return NULL;
    char *text = malloc((size_t)length + 1);
    if (!text)
        return NULL;
    if (fread(text, 1, (size_t)length, file) != (size_t)length)
    {
        free(text);
        return NULL;
    }
    text[length] = '\0';
    if (length_out)
        *length_out = (size_t)length;
    return text;
}

static char *_read_text(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file)
        return NULL;
    char *text = _read_stream(file, NULL);
    fclose(file);
    return text;
}

static bool _copy_file(FILE *source, FILE *destination)
{
    char buffer[8192];
    size_t count;
    while ((count = fread(buffer, 1, sizeof(buffer), source)) != 0)
        if (fwrite(buffer, 1, count, destination) != count)
            return FALSE;
    return !ferror(source);
}

/* Opens a file shipped next to the runtime (../resources/<asset>), falling
 * back to ./resources/<asset>. */
static FILE *_open_resource(const char *runtime_path, const char *asset)
{
    const char *separator = strrchr(runtime_path, '/');
    const char *backslash = strrchr(runtime_path, '\\');
    if (!separator || (backslash && backslash > separator))
        separator = backslash;
    if (separator)
    {
        size_t directory_length = (size_t)(separator - runtime_path);
        size_t capacity = directory_length + strlen("/../resources/") + strlen(asset) + 1;
        char *path = malloc(capacity);
        if (path)
        {
            snprintf(path, capacity, "%.*s/../resources/%s", (int)directory_length, runtime_path, asset);
            FILE *file = fopen(path, "rb");
            free(path);
            if (file)
                return file;
        }
    }
    char path[256];
    if (!_format(path, sizeof(path), "resources/%s", asset))
        return NULL;
    return fopen(path, "rb");
}

/* "game.pi" -> "game.px", anything else -> "<name>.px". */
static bool _payload_path(char *destination, size_t size, const char *entry)
{
    const char *dot = strrchr(entry, '.');
    size_t base = (dot && strcmp(dot, ".pi") == 0) ? (size_t)(dot - entry) : strlen(entry);
    return _format(destination, size, "%.*s.px", (int)base, entry);
}

static const LoonValue *_required_string(const LoonValue *object, const char *key)
{
    const LoonValue *value = loon_objectGet(object, key);
    if (!value || value->type != LOON_STRING)
    {
        fprintf(stderr, "Manifest field '%s' must be a string.\n", key);
        return NULL;
    }
    return value;
}

static bool _optional_string(const LoonValue *object, const char *key, const LoonValue **value)
{
    *value = loon_objectGet(object, key);
    if (*value && (*value)->type != LOON_STRING)
    {
        fprintf(stderr, "Manifest field '%s' must be a string.\n", key);
        return FALSE;
    }
    return TRUE;
}

static bool _is_stringArray(const LoonValue *value)
{
    if (value->type != LOON_ARRAY)
        return FALSE;
    for (size_t i = 0; i < value->as.array.count; i++)
        if (value->as.array.items[i]->type != LOON_STRING)
            return FALSE;
    return TRUE;
}

/* Reads and parses ./package.loon. Prints the reason on failure. */
static bool _load_manifest(LoonValue **manifest_out)
{
    char *source = _read_text("package.loon");
    if (!source)
    {
        fprintf(stderr, "Could not read package.loon in the current directory.\n");
        return FALSE;
    }
    LoonError error = {0};
    LoonValue *manifest = loon_parse(source, &error);
    free(source);
    if (!manifest)
    {
        fprintf(stderr, "Invalid package.loon at %zu:%zu: %s\n", error.line, error.column, error.message);
        return FALSE;
    }
    if (manifest->type != LOON_OBJECT)
    {
        fprintf(stderr, "package.loon must contain an object.\n");
        loon_free(manifest);
        return FALSE;
    }
    *manifest_out = manifest;
    return TRUE;
}

bool package_load(PiPackage *package, const char *target)
{
    memset(package, 0, sizeof(*package));
    LoonValue *manifest = NULL;
    if (!_load_manifest(&manifest))
        return FALSE;

    const LoonValue *name = _required_string(manifest, "name");
    const LoonValue *version = _required_string(manifest, "version");
    const LoonValue *entry = _required_string(manifest, "entry");
    const LoonValue *targets = loon_objectGet(manifest, "targets");
    const LoonValue *config = NULL;
    const LoonValue *output = NULL;
    const LoonValue *icon = NULL;
    const LoonValue *files = NULL;
    const LoonValue *console = NULL;

    /* Validate 'targets' before looking anything up inside it. */
    if (!targets || targets->type != LOON_OBJECT)
        fprintf(stderr, "Manifest field 'targets' must be an object.\n");
    else if (!(config = loon_objectGet(targets, target)))
        fprintf(stderr, "Manifest has no '%s' target.\n", target);
    else if (config->type != LOON_OBJECT)
    {
        fprintf(stderr, "Manifest target '%s' must be an object.\n", target);
        config = NULL;
    }

    bool valid = name && version && entry && config;
    if (config)
    {
        output = _required_string(config, "output");
        valid = valid && output;
        valid = _optional_string(config, "icon", &icon) && valid;
        files = loon_objectGet(config, "files");
        console = loon_objectGet(config, "console");
        if (console && console->type != LOON_BOOL)
        {
            fprintf(stderr, "Manifest field 'console' must be true or false.\n");
            valid = FALSE;
        }
        if (files && !_is_stringArray(files))
        {
            fprintf(stderr, "Manifest field 'files' must be an array of strings.\n");
            valid = FALSE;
        }
    }
    if (!valid)
    {
        loon_free(manifest);
        return FALSE;
    }

    package->name = strdup(name->as.string);
    package->version = strdup(version->as.string);
    package->entry = strdup(entry->as.string);
    package->output = strdup(output->as.string);
    package->icon = icon ? strdup(icon->as.string) : NULL;
    package->console = !console || console->as.boolean;
    if (!package->name || !package->version || !package->entry || !package->output ||
        (icon && !package->icon))
        goto out_of_memory;

    if (files && files->as.array.count > 0)
    {
        size_t count = files->as.array.count;
        package->files = calloc(count, sizeof(char *));
        if (!package->files)
            goto out_of_memory;
        package->file_count = count; /* set early so package_free handles a partial list */
        for (size_t i = 0; i < count; i++)
        {
            package->files[i] = strdup(files->as.array.items[i]->as.string);
            if (!package->files[i])
                goto out_of_memory;
        }
    }
    loon_free(manifest);
    return TRUE;

out_of_memory:
    fprintf(stderr, "Out of memory while reading package.loon.\n");
    loon_free(manifest);
    package_free(package);
    return FALSE;
}

bool package_targets(char ***targets, size_t *target_count)
{
    *targets = NULL;
    *target_count = 0;
    LoonValue *manifest = NULL;
    if (!_load_manifest(&manifest))
        return FALSE;

    const LoonValue *configured = loon_objectGet(manifest, "targets");
    if (!configured || configured->type != LOON_OBJECT || configured->as.object.count == 0)
    {
        fprintf(stderr, "Manifest field 'targets' must be a non-empty object.\n");
        loon_free(manifest);
        return FALSE;
    }
    size_t count = configured->as.object.count;
    char **names = calloc(count, sizeof(char *));
    bool ok = names != NULL;
    for (size_t i = 0; ok && i < count; i++)
    {
        names[i] = strdup(configured->as.object.members[i].key);
        ok = names[i] != NULL;
    }
    loon_free(manifest);
    if (!ok)
    {
        if (names)
            package_freeTargets(names, count);
        return FALSE;
    }
    *targets = names;
    *target_count = count;
    return TRUE;
}

void package_freeTargets(char **targets, size_t target_count)
{
    for (size_t i = 0; i < target_count; i++)
        free(targets[i]);
    free(targets);
}

void package_free(PiPackage *package)
{
    free(package->name);
    free(package->version);
    free(package->entry);
    free(package->output);
    free(package->icon);
    for (size_t i = 0; i < package->file_count; i++)
        free(package->files[i]);
    free(package->files);
    memset(package, 0, sizeof(*package));
}

#ifdef _WIN32

typedef struct
{
    char *data;
    size_t length;
    size_t capacity;
} PiTextBuffer;

static bool _text_append(PiTextBuffer *buffer, const char *text, size_t length)
{
    size_t needed = buffer->length + length + 1;
    if (needed < buffer->length)
        return FALSE;
    if (needed > buffer->capacity)
    {
        size_t capacity = buffer->capacity ? buffer->capacity : 256;
        while (capacity < needed)
            capacity *= 2;
        char *grown = realloc(buffer->data, capacity);
        if (!grown)
            return FALSE;
        buffer->data = grown;
        buffer->capacity = capacity;
    }
    memcpy(buffer->data + buffer->length, text, length);
    buffer->length += length;
    buffer->data[buffer->length] = '\0';
    return TRUE;
}

/* Appends a JSON string literal. '<', '>' and '&' are escaped as well so the
 * result is safe to embed inside an HTML <script> block. */
static bool _text_appendJson(PiTextBuffer *buffer, const char *text)
{
    if (!_text_append(buffer, "\"", 1))
        return FALSE;
    for (; *text; text++)
    {
        unsigned char c = (unsigned char)*text;
        char escaped[8];
        size_t length = 1;
        switch (c)
        {
        case '"':
            memcpy(escaped, "\\\"", 2);
            length = 2;
            break;
        case '\\':
            memcpy(escaped, "\\\\", 2);
            length = 2;
            break;
        case '\n':
            memcpy(escaped, "\\n", 2);
            length = 2;
            break;
        case '\r':
            memcpy(escaped, "\\r", 2);
            length = 2;
            break;
        case '\t':
            memcpy(escaped, "\\t", 2);
            length = 2;
            break;
        default:
            if (c < 0x20 || c == '<' || c == '>' || c == '&')
            {
                snprintf(escaped, sizeof(escaped), "\\u%04x", (unsigned)c);
                length = 6;
            }
            else
                escaped[0] = (char)c;
        }
        if (!_text_append(buffer, escaped, length))
            return FALSE;
    }
    return _text_append(buffer, "\"", 1);
}

static bool _copy_path(const char *source, const char *destination)
{
    FILE *in = fopen(source, "rb");
    if (!in)
        return FALSE;
    FILE *out = fopen(destination, "wb");
    if (!out)
    {
        fclose(in);
        return FALSE;
    }
    bool ok = _copy_file(in, out);
    fclose(in);
    if (fclose(out) != 0) /* buffered writes can fail only at close */
        ok = FALSE;
    return ok;
}

static bool _web_copyAsset(const char *runtime_path, const char *asset, const char *destination)
{
    FILE *in = _open_resource(runtime_path, asset);
    if (!in)
        return FALSE;
    FILE *out = fopen(destination, "wb");
    if (!out)
    {
        fclose(in);
        return FALSE;
    }
    bool ok = _copy_file(in, out);
    fclose(in);
    if (fclose(out) != 0)
        ok = FALSE;
    return ok;
}

/* Relative, no drive letter, no ".." component, and at least one real name
 * ("." alone would make the output directory the project directory). */
static bool _web_safePath(const char *path)
{
    if (!path || !path[0] || path[0] == '/' || path[0] == '\\' || strchr(path, ':'))
        return FALSE;
    bool has_name = FALSE;
    const char *p = path;
    while (*p)
    {
        size_t length = strcspn(p, "/\\");
        if (length == 2 && p[0] == '.' && p[1] == '.')
            return FALSE;
        if (length > 0 && !(length == 1 && p[0] == '.'))
            has_name = TRUE;
        p += length;
        if (*p)
            p++;
    }
    return has_name;
}

static const char *_skip_dots(const char *p)
{
    for (;;)
    {
        while (*p == '/' || *p == '\\')
            p++;
        if (p[0] == '.' && (p[1] == '/' || p[1] == '\\' || p[1] == '\0'))
            p++;
        else
            return p;
    }
}

/* TRUE when 'path' is 'dir' itself or lies inside it (case-insensitive,
 * either slash style, "." components ignored). */
static bool _web_within(const char *path, const char *dir)
{
    for (;;)
    {
        path = _skip_dots(path);
        dir = _skip_dots(dir);
        if (!*dir)
            return TRUE;
        if (!*path)
            return FALSE;
        size_t path_length = strcspn(path, "/\\");
        size_t dir_length = strcspn(dir, "/\\");
        if (path_length != dir_length || _strnicmp(path, dir, path_length) != 0)
            return FALSE;
        path += path_length;
        dir += dir_length;
    }
}

static bool _web_writeHtmlEscaped(FILE *output, const char *text)
{
    for (; *text; text++)
    {
        const char *escaped = NULL;
        switch (*text)
        {
        case '&':
            escaped = "&amp;";
            break;
        case '<':
            escaped = "&lt;";
            break;
        case '>':
            escaped = "&gt;";
            break;
        case '"':
            escaped = "&quot;";
            break;
        case '\'':
            escaped = "&#39;";
            break;
        }
        if (escaped)
        {
            if (fputs(escaped, output) == EOF)
                return FALSE;
        }
        else if (fputc((unsigned char)*text, output) == EOF)
            return FALSE;
    }
    return TRUE;
}

static bool _web_writeTemplate(FILE *output, const char *text, const char *files, const PiPackage *package)
{
    const char *cursor = text;
    while (*cursor)
    {
        const char *token = strstr(cursor, "{{");
        if (!token)
            return fputs(cursor, output) != EOF;
        size_t before = (size_t)(token - cursor);
        if (fwrite(cursor, 1, before, output) != before)
            return FALSE;
        if (!strncmp(token, "{{TITLE}}", 9))
        {
            if (!_web_writeHtmlEscaped(output, package->name))
                return FALSE;
            cursor = token + 9;
        }
        else if (!strncmp(token, "{{ICON}}", 8))
        {
            if (package->icon && _web_safePath(package->icon) &&
                (fputs("<link rel=\"icon\" href=\"", output) == EOF ||
                 !_web_writeHtmlEscaped(output, package->icon) || fputs("\">", output) == EOF))
                return FALSE;
            cursor = token + 8;
        }
        else if (!strncmp(token, "{{FILES}}", 9))
        {
            if (fputs(files, output) == EOF)
                return FALSE;
            cursor = token + 9;
        }
        else
        {
            /* Unknown placeholder: emit the first brace and rescan after it. */
            if (fputc('{', output) == EOF)
                return FALSE;
            cursor = token + 1;
        }
    }
    return TRUE;
}

/* Creates every directory leading up to the last component of 'path'. */
static bool _web_makeParents(char *path)
{
    for (char *p = path + 1; *p; p++)
        if (*p == '/' || *p == '\\')
        {
            char saved = *p;
            *p = '\0';
            bool failed = _mkdir(path) != 0 && errno != EEXIST;
            *p = saved;
            if (failed)
                return FALSE;
        }
    return TRUE;
}

static bool _web_deleteFile(const char *path, DWORD attr)
{
    if (attr & FILE_ATTRIBUTE_READONLY)
        SetFileAttributesA(path, attr & ~(DWORD)FILE_ATTRIBUTE_READONLY);
    return DeleteFileA(path) != 0;
}

static bool _web_removeTree(const char *path)
{
    DWORD attr = GetFileAttributesA(path);
    if (attr == INVALID_FILE_ATTRIBUTES)
    {
        DWORD code = GetLastError();
        return code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND;
    }
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY))
        return _web_deleteFile(path, attr);
    /* A junction or directory symlink: remove the link, never what it points to. */
    if (attr & FILE_ATTRIBUTE_REPARSE_POINT)
        return RemoveDirectoryA(path) != 0;

    char pattern[MAX_PATH];
    if (!_format(pattern, sizeof(pattern), "%s\\*", path))
        return FALSE;
    WIN32_FIND_DATAA item;
    HANDLE find = FindFirstFileA(pattern, &item);
    if (find == INVALID_HANDLE_VALUE)
        return RemoveDirectoryA(path) != 0;

    bool ok = TRUE;
    do
    {
        if (!strcmp(item.cFileName, ".") || !strcmp(item.cFileName, ".."))
            continue;
        char child[MAX_PATH];
        if (!_format(child, sizeof(child), "%s\\%s", path, item.cFileName) || !_web_removeTree(child))
        {
            ok = FALSE;
            break;
        }
    } while (FindNextFileA(find, &item));
    FindClose(find);
    return ok && RemoveDirectoryA(path) != 0;
}

/* Copies a file or directory tree into 'output' and records each copied file
 * (as a URL-style relative path) in 'listing' as a comma-separated JSON list. */
static bool _web_copyPath(const char *output, const char *source, const char *relative, PiTextBuffer *listing)
{
    DWORD attr = GetFileAttributesA(source);
    if (attr == INVALID_FILE_ATTRIBUTES)
        return FALSE;
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY))
    {
        char target[MAX_PATH];
        char url[MAX_PATH];
        if (!_format(target, sizeof(target), "%s/%s", output, relative) ||
            !_format(url, sizeof(url), "%s", relative) ||
            !_web_makeParents(target) || !_copy_path(source, target))
            return FALSE;
        for (char *p = url; *p; p++)
            if (*p == '\\')
                *p = '/';
        return (listing->length == 0 || _text_append(listing, ",", 1)) && _text_appendJson(listing, url);
    }

    char pattern[MAX_PATH];
    if (!_format(pattern, sizeof(pattern), "%s\\*", source))
        return FALSE;
    WIN32_FIND_DATAA item;
    HANDLE find = FindFirstFileA(pattern, &item);
    if (find == INVALID_HANDLE_VALUE)
        return FALSE;
    bool ok = TRUE;
    do
    {
        if (!strcmp(item.cFileName, ".") || !strcmp(item.cFileName, ".."))
            continue;
        char child_source[MAX_PATH], child_relative[MAX_PATH];
        if (!_format(child_source, sizeof(child_source), "%s\\%s", source, item.cFileName) ||
            !_format(child_relative, sizeof(child_relative), "%s/%s", relative, item.cFileName) ||
            !_web_copyPath(output, child_source, child_relative, listing))
        {
            ok = FALSE;
            break;
        }
    } while (FindNextFileA(find, &item));
    FindClose(find);
    return ok;
}

/* Runs "make -C <root> web" without going through the shell. */
static bool _web_buildRuntime(const char *root)
{
    char command[MAX_PATH + 32];
    if (!_format(command, sizeof(command), "make -C \"%s\" web", root))
        return FALSE;
    STARTUPINFOA startup;
    PROCESS_INFORMATION process;
    memset(&startup, 0, sizeof(startup));
    startup.cb = sizeof(startup);
    if (!CreateProcessA(NULL, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process))
        return FALSE;
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return code == 0;
}

bool package_web(const char *runtime_path, const PiPackage *package, char *error, size_t error_size)
{
    static const char *const runtime_files[] = {"pilang.js", "pilang.wasm", "pilang.data"};
    bool ok = FALSE;
    bool missing = FALSE;
    bool written = FALSE;
    PiTextBuffer listing = {0};
    char *template_text = NULL;
    FILE *template_file = NULL;
    FILE *index = NULL;
    char root[MAX_PATH], source[MAX_PATH], target[MAX_PATH], entry_px[MAX_PATH], directory[MAX_PATH];

    if (error && error_size)
        error[0] = '\0';

    /* <root>\bin\pilang.exe -> <root> */
    DWORD root_length = GetModuleFileNameA(NULL, root, sizeof(root));
    if (root_length == 0 || root_length >= sizeof(root))
    {
        _bundle_error(error, error_size, "could not locate Pilang runtime");
        goto done;
    }
    for (int level = 0; level < 2; level++)
    {
        char *slash = strrchr(root, '\\');
        if (!slash)
        {
            _bundle_error(error, error_size, "could not locate Pilang runtime");
            goto done;
        }
        *slash = '\0';
    }

    for (size_t i = 0; i < sizeof(runtime_files) / sizeof(runtime_files[0]); i++)
    {
        if (!_format(source, sizeof(source), "%s/bin/%s", root, runtime_files[i]))
        {
            _bundle_error(error, error_size, "Pilang installation path is too long");
            goto done;
        }
        if (GetFileAttributesA(source) == INVALID_FILE_ATTRIBUTES)
            missing = TRUE;
    }
    if (missing && !_web_buildRuntime(root))
    {
        _bundle_error(error, error_size, "Emscripten web runtime build failed");
        goto done;
    }

    /* Validate every path before anything is deleted. */
    if (!_web_safePath(package->output))
    {
        _bundle_errorf(error, error_size,
                       "invalid web output directory '%s' (use a relative path inside the project)",
                       package->output);
        goto done;
    }
    if (!_payload_path(entry_px, sizeof(entry_px), package->entry) || !_web_safePath(entry_px))
    {
        _bundle_errorf(error, error_size, "invalid entry path '%s'", package->entry);
        goto done;
    }
    if (_web_within("package.loon", package->output) || _web_within(entry_px, package->output))
    {
        _bundle_errorf(error, error_size, "web output directory '%s' would overwrite project files",
                       package->output);
        goto done;
    }
    for (size_t i = 0; i < package->file_count; i++)
    {
        if (!_web_safePath(package->files[i]))
        {
            _bundle_errorf(error, error_size, "invalid file path '%s' in manifest", package->files[i]);
            goto done;
        }
        if (_web_within(package->files[i], package->output))
        {
            _bundle_errorf(error, error_size, "web output directory '%s' would overwrite '%s'",
                           package->output, package->files[i]);
            goto done;
        }
    }

    if (!_web_removeTree(package->output))
    {
        _bundle_errorf(error, error_size, "could not clear web output directory '%s'", package->output);
        goto done;
    }
    if (!_format(directory, sizeof(directory), "%s", package->output) || !_web_makeParents(directory) ||
        (_mkdir(directory) != 0 && errno != EEXIST))
    {
        _bundle_errorf(error, error_size, "could not create web output directory '%s'", package->output);
        goto done;
    }

    if (!_web_copyPath(package->output, entry_px, entry_px, &listing))
    {
        _bundle_errorf(error, error_size, "could not copy compiled application '%s'", entry_px);
        goto done;
    }
    for (size_t i = 0; i < package->file_count; i++)
        if (!_web_copyPath(package->output, package->files[i], package->files[i], &listing))
        {
            _bundle_errorf(error, error_size, "could not copy web package file '%s'", package->files[i]);
            goto done;
        }

    if (!_format(target, sizeof(target), "%s/_launch.png", package->output) ||
        !_web_copyAsset(runtime_path, "_launch.png", target))
    {
        _bundle_error(error, error_size, "could not copy launch image 'resources/_launch.png'");
        goto done;
    }
    if (!_format(target, sizeof(target), "%s/resources/JetBrainsMono-Light.ttf", package->output) ||
        !_web_makeParents(target) || !_web_copyAsset(runtime_path, "JetBrainsMono-Light.ttf", target))
    {
        _bundle_error(error, error_size, "could not copy splash font 'resources/JetBrainsMono-Light.ttf'");
        goto done;
    }

    template_file = _open_resource(runtime_path, "web-package.html");
    if (template_file)
    {
        template_text = _read_stream(template_file, NULL);
        fclose(template_file);
        template_file = NULL;
    }
    if (!template_text)
    {
        _bundle_error(error, error_size, "could not read web template 'resources/web-package.html'");
        goto done;
    }
    if (!_format(target, sizeof(target), "%s/index.html", package->output))
    {
        _bundle_error(error, error_size, "web output path is too long");
        goto done;
    }
    index = fopen(target, "wb");
    written = index && _web_writeTemplate(index, template_text, listing.data ? listing.data : "", package);
    if (index && fclose(index) != 0)
        written = FALSE;
    index = NULL;
    if (!written)
    {
        _bundle_error(error, error_size, "could not write index.html");
        goto done;
    }

    for (size_t i = 0; i < sizeof(runtime_files) / sizeof(runtime_files[0]); i++)
        if (!_format(source, sizeof(source), "%s/bin/%s", root, runtime_files[i]) ||
            !_format(target, sizeof(target), "%s/%s", package->output, runtime_files[i]) ||
            !_copy_path(source, target))
        {
            _bundle_errorf(error, error_size, "could not copy web runtime file '%s'", runtime_files[i]);
            goto done;
        }
    ok = TRUE;

done:
    if (template_file)
        fclose(template_file);
    if (index)
        fclose(index);
    free(template_text);
    free(listing.data);
    return ok;
}
#else
bool package_web(const char *runtime_path, const PiPackage *package, char *error, size_t error_size)
{
    (void)runtime_path;
    (void)package;
    _bundle_error(error, error_size, "web packaging is available from Windows development builds only");
    return FALSE;
}
#endif

#ifdef _WIN32
static uint32_t _be32(const unsigned char *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static uint32_t _le32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Embeds a PNG (<= 256x256) or ICO as the executable's icon. Must run before
 * the payload is appended: updating resources rewrites the executable. */
static bool _set_windowsIcon(const char *executable, const char *icon_path)
{
    static const unsigned char png_signature[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    FILE *file = fopen(icon_path, "rb");
    if (!file)
        return FALSE;
    size_t length = 0;
    unsigned char *png = (unsigned char *)_read_stream(file, &length);
    fclose(file);
    if (!png)
        return FALSE;
    if (length <= 24 || (uint64_t)length > UINT32_MAX)
    {
        free(png);
        return FALSE;
    }

    const unsigned char *image = png;
    uint32_t image_size = (uint32_t)length;
    unsigned char group[20] = {0, 0, 1, 0, 1, 0};
    bool ok = TRUE;

    if (memcmp(png, png_signature, sizeof(png_signature)) == 0)
    {
        uint32_t width = _be32(png + 16);
        uint32_t height = _be32(png + 20);
        if (memcmp(png + 12, "IHDR", 4) != 0 || !width || !height || width > 256 || height > 256)
            ok = FALSE;
        else
        {
            group[6] = (unsigned char)(width == 256 ? 0 : width);
            group[7] = (unsigned char)(height == 256 ? 0 : height);
            group[10] = 1;
            group[12] = 32;
        }
    }
    else if (png[0] == 0 && png[1] == 0 && png[2] == 1 && png[3] == 0)
    {
        uint16_t count = (uint16_t)(png[4] | (png[5] << 8));
        const unsigned char *selected = NULL;
        uint32_t selected_pixels = 0;
        for (uint16_t i = 0; i < count && 6 + ((size_t)i + 1) * 16 <= length; i++)
        {
            const unsigned char *entry = png + 6 + (size_t)i * 16;
            uint32_t width = entry[0] ? entry[0] : 256;
            uint32_t height = entry[1] ? entry[1] : 256;
            uint32_t size = _le32(entry + 8);
            uint32_t offset = _le32(entry + 12);
            if (size && offset <= (uint32_t)length && size <= (uint32_t)length - offset &&
                width * height > selected_pixels)
            {
                selected = entry;
                selected_pixels = width * height;
            }
        }
        if (!selected)
            ok = FALSE;
        else
        {
            image_size = _le32(selected + 8);
            image = png + _le32(selected + 12);
            memcpy(group + 6, selected, 8);
        }
    }
    else
        ok = FALSE;

    if (!ok)
    {
        free(png);
        return FALSE;
    }
    group[14] = (unsigned char)image_size;
    group[15] = (unsigned char)(image_size >> 8);
    group[16] = (unsigned char)(image_size >> 16);
    group[17] = (unsigned char)(image_size >> 24);
    group[18] = 1;

    HANDLE update = BeginUpdateResourceA(executable, FALSE);
    if (!update)
    {
        free(png);
        return FALSE;
    }
    ok = UpdateResourceA(update, RT_ICON, MAKEINTRESOURCEA(1), 0, (void *)image, image_size) &&
         UpdateResourceA(update, RT_GROUP_ICON, MAKEINTRESOURCEA(1), 0, group, sizeof(group));
    BOOL ended = EndUpdateResourceA(update, ok ? FALSE : TRUE);
    free(png);
    return ok && ended;
}
#endif

bool package_bundle(const char *runtime_path, const PiPackage *package, char *error, size_t error_size)
{
    bool ok = FALSE;
    bool output_created = FALSE;
    char *payload_path = NULL;
    FILE *runtime = NULL, *payload = NULL, *launch = NULL, *font = NULL, *output = NULL;
    int64_t launch_size = 0, font_size = 0, payload_size = 0;
    int64_t launch_offset = 0, font_offset = 0, payload_offset = 0;

    if (error && error_size)
        error[0] = '\0';

#ifndef _WIN32
    if (package->icon)
    {
        _bundle_error(error, error_size, "executable icons are supported only for Windows packages");
        return FALSE;
    }
#endif

    /* Open and measure every input first so a failure leaves no partial output. */
    size_t capacity = strlen(package->entry) + 4;
    payload_path = malloc(capacity);
    if (!payload_path || !_payload_path(payload_path, capacity, package->entry))
    {
        _bundle_error(error, error_size, "out of memory while preparing the compiled application");
        goto done;
    }
    runtime = fopen(runtime_path, "rb");
    if (!runtime)
    {
        _bundle_errorf(error, error_size, "could not read Pilang runtime '%s': %s", runtime_path, strerror(errno));
        goto done;
    }
    payload = fopen(payload_path, "rb");
    if (!payload)
    {
        _bundle_errorf(error, error_size, "could not read compiled application '%s'", payload_path);
        goto done;
    }
    launch = _open_resource(runtime_path, "_launch.png");
    if (!launch)
    {
        _bundle_error(error, error_size, "could not read launch logo 'resources/_launch.png'");
        goto done;
    }
    font = _open_resource(runtime_path, "JetBrainsMono-Light.ttf");
    if (!font)
    {
        _bundle_error(error, error_size, "could not read splash font 'resources/JetBrainsMono-Light.ttf'");
        goto done;
    }
    if (!_file_size(launch, &launch_size))
    {
        _bundle_error(error, error_size, "could not measure the launch image");
        goto done;
    }
    if (!_file_size(font, &font_size))
    {
        _bundle_error(error, error_size, "could not measure the splash font");
        goto done;
    }
    if (!_file_size(payload, &payload_size))
    {
        _bundle_error(error, error_size, "could not measure the compiled application");
        goto done;
    }

    /* Step 1: runtime executable (+ icon, which rewrites the file). */
    output = fopen(package->output, "wb");
    if (!output)
    {
        _bundle_errorf(error, error_size, "could not create '%s': %s", package->output, strerror(errno));
        goto done;
    }
    output_created = TRUE;
    if (!_copy_file(runtime, output))
    {
        _bundle_error(error, error_size, "failed while copying the Pilang runtime");
        goto done;
    }
    if (fclose(output) != 0)
    {
        output = NULL;
        _bundle_error(error, error_size, "failed while writing the Pilang runtime");
        goto done;
    }
    output = NULL;
#ifdef _WIN32
    if (package->icon && !_set_windowsIcon(package->output, package->icon))
    {
        _bundle_errorf(error, error_size, "could not embed icon '%s' (use a PNG up to 256x256 or an ICO file)",
                       package->icon);
        goto done;
    }
#endif

    /* Step 2: append launch image, font and payload, then the trailer. */
    output = fopen(package->output, "ab");
    if (!output)
    {
        _bundle_errorf(error, error_size, "could not reopen '%s': %s", package->output, strerror(errno));
        goto done;
    }
    if (seek_(output, 0, SEEK_END) != 0)
    {
        _bundle_error(error, error_size, "could not seek the package output");
        goto done;
    }
    launch_offset = tell_(output);
    if (launch_offset < 0 || !_copy_file(launch, output))
    {
        _bundle_error(error, error_size, "failed while appending the launch image");
        goto done;
    }
    font_offset = tell_(output);
    if (font_offset < 0 || !_copy_file(font, output))
    {
        _bundle_error(error, error_size, "failed while appending the splash font");
        goto done;
    }
    payload_offset = tell_(output);
    if (payload_offset < 0 || !_copy_file(payload, output))
    {
        _bundle_error(error, error_size, "failed while appending the compiled application");
        goto done;
    }

    PiPackageTrailer trailer = {{'P', 'I', 'P', 'A', 'C', 'K', '3', package->console ? 'C' : 'G'},
                                (uint64_t)payload_offset,
                                (uint64_t)payload_size,
                                (uint64_t)launch_offset,
                                (uint64_t)launch_size,
                                (uint64_t)font_offset,
                                (uint64_t)font_size};
    if (fwrite(&trailer, 1, sizeof(trailer), output) != sizeof(trailer))
    {
        _bundle_error(error, error_size, "failed while writing package information");
        goto done;
    }
    if (fclose(output) != 0)
    {
        output = NULL;
        _bundle_error(error, error_size, "failed while finishing the package output");
        goto done;
    }
    output = NULL;
    ok = TRUE;

done:
    if (runtime)
        fclose(runtime);
    if (payload)
        fclose(payload);
    if (launch)
        fclose(launch);
    if (font)
        fclose(font);
    if (output)
        fclose(output);
    free(payload_path);
    if (!ok && output_created)
        remove(package->output);
    return ok;
}

bool package_embeddedOffset(const char *path, uint64_t *offset, bool *console,
                            uint64_t *launch_offset, uint64_t *launch_size,
                            uint64_t *font_offset, uint64_t *font_size)
{
    FILE *file = fopen(path, "rb");
    if (!file)
        return FALSE;
    PiPackageTrailer trailer;
    int64_t file_size = 0;
    bool read = _file_size(file, &file_size) && file_size >= (int64_t)sizeof(trailer) &&
                seek_(file, file_size - (int64_t)sizeof(trailer), SEEK_SET) == 0 &&
                fread(&trailer, 1, sizeof(trailer), file) == sizeof(trailer);
    fclose(file);
    if (!read || memcmp(trailer.magic, "PIPACK3", 7) != 0)
        return FALSE;

    /* Reject trailers that point outside the data area in front of them. */
    uint64_t limit = (uint64_t)file_size - sizeof(trailer);
    if (trailer.payload_offset > limit ||
        trailer.launch_size > limit || trailer.launch_offset > limit - trailer.launch_size ||
        trailer.font_size > limit || trailer.font_offset > limit - trailer.font_size)
        return FALSE;

    if (offset)
        *offset = trailer.payload_offset;
    if (console)
        *console = trailer.magic[7] != 'G';
    if (launch_offset)
        *launch_offset = trailer.launch_offset;
    if (launch_size)
        *launch_size = trailer.launch_size;
    if (font_offset)
        *font_offset = trailer.font_offset;
    if (font_size)
        *font_size = trailer.font_size;
    return TRUE;
}