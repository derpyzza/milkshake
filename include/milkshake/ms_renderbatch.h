/* milkshake/ms_renderbatch.h
 * generic streaming vertex batcher
 * 
 * Copyright (c) 2026 derpyzza
 * 
 * This file is released under the terms of the MIT license.
 * Read LICENSE for more information.
*/ 

#pragma once
#include "milkshake/milkshake.h"

#ifdef __cplusplus
  extern "C" {
#endif

// drawmode defines how the vertices in a renderbatch are actually laid out
// and then rendered.
// lines renders in groups of two verts, tris in threes, and quads in fours
typedef enum ms_batchmode {
  MS_BatchMode_Lines,
  MS_BatchMode_Tris,
  MS_BatchMode_Quads
} ms_batchmode;

typedef struct ms_drawcall {
  ms_batchmode mode;
  int vert_align, num_verts;
  ms_texture texture;
} ms_drawcall;

typedef struct ms_renderbatch {
  int num_verts, max_verts;

  isize vert_size;
  ms_vertex_layout layout;

  void * verts;

  int num_drawcalls, max_drawcalls;
  ms_drawcall * drawcalls;
  ms_vao vao;
  ms_buffer vbo, ebo;

  d_allocator alloc;
} ms_renderbatch;


ms_renderbatch ms_new_renderbatch(isize elem_size, ms_vertex_layout layout, int num_elems, int num_drawcalls, d_allocator alloc);
ms_renderbatch ms_create_renderbatch(isize elem_size, ms_vertex_layout layout);
void ms_destroy_renderbatch(ms_renderbatch * batch);

void ms_renderbatch_bind(ms_renderbatch * batch);
void ms_renderbatch_submit_poly(ms_batchmode mode, ms_texture tex, const void* verts, uint num_verts);
void ms_renderbatch_flush(void);

// creates and returns the default texture: a 1x1 white pixel :)
ms_texture ms_default_texture(void);


#ifdef __cplusplus
  }
#endif
