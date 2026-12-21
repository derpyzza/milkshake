/* milkshake/3D_trs.h
 * 3D transform struct + associated functions.
 * 
 * Copyright (c) 2026 derpyzza
 * 
 * This file is released under the terms of the MIT license.
 * Read LICENSE for more information.
*/ 

#pragma once
#include "milkshake/milkshake.h"

typedef struct ms3d_transform {
  mat4s matrix;
  versors rot;
  vec3s   pos;
  vec3s   scale;

  bool dirty;
} ms3d_transform;

ms3d_transform ms3d_trs_from_mat4 ( mat4s m );
mat4s ms3d_trs_to_mat4 ( ms3d_transform * t );

ms3d_transform ms3d_trs_identity(void);
ms3d_transform ms3d_compose_trs ( ms3d_transform parent, ms3d_transform local );

void ms3d_trs_set_pos   ( ms3d_transform * t, vec3s pos );
void ms3d_trs_set_scale ( ms3d_transform * t, vec3s scale );
void ms3d_trs_set_rot   ( ms3d_transform * t, versors rot );

void ms3d_trs_translate   ( ms3d_transform * t, vec3s v );
// NOTE: These rotate in local-space, not world-space
// translate `t.x` by `x`
void ms3d_trs_translate_x ( ms3d_transform * t, f32 x );
// translate `t.y` by `y`
void ms3d_trs_translate_y ( ms3d_transform * t, f32 y );
// translate `t.z` by `z`
void ms3d_trs_translate_z ( ms3d_transform * t, f32 z );

void ms3d_trs_scale ( ms3d_transform * t, vec3s s );
void ms3d_trs_scale_uni ( ms3d_transform * t, f32 s );

void ms3d_trs_set_rot_eu ( ms3d_transform * t, vec3s angles);
void ms3d_trs_set_rot_x  ( ms3d_transform * t, f32 angle );
void ms3d_trs_set_rot_y  ( ms3d_transform * t, f32 angle );
void ms3d_trs_set_rot_z  ( ms3d_transform * t, f32 angle );

void ms3d_trs_rotate_eu ( ms3d_transform * t, vec3s angles );
void ms3d_trs_rotate_x  ( ms3d_transform * t, f32 angle );
void ms3d_trs_rotate_y  ( ms3d_transform * t, f32 angle );
void ms3d_trs_rotate_z  ( ms3d_transform * t, f32 angle );
ms3d_transform ms3d_trs_lerp(ms3d_transform a, ms3d_transform b, f32 t);

void ms3d_print_trs   ( ms3d_transform t );

