#ifndef PI_FRAME_H
#define PI_FRAME_H

#include "pi_list.h"
#include "pi_table.h"

// Forward declare Function to avoid circular include
typedef struct Function Function;
typedef struct GlobalCache GlobalCache;

typedef struct
{
    int pc; // program counter
    int sp; // stack pointer
    int bp; // base pointer
    int ip; // instruction pointer

    List *code; // list of instructions
    List *constants; // constants table for the frame
    List *names; // names table for the frame
    HT_Table *instrs; // instruction metadata for the frame
    HT_Table *globals; // global environment for the frame
    GlobalCache *global_cache; // resolved globals for this code unit

    int iters_top; // to track the state of iterators stack

    Function *function;
    bool is_recursive; // Self-recursive fast calls reuse the current function context.
    Object *receiver;    // Caller's `this` (Object *), restored on return from a direct method call.
} Frame;

Frame *create_frame(int pc, int sp, int bp, List *code, List *constants, List *names, HT_Table *instrs, int iters_top, int ip, Function *fn);
void free_frame(Frame *frame);

#endif