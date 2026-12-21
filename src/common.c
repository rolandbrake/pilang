
#include <stdint.h>
#include <time.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <ctype.h>
#include "common.h"
#include "pi_vm.h"

ErrorHandlerFunc global_errorHandler = NULL;
int pi_cli_argc = 0;
char **pi_cli_argv = NULL;

bool is_AbsolutePath(const char *path)
{
    if (!path || !path[0])
        return FALSE;

#ifdef _WIN32
    return (isalpha((unsigned char)path[0]) && path[1] == ':') ||
           (path[0] == '\\' && path[1] == '\\');
#else
    return path[0] == '/';
#endif
}

char *resolve_path(VM *vm, const char *path)
{
    if (is_AbsolutePath(path) || !vm || !vm->current_path)
        return strdup(path);

    size_t length = strlen(vm->current_path) + 1 + strlen(path) + 1;
    char *resolved = malloc(length);
    if (resolved)
        snprintf(resolved, length, "%s/%s", vm->current_path, path);
    return resolved;
}

char *itos(int num)
{
    int length = snprintf(NULL, 0, "%d", num);
    if (length < 0)
        return NULL;

    char *str = malloc((size_t)length + 1);
    if (str)
        snprintf(str, (size_t)length + 1, "%d", num);
    return str;
}

void error(const char *format, ...)
{
    va_list args;
    va_start(args, format);

    fflush(stdout); // Make sure stdout is flushed before printing to stderr
    fprintf(stderr, PI_COLOR_ERROR "[Error]" PI_COLOR_RESET " ");
    vfprintf(stderr, format, args);
    fprintf(stderr, "\n");

    va_end(args);
    exit(EXIT_FAILURE);
}

/**
 * Sets a custom error handler function to be called on parsing errors.
 *
 * @param handler A function pointer to the custom error handler. If NULL,
 *                the default behavior (printing to stderr and exiting) is restored.
 */
void set_errorHandler(ErrorHandlerFunc handler)
{
    global_errorHandler = handler;
}

