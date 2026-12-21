/* milkshake/3D.h
 * utility functions for 3D rendering.
 * 
 * Copyright (c) 2026 derpyzza
 * 
 * This file is released under the terms of the MIT license.
 * Read LICENSE for more information.
*/ 

#pragma once
#include "libderp/derp.h"
#include "milkshake/milkshake.h"

#include "ms3d_trs.h"

/*
  NOTE:
  > eventually i'd like to add a default texture that represents erroneous or incorrectly loaded textures.
    ideally this should be overridable by the user s they can provide their own texture if they so wish.
  > materials are still kinda weird, i need to figure out what to do with them.
  > idk what to do about vertex data handling. there needs to be some sort of fine-grained system where
    you can extract vertex data from a model or even specific sub-meshes for collision data or whatever
    else and then discard the rest, while it also being super easy to use and manage.
    currently the loader just loads all the vertex data into an arena, uploads it to the GPU, and then
    clears the arena for the next batch of vertices.
*/

typedef enum ms3d_interp {
	MS3D_INTERP_STEP,
	MS3D_INTERP_LINEAR,
	MS3D_INTERP_CUBIC,
	MS3D_NUM_INTERPOLATIONS,
} ms3d_interp;

typedef enum {
  MS3D_TRACK_NONE,
	MS3D_TRACK_TRANSLATION,
	MS3D_TRACK_SCALE,
	MS3D_TRACK_ROTATION,
	MS3D_NUM_TRACK_TYPES
} ms3d_track_type;

typedef struct ms3d_node {
  dstr name;

  int parent_id;
  struct ms3d_node ** children; int num_children;

  ms3d_transform trs;
  mat4s world_mat;

  int mesh_id; int num_meshes;
  int skin_id;

  djson_node * extra;
} ms3d_node;

typedef struct ms3d_mesh {
  dstr name;
  ms_vao vao;
  ms_buffer vbo[MS_MAX_VBOS];
  int num_vbos;
  ms_buffer ebo;

  int mat_id;

  isize num_attribs;
  isize num_verts, num_indices;
  ms_draw_primitives prim_type;

  djson_node * extra;
} ms3d_mesh;

typedef struct ms3d_skin {
  dstr name;
  int * joints;
  mat4s * inv_bind;
  int num_joints;

  djson_node * extra;
} ms3d_skin;

typedef struct ms3d_anim_track {
  int node_id;

  ms3d_track_type type;
  ms3d_interp interp;

  f32 *times;
  int num_keys;

  vec4s *values;
} ms3d_anim_track;

typedef struct ms3d_anim {
  dstr name;
  f32 duration;

  int num_tracks;
  ms3d_anim_track *tracks;

  djson_node * extra;
} ms3d_anim;

// helper struct that holds the data of a single vertex
// attribute stream.
// the reason this is a public type now is because i'd like
// for the user to be able to extract and keep any of the
// vertex data they want CPU side before discarding all
// the rest of the data and shipping everything to the GPU
// ( mainly for collision mesh data and such )
typedef struct ms3d_vert_data {
    dstr name;
    ms_vert_attr_kinds attrib;
    int set_idx;
    union {
        float * _floats;
        uint  * _uints;
    } data;
    // for custom vertex attributes
    isize num_comps; bool is_float;
    isize num_verts;
} ms3d_vert_data;

typedef struct ms3d_model_data {
  dstr path;
  ms3d_mesh * meshes;
  ms3d_node * nodes ;
  ms3d_skin * skins ;
  ms3d_anim * anims ;

  // temporary. eventually i should replace textures with
  // indices to textures that are stored by the program itself,
  // so that you can skip loading textures that have already been loaded.
  ms_texture * textures;
  // also temporary, i'm not sure what to do with materials yet.
  void ** materials; // indexes into global material arrays

  int num_meshes
    , num_nodes
    , num_skins
    , num_anims
    , num_textures
    , num_materials
    ;

  djson_node * extra;
} ms3d_model_data;

struct cgltf_material;
typedef void (*ms3d_mat_cb)(struct cgltf_material* materials, void * user);

// callback that runs on a mesh's extracted vertices just before the vertices are uploaded
// to the GPU and discarded from the CPU-side. this callback is handy for extracting meshes
// that you don't want to draw but instead use for a different purpose, with the most common
// purpose being collision. you simply pass in the callback, check to see if the current mesh
// is your collision mesh, and if so you simply extract all it's vertex data and do whatever
// processing you want, in order to turn it into a collider.
//
// if the callback returns TRUE, the mesh is understood to be a CPU-only / data mesh and it's
// associated data is discarded and not uploaded to the GPU. if the callback returns FALSE,
// the mesh is understood to be a renderable mesh and is uploaded to the GPU after the
// callback is run. In this way, you can for instance have a collision mesh that is also
// renderable
// 
// WARNING:
//   > Make sure your collision mesh is not referenced by any nodes/skeletons/whatever when
// you discard it, as that can create issues where the node tries to reach a mesh that no longer
// exists. If you do encounter such a situation, just edit your model so that the mesh to be
// discarded doesn't have any dependants. 
typedef bool (*ms3d_vert_cb)(ms3d_mesh * mesh, const ms3d_vert_data * attrs, isize num_attrs, const uint* indices, isize num_indices, void* user);

typedef struct {
  ms_vertex_layout layout;
  ms3d_mat_cb  mat_cb;
  ms3d_vert_cb vert_cb;

  void * vert_cb_data;
  void *  mat_cb_data;
  const char * texture_path;

  bool load_anims; bool load_skins;
} ms3d_model_opts;

typedef struct {
  ms3d_vert_cb vert_cb;

  void * vert_cb_data;
  bool bake_transforms;
} ms3d_mesh_opts;

bool ms3d_load_model( ms3d_model_data * model, const char* path, d_allocator alloc, const ms3d_model_opts * opts );

// UNIMPLEMENTED:
// grabs a list of static meshes from a gltf model
bool ms3d_load_meshes(ms3d_mesh * meshes, int * mesh_count, const char* path, d_allocator alloc, const ms3d_mesh_opts * opts);

// UNIMPLEMENTED:
ms_buffer ms3d_mesh_attach_buffer(ms3d_mesh *m, const ms_vertex_layout *layout, int vbo_slot, ms_buffer_usage usage, isize capacity);
// UNIMPLEMENTED:
void ms3d_mesh_draw(const ms3d_mesh *m, int instance_count);
// UNIMPLEMENTED:
void ms3d_mesh_destroy(ms3d_mesh *m);

// these functions all require a ms_renderbuffer to function.
// kinda weird i suppose, but idk how to handle this otherwise rn
void ms3d_draw_plane(f32 x, f32 y, f32 z, f32 w, f32 h, uint colour);
