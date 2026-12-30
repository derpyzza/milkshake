/* milkshake
 * 
 * Copyright (c) 2026 derpyzza
 * 
 * This file is released under the terms of the MIT license.
 * Read LICENSE for more information.
 *
*/ 

// ms_gpu.c:
// implements a simple wrapper over opengl functions
// the idea is to provide functions that wrap over common tedious opengl
// functionality, though you may directly use the proper opengl functions
// if you really want to.
//
// in the future i'd probably like to implement other backends to this as well
// mainly a software renderer and *maybe* vulkan? dunno.
// though i'd have to change up a lot of the api if i did that, as currently
// it's extremely opengl-coded.

#include "glad/glad.h"
#include "milkshake/milkshake.h"
#include "internal.h"

static GLenum _gl_draw_prim(ms_draw_primitives prim) {
	switch(prim) {
		case MS_PrimMode_Points: return GL_POINTS; break;
		case MS_PrimMode_Lines: return GL_LINES; break;
		case MS_PrimMode_LineLoop: return GL_LINE_LOOP; break;
		case MS_PrimMode_LineStrip: return GL_LINE_STRIP; break;
		case MS_PrimMode_Triangles: return GL_TRIANGLES; break;
		case MS_PrimMode_TriangleStrip: return GL_TRIANGLE_STRIP; break;
		case MS_PrimMode_TriangleFan: return GL_TRIANGLE_FAN; break;
		default: {
			dlog_error("Invalid primitive value: %i", prim);
			return GL_INVALID_ENUM;
		} break;
	}
}

static GLenum _gl_buffer_type(ms_buffer_type t) {
	switch(t) {
		case MS_BufferType_Vertex: return GL_ARRAY_BUFFER; break;
		case MS_BufferType_Index: return GL_ELEMENT_ARRAY_BUFFER; break;
		case MS_BufferType_ShaderStorage: return GL_SHADER_STORAGE_BUFFER; break;
		case MS_BufferType_Uniform: return GL_UNIFORM_BUFFER; break;
		case MS_BufferType_Texture: return GL_TEXTURE_BUFFER; break;

		default:
			return GL_INVALID_ENUM;
		break;
	}
}

static GLenum _gl_buffer_usage(ms_buffer_usage u) {
	switch(u) {
		case MS_BufferUsage_StaticDraw: return GL_STATIC_DRAW; break;
		case MS_BufferUsage_StaticCopy: return GL_STATIC_COPY; break;
		case MS_BufferUsage_StaticRead: return GL_STATIC_READ; break;

		case MS_BufferUsage_StreamDraw: return GL_STREAM_DRAW; break;
		case MS_BufferUsage_StreamCopy: return GL_STREAM_COPY; break;
		case MS_BufferUsage_StreamRead: return GL_STREAM_READ; break;

		case MS_BufferUsage_DynamicDraw: return GL_DYNAMIC_DRAW; break;
		case MS_BufferUsage_DynamicCopy: return GL_DYNAMIC_COPY; break;
		case MS_BufferUsage_DynamicRead: return GL_DYNAMIC_READ; break;

		default:
			return GL_INVALID_ENUM;
		break;
	}
}

static GLenum _gl_texture_type(ms_texture_type t) {
	switch(t) {
		case MS_Texture_2D: return GL_TEXTURE_2D; break;
		case MS_Texture_3D: return GL_TEXTURE_3D; break;
		case MS_Texture_Cube: return GL_TEXTURE_CUBE_MAP; break;
		case MS_Texture_CubeArray: return GL_TEXTURE_CUBE_MAP_ARRAY; break;
		default:
			return GL_INVALID_ENUM;
		break;
	}
}

int _gl_type_size(int t) {
  switch (t) {
    case GL_FLOAT: case GL_INT: case GL_UNSIGNED_INT: return 4;
    case GL_SHORT: case GL_UNSIGNED_SHORT: return 2;
    case GL_BYTE:  case GL_UNSIGNED_BYTE:  return 1;
  }
  return 0;
}


ms_vertex_layout ms_vert_layout_resolve(ms_vertex_layout out) {
	int cursor[MS_MAX_VBOS] = {0};
  out.num_vbos = 0;
  for (isize i = 0; i < out.num_attribs; i++) {
    ms_vertex_attrib* a = &out.attribs[i];
    int bytes = (a->size * _gl_type_size(a->type) + 3) & ~3;
    a->offset = cursor[a->vbo];
    cursor[a->vbo] += bytes;
    if (a->vbo + 1 > out.num_vbos) {
    	out.num_vbos = a->vbo + 1;
    }
  }
  for (int b = 0; b < out.num_vbos; b++) {
  	out.buffers[b].stride = cursor[b];
  }
  return out;
}

ms_vertex_layout ms_vert_layout_interleaved(ms_vertex_layout base) {
	for(int i = 0; i < base.num_attribs; i++) {
		base.attribs[i].vbo = 0;
	}
	return ms_vert_layout_resolve(base);
}

ms_vertex_layout ms_vert_layout_separate(ms_vertex_layout base) {
	for (isize i = 0; i < base.num_attribs; i++) {
		base.attribs[i].vbo = (int)i;
	}
  return ms_vert_layout_resolve(base);
}

void ms_draw_elems(ms_vao vao, ms_draw_primitives prim_mode, int type, isize count, const int* start) {
	ms_bind_vao(vao);
	glDrawElements(_gl_draw_prim(prim_mode), count, type, start);
	G_core.stats.num_draw_calls++;
}

void ms_draw_arrays(ms_vao vao, ms_draw_primitives prim_mode, int index, int num_verts) {
	ms_bind_vao(vao);
	glDrawArrays(_gl_draw_prim(prim_mode), index, num_verts);
	G_core.stats.num_draw_calls++;
}

void ms_draw_elems_inst(ms_vao vao, int num_inst, ms_draw_primitives prim_mode, int type, isize count, const int* start) {
	ms_bind_vao(vao);

	glDrawElementsInstanced(_gl_draw_prim(prim_mode), count, type, start, num_inst);

	G_core.stats.num_draw_calls++;
}

void ms_draw_arrays_inst(ms_vao vao, int num_inst, ms_draw_primitives prim_mode, int index, int num_verts) {
	ms_bind_vao(vao);
	glDrawArraysInstanced(_gl_draw_prim(prim_mode), index, num_verts, num_inst);
	G_core.stats.num_draw_calls++;
}

void ms_clear_colour(u32 hex) {
	vec4s col = ms_col_from_hex(hex);
	glClearColor(col.r, col.g, col.b, col.a);
}


ms_vao ms_create_vao(void) {
	ms_vao out;
	glGenVertexArrays(1, &out.id);
	return out;
}

void ms_destroy_vao(ms_vao vao) {
	glDeleteVertexArrays(1, &vao.id);
}

void ms_bind_vao(ms_vao vao) {
	if(G_core.gl_data.current_vao.id != vao.id) {
		G_core.gl_data.current_vao = vao;
		glBindVertexArray(vao.id);
	}
}

isize _get_type_size(int type) {
	switch (type) {
		case GL_FLOAT:
			return sizeof(float);
		break;
		case GL_DOUBLE:
			return sizeof(double);
		break;

		case GL_SHORT:
		case GL_UNSIGNED_SHORT:
			return sizeof(short);
		break;

		case GL_INT:
		case GL_UNSIGNED_INT:
			return sizeof(int);
		break;

		case GL_BYTE:
		case GL_UNSIGNED_BYTE:
			return sizeof(char);
		break;

		// yeah idk what to put here tbh
		default: return sizeof(float); break;
	}
}

static void _bind_buf_safe(ms_buffer buf) {
	if (buf.type == MS_BufferType_Index) {
		ms_bind_vao((ms_vao){0});
	}
	glBindBuffer(_gl_buffer_type(buf.type), buf.id);
}

ms_buffer ms_create_buffer(ms_buffer_type type, ms_buffer_usage usage, isize size, const void * data) {
	ms_buffer out = {0};
	out.size = size;
	out.type = type;
	out.usage = usage;

	glGenBuffers(1, &out.id);
	_bind_buf_safe(out);
	glBufferData(_gl_buffer_type(type), size, data, _gl_buffer_usage(usage));

	return out;
}

void ms_destroy_buffer(ms_buffer buffer) {
	glDeleteBuffers(1, &buffer.id);
}

void ms_vao_attach_vbo(int index, ms_vao vao, ms_buffer buffer, ms_vertex_layout layout) {
	ms_bind_vao(vao);
	glBindBuffer(_gl_buffer_type(buffer.type), buffer.id);

	dforeach(ms_vertex_attrib, attr, layout.attribs, layout.num_attribs) {
		if(attr->vbo != index) continue;

		glEnableVertexAttribArray(attr->loc);
		bool int_type =  attr->type == GL_UNSIGNED_INT || attr->type == GL_INT ||
    attr->type == GL_UNSIGNED_SHORT || attr->type == GL_SHORT ||
    attr->type == GL_UNSIGNED_BYTE || attr->type == GL_BYTE;

		if (int_type && !attr->normalized) {
			glVertexAttribIPointer(
			  attr->loc,
			  attr->size,
			  attr->type,
			  layout.buffers[index].stride,
			  (const void*) attr->offset
			);
		} else {
			glVertexAttribPointer(
			  attr->loc,
			  attr->size,
			  attr->type,
			  attr->normalized,
			  layout.buffers[index].stride,
			  (const void*) attr->offset
			);
		}

		// NOTE: Add some mechanism to ensure that step_rate gets set to 1 by default somehow
		int step =
			layout.buffers[index].step_func == MS_VertStep_PerVertex
			? MS_VertStep_PerVertex // i.e 0 
			: (layout.buffers[index].step_rate > 0 ? layout.buffers[index].step_rate : 1)
			;
		glVertexAttribDivisor(attr->loc, step);
	}
}

void ms_buffer_replace(ms_buffer buf, isize size, const void * data) {
  dassert(size <= buf.size, "Trying to upload larger sized buffer than is allocated");
  GLenum type = _gl_buffer_type(buf.type);
  _bind_buf_safe(buf);
  // orphan
  glBufferData(type, buf.size, NULL, _gl_buffer_usage(buf.usage));
  glBufferSubData(type, 0, size, data);
}

void ms_buffer_update(ms_buffer buf, isize offset, isize size, const void * data) {
	dassert(offset + size <= buf.size, "Trying to upload larger sized buffer than is allocated");
	_bind_buf_safe(buf);
	glBufferSubData(_gl_buffer_type(buf.type), offset, size, data);
}

void ms_vao_attach_ebo(ms_vao vao, ms_buffer buffer) {
	ms_bind_vao(vao);
	glBindBuffer(_gl_buffer_type(buffer.type), buffer.id);
	ms_bind_vao((ms_vao){0});
}

// FRAMEBUFFERS {{

ms_framebuffer ms_create_fbo (void) {
	ms_framebuffer out = { 0 };
	glGenFramebuffers(1, &out.id);
	return out;
}

void ms_destroy_fbo(ms_framebuffer fbo) {
	glDeleteFramebuffers(1, &fbo.id);
}

void ms_bind_fbo(ms_framebuffer fbo) {
	if(G_core.gl_data.current_fbo.id != fbo.id) {
		G_core.gl_data.current_fbo = fbo;
		glBindFramebuffer(GL_FRAMEBUFFER, fbo.id);
	}
}

// binds 0 (the default screen)
void ms_unbind_fbo (void) {
	ms_bind_fbo((ms_framebuffer){ 0 });
}

void ms_fbo_attach_texture(ms_framebuffer fbo, ms_texture tex, enum ms_attachment slot, int num, int mip_level) {
	ms_bind_fbo(fbo);
	int _slot = slot == MS_ATTACHMENT_COLOR_N ? (int)slot+num : (int)slot;
  glFramebufferTexture(GL_FRAMEBUFFER, _slot, tex.id, mip_level);
}

void ms_fbo_attach_rbo(ms_framebuffer fbo, ms_renderbuffer rbo, enum ms_attachment slot, int num) {
	ms_bind_fbo(fbo);
	int _slot = slot == MS_ATTACHMENT_COLOR_N ? (int)slot+num : (int)slot;
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, _slot, GL_RENDERBUFFER, rbo.id);
}

bool ms_fbo_is_complete(ms_framebuffer fbo) {
	ms_bind_fbo(fbo);
  u32 status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  ms_unbind_fbo();
  return status == GL_FRAMEBUFFER_COMPLETE;
}
// }} FRAMEBUFFERS

// RENDER BUFFERS {{

ms_renderbuffer ms_create_rbo (void) {
	ms_renderbuffer out = { 0 };
	glGenRenderbuffers(1, &out.id);
	return out;
}

void ms_destroy_rbo(ms_renderbuffer rbo) {
	glDeleteRenderbuffers(1, &rbo.id);
}

// }} RENDER BUFFERS
