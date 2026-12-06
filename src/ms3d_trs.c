#include "milkshake/ms3d_trs.h"

ms3d_transform ms3d_trs_from_mat4 ( mat4s m ) {
    ms3d_transform t = { 0 };

    t.pos = (vec3s){{ m.col[3].x, m.col[3].y, m.col[3].z }};

    vec3s col0 = (vec3s){{m.col[0].x, m.col[0].y, m.col[0].z}};
    vec3s col1 = (vec3s){{m.col[1].x, m.col[1].y, m.col[1].z}};
    vec3s col2 = (vec3s){{m.col[2].x, m.col[2].y, m.col[2].z}};

    t.scale.x = glms_vec3_norm(col0);
    t.scale.y = glms_vec3_norm(col1);
    t.scale.z = glms_vec3_norm(col2);

    if (t.scale.x != 0.0f) col0 = glms_vec3_scale(col0, 1.0f / t.scale.x);
    if (t.scale.y != 0.0f) col1 = glms_vec3_scale(col1, 1.0f / t.scale.y);
    if (t.scale.z != 0.0f) col2 = glms_vec3_scale(col2, 1.0f / t.scale.z);

    mat3s rot;
    rot.col[0] = col0;
    rot.col[1] = col1;
    rot.col[2] = col2;

    if (glms_mat3_det(rot) < 0.0f) {
        t.scale.x = -t.scale.x;
        rot.col[0] = glms_vec3_negate(rot.col[0]);
    }
    t.rot = glms_mat3_quat(rot);

    t.dirty = true;

    return t;
}

mat4s ms3d_trs_to_mat4 ( ms3d_transform * t ) {
	if (!t->dirty) {
	 return t->matrix;
	}
	
  mat4s mt, mr, ms;
  mt = glms_translate_make(t->pos);
  mr = glms_quat_mat4(t->rot);
  ms = glms_scale_make(t->scale);

  t->matrix = glms_mat4_mul(mt, glms_mat4_mul(mr, ms));
  t->dirty = false;
  return t->matrix;
}

ms3d_transform ms3d_trs_identity(void) {
	return (ms3d_transform){
		.pos = { 0 },
		.scale = {{ 1, 1, 1 }},
		.rot = glms_quat_identity(),
		.matrix = glms_mat4_identity()
	};
}

ms3d_transform ms3d_compose_trs ( ms3d_transform parent, ms3d_transform local ) {
	ms3d_transform out = { 0 };
	out.dirty = true;

	out.scale = glms_vec3_mul(parent.scale, local.scale);

	out.rot = glms_quat_mul(parent.rot, local.rot);

	vec3s scaled = glms_vec3_mul(parent.scale, local.pos);
	vec3s rotated = glms_quat_rotatev(parent.rot, scaled);
	out.pos = glms_vec3_add(parent.pos, rotated);

	return out;
}

void ms3d_trs_set_pos ( ms3d_transform * t, vec3s pos ) {
	t->pos = pos;
	t->dirty = true;
}

void ms3d_trs_set_scale ( ms3d_transform * t, vec3s scale ) {
	t->scale = scale;
	t->dirty = true;
}

void ms3d_trs_set_rot ( ms3d_transform * t, versors rot ) {
	t->rot = rot;
	t->dirty = true;
}

void ms3d_trs_translate   ( ms3d_transform * t, vec3s v ) {
	t->pos = glms_vec3_add(t->pos, v);
	t->dirty = true;
}

// translate `t.x` by `x`
void ms3d_trs_translate_x ( ms3d_transform * t, f32 x ) {
	t->pos = glms_vec3_add(t->pos, (vec3s){.x = x, .y = 0, .z = 0});
	t->dirty = true;
}
// translate `t.y` by `y`
void ms3d_trs_translate_y ( ms3d_transform * t, f32 y ) {
	t->pos = glms_vec3_add(t->pos, (vec3s){.x = 0, .y = y, .z = 0});
	t->dirty = true;
}
// translate `t.z` by `z`
void ms3d_trs_translate_z ( ms3d_transform * t, f32 z ) {
	t->pos = glms_vec3_add(t->pos, (vec3s){.x = 0, .y = 0, .z = z});
	t->dirty = true;
}

void ms3d_trs_scale ( ms3d_transform * t, vec3s s ) {
	t->scale = (vec3s){
		.x = t->scale.x * s.x,
		.y = t->scale.y * s.y,
		.z = t->scale.z * s.z
	};

	t->dirty = true;
}

void ms3d_trs_scale_uni ( ms3d_transform * t, f32 s ) {
	t->scale = glms_vec3_scale(t->scale, s);
	t->dirty = true;
}

void ms3d_trs_set_rot_eu(ms3d_transform *t, vec3s angles) {
    t->rot = glms_euler_xyz_quat(angles);
    t->dirty = true;
}

void ms3d_trs_set_rot_x(ms3d_transform *t, f32 angle) {
    t->rot = glms_quatv(angle, (vec3s){{1.0f, 0.0f, 0.0f}});
    t->dirty = true;
}

void ms3d_trs_set_rot_y(ms3d_transform *t, f32 angle) {
    t->rot = glms_quatv(angle, (vec3s){{0.0f, 1.0f, 0.0f}});
    t->dirty = true;
}

void ms3d_trs_set_rot_z(ms3d_transform *t, f32 angle) {
    t->rot = glms_quatv(angle, (vec3s){{0.0f, 0.0f, 1.0f}});
    t->dirty = true;
}

void ms3d_trs_rotate_eu (ms3d_transform *t, vec3s angles) {
    versors q = glms_euler_xyz_quat(angles);
    t->rot = glms_quat_normalize(glms_quat_mul(t->rot, q));
    t->dirty = true;
}

// rotate transform by angle on the x
void ms3d_trs_rotate_x  ( ms3d_transform * t, f32 angle ) {
    versors delta = glms_quatv(angle, (vec3s){{1.0f, 0.0f, 0.0f}});
    t->rot = glms_quat_normalize(glms_quat_mul(t->rot, delta));
    t->dirty = true;
}

// rotate transform by angle on the y
void ms3d_trs_rotate_y  ( ms3d_transform * t, f32 angle ) {
    versors delta = glms_quatv(angle, (vec3s){{0.0f, 1.0f, 0.0f}});
    t->rot = glms_quat_normalize(glms_quat_mul(t->rot, delta));
    t->dirty = true;
}
// rotate transform by angle on the z
void ms3d_trs_rotate_z  ( ms3d_transform * t, f32 angle ) {
    versors delta = glms_quatv(angle, (vec3s){{0.0f, 0.0f, 1.0f}});
    t->rot = glms_quat_normalize(glms_quat_mul(t->rot, delta));
    t->dirty = true;
}

void ms3d_print_trs   ( ms3d_transform t ) {
	const char* msg =
	"Transform: {\n"
	"         > pos:   (%f, %f, %f)\n"
	"         > scale: (%f, %f, %f)\n"
	"         > rot:   (%f, %f, %f, %f)\n"
	" } "
	;

	dlog_debug(
	  msg
	  , t.pos.x, t.pos.y, t.pos.z
	  , t.scale.x, t.scale.y, t.scale.z
	  , t.rot.x, t.rot.y, t.rot.z, t.rot.w
	);
}

ms3d_transform ms3d_trs_lerp(ms3d_transform a, ms3d_transform b, f32 t) {
  ms3d_transform out;
  out.pos   = glms_vec3_lerp(a.pos, b.pos, t);
  out.rot   = glms_quat_normalize(glms_quat_slerp(a.rot, b.rot, t));
  out.scale = glms_vec3_lerp(a.scale, b.scale, t);
  out.dirty = true;
  return out;
}

