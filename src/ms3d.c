#include "milkshake/ms3d.h"
#include "cgltf/cgltf.h"
#include "libderp/derp.h"
#include "milkshake/milkshake.h"


struct mod_ctx {
    ms3d_model_data * m;
    const cgltf_data * const data;
    d_allocator alloc;
    const ms3d_model_opts * opts;

    // data to help with mesh index reorganization
    // in the case where the user discards mesh
    // data via the vert_cb callback
    ms3d_mesh * mesh_scratch;
    int * mesh_id;
    int * mesh_count;

    // node remap data
    const int * node_order; // order[new] = old ( cgltf_node index )
    const int * node_remap; // remap[old] = new ( ms3d_node index )
};

void load_mesh_data (struct mod_ctx ctx, ms_vertex_layout layout);
void load_node_data (struct mod_ctx ctx);
void load_skin_data (struct mod_ctx ctx);
void load_anim_data (struct mod_ctx ctx);
void load_tex_data  (struct mod_ctx ctx);
void update_global_transforms (ms3d_model_data * m);

void update_global_transforms(ms3d_model_data * m) {
    for (int i = 0; i < m->num_nodes; i++) {
        ms3d_node * n = &m->nodes[i];

        if(n->parent_id >= 0) {
            ms3d_node * parent = &m->nodes[n->parent_id];
            n->world_mat = glms_mat4_mul(parent->world_mat , ms3d_trs_to_mat4(&n->trs));
        } else {
            n->world_mat = ms3d_trs_to_mat4(&n->trs);
        }
    }
}

cgltf_result
_cgltf_file_read_cb (const struct cgltf_memory_options *mem_opts, const struct cgltf_file_options *file_opts, const char *path, cgltf_size *size, void **data) {
    d_allocator alloc = *(d_allocator*)mem_opts->user_data;
    dstr file = dfile_read_alloc(path, alloc);

    if(file.cptr == NULL || file.len == 0) {
        return cgltf_result_io_error;
    }

    *size = file.len;
    *data = file.cptr;
    return cgltf_result_success;
}

void _cgltf_file_release_cb (const struct cgltf_memory_options *mem_opts, const struct cgltf_file_options *file_opts, void *data, cgltf_size size) {
    d_allocator alloc = *(d_allocator*)mem_opts->user_data;
    dalloc_free(alloc, data);
}

void * _cgltf_alloc_cb (void * user, cgltf_size size) {
    d_allocator alloc = *(d_allocator*)user;
    return dalloc_alloc(alloc, size);
}

void _cgltf_free_cb (void * user, void * ptr) {
    d_allocator alloc = *(d_allocator*)user;
    dalloc_free(alloc, ptr);
}


cgltf_data* load_gltf_data ( const char *path, d_allocator * alloc ) {
    cgltf_options opts = {0};
    cgltf_data * data = NULL;

    dstr file_data = dfile_read_alloc(path, *alloc);
    if(file_data.cptr == NULL || file_data.len == 0) {
        return data;
    }
    opts.file.read    = _cgltf_file_read_cb;
    opts.file.release = _cgltf_file_release_cb;
    opts.memory.alloc_func = _cgltf_alloc_cb;
    opts.memory.free_func  = _cgltf_free_cb;
    opts.memory.user_data  = (void*)alloc;

    if ( cgltf_parse(&opts, file_data.cptr, file_data.len, &data) != cgltf_result_success ) {
        dlog_error("[GLTF Loader]: Could not parse gltf file: %s", path);
        return NULL;
    };

    if ( cgltf_load_buffers(&opts, data, path) != cgltf_result_success ) {
        dlog_error("[GLTF Loader]: Could not load buffers for file: %s", path);
        return NULL;
    }

    if ( cgltf_validate(data) != cgltf_result_success ) {
        dlog_error("[GLTF Loader]: Could not validate data for file: %s", path);
        return NULL;
    }

    if ( data->file_type == cgltf_file_type_glb ) {
        dlog_trace("[GLTF]: Model basic data (glb) loaded successfully: %s", path);
    }
    else if ( data->file_type == cgltf_file_type_gltf ) {
        dlog_trace("[GLTF]: Model basic data (glTF) loaded successfully: %s", path);
    }
    else {
        dlog_error("[GLTF] model format not recognized: %s", path);
        return NULL;
    }
    return data;
}

static const ms3d_model_opts default_opts = {
    .layout = MS_VERTLAYOUT_POSUVCOL,
    .vert_cb = NULL,
    .vert_cb_data = NULL,
    .mat_cb = NULL,
    .mat_cb_data = NULL,

    .texture_path = NULL,

    .load_anims = false,
    .load_skins = false
};

void _node_dfs(const cgltf_data* d, const cgltf_node* node, int * order, int * count) {
    order[(*count)] = (int)(node - d->nodes);
    *count += 1;
    for(int i = 0; i < node->children_count; i++) {
        _node_dfs(d, node->children[i], order, count);
    }
}

void _remap_nodes(const cgltf_data* d, int * order, int * remap) {
    int count = 0;
    for( isize i = 0; i < d->nodes_count; i++) {
        if(d->nodes[i].parent == NULL) {
            _node_dfs(d, &d->nodes[i], order, &count);
        }
    }
    dassert(count == (int)d->nodes_count, "node tree has a cycle or a broken parent link");

    for( int new = 0; new < count; new++) {
        remap[order[new]] = new;
    }
}

static inline int _node_idx(struct mod_ctx ctx, const cgltf_node * n) {
    return ctx.node_remap[n - ctx.data->nodes];
}

bool ms3d_load_model(ms3d_model_data *m, const char *path, d_allocator alloc, const ms3d_model_opts * opts) {
    dassert(m != NULL, "nullptr passed to ms3d_load_model");
    if(opts == NULL) opts = (ms3d_model_opts*)&default_opts;

    d_arena scratch = darena_init(512, alloc);
    d_allocator scratch_alloc = darena_make_allocator(&scratch);
    cgltf_data* data = load_gltf_data(path, &scratch_alloc);

    if(!data) {
        darena_free(&scratch);
        return false;
    } if(data->scenes_count > 1) {
        dlog_warn("[GLTF] file %s has more than one scene (%lu), which is unsupported for now...", path, data->scenes_count);
    }

    // remap node tree to ensure [parent/root]s come before their children.
    int * node_order = dalloc_calloc(scratch_alloc, data->nodes_count, sizeof(int));
    int * node_remap = dalloc_calloc(scratch_alloc, data->nodes_count, sizeof(int));
    _remap_nodes(data, node_order, node_remap);

    struct mod_ctx ctx = {
        .alloc = alloc,
        .m = m,
        .data = data,
        .opts = opts,
        .node_remap = node_remap,
        .node_order = node_order
    };

    int num_prims = 0;

    for(int i = 0; i < (int)data->meshes_count; i++) {
        num_prims += data->meshes[i].primitives_count;
    }

    dlog_debug("     >> Node count: %i", m->num_nodes);
    dlog_debug("     >> Mesh count: %i", num_prims);
    dlog_debug("     >> Skin count: %i", m->num_skins);
    dlog_debug("     >> Animation count: %i", m->num_anims);
    dlog_debug("     >> Material count: %zu", data->materials_count);
    dlog_debug("     >> Texture count: %i", m->num_textures);
    dlog_debug("     >> Image count: %zu", data->images_count);
    if(data->extras.data) {
        dstr ext_json = {data->extras.data, strlen(data->extras.data)};
        djson_err json_err = { 0 };
        djson_node * extras = djson_parse_mem(ext_json, alloc, &json_err, true);
        if(!json_err.had_err) {
            m->extra = extras;
        }
        dlog_debug("     >> Extras: %s", data->extras.data);
    }

    ctx.mesh_scratch = dalloc_calloc(scratch_alloc, num_prims,          sizeof(ms3d_mesh));
    ctx.mesh_id      = dalloc_calloc(scratch_alloc, data->meshes_count, sizeof(int));
    ctx.mesh_count   = dalloc_calloc(scratch_alloc, data->meshes_count, sizeof(int));
    for(int i = 0; i < data->meshes_count; i++) {
        ctx.mesh_id[i] = -1;
    }

    m->num_meshes = 0;

    m->path = (dstr){ (char*)path, strlen(path) };

    m->num_nodes      = data->nodes_count;
    m->num_skins      = data->skins_count;
    m->num_anims      = data->animations_count;
    m->num_textures   = data->textures_count;
    m->num_materials  = data->materials_count;

    m->nodes  = dalloc_calloc(ctx.alloc, m->num_nodes,  sizeof(ms3d_node));

    if(m->num_textures > 0) {
        m->textures = dalloc_calloc(ctx.alloc, m->num_textures, sizeof(ms_texture)); 
        // load textures
        load_tex_data(ctx);
    }

    if(m->num_materials > 0) {
        m->materials = dalloc_calloc(ctx.alloc, m->num_materials, sizeof(void*));
    }

    load_node_data(ctx);
    update_global_transforms(m);

    if(opts->load_skins && m->num_skins > 0) {
        m->skins = dalloc_calloc(ctx.alloc, m->num_skins, sizeof(ms3d_skin));
        load_skin_data(ctx);
    }

    if(opts->load_anims && m->num_anims > 0) {
        m->anims = dalloc_calloc(ctx.alloc, m->num_anims, sizeof(ms3d_anim));
        load_anim_data(ctx);
    }

    // load all the mesh data and such into the model
    load_mesh_data(ctx, opts->layout);
    m->meshes = dalloc_calloc(ctx.alloc, m->num_meshes, sizeof(ms3d_mesh));
    memcpy(m->meshes, ctx.mesh_scratch, sizeof(ms3d_mesh) * m->num_meshes);

    for(int i = 0; i < m->num_nodes; i++) {
        const cgltf_node * src = &data->nodes[ctx.node_order[i]];
        if(!src->mesh) { continue; }
        int m_id = (int)(src->mesh - data->meshes);
        m->nodes[i].mesh_id = ctx.mesh_id[m_id];
        m->nodes[i].num_meshes = ctx.mesh_count[m_id];
    }

    cgltf_free(data);
    darena_free(&scratch);

    return true;
}

void load_node_data(struct mod_ctx ctx) {
    for(int i = 0; i < ctx.m->num_nodes; i++) {
        const cgltf_node *src = &ctx.data->nodes[ctx.node_order[i]];
        ms3d_node *dest = &(ctx.m->nodes[i]);
        dest->name = dstr_from(src->name, ctx.alloc);

        if(src->extras.data) {
            dstr ext_json = {src->extras.data, strlen(src->extras.data)};
            djson_err json_err = { 0 };
            djson_node * extras = djson_parse_mem(ext_json, ctx.alloc, &json_err, true);
            if(!json_err.had_err) {
                dest->extra = extras;
            }
            dlog_debug("[Node::%.*s] extras: %s", dstr_fmt(dest->name), src->extras.data);
        }

        if (src->parent) {
            dest->parent_id = _node_idx(ctx, src->parent);
        } else {
            dest->parent_id = -1;
        }

        if (src->children) {
            dest->children = dalloc_calloc(ctx.alloc, src->children_count, sizeof(ms3d_node*));
            for(int c = 0; c < src->children_count; c++) {
                cgltf_node* node = src->children[c];
                int index = _node_idx(ctx, node);
                dest->children[c] = &ctx.m->nodes[index];
            }
        }

        // mat4s tmp;
        cgltf_node_transform_local(src, (f32*)dest->trs.matrix.raw);
        dest->trs = ms3d_trs_from_mat4(dest->trs.matrix);
        dest->world_mat = glms_mat4_identity();

        dest->mesh_id = -1;
        dest->num_meshes = 0;
        dest->skin_id = -1;

        if(src->skin) {
            dest->skin_id = (int)(src->skin - ctx.data->skins);
        }
    }
}


void load_skin_data (struct mod_ctx ctx) {
    for(int i = 0; i < (int)ctx.data->skins_count; i++) {
        const cgltf_skin * src = &ctx.data->skins[i];
        ms3d_skin * skin = &(ctx.m->skins[i]);
        skin->name = dstr_from(src->name, ctx.alloc);

        if(src->extras.data) {
            dstr ext_json = {src->extras.data, strlen(src->extras.data)};
            djson_err json_err = { 0 };
            djson_node * extras = djson_parse_mem(ext_json, ctx.alloc, &json_err, true);
            if(!json_err.had_err) {
                skin->extra = extras;
            }
        }

        skin->num_joints = src->joints_count;
        skin->joints = dalloc_calloc(ctx.alloc, skin->num_joints, sizeof(int));
        skin->inv_bind = dalloc_calloc(ctx.alloc, skin->num_joints, sizeof(mat4s));

        for(int j = 0; j < skin->num_joints; j++) {
            skin->joints[j] = _node_idx(ctx, src->joints[j]);            

            if(src->inverse_bind_matrices) {
                cgltf_accessor_read_float(
                    src->inverse_bind_matrices,
                    j,
                    (f32*)skin->inv_bind[j].raw,
                    16);
            } else {
                skin->inv_bind[j] = glms_mat4_identity();
            }
        }
    }
}


ms3d_track_type get_track_type(cgltf_animation_channel ch) {
    switch(ch.target_path) {
        case cgltf_animation_path_type_translation:
            return MS3D_TRACK_TRANSLATION;
        case cgltf_animation_path_type_scale:
            return MS3D_TRACK_SCALE;
        case cgltf_animation_path_type_rotation:
            return MS3D_TRACK_ROTATION;
        default: return MS3D_TRACK_NONE;
    }
}

ms3d_anim_track load_track( const cgltf_animation_channel * ch, const cgltf_animation_sampler * samp, struct mod_ctx ctx) {
    ms3d_anim_track track = {0};

    track.node_id = ch->target_node ? _node_idx(ctx, ch->target_node) : -1;

    track.num_keys = samp->input->count;
    track.values = dalloc_alloc(ctx.alloc, sizeof(vec4s) * track.num_keys);

    track.times = dalloc_alloc(ctx.alloc, sizeof(f32) * track.num_keys);
    for ( int i = 0; i < track.num_keys; i++ ) {
        cgltf_accessor_read_float(samp->input, i, &track.times[i], 1);
    }

    track.type = get_track_type(*ch);

    switch(samp->interpolation) {
        case cgltf_interpolation_type_step: track.interp = MS3D_INTERP_STEP; break;
        case cgltf_interpolation_type_cubic_spline: track.interp = MS3D_INTERP_CUBIC; break;
        default: track.interp = MS3D_INTERP_LINEAR; break;
    }

    cgltf_accessor * out = samp->output;
    switch(track.type) {
        case MS3D_TRACK_TRANSLATION:
            for (int i = 0; i < track.num_keys; i++) {
                float v[3];
                cgltf_accessor_read_float(out, i, v, 3);
                track.values[i] = (vec4s){{ v[0], v[1], v[2], 0}};
            }
        break;
        case MS3D_TRACK_SCALE:
            for (int i = 0; i < track.num_keys; i++) {
                float v[3];
                cgltf_accessor_read_float(out, i, v, 3);
                track.values[i] = (vec4s){{ v[0], v[1], v[2], 0 }};
            }
        break;
        case MS3D_TRACK_ROTATION:
            for (int i = 0; i < track.num_keys; i++) {
                float q[4];
                cgltf_accessor_read_float(out, i, q, 4);
                track.values[i] = (vec4s){{ q[0], q[1], q[2], q[3] }};
            }
        break;
        default:;
    }

    return track;
}

void load_anim_data( struct mod_ctx ctx ) {
    for(int i = 0; i < ctx.m->num_anims; i++) {
        const cgltf_animation *src = &ctx.data->animations[i];
        ms3d_anim * dest = &ctx.m->anims[i];
        dest->num_tracks = src->channels_count;
        dest->tracks = dalloc_calloc(ctx.alloc, dest->num_tracks, sizeof(ms3d_anim_track));
        dest->name = dstr_from(src->name, ctx.alloc);

        if(src->extras.data) {
            dstr ext_json = {src->extras.data, strlen(src->extras.data)};
            djson_err json_err = { 0 };
            djson_node * extras = djson_parse_mem(ext_json, ctx.alloc, &json_err, true);
            if(!json_err.had_err) {
                dest->extra = extras;
            }
        }

        f32 max_time = 0;

        for(int j = 0; j < dest->num_tracks; j++) {
            ms3d_anim_track * track = &dest->tracks[j];

            cgltf_animation_channel * ch = &src->channels[j];
            cgltf_animation_sampler * samp = ch->sampler;

            *track = load_track(ch, samp, ctx);

            if(track->num_keys > 0) {
                f32 last = track->times[track->num_keys - 1];
                if (last > max_time) {
                    max_time = last;
                }
            }
        }
        dest->duration = max_time;
    }
}

ms_sampler load_sampler_data ( const cgltf_sampler * samp ) {
    ms_sampler out = { 0 };

    switch (samp->wrap_t) {
        case cgltf_wrap_mode_clamp_to_edge:
            out.wrap_t = GL_CLAMP_TO_EDGE;
        break;
        case cgltf_wrap_mode_mirrored_repeat:
            out.wrap_t = GL_MIRRORED_REPEAT;
        break;
        case cgltf_wrap_mode_repeat:
            out.wrap_t = GL_REPEAT;
        break;
    }

    switch (samp->wrap_s) {
        case cgltf_wrap_mode_clamp_to_edge:
            out.wrap_s = GL_CLAMP_TO_EDGE;
        break;
        case cgltf_wrap_mode_mirrored_repeat:
            out.wrap_s = GL_MIRRORED_REPEAT;
        break;
        case cgltf_wrap_mode_repeat:
            out.wrap_s = GL_REPEAT;
        break;
    }

    switch (samp->min_filter) {
        case cgltf_filter_type_linear:
            out.min_filter = GL_LINEAR;
        break;

        case cgltf_filter_type_nearest:
            out.min_filter = GL_NEAREST;
        break;

        case cgltf_filter_type_linear_mipmap_linear:
            out.min_filter = GL_LINEAR_MIPMAP_LINEAR;
        break;

        case cgltf_filter_type_linear_mipmap_nearest:
            out.min_filter = GL_LINEAR_MIPMAP_NEAREST;
        break;

        case cgltf_filter_type_nearest_mipmap_linear:
            out.min_filter = GL_NEAREST_MIPMAP_LINEAR;
        break;

        case cgltf_filter_type_nearest_mipmap_nearest:
            out.min_filter = GL_NEAREST_MIPMAP_NEAREST;
        break;
        case cgltf_filter_type_undefined:
            dlog_warn("Unknown filter type");
        break;
    }

    switch (samp->mag_filter) {
        case cgltf_filter_type_linear:
            out.max_filter = GL_LINEAR;
        break;

        case cgltf_filter_type_nearest:
            out.max_filter = GL_NEAREST;
        break;

        case cgltf_filter_type_linear_mipmap_linear:
            out.max_filter = GL_LINEAR_MIPMAP_LINEAR;
        break;

        case cgltf_filter_type_linear_mipmap_nearest:
            out.max_filter = GL_LINEAR_MIPMAP_NEAREST;
        break;

        case cgltf_filter_type_nearest_mipmap_linear:
            out.max_filter = GL_NEAREST_MIPMAP_LINEAR;
        break;

        case cgltf_filter_type_nearest_mipmap_nearest:
            out.max_filter = GL_NEAREST_MIPMAP_NEAREST;
        break;
        case cgltf_filter_type_undefined:
            dlog_warn("Unknown filter type");
        break;
    }

    return out;
}

void load_tex_data  (struct mod_ctx ctx) {
    for(int i = 0; i < ctx.data->textures_count; i++) {
        const cgltf_texture * gltex = &ctx.data->textures[i];
        const cgltf_image * image = gltex->image;

        if (!image) {
            dlog_error("Image is NULL");
            continue;
        }

        ms_sampler samp = load_sampler_data(gltex->sampler);
        ms_texture * tex = &ctx.m->textures[i];

        // NOTE: Adapted from raylib's LoadImageFromGltf function
        if(image->uri){
            // embedded image
            if (strncmp(image->uri, "data:", 5) == 0) {
                int i = 0;
                while ( (image->uri[i] != ',') && (image->uri[i] != 0)) i++;

                if(image->uri[i] == 0) {
                    dlog_warn("gltf data uri is not a valid image");
                    continue;
                }

                int b64_len = (int)strlen(image->uri + i + 1);
                while (image->uri[i + b64_len] == '=') b64_len--;
                int encoded_bits = b64_len*6 - (b64_len*6) % 8 ;
                int image_size = encoded_bits/8 ;
                void *data = 0;

                cgltf_options opt = {0};
                if (cgltf_load_buffer_base64(&opt, image_size, image->uri + i + 1, &data) == cgltf_result_success) {
                    *tex = ms_load_texture_from_memory((const u8*)data, image_size, &samp);
                    cgltf_free(data);
                }
            } else {
                isize len = strlen(image->uri);
                char * path;
                if(ctx.opts->texture_path) {
                    isize pref_len = strlen(ctx.opts->texture_path);
                    path = dalloc_alloc(ctx.alloc, (len + pref_len + 1) * sizeof(char));
                    memcpy(path, ctx.opts->texture_path, pref_len );
                    memcpy(path+pref_len, image->uri, len+1);
                } else {
                    path = dalloc_alloc(ctx.alloc, (len + 1) * sizeof(char));
                    memcpy(path, image->uri, len+1);
                }
                *tex = ms_load_texture( path, &samp );
            }            
        } else if ((image->buffer_view != NULL) && (image->buffer_view->buffer->data != NULL)) {
            const cgltf_buffer_view * buf = image->buffer_view;
            u8* data = dalloc_alloc(ctx.alloc, buf->size);
            int offset = buf->offset;
            int stride = buf->stride ? buf->stride : 1;
            for(int i = 0; i < buf->size; i++) {
                data[i] = ((u8*)buf->buffer->data)[offset];
                offset += stride;
            }

            *tex = ms_load_texture_from_memory( (const u8*)data, buf->size, &samp );
            d_free(data);
        } else {
            dlog_error("[GLTF::Image] No image :/");
            // *tex = G_error_tex;
        }
    }
}

const ms3d_vert_data * _find_source(ms3d_vert_data * verts, isize num_attrs, ms_vert_attr_kinds kind, int set_id) {

    for(int i = 0; i < num_attrs; i++) {
        const ms3d_vert_data * out = &verts[i];
        if(out->attrib == kind && out->set_idx == set_id) {
            return out;
        }
    }
    return NULL;
}

void _pack_attr(u8* buffer, isize stride, const ms3d_vert_data * vdata, const ms_vertex_attrib* attr, isize num_attrs) {
    for (isize v = 0; v < num_attrs; v++) {
        u8* dptr = buffer + v * stride;
        for (int c = 0; c < attr->size; c++) {
            // fetch as float or uint, with defaults when there's no source
            float f = 0.0f;
            uint u = 0;
            if (vdata && c < vdata->num_comps) {
                if (vdata->is_float) {
                    f = vdata->data._floats[v*vdata->num_comps + c];
                    u = (uint)f;
                }
                else {
                    u = vdata->data._uints [v*vdata->num_comps + c];
                    f = (float)u;
                }
            }
            // FIXME: THIS IS SCUFFED AND ERROR-PRONE, I'M JUST LEAVING IT AS-IS FOR NOW.
            else if (attr->optional) {
                if(attr->type == GL_FLOAT) {
                    f = attr->fallback._f[c];
                } else if (attr->type == GL_INT) {
                    u = attr->fallback._i[c];
                }
            }

            switch (attr->type) {
                case GL_FLOAT:
                    ((float*)dptr)[c] = f;
                break;
                case GL_UNSIGNED_INT:
                    ((uint*) dptr)[c] = u;
                break;
                case GL_UNSIGNED_SHORT:
                    if(attr->normalized && vdata && vdata->is_float) {
                        ((u16*)dptr)[c] = (u16)(MIN(MAX(f, 0), 1) * 65535.0f + 0.5f);
                    } else {
                        ((u16*)dptr)[c] = (u16)u;
                    }
                break;
                case GL_UNSIGNED_BYTE:
                    if (attr->normalized && vdata && vdata->is_float) {
                        dptr[c] = (u8)(MIN(MAX(f,0),1) * 255.0f + 0.5f);
                    } else {
                        dptr[c] = (u8)u;
                    }
                break;
            }
        }
    }
}

bool _upload_mesh(ms3d_mesh* mesh, const ms_vertex_layout layout, ms3d_vert_data * verts, isize num_attrs, uint* indices, d_allocator alloc) {
    if(!mesh) {
        dlog_error("[MESH] mesh is null");
        return false;
    }
    if(!verts) {
        dlog_error("[MESH] verts array is null");
        return false;
    }
    if (layout.num_vbos <= 0) {
        dlog_error("[MESH] layout has no vbos");
        return false;
    }
    if (mesh->num_indices > 0 && !indices) {
        dlog_error("[MESH] indices missing");
        return false;
    }
    for (isize i = 0; i < layout.num_attribs; i++) {
        if (layout.attribs[i].vbo < 0 || layout.attribs[i].vbo >= layout.num_vbos) {
            dlog_error("[MESH] attribute %li has bad vbo slot", i);
            return false;
        }
    }

    mesh->num_vbos = layout.num_vbos;

    mesh->vao = ms_create_vao();
    ms_bind_vao(mesh->vao);

    if(mesh->num_indices > 0) {
        mesh->ebo = ms_create_buffer(MS_BufferType_Index, MS_BufferUsage_StaticDraw, mesh->num_indices * sizeof(uint), indices);
        ms_vao_attach_ebo(mesh->vao, mesh->ebo);
    }

    for(int vbo_id = 0; vbo_id < layout.num_vbos; vbo_id++) {
        int stride = layout.buffers[vbo_id].stride;
        u8* buf = dalloc_calloc(alloc, mesh->num_verts, stride);

        // pack attribute arrays into single buffer per vbo
        for(int attr_id = 0; attr_id < layout.num_attribs; attr_id++) {
            const ms_vertex_attrib* attr = &layout.attribs[attr_id];
            if (attr->vbo != vbo_id) continue;
            const ms3d_vert_data* src = _find_source(verts, num_attrs, attr->attr_kind, attr->set_id);
            _pack_attr(buf + attr->offset, stride, src, attr, mesh->num_verts);
        }

        mesh->vbo[vbo_id] = ms_create_buffer(MS_BufferType_Vertex, MS_BufferUsage_StaticDraw, mesh->num_verts * stride, buf);
        ms_vao_attach_vbo(vbo_id, mesh->vao, mesh->vbo[vbo_id], layout);
    }

    ms_bind_vao((ms_vao){0});
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return true;
}

void _norm_weights(float * vp, isize num_verts) {
    for(int v = 0; v < num_verts; v++) {
        f32 sum = vp[v*4 + 0] + vp[v*4 + 1] + vp[v*4 + 2] + vp[v*4 + 3];
        if (sum > 0.0f) {
            f32 inv_sum = 1.0f / sum;
            vp[v*4 + 0] *= inv_sum;
            vp[v*4 + 1] *= inv_sum;
            vp[v*4 + 2] *= inv_sum;
            vp[v*4 + 3] *= inv_sum;
        }
    }
}

bool _read_attr(const cgltf_accessor * acc, d_allocator alloc, bool is_float, int num_comps, ms3d_vert_data* out) {
    isize num_verts = acc->count;
    isize src_comps = cgltf_num_components(acc->type);
    out->num_comps = num_comps;
    out->is_float = is_float;

    if (is_float) {
        float* p = dalloc_calloc(alloc, num_verts * num_comps, sizeof(float));
        for (isize v = 0; v < num_verts; v++) {
            if (!cgltf_accessor_read_float(acc, v, &p[v*num_comps], num_comps)) {
                out->data._floats = p;
                return false;
            }
            for (isize c = src_comps; c < num_comps; c++) {
                p[v*num_comps + c] = 1.0f; // RGB -> RGBA
            }
        }
        out->data._floats = p;
    } else {
        uint* p = dalloc_calloc(alloc, num_verts * num_comps, sizeof(uint));
        for (isize v = 0; v < num_verts; v++) {
            if (!cgltf_accessor_read_uint(acc, v, &p[v*num_comps], src_comps)) {
                out->data._uints = p;
                return false;
            }
        }
        out->data._uints = p;
    }
    return true;
}

bool _validate_layout(dstr name, ms_vertex_layout layout, ms3d_vert_data* verts, isize num_attrs) {
    for(int i = 0; i < layout.num_attribs; i++) {
        bool has_attr = false;
        for(int j = 0; j < num_attrs; j++) {
            if(layout.attribs[i].attr_kind == verts[j].attrib) {
                has_attr = true;
                break;
            }
        }

        if(!has_attr && !layout.attribs[i].optional) {
            dlog_error("[MESH] %.*s requires attribute [%s] that input mesh does not have", dstr_fmt(name), ms_vert_attr_names[layout.attribs[i].attr_kind]);
            return false;
        }
    }
    return true;
}

void load_mesh_data (struct mod_ctx ctx, ms_vertex_layout layout) {
    // temporary allocator
    d_arena vert_arena = darena_init(256*sizeof(void*), ctx.alloc);
    d_allocator vert_alloc = darena_make_allocator(&vert_arena);

    for (int i = 0; i < (int)ctx.data->meshes_count; i++) {
        cgltf_mesh * src = &(ctx.data->meshes[i]);
        if(src->extras.data) dlog_debug("[Mesh::%s] extras: %s", src->name, src->extras.data);

        // each primitive turns into an ms3d_mesh
        for(int j = 0; j < (int)src->primitives_count; j++) {
            const cgltf_primitive* prim = &(src->primitives[j]);

            ms3d_mesh dest = {0};
            dest.name = dstr_from(src->name, ctx.alloc);

            switch(prim->type) {
                case cgltf_primitive_type_points:         dest.prim_type = MS_PrimMode_Points;        break;
                case cgltf_primitive_type_lines:          dest.prim_type = MS_PrimMode_Lines;         break;
                case cgltf_primitive_type_line_loop:      dest.prim_type = MS_PrimMode_LineLoop;      break;
                case cgltf_primitive_type_line_strip:     dest.prim_type = MS_PrimMode_LineStrip;     break;
                case cgltf_primitive_type_triangles:      dest.prim_type = MS_PrimMode_Triangles;      break;
                case cgltf_primitive_type_triangle_fan:   dest.prim_type = MS_PrimMode_TriangleFan;   break;
                case cgltf_primitive_type_triangle_strip: dest.prim_type = MS_PrimMode_TriangleStrip; break;
                default:
                    dlog_warn("[MESH] %s, primitive number %i has an unknown primitive type: %i", src->name, j, prim->type);
                break;
            }

            if(prim->material) {
                int index = (int)(prim->material - ctx.data->materials);
                dest.mat_id = index;
            } else {
                dest.mat_id = -1;
            }

            const isize num_attrs = prim->attributes_count;
            // dlog_trace("[MESH] %s prim #%i has %li attributes", src_mesh->name, j, num_attrs);
            const isize num_verts = prim->attributes[0].data->count;
            isize num_index = 0;

            dest.num_verts = num_verts;

            ms3d_vert_data * verts = dalloc_calloc(vert_alloc, num_attrs, sizeof(ms3d_vert_data));
            uint  * indices = NULL;
            if(prim->indices != NULL) {
                num_index = prim->indices->count; 
                indices = dalloc_calloc(vert_alloc, num_index, sizeof(uint));
                dest.num_indices = prim->indices->count;
                cgltf_accessor_unpack_indices(prim->indices, indices, sizeof(uint), prim->indices->count);
            }

            isize loaded = 0;
            for(int a = 0; a < (int)num_attrs; a++) {
                const cgltf_accessor *acc = prim->attributes[a].data;
                const cgltf_attribute_type attr_type = prim->attributes[a].type;

                if(!acc) {
                    dlog_error("[GLTF Model]: NULL accessor");
                    continue;
                }

                ms3d_vert_data vdata = { .set_idx = prim->attributes[a].index, .num_verts = num_verts };
                bool is_float = true;
                int comps = (int)cgltf_num_components(acc->type);
                
                switch(attr_type) {
                    case cgltf_attribute_type_position:
                        vdata.attrib = MS_VertKind_Position;
                        comps = 3;
                    break;
                    case cgltf_attribute_type_normal:
                        vdata.attrib = MS_VertKind_Normal;
                        comps = 3;
                    break;
                    case cgltf_attribute_type_tangent:
                        vdata.attrib = MS_VertKind_Tangent;
                        comps = 4;
                    break;
                    case cgltf_attribute_type_texcoord:
                        vdata.attrib = MS_VertKind_TexCoord_N;
                        comps = 2;
                    break;      
                    case cgltf_attribute_type_color:
                        vdata.attrib = MS_VertKind_Colour_N;
                        comps = 4;
                    break;
                    case cgltf_attribute_type_joints:
                        vdata.attrib = MS_VertKind_Joints_N;
                        is_float = false;
                        comps = 4;
                    break;
                    case cgltf_attribute_type_weights:
                        vdata.attrib = MS_VertKind_Weights_N;
                        comps = 4;
                    break;
                    case cgltf_attribute_type_custom:
                        vdata.attrib = MS_VertKind_Custom_N;
                        is_float = (acc->component_type == cgltf_component_type_r_32f) || acc->normalized;
                        vdata.name = dstr_from(prim->attributes[a].name, vert_alloc);
                    break;
                    default:
                        dlog_warn("invalid attribute type: %i", attr_type);
                        continue;
                    break;
                }
                if(!_read_attr(acc, vert_alloc, is_float, comps, &vdata)) {
                    dlog_warn("[MESH] failed to read attribute %s, skipping", ms_vert_attr_names[attr_type]);
                    continue;
                }
                if(attr_type == cgltf_attribute_type_weights) {
                    _norm_weights(vdata.data._floats, num_verts);
                }
                verts[loaded++] = vdata;
            }

            dest.num_attribs = loaded;

            if(src->extras.data) {
                dstr ext_json = {src->extras.data, strlen(src->extras.data)};
                djson_err json_err = { 0 };
                djson_node * extras = djson_parse_mem(ext_json, ctx.alloc, &json_err, true);
                if(!json_err.had_err) {
                    dest.extra = extras;
                }
            }

            bool consumed = ctx.opts->vert_cb && ctx.opts->vert_cb(&dest, verts, loaded, indices, num_index, ctx.opts->vert_cb_data);
            if(!consumed) {
                if(
                    _validate_layout(dest.name, layout, verts, loaded) &&
                    _upload_mesh(&dest, layout, verts, loaded, indices, vert_alloc)
                ) {
                    if(ctx.mesh_id[i] < 0) {
                        ctx.mesh_id[i] = ctx.m->num_meshes;
                    }
                    ctx.mesh_scratch[ctx.m->num_meshes] = dest;
                    ctx.m->num_meshes++;
                    ctx.mesh_count[i]++;
                } else {
                    dlog_error("[MESH] %.*s prim #%i failed to upload, skipping lol", dstr_fmt(dest.name), j);
                }
            }
            darena_clear(&vert_arena);            
        }
    }
    darena_free(&vert_arena);
}
