#ifndef PI_VALUE_H
#define PI_VALUE_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>

#include "pi_string.h"
#include "pi_token.h"
#include "pi_list.h"
#include "common.h"

typedef struct Object Object;
typedef struct VM VM;

#define IS_NUM(val) ((val).type == VAL_NUM)
#define IS_NAN(val) ((val).type == VAL_NUM && (val).data.number == NAN)
#define IS_BOOL(val) ((val).type == VAL_BOOL)
#define IS_NIL(val) ((val).type == VAL_NIL)
#define IS_OBJ(val) ((val).type == VAL_OBJ)
#define IS_STR(val) ((val).type == VAL_OBJ && AS_OBJ(val)->type == OBJ_STRING)

#define AS_NUM(val) ((val).data.number)
#define AS_BOOL(val) ((val).data.boolean)
#define AS_OBJ(val) ((val).data.object)

#define NEW_NUM(val) ((Value){VAL_NUM, {.number = val}})           // Macro for creating a number value
#define NEW_NAN() ((Value){VAL_NUM, {.number = NAN}})              // Macro for creating a NaN value
#define NEW_BOOL(val) ((Value){VAL_BOOL, {.boolean = val}})        // Macro for creating a boolean value
#define NEW_NIL() ((Value){VAL_NIL, {.number = 0}})                // Macro for creating a nil value
#define NEW_OBJ(obj) ((Value){VAL_OBJ, {.object = (Object *)obj}}) // Macro for creating an object value

#define AS_INT(val) ((int)val.data.number)

#define VALUE_SIZE sizeof(Value)

// Enum for Value types
typedef enum
{
    VAL_NUM,
    VAL_BOOL,
    VAL_NIL,
    VAL_OBJ,
} ValueType;

typedef struct Value
{
    ValueType type;
    union
    {
        double number;
        bool boolean;
        Object *object;

    } data;

} Value;

typedef struct UpValue
{
    Value value;
    int index;
    int ref_count;
    struct UpValue *next;
} UpValue;

// Struct for key-value pair

bool equals(Value left, Value right);

int compare(Value left, Value right);

Value new_value(Token token);
// Returns an owned string, decoding escapes for string literal tokens.
char *string_fromToken(Token token);
UpValue new_upvalue(Value value, int index);

double as_number(Value val);
bool as_bool(Value val);

char *as_string(Value val);
char *as_stringWithFormat(VM *vm, Value val);
char *value_formatNumber(double number);
int value_compareNumbers(double left, double right);

List *as_list(Value val);

uint64_t value_hash(Value val);
bool value_keyEquals(Value left, Value right);

bool is_numeric(Value val);

Value copy_value(Value val);
void print_value(Value val, bool is_root);

char *type_name(Value val);

#endif
