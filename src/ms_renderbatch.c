#include "milkshake/ms_renderbatch.h"

static ms_renderbatch * cur_batch = NULL;
static ms_batchmode mode = MS_BatchMode_Quads;

ms_texture ms_default_texture(void) {
  static bool init_texture = false;
  static ms_texture out;
  if(!init_texture) {
    int col = 0xFFFFFFFF;
    out = ms_create_texture(
      1,         // width (px)
      1,         // height(px)
      GL_RGBA8,  // input format
      GL_RGBA,   // output format
      &col,      // pixel data
      &(ms_sampler){
        GL_CLAMP_TO_EDGE,
        GL_CLAMP_TO_EDGE,
        GL_NEAREST,
        GL_NEAREST
      }
    );
    init_texture = true;
  }

  return out;
}

ms_renderbatch ms_new_renderbatch(isize vert_size, ms_vertex_layout layout, int num_quads, int num_drawcalls, d_allocator alloc) {

  ms_renderbatch out = { 0 };
  const isize num_verts = num_quads * 4;
  const isize num_indices = num_quads * 6;

  out.num_drawcalls = 1;
  out.alloc = alloc;

  out.layout = layout;
  out.vert_size = vert_size;
  out.max_verts = num_verts;
  out.max_drawcalls = num_drawcalls;

  out.verts     = dalloc_calloc(alloc, out.max_verts, out.vert_size);
  out.drawcalls = (ms_drawcall*)dalloc_calloc(alloc, out.max_drawcalls, sizeof(ms_drawcall));

  for(int i = 0; i < out.max_drawcalls; i++) {
    ms_drawcall * call = &out.drawcalls[i];
    call->mode = MS_BatchMode_Quads;
    call->texture = ms_default_texture();
    call->num_verts = 0;
    call->vert_align = 0;
  }


  out.vao = ms_create_vao();
  out.vbo = ms_create_buffer(
    MS_BufferType_Vertex,
    MS_BufferUsage_DynamicDraw,
    vert_size * num_verts,
    NULL
  );

  // preload indices
  u32 indices[num_indices];
  int offset = 0;
  for (int i = 0; i < num_indices; i += 6) {
    indices[i + 0] = offset + 0;
    indices[i + 1] = offset + 1;
    indices[i + 2] = offset + 2;
    indices[i + 3] = offset + 2;
    indices[i + 4] = offset + 3;
    indices[i + 5] = offset + 0;
    offset += 4;
  }
  
  out.ebo = ms_create_buffer(
    MS_BufferType_Index
    , MS_BufferUsage_StaticDraw
    , sizeof(indices)
    , indices
  );

  ms_vao_attach_vbo(0, out.vao, out.vbo, layout);
  ms_vao_attach_ebo(out.vao, out.ebo);

  return out;
}

void ms_destroy_renderbatch(ms_renderbatch * batch) {
  dalloc_free(batch->alloc, batch->verts);
  dalloc_free(batch->alloc, batch->drawcalls);
  ms_destroy_buffer(batch->ebo);
  ms_destroy_buffer(batch->vbo);
  ms_destroy_vao(batch->vao);
}

void ms_renderbatch_bind(ms_renderbatch * batch) {
  dassert(batch != NULL, "renderbatch is null");
  cur_batch = batch;
}


void ms_renderbatch_flush(void) {
  dassert(cur_batch != NULL, "no bound renderbuffers, please bind a renderbuffer before trying to draw something");
  // return early bc we can't meaningfully render less than 2 verts
  if( cur_batch->num_verts <= 1 ) {
    return;
  }

  ms_buffer_replace(
    cur_batch->vbo,
    cur_batch->num_verts * cur_batch->vert_size,
    cur_batch->verts
  );

  for(int i = 0, offset = 0; i < cur_batch->num_drawcalls; i++) {
    ms_drawcall * call = &cur_batch->drawcalls[i];
    ms_bind_texture(call->texture);

    if(call->mode == MS_BatchMode_Lines || call->mode == MS_BatchMode_Tris) {
      int prim_mode = call->mode == MS_BatchMode_Lines ? MS_PrimMode_Lines : MS_PrimMode_Triangles;
      ms_draw_arrays(cur_batch->vao, prim_mode, offset, call->num_verts);
    } else {
      ms_draw_elems(
        cur_batch->vao,
        MS_PrimMode_Triangles,
        GL_UNSIGNED_INT,
        call->num_verts/4*6,
        (const int*)(offset/4*6*sizeof(GLuint))
      );
    }

    offset += call->num_verts + call->vert_align;
  }

  // reset state
  for(int i = 0; i < cur_batch->max_drawcalls; i++) {
    ms_drawcall * call = &cur_batch->drawcalls[i];
    call->mode = MS_BatchMode_Quads;
    call->texture = ms_default_texture();
    call->num_verts = 0;
    call->vert_align = 0;
  }

  cur_batch->num_verts = 0;
  cur_batch->num_drawcalls = 1;
}

void ms_renderbatch_submit_poly(ms_batchmode mode, ms_texture tex, const void * verts, uint num_verts) {
  dassert(cur_batch != NULL, "Renderbatch is NULL");
  // flush batch if the limit's been met
  if(cur_batch->num_verts+num_verts >= cur_batch->max_verts) {
    ms_renderbatch_flush();
  }

  // create a new draw call if either the mode or the texture have changed
  // and do alignment stuff
  ms_drawcall * call = &cur_batch->drawcalls[cur_batch->num_drawcalls-1];
  if(call->mode != mode || call->texture.id != tex.id) {
    // create new draw call
    if (call->num_verts > 0) {
      call->vert_align = (4 - (call->num_verts & 3)) & 3;

      if(
        cur_batch->num_drawcalls >= cur_batch->max_drawcalls ||
        cur_batch->num_verts + call->vert_align + num_verts > cur_batch->max_verts
      ) {
        ms_renderbatch_flush();
        call = &cur_batch->drawcalls[0];
      } else {
        cur_batch->num_verts += call->vert_align;
        cur_batch->num_drawcalls++;
        call = &cur_batch->drawcalls[cur_batch->num_drawcalls-1];
      }
    }
    call->mode = mode;
    call->texture = tex;
  }

  // submit vertices to buffer
  memcpy(cur_batch->verts + cur_batch->num_verts * cur_batch->vert_size, verts, num_verts * cur_batch->vert_size);
  cur_batch->num_verts += num_verts;
  call->num_verts += num_verts;
}
