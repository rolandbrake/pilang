#include <string.h>
#include <stdlib.h>
#include <ctype.h>

#include "_pi_string.h"
#include "../pi_object.h"
#include "pi_builtin.h"

// Return a single character string based on the given numeric argument.
Value pi_char(VM *vm, int argc, Value *argv)
{
    if (argc == 0 || !is_numeric(argv[0]))
        vm_error(vm, "[char] expects a single numeric argument.");

    char *result = (char *)malloc(2);
    result[0] = (char)as_number(argv[0]);
    result[1] = '\0';

    return NEW_OBJ(new_pistring(result));
}

/**
 * Returns the Unicode code point (ASCII value) of the first character in the string.
 * If the input is not a string or is empty, an error is raised.
 */
Value pi_ord(VM *vm, int argc, Value *argv)
{
    if (argc == 0 || !IS_STRING(argv[0]))
        vm_error(vm, "[ord] expects a non-empty string as argument.");

    PiString *str = AS_STRING(argv[0]);

    if (str->length == 0)
        vm_error(vm, "[ord] cannot operate on an empty string.");

    // Cast to unsigned char before widening to avoid sign-extension on chars > 127.
    unsigned char ch = str->chars[0];
    return NEW_NUM((double)ch);
}

/**
 * Removes leading and trailing whitespace from the input string.
 * Returns a new trimmed string.
 */
Value pi_trim(VM *vm, int argc, Value *argv)
{
    if (argc == 0 || !IS_STRING(argv[0]))
        vm_error(vm, "[trim] expects a string argument.");

    PiString *str = AS_STRING(argv[0]);
    char *s = str->chars;
    int start = 0;
    int end = str->length - 1;

    while (start <= end && isspace((unsigned char)s[start]))
        start++;

    while (end >= start && isspace((unsigned char)s[end]))
        end--;

    int new_length = end - start + 1;
    if (new_length <= 0)
        return NEW_OBJ(copy_pistring("", 0));

    return NEW_OBJ(copy_pistring(&s[start], new_length));
}

/**
 * Converts all characters in the string to uppercase.
 * Returns a new uppercase string.
 */
Value pi_upper(VM *vm, int argc, Value *argv)
{
    if (argc == 0 || !IS_STRING(argv[0]))
        vm_error(vm, "[upper] expects a string argument.");

    PiString *str = AS_STRING(argv[0]);
    int len = str->length;

    char *upper_str = malloc(len + 1);
    if (!upper_str)
        vm_error(vm, "[upper] Memory allocation failed.");

    for (int i = 0; i < len; i++)
        upper_str[i] = toupper((unsigned char)str->chars[i]);

    upper_str[len] = '\0';
    Value result = NEW_OBJ(copy_pistring(upper_str, len));
    free(upper_str);
    return result;
}

/**
 * Converts all characters in the string to lowercase.
 * Returns a new lowercase string.
 */
Value pi_lower(VM *vm, int argc, Value *argv)
{
    if (argc == 0 || !IS_STRING(argv[0]))
        vm_error(vm, "[lower] expects a string argument.");

    PiString *str = AS_STRING(argv[0]);
    int len = str->length;

    char *lower_str = malloc(len + 1);
    if (!lower_str)
        vm_error(vm, "[lower] Memory allocation failed.");

    for (int i = 0; i < len; i++)
        lower_str[i] = tolower((unsigned char)str->chars[i]);

    lower_str[len] = '\0';
    Value result = NEW_OBJ(copy_pistring(lower_str, len));
    free(lower_str);
    return result;
}

/**
 * Replaces all occurrences of `old` with `new` in the given string.
 * Returns a new string with replacements applied.
 */
Value st_replace(VM *vm, int argc, Value *argv)
{
    if (argc < 3 || !IS_STRING(argv[0]) || !IS_STRING(argv[1]) || !IS_STRING(argv[2]))
        vm_error(vm, "[replace] expects three string arguments: (str, old, new).");

    PiString *source = AS_STRING(argv[0]);
    PiString *old_sub = AS_STRING(argv[1]);
    PiString *new_sub = AS_STRING(argv[2]);

    const char *src = source->chars;
    const char *old_str = old_sub->chars;
    const char *new_str = new_sub->chars;

    if (old_sub->length == 0)
        vm_error(vm, "[replace] 'old' string must not be empty.");

    // Pre-count matches to allocate the result buffer in one shot.
    size_t count = 0;
    const char *scan = src;
    while ((scan = strstr(scan, old_str)) != NULL)
    {
        count++;
        scan += old_sub->length;
    }

    size_t new_len_estimate = source->length + count * new_sub->length - count * old_sub->length + 1;
    char *result = malloc(new_len_estimate);
    if (!result)
        vm_error(vm, "[replace] Memory allocation failed.");

    size_t src_index = 0, res_index = 0;
    while (src[src_index])
    {
        if (strncmp(&src[src_index], old_str, old_sub->length) == 0)
        {
            memcpy(&result[res_index], new_str, new_sub->length);
            res_index += new_sub->length;
            src_index += old_sub->length;
        }
        else
            result[res_index++] = src[src_index++];
    }
    result[res_index] = '\0';

    Value final = NEW_OBJ(copy_pistring(result, res_index));
    free(result);
    return final;
}

Value st_starts(VM *vm, int argc, Value *argv)
{
    if (argc != 2 || !IS_STRING(argv[0]) || !IS_STRING(argv[1]))
        vm_error(vm, "[starts] expects a string prefix.");
    PiString *str = AS_STRING(argv[0]);
    PiString *prefix = AS_STRING(argv[1]);
    return NEW_BOOL(prefix->length <= str->length &&
                    memcmp(str->chars, prefix->chars, prefix->length) == 0);
}

Value st_ends(VM *vm, int argc, Value *argv)
{
    if (argc != 2 || !IS_STRING(argv[0]) || !IS_STRING(argv[1]))
        vm_error(vm, "[ends] expects a string suffix.");
    PiString *str = AS_STRING(argv[0]);
    PiString *suffix = AS_STRING(argv[1]);
    return NEW_BOOL(suffix->length <= str->length &&
                    memcmp(str->chars + str->length - suffix->length, suffix->chars, suffix->length) == 0);
}

/**
 * Returns true if all alphabetic characters in the string are uppercase.
 * Non-alphabetic characters (digits, punctuation) are ignored.
 *
 * Example:
 *   is_upper("HELLO") -> true
 *   is_upper("Hello") -> false
 *   is_upper("123!")  -> true (no lowercase letters)
 */
Value st_isUpper(VM *vm, int argc, Value *argv)
{
    if (argc == 0 || !IS_STRING(argv[0]))
        vm_error(vm, "[is_upper] expects a string as argument.");

    PiString *str = AS_STRING(argv[0]);
    const char *s = str->chars;

    for (int i = 0; i < str->length; i++)
    {
        if (isalpha(s[i]) && !isupper(s[i]))
            return NEW_BOOL(FALSE);
    }

    return NEW_BOOL(TRUE);
}

/**
 * Returns true if all alphabetic characters in the string are lowercase.
 * Non-alphabetic characters (digits, punctuation) are ignored.
 *
 * Example:
 *   is_lower("hello") -> true
 *   is_lower("Hello") -> false
 *   is_lower("123!")  -> true (no uppercase letters)
 */
Value st_isLower(VM *vm, int argc, Value *argv)
{
    if (argc == 0 || !IS_STRING(argv[0]))
        vm_error(vm, "[is_lower] expects a string as argument.");

    PiString *str = AS_STRING(argv[0]);
    const char *s = str->chars;

    for (int i = 0; i < str->length; i++)
    {
        if (isalpha(s[i]) && !islower(s[i]))
            return NEW_BOOL(FALSE);
    }

    return NEW_BOOL(TRUE);
}

/**
 * Returns true if all characters in the string are digits (0-9).
 *
 * Example:
 *   is_digit("12345") -> true
 *   is_digit("123a5") -> false
 *   is_digit("")      -> false
 */
Value st_isDigit(VM *vm, int argc, Value *argv)
{
    if (argc == 0 || !IS_STRING(argv[0]))
        vm_error(vm, "[is_digit] expects a string as argument.");

    PiString *str = AS_STRING(argv[0]);
    const char *s = str->chars;

    if (str->length == 0)
        return NEW_BOOL(FALSE);

    for (int i = 0; i < str->length; i++)
    {
        if (!isdigit((unsigned char)s[i]))
            return NEW_BOOL(FALSE);
    }

    return NEW_BOOL(TRUE);
}

/**
 * Returns true if the given string represents a valid numeric value (integer or floating point).
 *
 * Examples:
 *   is_numeric("123")    -> true
 *   is_numeric("-45.67") -> true
 *   is_numeric("abc123") -> false
 *   is_numeric("")       -> false
 */
Value st_isNumeric(VM *vm, int argc, Value *argv)
{
    if (argc == 0 || !IS_STRING(argv[0]))
        vm_error(vm, "[is_numeric] expects a string as argument.");

    PiString *str = AS_STRING(argv[0]);
    const char *s = str->chars;
    int len = str->length;

    if (len == 0)
        return NEW_BOOL(FALSE);

    int i = 0;
    int dot_count = 0;

    if (s[i] == '+' || s[i] == '-')
        i++;

    if (i == len) // Sign character with no following digits.
        return NEW_BOOL(FALSE);

    for (; i < len; i++)
    {
        if (s[i] == '.')
        {
            dot_count++;
            if (dot_count > 1)
                return NEW_BOOL(FALSE);
        }
        else if (!isdigit((unsigned char)s[i]))
            return NEW_BOOL(FALSE);
    }

    return NEW_BOOL(TRUE);
}

/**
 * Returns true if the given string contains only alphabetic characters (A-Z, a-z).
 *
 * Examples:
 *   is_alpha("Hello")  -> true
 *   is_alpha("abc123") -> false
 *   is_alpha("")       -> false
 */
Value st_isAlpha(VM *vm, int argc, Value *argv)
{
    if (argc == 0 || !IS_STRING(argv[0]))
        vm_error(vm, "[is_alpha] expects a string as argument.");

    PiString *str = AS_STRING(argv[0]);
    const char *s = str->chars;
    int len = str->length;

    if (len == 0)
        return NEW_BOOL(FALSE);

    for (int i = 0; i < len; i++)
    {
        if (!isalpha((unsigned char)s[i]))
            return NEW_BOOL(FALSE);
    }

    return NEW_BOOL(TRUE);
}

/**
 * Returns true if the given string contains only alphanumeric characters (A-Z, a-z, 0-9).
 *
 * Examples:
 *   is_alnum("Hello123") -> true
 *   is_alnum("abc_123")  -> false
 *   is_alnum("")         -> false
 */
Value st_isAlnum(VM *vm, int argc, Value *argv)
{
    if (argc == 0 || !IS_STRING(argv[0]))
        vm_error(vm, "[is_alnum] expects a string as argument.");

    PiString *str = AS_STRING(argv[0]);
    const char *s = str->chars;
    int len = str->length;

    if (len == 0)
        return NEW_BOOL(FALSE);

    for (int i = 0; i < len; i++)
    {
        if (!isalnum((unsigned char)s[i]))
            return NEW_BOOL(FALSE);
    }

    return NEW_BOOL(TRUE);
}

Value st_split(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_STRING(argv[0]) || (argc >= 2 && !IS_STRING(argv[1])))
        vm_error(vm, "[split] expects a string and an optional string separator.");

    const char *str = AS_CSTRING(argv[0]);
    const char *delim = argc >= 2 ? AS_CSTRING(argv[1]) : "\n";

    size_t len = strlen(str);
    List *result = list_create(sizeof(Value));

    if (len == 0)
        return NEW_OBJ(add_obj(vm, new_list(result)));

    // Empty delimiter splits into individual characters.
    if (delim[0] == '\0')
    {
        for (size_t i = 0; i < len; i++)
        {
            char ch[2] = {str[i], '\0'};
            Value item = NEW_OBJ(add_obj(vm, new_pistring(strdup(ch))));
            _list_add(result, &item);
        }
        return NEW_OBJ(add_obj(vm, new_list(result)));
    }

    // strtok modifies the string in place, so work on a copy.
    char *copy = strdup(str);
    if (!copy)
        vm_error(vm, "[split] Memory allocation failed.");

    char *token = strtok(copy, delim);
    while (token != NULL)
    {
        Value item = NEW_OBJ(add_obj(vm, new_pistring(strdup(token))));
        _list_add(result, &item);
        token = strtok(NULL, delim);
    }
    free(copy);

    return NEW_OBJ(add_obj(vm, new_list(result)));
}

static BuiltinFunc string_funcs[] = {
    {"replace", st_replace},
    {"is_upper", st_isUpper},
    {"is_lower", st_isLower},
    {"is_digit", st_isDigit},
    {"is_numeric", st_isNumeric},
    {"is_alpha", st_isAlpha},
    {"is_alnum", st_isAlnum},
    {"split", st_split},
};

DEFINE_BUILTIN_MODULE(module_string, "string", string_funcs, NULL);