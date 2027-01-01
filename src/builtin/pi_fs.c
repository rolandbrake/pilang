#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdbool.h>
#include <errno.h>
#include <limits.h>
#include <sys/types.h>
#include <sys/stat.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
#else
#include <unistd.h>
#include <dirent.h>
#endif

#include "pi_fs.h"
#include "pi_builtin.h"
#include "pi_kwargs.h"

#ifndef PATH_MAX
#ifdef MAX_PATH
#define PATH_MAX MAX_PATH
#else
#define PATH_MAX 4096
#endif
#endif

#ifndef S_ISREG
#define S_ISREG(m) (((m) & S_IFMT) == S_IFREG)
#endif

#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)
#endif

static int sys_mkdir(const char *path)
{
#ifdef _WIN32
    return _mkdir(path);
#else
    return mkdir(path, 0755);
#endif
}

static int sys_rmdir(const char *path)
{
#ifdef _WIN32
    return _rmdir(path);
#else
    return rmdir(path);
#endif
}

static int sys_chdir(const char *path)
{
#ifdef _WIN32
    return _chdir(path);
#else
    return chdir(path);
#endif
}

static char *sys_getcwd(char *buffer, size_t size)
{
#ifdef _WIN32
    return _getcwd(buffer, (int)size);
#else
    return getcwd(buffer, size);
#endif
}

// Platform-specific path separator.
static char path_separator(void)
{
#ifdef _WIN32
    return '\\';
#else
    return '/';
#endif
}

// Check whether a character is a path separator.
static bool path_isSeparator(char c)
{
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

// Check whether a path is absolute (on Windows a rooted path such as
// "\folder" also counts; it is completed with the current drive when
// resolved).
static bool _path_isAbsolute(const char *path)
{
    if (!path || !*path)
        return false;

#ifdef _WIN32
    if (path[0] == '/' || path[0] == '\\')
        return true;

    if (isalpha((unsigned char)path[0]) &&
        path[1] == ':' &&
        path_isSeparator(path[2]))
        return true;

    return false;
#else
    return path[0] == '/';
#endif
}

// Length of the root part of a path:
//   POSIX:   "/"            -> 1
//   Windows: "C:\" -> 3, "C:" -> 2, "\\server\share\" -> whole prefix,
//            "\" -> 1
// Returns 0 for plain relative paths.
static size_t _path_rootLength(const char *p)
{
#ifdef _WIN32
    if (isalpha((unsigned char)p[0]) && p[1] == ':')
        return path_isSeparator(p[2]) ? 3 : 2;

    if (path_isSeparator(p[0]) && path_isSeparator(p[1]) &&
        p[2] && !path_isSeparator(p[2]))
    {
        // UNC: \\server\share[\]
        size_t i = 2;
        while (p[i] && !path_isSeparator(p[i]))
            i++;
        if (path_isSeparator(p[i]))
        {
            i++;
            while (p[i] && !path_isSeparator(p[i]))
                i++;
        }
        if (path_isSeparator(p[i]))
            i++;
        return i;
    }

    return path_isSeparator(p[0]) ? 1 : 0;
#else
    return p[0] == '/' ? 1 : 0;
#endif
}

// Compare two path components (case-insensitive on Windows).
static bool path_componentEquals(const char *a, const char *b)
{
#ifdef _WIN32
    return _stricmp(a, b) == 0;
#else
    return strcmp(a, b) == 0;
#endif
}

// Normalize a path lexically. Does not require the path to exist.
//  - removes "." components and duplicate separators
//  - resolves ".." where possible (kept at the start of relative paths,
//    dropped at an absolute root)
//  - preserves Windows drive prefixes ("C:foo" stays drive-relative)
//    and UNC prefixes
// The result is malloc'd; the caller frees it.
static char *_path_normalizeString(const char *path)
{
    if (!path)
        return NULL;

    size_t len = strlen(path);

    char *input = strdup(path);
    char **parts = malloc((len + 1) * sizeof(char *));
    char *output = malloc(len + 4);

    if (!input || !parts || !output)
    {
        free(input);
        free(parts);
        free(output);
        return NULL;
    }

#ifdef _WIN32
    for (size_t i = 0; i < len; i++)
        if (input[i] == '\\')
            input[i] = '/';
#endif

    size_t root = _path_rootLength(input);
    bool absolute = root > 0 && input[root - 1] == '/';

#ifdef _WIN32
    // UNC roots are always absolute, even without a trailing separator.
    if (root > 2 && input[0] == '/' && input[1] == '/')
        absolute = true;
#endif

    size_t pos = 0;
    memcpy(output, input, root);
    pos = root;

    if (absolute && (pos == 0 || output[pos - 1] != '/'))
        output[pos++] = '/';

    size_t count = 0;
    char *cursor = input + root;

    while (*cursor)
    {
        while (*cursor == '/')
            cursor++;

        if (!*cursor)
            break;

        char *component = cursor;

        while (*cursor && *cursor != '/')
            cursor++;

        if (*cursor)
            *cursor++ = '\0';

        if (strcmp(component, ".") == 0)
            continue;

        if (strcmp(component, "..") == 0)
        {
            if (count > 0 && strcmp(parts[count - 1], "..") != 0)
                count--;
            else if (!absolute)
                parts[count++] = component;

            continue;
        }

        parts[count++] = component;
    }

    for (size_t i = 0; i < count; i++)
    {
        if (i > 0)
            output[pos++] = '/';

        size_t part_len = strlen(parts[i]);
        memcpy(output + pos, parts[i], part_len);
        pos += part_len;
    }

    // Nothing but a prefix (or nothing at all) and not a root: "." / "C:."
    if (count == 0 && !absolute)
        output[pos++] = '.';

    output[pos] = '\0';

#ifdef _WIN32
    for (size_t i = 0; i < pos; i++)
        if (output[i] == '/')
            output[i] = path_separator();
#endif

    free(input);
    free(parts);

    return output;
}

// Make a path absolute (against the current directory) and normalize it,
// without touching the file system. Result is malloc'd, NULL on failure.
static char *_path_absolutize(const char *path)
{
    if (!path)
        return NULL;

    if (!*path)
        path = ".";

#ifdef _WIN32
    char full[PATH_MAX];
    DWORD n = GetFullPathNameA(path, (DWORD)sizeof(full), full, NULL);

    if (n == 0 || n >= sizeof(full))
        return NULL;

    return _path_normalizeString(full);
#else
    if (_path_isAbsolute(path))
        return _path_normalizeString(path);

    char cwd[PATH_MAX];
    if (!sys_getcwd(cwd, sizeof(cwd)))
        return NULL;

    size_t n = strlen(cwd) + strlen(path) + 2;
    char *combined = malloc(n);
    if (!combined)
        return NULL;

    snprintf(combined, n, "%s/%s", cwd, path);

    char *result = _path_normalizeString(combined);
    free(combined);

    return result;
#endif
}

// Resolve symlinks; the path must exist. Result is malloc'd, NULL on failure.
static char *_path_realpathAlloc(const char *path)
{
#ifdef _WIN32
    HANDLE h = CreateFileA(path, 0,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);

    if (h == INVALID_HANDLE_VALUE)
        return NULL;

    DWORD need = GetFinalPathNameByHandleA(h, NULL, 0, FILE_NAME_NORMALIZED);
    if (need == 0)
    {
        CloseHandle(h);
        return NULL;
    }

    char *buf = malloc((size_t)need + 1);
    if (!buf)
    {
        CloseHandle(h);
        return NULL;
    }

    DWORD got = GetFinalPathNameByHandleA(h, buf, need + 1, FILE_NAME_NORMALIZED);
    CloseHandle(h);

    if (got == 0 || got > need)
    {
        free(buf);
        return NULL;
    }

    // Strip the extended-length prefix.
    if (strncmp(buf, "\\\\?\\UNC\\", 8) == 0)
    {
        buf[6] = '\\';
        buf[7] = '\\';
        memmove(buf, buf + 6, strlen(buf + 6) + 1);
    }
    else if (strncmp(buf, "\\\\?\\", 4) == 0)
    {
        memmove(buf, buf + 4, strlen(buf + 4) + 1);
    }

    return buf;
#else
    return realpath(path, NULL);
#endif
}

// Split the components of `s` in place. Returns the component count.
// `parts` must have room for strlen(s) / 2 + 1 entries.
static size_t _path_split(char *s, char **parts)
{
    size_t n = 0;
    char *c = s;

    while (*c)
    {
        while (*c && path_isSeparator(*c))
            c++;

        if (!*c)
            break;

        parts[n++] = c;

        while (*c && !path_isSeparator(*c))
            c++;

        if (*c)
            *c++ = '\0';
    }

    return n;
}

// Read the rest of a stream into a malloc'd, NUL-terminated buffer.
// status: 0 = ok, 1 = out of memory, 2 = read error.
static char *_file_readAll(FILE *fp, int *status)
{
    const size_t chunk = (size_t)BUFFER_SIZE;
    size_t capacity = chunk + 1;
    size_t length = 0;

    char *content = malloc(capacity);
    if (!content)
    {
        *status = 1;
        return NULL;
    }

    for (;;)
    {
        // Invariant: room for `chunk` bytes plus the terminating NUL.
        if (capacity - length - 1 < chunk)
        {
            size_t new_capacity = capacity * 2;
            char *grown = realloc(content, new_capacity);

            if (!grown)
            {
                free(content);
                *status = 1;
                return NULL;
            }

            content = grown;
            capacity = new_capacity;
        }

        size_t got = fread(content + length, 1, chunk, fp);
        length += got;

        if (got < chunk)
        {
            if (ferror(fp))
            {
                free(content);
                *status = 2;
                return NULL;
            }
            break;
        }
    }

    content[length] = '\0';
    *status = 0;
    return content;
}

static void _list_addName(VM *vm, List *list, const char *name)
{
    Value item = NEW_OBJ(add_obj(vm, new_pistring(strdup(name))));
    _list_add(list, &item);
}

Value fs_read(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_OBJ_TYPE(argv[0], OBJ_FILE))
        vm_error(vm, "[read] expects a single file handler as argument.");

    ObjFile *file = AS_FILE(argv[0]);

    if (file->closed)
        vm_error(vm, "[read] File is closed.");

    int status;
    char *content = _file_readAll(file->fp, &status);

    if (status == 1)
        vm_error(vm, "[read] Out of memory.");
    if (status == 2)
        vm_errorf(vm, "[read] Failed to read file: %s", file->filename);

    return NEW_OBJ(new_pistring(content));
}

Value fs_readBytes(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[read_bytes] expects a file path.");

    FILE *file = fopen(AS_CSTRING(argv[0]), "rb");
    if (!file)
        vm_errorf(vm, "[read_bytes] Failed to open file: %s", AS_CSTRING(argv[0]));

    List *bytes = list_create(sizeof(Value));
    if (!bytes)
    {
        fclose(file);
        vm_error(vm, "[read_bytes] Out of memory.");
    }

    unsigned char buffer[BUFFER_SIZE];
    size_t count;

    while ((count = fread(buffer, 1, sizeof(buffer), file)) > 0)
        for (size_t i = 0; i < count; i++)
        {
            Value byte = NEW_NUM((double)buffer[i]);
            _list_add(bytes, &byte);
        }

    if (ferror(file))
    {
        fclose(file);
        vm_errorf(vm, "[read_bytes] Failed to read file: %s", AS_CSTRING(argv[0]));
    }

    fclose(file);
    return NEW_OBJ(add_obj(vm, new_list(bytes)));
}

Value fs_writeBytes(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_STRING(argv[0]) || !IS_LIST(argv[1]))
        vm_error(vm, "[write_bytes] expects a file path and a list of Byte values.");

    FILE *file = fopen(AS_CSTRING(argv[0]), "wb");
    if (!file)
        vm_errorf(vm, "[write_bytes] Failed to open file: %s", AS_CSTRING(argv[0]));

    PiList *bytes = AS_LIST(argv[1]);

    for (int i = 0; i < bytes->items->size; i++)
    {
        Value value = LIST_AT(bytes->items, i);

        if (!IS_NUM(value) || AS_NUM(value) < 0 || AS_NUM(value) > 255 ||
            AS_NUM(value) != (int)AS_NUM(value))
        {
            fclose(file);
            vm_error(vm, "[write_bytes] Byte values must be integers from 0 through 255.");
        }

        if (fputc((unsigned char)AS_NUM(value), file) == EOF)
        {
            fclose(file);
            vm_errorf(vm, "[write_bytes] Failed to write file: %s", AS_CSTRING(argv[0]));
        }
    }

    if (fclose(file) != 0)
        vm_errorf(vm, "[write_bytes] Failed to close file: %s", AS_CSTRING(argv[0]));

    return NEW_BOOL(TRUE);
}

// NOTE: kept from the original: this returns the remaining content as one
// string, exactly like fs_read.
Value fs_readlines(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_OBJ_TYPE(argv[0], OBJ_FILE))
        vm_error(vm, "[readlines] expects a single file handler as argument.");

    ObjFile *file = AS_FILE(argv[0]);

    if (file->closed)
        vm_error(vm, "[readlines] File is closed.");

    int status;
    char *content = _file_readAll(file->fp, &status);

    if (status == 1)
        vm_error(vm, "[readlines] Out of memory.");
    if (status == 2)
        vm_errorf(vm, "[readlines] Failed to read file: %s", file->filename);

    return NEW_OBJ(new_pistring(content));
}

Value fs_readLinesLimit(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[read_lines] expects a path string.");

    int limit = -1;
    if (argc >= 2 && !IS_NIL(argv[1]))
    {
        if (!IS_NUM(argv[1]))
            vm_error(vm, "[read_lines] limit must be a number.");

        limit = (int)AS_NUM(argv[1]);

        if (limit < 0)
            vm_error(vm, "[read_lines] limit must be non-negative.");
    }

    FILE *file = fopen(AS_CSTRING(argv[0]), "r");
    if (!file)
        vm_errorf(vm, "[read_lines] Failed to open file: %s", AS_CSTRING(argv[0]));

    List *lines = list_create(sizeof(Value));
    if (!lines)
    {
        fclose(file);
        vm_error(vm, "[read_lines] allocation failed.");
    }

    // Lines of any length: pieces are accumulated until a newline or EOF.
    char chunk[4096];
    char *line = NULL;
    size_t cap = 0;
    int count = 0;

    while (limit < 0 || count < limit)
    {
        size_t len = 0;
        bool got = false;

        while (fgets(chunk, sizeof(chunk), file))
        {
            got = true;

            size_t n = strlen(chunk);

            if (len + n + 1 > cap)
            {
                size_t new_cap = cap ? cap * 2 : 8192;
                while (new_cap < len + n + 1)
                    new_cap *= 2;

                char *grown = realloc(line, new_cap);
                if (!grown)
                {
                    free(line);
                    fclose(file);
                    vm_error(vm, "[read_lines] Out of memory.");
                }

                line = grown;
                cap = new_cap;
            }

            memcpy(line + len, chunk, n);
            len += n;
            line[len] = '\0';

            if (n > 0 && chunk[n - 1] == '\n')
                break;
        }

        if (!got)
            break;

        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';

        Value item = NEW_OBJ(add_obj(vm, new_pistring(strdup(line))));
        _list_add(lines, &item);
        count++;
    }

    free(line);
    fclose(file);

    PiList *result = (PiList *)new_list(lines);
    result->is_numeric = FALSE;
    return NEW_OBJ(add_obj(vm, (Object *)result));
}

Value fs_open(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[open] expects a single string argument as a file path.");

    char *mode = "r";
    if (argc >= 2)
    {
        if (IS_STRING(argv[1]))
            mode = AS_CSTRING(argv[1]);
        else
            vm_error(vm, "[open] expects a string argument as a file mode.");
    }

    PiMap *kwargs = _kw_map(vm);
    if (kwargs)
    {
        Value value;
        if (_kw_get(kwargs, "mode", &value) && !IS_NIL(value))
        {
            if (!IS_STRING(value))
                vm_error(vm, "[open] expects a string argument as a file mode.");
            mode = AS_CSTRING(value);
        }
    }

    PiString *path = AS_STRING(argv[0]);
    FILE *file = fopen(path->chars, mode);

    if (!file)
        vm_errorf(vm, "[open] Failed to open file: %s", path->chars);

    const char *fullpath = path->chars;
    const char *last = strrchr(fullpath, '/');

#ifdef _WIN32
    // Accept both POSIX and Windows separators when extracting the display name.
    const char *_last = strrchr(fullpath, '\\');
    if (!last || (_last && _last > last))
        last = _last;
#endif

    const char *filename = last ? last + 1 : fullpath;

    char *_filename = strdup(filename);
    char *_mode = strdup(mode);
    ObjFile *f = (ObjFile *)new_file(file, _filename, _mode);

    return NEW_OBJ(f);
}

Value fs_seek(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_OBJ_TYPE(argv[0], OBJ_FILE))
        vm_error(vm, "[seek] expects a file handler and a number as arguments.");

    ObjFile *file = AS_FILE(argv[0]);

    if (file->closed)
        vm_error(vm, "[seek] File is closed.");

    if (!IS_NUM(argv[1]))
        vm_error(vm, "[seek] second argument must be a number.");

    long pos = (long)as_number(argv[1]);

    if (fseek(file->fp, pos, SEEK_SET) != 0)
        vm_errorf(vm, "[seek] Failed to seek in file: %s", file->filename);

    return NEW_BOOL(TRUE);
}

static Value file_writeString(VM *vm, int argc, Value *argv, const char *name)
{
    if (argc < 2 || !IS_OBJ_TYPE(argv[0], OBJ_FILE))
        vm_errorf(vm, "[%s] expects a file handler and a string as arguments.", name);

    if (!IS_STRING(argv[1]))
        vm_errorf(vm, "[%s] second argument must be a string.", name);

    ObjFile *file = AS_FILE(argv[0]);

    if (file->closed)
        vm_errorf(vm, "[%s] File is closed.", name);

    const char *str = AS_CSTRING(argv[1]);
    size_t length = strlen(str);
    size_t written = fwrite(str, 1, length, file->fp);

    if (written < length || ferror(file->fp))
        vm_errorf(vm, "[%s] Failed to write to file: %s", name, file->filename);

    return NEW_BOOL(TRUE);
}

Value fs_write(VM *vm, int argc, Value *argv)
{
    return file_writeString(vm, argc, argv, "write");
}

Value fs_append(VM *vm, int argc, Value *argv)
{
    return file_writeString(vm, argc, argv, "append");
}

Value fs_close(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_OBJ_TYPE(argv[0], OBJ_FILE))
        vm_error(vm, "[close] expects a file handler as argument.");

    ObjFile *file = AS_FILE(argv[0]);

    // Closing twice is a no-op (a second fclose would be undefined behavior).
    if (file->closed)
        return NEW_BOOL(TRUE);

    file->closed = TRUE;

    if (fclose(file->fp) != 0)
        vm_errorf(vm, "[close] Failed to close file: %s", file->filename);

    return NEW_BOOL(TRUE);
}

Value fs_exists(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[exists] expects a string path as argument.");

    const char *path = AS_CSTRING(argv[0]);

    struct stat st;
    if (stat(path, &st) != 0)
    {
        if (errno == ENOENT || errno == ENOTDIR)
            return NEW_BOOL(FALSE);

        vm_errorf(vm, "[exists] Failed to stat file: %s", path);
    }

    return NEW_BOOL(TRUE);
}

Value fs_isfile(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[isfile] expects a string path as argument.");

    struct stat st;
    if (stat(AS_CSTRING(argv[0]), &st) != 0)
        return NEW_BOOL(FALSE);

    return NEW_BOOL(S_ISREG(st.st_mode));
}

Value fs_isdir(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[isdir] expects a string path as argument.");

    struct stat st;
    if (stat(AS_CSTRING(argv[0]), &st) != 0)
        return NEW_BOOL(FALSE);

    return NEW_BOOL(S_ISDIR(st.st_mode));
}

Value fs_size(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[size] expects a string path as argument.");

    struct stat st;
    if (stat(AS_CSTRING(argv[0]), &st) != 0)
        vm_errorf(vm, "[size] cannot stat file: %s", AS_CSTRING(argv[0]));

    return NEW_NUM((double)st.st_size);
}

// Lexical absolute path. Does not require the path to exist and does not
// follow symlinks (use realpath for that).
Value fs_abspath(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[abspath] expects a string path as argument.");

    char *result = _path_absolutize(AS_CSTRING(argv[0]));
    if (!result)
        vm_errorf(vm, "[abspath] Failed to resolve: %s", AS_CSTRING(argv[0]));

    return NEW_OBJ(new_pistring(result));
}

Value fs_basename(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[basename] expects a string.");

    const char *path = AS_CSTRING(argv[0]);
    const char *last = strrchr(path, '/');

#ifdef _WIN32
    const char *bslash = strrchr(path, '\\');
    if (!last || (bslash && bslash > last))
        last = bslash;
#endif

    const char *name = last ? last + 1 : path;
    return NEW_OBJ(new_pistring(strdup(name)));
}

Value fs_dirname(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[dirname] expects a string as argument.");

    char *path = strdup(AS_CSTRING(argv[0]));
    if (!path)
        vm_error(vm, "[dirname] Out of memory.");

    size_t len = strlen(path);

    // Ignore trailing separators ("a/b/" -> "a").
    while (len > 1 && path_isSeparator(path[len - 1]))
        path[--len] = '\0';

    char *last = NULL;
    for (size_t i = 0; i < len; i++)
        if (path_isSeparator(path[i]))
            last = path + i;

    if (!last)
    {
        strcpy(path, ".");
    }
    else
    {
        // Collapse repeated separators before the final component.
        char *end = last;
        while (end > path && path_isSeparator(end[-1]))
            end--;

        if (end == path)
            path[1] = '\0'; // "/a" -> "/"
#ifdef _WIN32
        else if (end == path + 2 && path[1] == ':')
            path[3] = '\0'; // "C:\a" -> "C:\"
#endif
        else
            *end = '\0';
    }

    return NEW_OBJ(new_pistring(path));
}

Value fs_ext(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[ext] expects a string.");

    const char *path = AS_CSTRING(argv[0]);

    // Only look at the final component ("a.b/c" has no extension).
    const char *name = path;
    for (const char *p = path; *p; p++)
        if (path_isSeparator(*p))
            name = p + 1;

    const char *dot = strrchr(name, '.');

    // No dot, or a leading dot (".bashrc"): no extension.
    if (!dot || dot == name)
        return NEW_OBJ(new_pistring(strdup("")));

    return NEW_OBJ(new_pistring(strdup(dot + 1)));
}

Value fs_join(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[join] expects at least two strings.");

    size_t capacity = 1;

    for (int i = 0; i < argc; i++)
    {
        if (!IS_STRING(argv[i]))
            vm_error(vm, "[join] expects string arguments.");

        capacity += strlen(AS_CSTRING(argv[i])) + 1;
    }

    char *result = malloc(capacity);
    if (!result)
        vm_error(vm, "[join] Out of memory.");

    size_t pos = 0;

    for (int i = 0; i < argc; i++)
    {
        const char *part = AS_CSTRING(argv[i]);
        size_t len = strlen(part);

        if (pos > 0 && len > 0 &&
            !path_isSeparator(result[pos - 1]) &&
            !path_isSeparator(part[0]))
            result[pos++] = path_separator();

        memcpy(result + pos, part, len);
        pos += len;
    }

    result[pos] = '\0';

    return NEW_OBJ(new_pistring(result));
}

Value fs_mkdir(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[mkdir] expects a string path.");

    const char *path = AS_CSTRING(argv[0]);

    if (sys_mkdir(path) != 0)
    {
        if (errno == EEXIST)
            return NEW_BOOL(FALSE);

        vm_errorf(vm, "[mkdir] Failed to create '%s': %s", path, strerror(errno));
    }

    return NEW_BOOL(TRUE);
}

Value fs_rmdir(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[rmdir] expects a string path as argument.");

    const char *path = AS_CSTRING(argv[0]);

    if (sys_rmdir(path) != 0)
        vm_errorf(vm, "[rmdir] Failed to remove '%s': %s", path, strerror(errno));

    return NEW_BOOL(TRUE);
}

// Entries "." and ".." are not included.
Value fs_listdir(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[listdir] expects a path.");

    const char *path = AS_CSTRING(argv[0]);

    List *list = list_create(sizeof(Value));
    if (!list)
        vm_error(vm, "[listdir] Out of memory.");

#ifdef _WIN32
    size_t n = strlen(path) + 3;
    char *pattern = malloc(n);
    if (!pattern)
        vm_error(vm, "[listdir] Out of memory.");

    snprintf(pattern, n, "%s\\*", path);

    WIN32_FIND_DATAA data;
    HANDLE h = FindFirstFileA(pattern, &data);
    free(pattern);

    if (h == INVALID_HANDLE_VALUE)
        vm_errorf(vm, "[listdir] cannot open directory: %s", path);

    do
    {
        if (strcmp(data.cFileName, ".") == 0 || strcmp(data.cFileName, "..") == 0)
            continue;

        _list_addName(vm, list, data.cFileName);
    } while (FindNextFileA(h, &data));

    FindClose(h);
#else
    DIR *dir = opendir(path);
    if (!dir)
        vm_errorf(vm, "[listdir] cannot open directory: %s", path);

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL)
    {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;

        _list_addName(vm, list, entry->d_name);
    }

    closedir(dir);
#endif

    return NEW_OBJ(new_list(list));
}

Value fs_cwd(VM *vm, int argc, Value *argv)
{
    char buffer[PATH_MAX];

    if (!sys_getcwd(buffer, sizeof(buffer)))
        vm_error(vm, "[cwd] failed.");

    return NEW_OBJ(new_pistring(strdup(buffer)));
}

Value fs_chdir(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[chdir] expects a path.");

    if (sys_chdir(AS_CSTRING(argv[0])) != 0)
        vm_errorf(vm, "[chdir] Failed to change directory: %s", AS_CSTRING(argv[0]));

    return NEW_BOOL(TRUE);
}

// Lexical parent of a path.
//   "/a/b" -> "/a"      "/a" -> "/"        "/" -> "/"
//   "a/b"  -> "a"       "a"  -> "."        "." -> "."
//   ".."   -> "../.."   "C:\a" -> "C:\"    "C:foo" -> "C:."
Value fs_parent(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[parent] expects a string path.");

    char *norm = _path_normalizeString(AS_CSTRING(argv[0]));
    if (!norm)
        vm_error(vm, "[parent] Out of memory.");

    size_t len = strlen(norm);
    size_t root = _path_rootLength(norm);

    // The parent of a root is the root itself.
    if (root > 0 && len == root)
        return NEW_OBJ(new_pistring(norm));

    // Find the last separator that follows the root.
    bool found = false;
    size_t last_sep = 0;

    for (size_t i = root; i < len; i++)
        if (path_isSeparator(norm[i]))
        {
            found = true;
            last_sep = i;
        }

    const char *component = found ? norm + last_sep + 1 : norm + root;

    if (strcmp(component, "..") == 0)
    {
        // Parent of a path that ends in ".." climbs one more level.
        char *result = malloc(len + 4);
        if (!result)
        {
            free(norm);
            vm_error(vm, "[parent] Out of memory.");
        }

        snprintf(result, len + 4, "%s%c..", norm, path_separator());
        free(norm);
        return NEW_OBJ(new_pistring(result));
    }

    if (strcmp(component, ".") == 0)
    {
        // Only "." (or "C:.") ends in "." after normalization.
        return NEW_OBJ(new_pistring(norm));
    }

    if (found)
    {
        norm[last_sep] = '\0';
    }
    else if (root > 0)
    {
        if (path_isSeparator(norm[root - 1]))
        {
            norm[root] = '\0'; // "/a" -> "/"
        }
        else
        {
            norm[root] = '.'; // "C:foo" -> "C:."
            norm[root + 1] = '\0';
        }
    }
    else
    {
        strcpy(norm, ".");
    }

    return NEW_OBJ(new_pistring(norm));
}

// Resolves symlinks. The path must exist.
Value fs_realPath(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[realpath] expects a string path.");

    const char *path = AS_CSTRING(argv[0]);
    char *resolved = _path_realpathAlloc(path);

    if (!resolved)
        vm_errorf(vm, "[realpath] Failed to resolve: %s", path);

    return NEW_OBJ(new_pistring(resolved));
}

// Lexical absolute path (against the current directory), normalized.
// Does not require the path to exist.
Value fs_resolve(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[resolve] expects a string path.");

    char *result = _path_absolutize(AS_CSTRING(argv[0]));
    if (!result)
        vm_errorf(vm, "[resolve] Failed to resolve: %s", AS_CSTRING(argv[0]));

    return NEW_OBJ(new_pistring(result));
}

Value fs_isAbsolute(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[is_absolute] expects a string path.");

    return NEW_BOOL(_path_isAbsolute(AS_CSTRING(argv[0])));
}

Value fs_normalize(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[normalize] expects a string path.");

    char *result = _path_normalizeString(AS_CSTRING(argv[0]));
    if (!result)
        vm_error(vm, "[normalize] Out of memory.");

    return NEW_OBJ(new_pistring(result));
}

// Relative path from `from` to `to`; both are resolved against the
// current directory first.
Value fs_relative(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_STRING(argv[0]) || !IS_STRING(argv[1]))
        vm_error(vm, "[relative] expects two string paths.");

    char *abs_from = _path_absolutize(AS_CSTRING(argv[0]));
    char *abs_to = _path_absolutize(AS_CSTRING(argv[1]));

    if (!abs_from || !abs_to)
    {
        free(abs_from);
        free(abs_to);
        vm_error(vm, "[relative] Failed to resolve paths.");
    }

    size_t root_from = _path_rootLength(abs_from);
    size_t root_to = _path_rootLength(abs_to);

    // Roots must match (same drive / same UNC share on Windows).
    bool same_root = root_from == root_to && root_from > 0;
#ifdef _WIN32
    if (same_root && _strnicmp(abs_from, abs_to, root_from) != 0)
        same_root = false;
#endif

    if (!same_root)
    {
        free(abs_from);
        free(abs_to);
        vm_error(vm, "[relative] Paths have different roots.");
    }

    char **from_parts = malloc((strlen(abs_from) / 2 + 2) * sizeof(char *));
    char **to_parts = malloc((strlen(abs_to) / 2 + 2) * sizeof(char *));

    if (!from_parts || !to_parts)
    {
        free(abs_from);
        free(abs_to);
        free(from_parts);
        free(to_parts);
        vm_error(vm, "[relative] Out of memory.");
    }

    size_t nf = _path_split(abs_from + root_from, from_parts);
    size_t nt = _path_split(abs_to + root_to, to_parts);

    // Common leading components.
    size_t common = 0;
    while (common < nf && common < nt &&
           path_componentEquals(from_parts[common], to_parts[common]))
        common++;

    // Exact capacity: "../" per remaining `from` part, "part/" per `to` part.
    size_t capacity = 2 + (nf - common) * 3;
    for (size_t i = common; i < nt; i++)
        capacity += strlen(to_parts[i]) + 1;

    char *result = malloc(capacity);
    if (!result)
    {
        free(abs_from);
        free(abs_to);
        free(from_parts);
        free(to_parts);
        vm_error(vm, "[relative] Out of memory.");
    }

    size_t pos = 0;

    for (size_t i = common; i < nf; i++)
    {
        if (pos > 0)
            result[pos++] = path_separator();

        result[pos++] = '.';
        result[pos++] = '.';
    }

    for (size_t i = common; i < nt; i++)
    {
        if (pos > 0)
            result[pos++] = path_separator();

        size_t n = strlen(to_parts[i]);
        memcpy(result + pos, to_parts[i], n);
        pos += n;
    }

    if (pos == 0)
        result[pos++] = '.';

    result[pos] = '\0';

    free(abs_from);
    free(abs_to);
    free(from_parts);
    free(to_parts);

    return NEW_OBJ(new_pistring(result));
}

Value fs_copy(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_STRING(argv[0]) || !IS_STRING(argv[1]))
        vm_error(vm, "[copy] expects src and dst.");

    FILE *src = fopen(AS_CSTRING(argv[0]), "rb");
    if (!src)
        vm_error(vm, "[copy] cannot open source.");

    FILE *dst = fopen(AS_CSTRING(argv[1]), "wb");
    if (!dst)
    {
        fclose(src);
        vm_error(vm, "[copy] cannot open destination.");
    }

    char buffer[16384];
    size_t n;

    while ((n = fread(buffer, 1, sizeof(buffer), src)) > 0)
    {
        if (fwrite(buffer, 1, n, dst) != n)
        {
            fclose(src);
            fclose(dst);
            vm_error(vm, "[copy] failed while writing destination.");
        }
    }

    if (ferror(src))
    {
        fclose(src);
        fclose(dst);
        vm_error(vm, "[copy] failed while reading source.");
    }

    fclose(src);

    if (fclose(dst) != 0)
        vm_error(vm, "[copy] failed while closing destination.");

    return NEW_BOOL(TRUE);
}

Value fs_move(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_STRING(argv[0]) || !IS_STRING(argv[1]))
        vm_error(vm, "[move] expects src and dst.");

    if (rename(AS_CSTRING(argv[0]), AS_CSTRING(argv[1])) != 0)
        vm_errorf(vm, "[move] failed: %s", strerror(errno));

    return NEW_BOOL(TRUE);
}

Value fs_delete(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]))
        vm_error(vm, "[delete] expects a path.");

    if (remove(AS_CSTRING(argv[0])) != 0)
        vm_errorf(vm, "[delete] failed: %s", strerror(errno));

    return NEW_BOOL(TRUE);
}

static BuiltinConst fs_consts[] = {

};

static BuiltinFunc fs_functions[] = {
    {"read", fs_read},
    {"read_bytes", fs_readBytes},
    {"write_bytes", fs_writeBytes},
    {"readlines", fs_readlines},
    {"read_lines", fs_readLinesLimit},
    {"open", fs_open},
    {"seek", fs_seek},
    {"write", fs_write},
    {"append", fs_append},
    {"close", fs_close},
    {"exists", fs_exists},
    {"isdir", fs_isdir},
    {"isfile", fs_isfile},
    {"size", fs_size},
    {"abspath", fs_abspath},
    {"basename", fs_basename},
    {"dirname", fs_dirname},
    {"ext", fs_ext},
    {"join", fs_join},
    {"listdir", fs_listdir},
    {"mkdir", fs_mkdir},
    {"rmdir", fs_rmdir},
    {"cwd", fs_cwd},
    {"chdir", fs_chdir},
    {"parent", fs_parent},
    {"resolve", fs_resolve},
    {"normalize", fs_normalize},
    {"realpath", fs_realPath},
    {"is_absolute", fs_isAbsolute},
    {"relative", fs_relative},
    {"copy", fs_copy},
    {"move", fs_move},
    {"delete", fs_delete},
};

DEFINE_BUILTIN_MODULE(module_fs, "fs", fs_functions, fs_consts);