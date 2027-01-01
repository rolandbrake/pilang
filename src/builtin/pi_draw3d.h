#ifndef PI_DRAW3D_H
#define PI_DRAW3D_H

#include "../pi_vm.h"

Value d3_canvas(VM *vm, int argc, Value *argv);
Value d3_run(VM *vm, int argc, Value *argv);
Value d3_clear(VM *vm, int argc, Value *argv);
Value d3_mesh(VM *vm, int argc, Value *argv);
Value d3_draw(VM *vm, int argc, Value *argv);
Value d3_animate(VM *vm, int argc, Value *argv);
Value d3_key(VM *vm, int argc, Value *argv);
Value d3_text(VM *vm, int argc, Value *argv);
Value d3_close(VM *vm, int argc, Value *argv);
Value d3_camera(VM *vm, int argc, Value *argv);
Value d3_light(VM *vm, int argc, Value *argv);
Value d3_cube(VM *vm, int argc, Value *argv);
Value d3_sphere(VM *vm, int argc, Value *argv);
Value d3_plane(VM *vm, int argc, Value *argv);
Value d3_loadObj(VM *vm, int argc, Value *argv);
Value d3_setTexture(VM *vm, int argc, Value *argv);
Value d3_freeMesh(VM *vm, int argc, Value *argv);
Value d3_mouseX(VM *vm, int argc, Value *argv);
Value d3_mouseY(VM *vm, int argc, Value *argv);
Value d3_mouseDown(VM *vm, int argc, Value *argv);

void d3_cleanupContext(PiContext *ctx);

#endif