/* SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com> */
/* SPDX-License-Identifier: GPL-3.0-or-later */

/* OpenGL 3.3 core renderer for the meshes tdg_load understands.
   The camera matches the on-disk axes: Y is up, and a larger Z after
   yaw and pitch is towards the viewer. */

#include "glview.h"

#include <epoxy/gl.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    float x, y, z, u, v, nx, ny, nz, r, g, b;
} Vert;

typedef struct {
    uint32_t first;
    uint32_t count;
    GLuint tex;
    uint16_t kind;
    int8_t spin_idx;
} Batch;

typedef struct {
    GLuint vao, vbo;
    GLuint *textures;
    int ntex;
    Batch *batches;
    int nbatches;
    GLuint lvao, lvbo;
    int nlverts;
    int l_first[9], l_count[9]; /* bucket 0 = static, 1..8 = spinner 0..7 */
    GLuint pvao, pvbo;
    int npverts;
    TdgSpinner spinners[8];
    int nspinners;
} GlModel;

typedef struct {
    int model_idx;
    float x, y, z;
    float rot[3];
    float mat[9];
    int has_mat;
} GlInstance;

struct GlView {
    GLuint program;
    GLint u_mode, u_center, u_yaw, u_pitch, u_roll, u_scale, u_view, u_extent;
    GLint u_tex, u_use_tex, u_obj_pos, u_obj_rot, u_fog_range, u_alpha;
    GLint u_sky_horizon, u_sky_zenith, u_light_dir, u_light_params;
    GLuint vao, vbo;
    GLuint fbo, color, depth;
    int width, height;
    GLuint *textures;
    int ntex;
    Batch *batches;
    int nbatches;
    GlModel *models;
    int nmodels;
    GlInstance *instances;
    int ninstances;
    GLuint line_vao, line_vbo;
    int nline_verts;
    GLuint outer_vao, outer_vbo;
    int nouter_verts;
    GLuint road_vao, road_vbo;
    int nroad_verts;
    GLuint mesh_lvao, mesh_lvbo;
    int mesh_nlverts;
    int mesh_l_first[9], mesh_l_count[9];
    GLuint mesh_pvao, mesh_pvbo;
    int mesh_npverts;
    GLuint picture;
    int pic_w, pic_h;
    int is_picture;
    int is_terrain;
    float cx, cy, cz, extent, terrain_span;
    uint8_t hud_w[256];
    uint8_t hud_h[256];
    uint32_t hud_off[256];
    uint32_t hud_line_h;
    uint32_t hud_bsize;
    uint8_t *hud_bits;
    int has_hud_font;
    TdgSpinner spinners[8];
    int nspinners;
    float sim_time;
    float sky_horizon[3];
    float sky_zenith[3];
    float light_dir[3];
    float ocean_rgb[3];
    float ambient, diffuse, fog_mul;
};

static void set_err(char *err, size_t n, const char *msg) {
    if (err && n) {
        snprintf(err, n, "%s", msg);
    }
}

static const char *VERT_SRC =
    "#version 330 core\n"
    "layout(location = 0) in vec3 a_pos;\n"
    "layout(location = 1) in vec2 a_uv;\n"
    "layout(location = 2) in vec3 a_n;\n"
    "layout(location = 3) in vec3 a_color;\n"
    "uniform int u_mode;\n"
    "uniform vec3 u_center;\n"
    "uniform float u_yaw;\n"
    "uniform float u_pitch;\n"
    "uniform float u_roll;\n"
    "uniform float u_scale;\n"
    "uniform vec2 u_view;\n"
    "uniform float u_extent;\n"
    "uniform vec3 u_obj_pos;\n"
    "uniform mat3 u_obj_rot;\n"
    "out vec2 v_uv;\n"
    "out vec3 v_n;\n"
    "out vec3 v_color;\n"
    "out float v_dist;\n"
    "void main() {\n"
    "    v_color = a_color;\n"
    "    v_uv = a_uv;\n"
    "    v_dist = 0.0;\n"
    "    if (u_mode == 1) {\n"
    "        gl_Position = vec4(a_pos.xy, 0.0, 1.0);\n"
    "        v_n = a_n;\n"
    "        return;\n"
    "    }\n"
    "    if (u_mode == 3) {\n"
    "        gl_Position = vec4(a_pos.xy, 0.9999, 1.0);\n"
    "        v_n = vec3(0.0, 1.0, 0.0);\n"
    "        return;\n"
    "    }\n"
    "    if (u_mode == 4) {\n"
    "        gl_Position = vec4(a_pos.xy, 0.0, 1.0);\n"
    "        v_n = vec3(0.0, 1.0, 0.0);\n"
    "        return;\n"
    "    }\n"
    "    vec3 wp = u_obj_rot * a_pos + u_obj_pos;\n"
    "    vec3 wn = u_obj_rot * a_n;\n"
    "    vec3 p = wp - u_center;\n"
    "    float cy = cos(u_yaw);\n"
    "    float sy = sin(u_yaw);\n"
    "    float cp = cos(u_pitch);\n"
    "    float sp = sin(u_pitch);\n"
    "    float xr = cy * p.x + sy * p.z;\n"
    "    float zr = -sy * p.x + cy * p.z;\n"
    "    float yr = cp * p.y - sp * zr;\n"
    "    float zc = sp * p.y + cp * zr;\n"
    "    if (u_roll != 0.0) {\n"
    "        float cr = cos(u_roll);\n"
    "        float sr = sin(u_roll);\n"
    "        float rx = cr * xr - sr * yr;\n"
    "        float ry = sr * xr + cr * yr;\n"
    "        xr = rx;\n"
    "        yr = ry;\n"
    "    }\n"
    "    v_n = wn;\n"
    "    if (u_mode == 2) {\n"
    "        float cam_d = u_extent;\n"
    "        float zeye = cam_d - zc;\n"
    "        float near_p = max(1.0, cam_d * 0.005);\n"
    "        float far_p = max(120000.0, cam_d * 10.0);\n"
    "        float aspect = u_view.x / max(1.0, u_view.y);\n"
    "        float f = 1.0 / tan(0.4537856);\n"
    "        v_dist = zeye;\n"
    "        gl_Position = vec4(xr * f / aspect, yr * f,\n"
    "                           (far_p + near_p) / (far_p - near_p) * zeye - 2.0 * far_p * near_p / (far_p - near_p),\n"
    "                           zeye);\n"
    "        return;\n"
    "    }\n"
    "    gl_Position = vec4(xr * u_scale * 2.0 / u_view.x,\n"
    "                       yr * u_scale * 2.0 / u_view.y,\n"
    "                       clamp(-zc / u_extent, -1.0, 1.0), 1.0);\n"
    "}\n";

static const char *FRAG_SRC =
    "#version 330 core\n"
    "in vec2 v_uv;\n"
    "in vec3 v_n;\n"
    "in vec3 v_color;\n"
    "in float v_dist;\n"
    "uniform sampler2D u_tex;\n"
    "uniform int u_use_tex;\n"
    "uniform int u_mode;\n"
    "uniform vec2 u_fog_range;\n"
    "uniform float u_roll;\n"
    "uniform vec2 u_view;\n"
    "uniform float u_alpha;\n"
    "uniform vec3 u_sky_horizon;\n"
    "uniform vec3 u_sky_zenith;\n"
    "uniform vec3 u_light_dir;\n"
    "uniform vec2 u_light_params;\n"
    "layout(location = 0) out vec4 frag;\n"
    "void main() {\n"
    "    if (u_mode == 3) {\n"
    "        float nx = (v_uv.x * 2.0 - 1.0) * (u_view.x / max(1.0, u_view.y));\n"
    "        float ny = v_uv.y * 2.0 - 1.0;\n"
    "        float ndc_y = (u_roll != 0.0) ? (-nx * sin(u_roll) + ny * cos(u_roll)) : ny;\n"
    "        float t = clamp((ndc_y - u_fog_range.x) / max(0.05, 1.0 - u_fog_range.x), 0.0, 1.0);\n"
    "        vec3 col = mix(u_sky_horizon, u_sky_zenith, pow(t, 0.6));\n"
    "        frag = vec4(col, 1.0);\n"
    "        return;\n"
    "    }\n"
    "    if (u_mode == 4) {\n"
    "        frag = vec4(v_color, u_alpha);\n"
    "        return;\n"
    "    }\n"
    "    vec4 tex = texture(u_tex, v_uv);\n"
    "    if (u_mode == 1) {\n"
    "        if (tex.a < 0.5) discard;\n"
    "        frag = vec4(tex.rgb, 1.0);\n"
    "        return;\n"
    "    }\n"
    "    float len = length(v_n);\n"
    "    float shade = 0.7;\n"
    "    if (len > 1e-8) {\n"
    "        vec3 n = v_n / len;\n"
    "        vec3 light = normalize(u_light_dir);\n"
    "        float amb = (u_mode == 2) ? u_light_params.x : 0.35;\n"
    "        float dif = (u_mode == 2) ? u_light_params.y : 0.65;\n"
    "        shade = amb + dif * abs(dot(n, light));\n"
    "    }\n"
    "    if (u_use_tex != 0 && tex.a < 0.5) discard;\n"
    "    vec3 color = (u_use_tex != 0 ? tex.rgb : v_color) * shade;\n"
    "    if (u_mode == 2 && u_fog_range.y > u_fog_range.x) {\n"
    "        float fd = max(0.0, v_dist - u_fog_range.x);\n"
    "        float fs = max(1.0, u_fog_range.y - u_fog_range.x);\n"
    "        float fog = clamp(1.0 - exp(-pow(fd / fs, 1.25) * 3.2), 0.0, 1.0);\n"
    "        color = mix(color, u_sky_horizon, fog);\n"
    "    }\n"
    "    frag = vec4(color, u_alpha);\n"
    "}\n";

static GLuint compile_shader(GLenum type, const char *src, char *err, size_t err_size) {
    GLuint shader = glCreateShader(type);
    GLint ok = 0;
    glShaderSource(shader, 1, &src, NULL);
    glCompileShader(shader);
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(shader, (GLsizei)sizeof log, NULL, log);
        snprintf(err, err_size, "shader: %.180s", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

static void drop_assets(GlView *view) {
    int i;
    if (view->textures && view->ntex > 0) {
        glDeleteTextures(view->ntex, view->textures);
    }
    free(view->textures);
    view->textures = NULL;
    view->ntex = 0;
    if (view->models) {
        for (i = 0; i < view->nmodels; i++) {
            GlModel *m = &view->models[i];
            if (m->textures && m->ntex > 0) glDeleteTextures(m->ntex, m->textures);
            free(m->textures);
            free(m->batches);
            if (m->vbo) glDeleteBuffers(1, &m->vbo);
            if (m->vao) glDeleteVertexArrays(1, &m->vao);
            if (m->lvbo) glDeleteBuffers(1, &m->lvbo);
            if (m->lvao) glDeleteVertexArrays(1, &m->lvao);
            if (m->pvbo) glDeleteBuffers(1, &m->pvbo);
            if (m->pvao) glDeleteVertexArrays(1, &m->pvao);
        }
        free(view->models);
        view->models = NULL;
        view->nmodels = 0;
    }
    free(view->instances);
    view->instances = NULL;
    view->ninstances = 0;
    if (view->line_vbo) { glDeleteBuffers(1, &view->line_vbo); view->line_vbo = 0; }
    if (view->line_vao) { glDeleteVertexArrays(1, &view->line_vao); view->line_vao = 0; }
    view->nline_verts = 0;
    if (view->outer_vbo) { glDeleteBuffers(1, &view->outer_vbo); view->outer_vbo = 0; }
    if (view->outer_vao) { glDeleteVertexArrays(1, &view->outer_vao); view->outer_vao = 0; }
    view->nouter_verts = 0;
    if (view->road_vbo) { glDeleteBuffers(1, &view->road_vbo); view->road_vbo = 0; }
    if (view->road_vao) { glDeleteVertexArrays(1, &view->road_vao); view->road_vao = 0; }
    view->nroad_verts = 0;
    if (view->mesh_lvbo) { glDeleteBuffers(1, &view->mesh_lvbo); view->mesh_lvbo = 0; }
    if (view->mesh_lvao) { glDeleteVertexArrays(1, &view->mesh_lvao); view->mesh_lvao = 0; }
    view->mesh_nlverts = 0;
    if (view->mesh_pvbo) { glDeleteBuffers(1, &view->mesh_pvbo); view->mesh_pvbo = 0; }
    if (view->mesh_pvao) { glDeleteVertexArrays(1, &view->mesh_pvao); view->mesh_pvao = 0; }
    view->mesh_npverts = 0;
    if (view->picture) {
        glDeleteTextures(1, &view->picture);
        view->picture = 0;
    }
    free(view->batches);
    view->batches = NULL;
    view->nbatches = 0;
    view->is_picture = 0;
    view->is_terrain = 0;
    view->pic_w = view->pic_h = 0;
}

static GLuint upload_texture(const Image *image) {
    GLuint id = 0;
    if (!image || !image->rgba || image->w <= 0 || image->h <= 0) {
        return 0;
    }
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image->w, image->h, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, image->rgba);
    return id;
}

static void push_vert(Vert *vert, const TdgVec *p, float u, float v,
                      float nx, float ny, float nz, float r, float g, float b) {
    vert->x = p->x;
    vert->y = p->y;
    vert->z = p->z;
    vert->u = u;
    vert->v = v;
    vert->nx = nx;
    vert->ny = ny;
    vert->nz = nz;
    vert->r = r;
    vert->g = g;
    vert->b = b;
}

static void corner_rgb(const TdgCorner *c, float fr, float fg, float fb,
                       float *r, float *g, float *b) {
    if (c->has_rgb) {
        *r = c->r;
        *g = c->g;
        *b = c->b;
    } else {
        *r = fr;
        *g = fg;
        *b = fb;
    }
}

static void tri_normal(const TdgVec *a, const TdgVec *b, const TdgVec *c,
                       float *nx, float *ny, float *nz) {
    float e1x = b->x - a->x, e1y = b->y - a->y, e1z = b->z - a->z;
    float e2x = c->x - a->x, e2y = c->y - a->y, e2z = c->z - a->z;
    *nx = e1y * e2z - e1z * e2y;
    *ny = e1z * e2x - e1x * e2z;
    *nz = e1x * e2y - e1y * e2x;
}

static void mesh_bounds(const TdgMesh *mesh, float *cx, float *cy, float *cz, float *extent) {
    float minx, miny, minz, maxx, maxy, maxz, span;
    uint32_t i;
    if (!mesh || !mesh->nverts) {
        *cx = *cy = *cz = 0;
        *extent = 1;
        return;
    }
    minx = maxx = mesh->verts[0].x;
    miny = maxy = mesh->verts[0].y;
    minz = maxz = mesh->verts[0].z;
    for (i = 1; i < mesh->nverts; i++) {
        TdgVec v = mesh->verts[i];
        if (v.x < minx) minx = v.x;
        if (v.y < miny) miny = v.y;
        if (v.z < minz) minz = v.z;
        if (v.x > maxx) maxx = v.x;
        if (v.y > maxy) maxy = v.y;
        if (v.z > maxz) maxz = v.z;
    }
    *cx = (minx + maxx) * 0.5f;
    *cy = (miny + maxy) * 0.5f;
    *cz = (minz + maxz) * 0.5f;
    span = maxx - minx;
    if (maxy - miny > span) span = maxy - miny;
    if (maxz - minz > span) span = maxz - minz;
    *extent = span > 1e-6f ? span : 1.f;
}

GlView *gl_create(char *err, size_t err_size) {
    GlView *view;
    GLuint vert, frag, program;
    GLint ok = 0;
    const GLubyte *version = glGetString(GL_VERSION);
    if (!version || version[0] < '3') {
        set_err(err, err_size, "OpenGL 3.3 is not available");
        return NULL;
    }
    view = calloc(1, sizeof *view);
    if (!view) {
        set_err(err, err_size, "out of memory");
        return NULL;
    }
    vert = compile_shader(GL_VERTEX_SHADER, VERT_SRC, err, err_size);
    frag = vert ? compile_shader(GL_FRAGMENT_SHADER, FRAG_SRC, err, err_size) : 0;
    program = (vert && frag) ? glCreateProgram() : 0;
    if (!program) {
        if (vert) glDeleteShader(vert);
        if (frag) glDeleteShader(frag);
        free(view);
        if (err && err_size && !err[0]) {
            set_err(err, err_size, "could not compile the mesh shader");
        }
        return NULL;
    }
    glAttachShader(program, vert);
    glAttachShader(program, frag);
    glLinkProgram(program);
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    glDeleteShader(vert);
    glDeleteShader(frag);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(program, (GLsizei)sizeof log, NULL, log);
        snprintf(err, err_size, "link: %.180s", log);
        glDeleteProgram(program);
        free(view);
        return NULL;
    }
    view->program = program;
    view->u_mode = glGetUniformLocation(program, "u_mode");
    view->u_center = glGetUniformLocation(program, "u_center");
    view->u_yaw = glGetUniformLocation(program, "u_yaw");
    view->u_pitch = glGetUniformLocation(program, "u_pitch");
    view->u_roll = glGetUniformLocation(program, "u_roll");
    view->u_scale = glGetUniformLocation(program, "u_scale");
    view->u_view = glGetUniformLocation(program, "u_view");
    view->u_extent = glGetUniformLocation(program, "u_extent");
    view->u_tex = glGetUniformLocation(program, "u_tex");
    view->u_use_tex = glGetUniformLocation(program, "u_use_tex");
    view->u_obj_pos = glGetUniformLocation(program, "u_obj_pos");
    view->u_obj_rot = glGetUniformLocation(program, "u_obj_rot");
    view->u_fog_range = glGetUniformLocation(program, "u_fog_range");
    view->u_alpha = glGetUniformLocation(program, "u_alpha");
    view->u_sky_horizon = glGetUniformLocation(program, "u_sky_horizon");
    view->u_sky_zenith = glGetUniformLocation(program, "u_sky_zenith");
    view->u_light_dir = glGetUniformLocation(program, "u_light_dir");
    view->u_light_params = glGetUniformLocation(program, "u_light_params");
    glUseProgram(program);
    glUniform1i(view->u_tex, 0);
    glUniform1f(view->u_alpha, 1.f);
    gl_set_atmosphere(view, 0, 12, 0, 0);

    glGenVertexArrays(1, &view->vao);
    glGenBuffers(1, &view->vbo);
    glBindVertexArray(view->vao);
    glBindBuffer(GL_ARRAY_BUFFER, view->vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vert), (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vert), (void *)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(Vert), (void *)(5 * sizeof(float)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(Vert), (void *)(8 * sizeof(float)));
    glBindVertexArray(0);
    return view;
}

void gl_destroy(GlView *view) {
    if (!view) {
        return;
    }
    drop_assets(view);
    if (view->fbo) glDeleteFramebuffers(1, &view->fbo);
    if (view->color) glDeleteTextures(1, &view->color);
    if (view->depth) glDeleteRenderbuffers(1, &view->depth);
    if (view->vbo) glDeleteBuffers(1, &view->vbo);
    if (view->vao) glDeleteVertexArrays(1, &view->vao);
    if (view->program) glDeleteProgram(view->program);
    free(view->hud_bits);
    free(view);
}

int gl_resize(GlView *view, int width, int height, char *err, size_t err_size) {
    GLenum status;
    if (width < 1 || height < 1) {
        set_err(err, err_size, "framebuffer size is empty");
        return -1;
    }
    if (view->fbo) glDeleteFramebuffers(1, &view->fbo);
    if (view->color) glDeleteTextures(1, &view->color);
    if (view->depth) glDeleteRenderbuffers(1, &view->depth);
    view->fbo = view->color = view->depth = 0;
    glGenTextures(1, &view->color);
    glBindTexture(GL_TEXTURE_2D, view->color);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, width, height, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glGenRenderbuffers(1, &view->depth);
    glBindRenderbuffer(GL_RENDERBUFFER, view->depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
    glGenFramebuffers(1, &view->fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, view->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, view->color, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, view->depth);
    status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        set_err(err, err_size, "OpenGL framebuffer is incomplete");
        return -1;
    }
    view->width = width;
    view->height = height;
    return 0;
}

static void upload_mesh_buffers(const TdgMesh *mesh, const Image *textures,
                                GLuint vbo, GLuint **out_tex, int *out_ntex,
                                Batch **out_batches, int *out_nbatches) {
    uint32_t total = 0, cursor = 0, i;
    Vert *verts = NULL;
    Batch *batches = NULL;
    GLuint *texs = NULL;
    int ntex = 0, nbatches = 0, bi;
    *out_tex = NULL;
    *out_ntex = 0;
    *out_batches = NULL;
    *out_nbatches = 0;
    if (!mesh) {
        return;
    }
    ntex = (int)mesh->ntex;
    if (ntex > 0) {
        texs = calloc((size_t)ntex, sizeof *texs);
        if (!texs) return;
        for (bi = 0; bi < ntex; bi++) {
            texs[bi] = upload_texture(textures ? &textures[bi] : NULL);
        }
    }
    for (i = 0; i < mesh->nfaces; i++) {
        if (mesh->faces[i].count >= 3) {
            total += (uint32_t)(mesh->faces[i].count - 2) * 3u;
        }
    }
    if (!total) {
        *out_tex = texs;
        *out_ntex = ntex;
        return;
    }
    verts = malloc((size_t)total * sizeof *verts);
    batches = malloc((size_t)mesh->nfaces * sizeof *batches);
    if (!verts || !batches) {
        free(verts);
        free(batches);
        free(texs);
        return;
    }
    for (i = 0; i < mesh->nfaces; i++) {
        const TdgFace *face = &mesh->faces[i];
        GLuint tex = 0;
        float fr = 70.f / 255.f, fg = 110.f / 255.f, fb = 150.f / 255.f;
        uint16_t k;
        if (face->count < 3) continue;
        if (face->kind == 0x300 || face->kind == 0x301 || face->kind == 0xf00 || face->kind == 0x504) {
            fr = 170.f / 255.f;
            fg = 90.f / 255.f;
            fb = 60.f / 255.f;
        }
        if (face->tex != 0xffff && face->tex < mesh->ntex && texs) {
            tex = texs[face->tex];
        }
        if (nbatches == 0 ||
            batches[nbatches - 1].tex != tex ||
            batches[nbatches - 1].kind != face->kind ||
            batches[nbatches - 1].spin_idx != face->spin_idx) {
            Batch *batch = &batches[nbatches++];
            batch->first = cursor;
            batch->count = 0;
            batch->tex = tex;
            batch->kind = face->kind;
            batch->spin_idx = face->spin_idx;
        }
        for (k = 2; k < face->count; k++) {
            const TdgCorner *c0 = &mesh->corners[face->first];
            const TdgCorner *c1 = &mesh->corners[face->first + k - 1];
            const TdgCorner *c2 = &mesh->corners[face->first + k];
            const TdgVec *p0 = &mesh->verts[c0->vertex];
            const TdgVec *p1 = &mesh->verts[c1->vertex];
            const TdgVec *p2 = &mesh->verts[c2->vertex];
            float nx = 0, ny = 1, nz = 0, r0, g0, b0, r1, g1, b1, r2, g2, b2;
            if (!c0->has_n || !c1->has_n || !c2->has_n) {
                tri_normal(p0, p1, p2, &nx, &ny, &nz);
            }
            corner_rgb(c0, fr, fg, fb, &r0, &g0, &b0);
            corner_rgb(c1, fr, fg, fb, &r1, &g1, &b1);
            corner_rgb(c2, fr, fg, fb, &r2, &g2, &b2);
            push_vert(&verts[cursor++], p0, c0->u, c0->v,
                      c0->has_n ? c0->nx : nx, c0->has_n ? c0->ny : ny, c0->has_n ? c0->nz : nz,
                      r0, g0, b0);
            push_vert(&verts[cursor++], p1, c1->u, c1->v,
                      c1->has_n ? c1->nx : nx, c1->has_n ? c1->ny : ny, c1->has_n ? c1->nz : nz,
                      r1, g1, b1);
            push_vert(&verts[cursor++], p2, c2->u, c2->v,
                      c2->has_n ? c2->nx : nx, c2->has_n ? c2->ny : ny, c2->has_n ? c2->nz : nz,
                      r2, g2, b2);
            batches[nbatches - 1].count += 3;
        }
    }
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)cursor * sizeof *verts), verts, GL_STATIC_DRAW);
    free(verts);
    *out_tex = texs;
    *out_ntex = ntex;
    *out_batches = batches;
    *out_nbatches = nbatches;
}

static void setup_vao_attribs(void) {
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vert), (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vert), (void *)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(Vert), (void *)(5 * sizeof(float)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(Vert), (void *)(8 * sizeof(float)));
}

static void setup_vao_attribs(void);

static void upload_mesh_extras(const TdgMesh *mesh,
                               GLuint *lvao, GLuint *lvbo, int *nlverts,
                               int l_first[9], int l_count[9],
                               GLuint *pvao, GLuint *pvbo, int *npverts) {
    uint32_t i;
    int b, cur = 0;
    *lvao = *lvbo = 0; *nlverts = 0;
    *pvao = *pvbo = 0; *npverts = 0;
    memset(l_first, 0, 9 * sizeof *l_first);
    memset(l_count, 0, 9 * sizeof *l_count);
    if (!mesh) return;
    if (mesh->nlines > 0 && mesh->lines) {
        Vert *lv = calloc((size_t)mesh->nlines * 2u, sizeof *lv);
        if (lv) {
            for (b = 0; b < 9; b++) {
                l_first[b] = cur;
                for (i = 0; i < mesh->nlines; i++) {
                    const TdgLine *l = &mesh->lines[i];
                    int bk = (l->spin_idx >= 0 && l->spin_idx < 8) ? (l->spin_idx + 1) : 0;
                    if (bk != b) continue;
                    push_vert(&lv[cur++], &mesh->verts[l->v0], 0, 0, 0, 1, 0, l->r, l->g, l->b);
                    push_vert(&lv[cur++], &mesh->verts[l->v1], 0, 0, 0, 1, 0, l->r, l->g, l->b);
                }
                l_count[b] = cur - l_first[b];
            }
            glGenVertexArrays(1, lvao);
            glGenBuffers(1, lvbo);
            glBindVertexArray(*lvao);
            glBindBuffer(GL_ARRAY_BUFFER, *lvbo);
            setup_vao_attribs();
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)cur * sizeof *lv),
                         lv, GL_STATIC_DRAW);
            glBindVertexArray(0);
            *nlverts = cur;
            free(lv);
        }
    }
    if (mesh->npoints > 0 && mesh->points) {
        Vert *pv = calloc((size_t)mesh->npoints, sizeof *pv);
        if (pv) {
            for (i = 0; i < mesh->npoints; i++) {
                const TdgPoint *pt = &mesh->points[i];
                push_vert(&pv[i], &mesh->verts[pt->v], 0, 0, 0, 1, 0, pt->r, pt->g, pt->b);
            }
            glGenVertexArrays(1, pvao);
            glGenBuffers(1, pvbo);
            glBindVertexArray(*pvao);
            glBindBuffer(GL_ARRAY_BUFFER, *pvbo);
            setup_vao_attribs();
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)mesh->npoints * sizeof *pv),
                         pv, GL_STATIC_DRAW);
            glBindVertexArray(0);
            *npverts = (int)mesh->npoints;
            free(pv);
        }
    }
}

void gl_set_mesh(GlView *view, const TdgMesh *mesh, const Image *textures) {
    drop_assets(view);
    mesh_bounds(mesh, &view->cx, &view->cy, &view->cz, &view->extent);
    upload_mesh_buffers(mesh, textures, view->vbo,
                        &view->textures, &view->ntex,
                        &view->batches, &view->nbatches);
    upload_mesh_extras(mesh,
                       &view->mesh_lvao, &view->mesh_lvbo, &view->mesh_nlverts,
                       view->mesh_l_first, view->mesh_l_count,
                       &view->mesh_pvao, &view->mesh_pvbo, &view->mesh_npverts);
    memcpy(view->spinners, mesh->spinners, sizeof view->spinners);
    view->nspinners = (int)mesh->nspinners;
}

void gl_add_attachment(GlView *view, const TdgMesh *mesh, const Image *textures,
                       float x, float y, float z, const float m_row[9]) {
    GlModel *gm;
    GlInstance *inst;
    int mi;
    if (!view || !mesh || (!mesh->nfaces && !mesh->nlines && !mesh->npoints)) {
        return;
    }
    gm = realloc(view->models, (size_t)(view->nmodels + 1) * sizeof *gm);
    if (!gm) return;
    view->models = gm;
    mi = view->nmodels++;
    gm = &view->models[mi];
    memset(gm, 0, sizeof *gm);
    glGenVertexArrays(1, &gm->vao);
    glGenBuffers(1, &gm->vbo);
    glBindVertexArray(gm->vao);
    glBindBuffer(GL_ARRAY_BUFFER, gm->vbo);
    setup_vao_attribs();
    upload_mesh_buffers(mesh, textures, gm->vbo,
                        &gm->textures, &gm->ntex,
                        &gm->batches, &gm->nbatches);
    glBindVertexArray(0);
    upload_mesh_extras(mesh, &gm->lvao, &gm->lvbo, &gm->nlverts,
                       gm->l_first, gm->l_count,
                       &gm->pvao, &gm->pvbo, &gm->npverts);

    inst = realloc(view->instances, (size_t)(view->ninstances + 1) * sizeof *inst);
    if (!inst) return;
    view->instances = inst;
    inst = &view->instances[view->ninstances++];
    memset(inst, 0, sizeof *inst);
    inst->model_idx = mi;
    inst->x = x; inst->y = y; inst->z = z;
    if (m_row) {
        /* Convert row-major 3x3 to column-major for GLSL mat3. */
        int r, c;
        for (r = 0; r < 3; r++) {
            for (c = 0; c < 3; c++) {
                inst->mat[c * 3 + r] = m_row[r * 3 + c];
            }
        }
        inst->has_mat = 1;
    }
}

void gl_set_terrain(GlView *view, const TerrainPatch *t, const WorldScene *world) {
    int n, r, c;
    uint32_t total, cursor = 0;
    Vert *verts;
    float half, cs;
    float miny = 0, maxy = 0;
    float inv_w, inv_h;
    drop_assets(view);
    if (!t || t->size < 2 || !t->height || !t->tile || !t->atlas.rgba) {
        return;
    }
    n = t->size;
    cs = t->cell_size;
    half = (float)(n - 1) * cs * 0.5f;
    view->ntex = 1;
    view->textures = calloc(1, sizeof *view->textures);
    if (!view->textures) {
        view->ntex = 0;
        return;
    }
    view->textures[0] = upload_texture(&t->atlas);
    glBindTexture(GL_TEXTURE_2D, view->textures[0]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    total = (uint32_t)(n - 1) * (uint32_t)(n - 1) * 6u;
    verts = malloc((size_t)total * sizeof *verts);
    view->batches = malloc(sizeof *view->batches);
    if (!verts || !view->batches) {
        free(verts);
        free(view->batches);
        view->batches = NULL;
        return;
    }
    inv_w = 1.f / (float)t->atlas.w;
    inv_h = 1.f / (float)t->atlas.h;
    miny = maxy = (float)t->height[0];
    for (r = 0; r < n - 1; r++) {
        for (c = 0; c < n - 1; c++) {
            float x0 = (float)c * cs - half;
            float x1 = (float)(c + 1) * cs - half;
            float z0 = (float)r * cs - half;
            float z1 = (float)(r + 1) * cs - half;
            float h00 = (float)t->height[r * n + c];
            float h10 = (float)t->height[r * n + c + 1];
            float h01 = (float)t->height[(r + 1) * n + c];
            float h11 = (float)t->height[(r + 1) * n + c + 1];
            uint16_t tid = t->tile[r * n + c];
            uint8_t fl = t->attr ? (t->attr[r * n + c] & 7u) : 0u;
            float u00, v00, u10, v10, u11, v11, u01, v01;
            float n00x = 0, n00y = 1, n00z = 0, n10x = 0, n10y = 1, n10z = 0;
            float n01x = 0, n01y = 1, n01z = 0, n11x = 0, n11y = 1, n11z = 0;
            TdgVec p00 = {x0, h00, z0}, p10 = {x1, h10, z0};
            TdgVec p01 = {x0, h01, z1}, p11 = {x1, h11, z1};
            int rr, cc;
            if (h00 < miny) miny = h00;
            if (h00 > maxy) maxy = h00;
            if (tid >= 0x420) tid = 0;
            {
                float tx = (float)((tid % 32) * 32);
                float ty = (float)((tid / 32) * 32);
                float su[4] = {0, 1, 1, 0};
                float sv[4] = {0, 0, 1, 1};
                int k;
                /* Apply NCAPE.SMP cell +0x00 low 3 bits: flip_u, flip_v, swap(u,v). */
                for (k = 0; k < 4; k++) {
                    float a = (fl & 1u) ? (1.f - su[k]) : su[k];
                    float b = (fl & 2u) ? (1.f - sv[k]) : sv[k];
                    if (fl & 4u) { float tmp = a; a = b; b = tmp; }
                    su[k] = (tx + 0.5f + a * 31.f) * inv_w;
                    sv[k] = (ty + 0.5f + b * 31.f) * inv_h;
                }
                u00 = su[0]; v00 = sv[0];
                u10 = su[1]; v10 = sv[1];
                u11 = su[2]; v11 = sv[2];
                u01 = su[3]; v01 = sv[3];
            }
            /* Finite-difference normals matching 0x5d02b4 (h_l - h_r, cell, h_u - h_d). */
            for (rr = 0; rr < 2; rr++) {
                for (cc = 0; cc < 2; cc++) {
                    int gr = r + rr, gc = c + cc;
                    int gl = gc > 0 ? gc - 1 : gc;
                    int gR = gc + 1 < n ? gc + 1 : gc;
                    int gu = gr > 0 ? gr - 1 : gr;
                    int gd = gr + 1 < n ? gr + 1 : gr;
                    float nx = (float)(t->height[gr * n + gl] - t->height[gr * n + gR]);
                    float ny = cs * 2.f * (gl == gc || gR == gc ? 0.5f : 1.f);
                    float nz = (float)(t->height[gu * n + gc] - t->height[gd * n + gc]);
                    if (rr == 0 && cc == 0) { n00x = nx; n00y = ny; n00z = nz; }
                    else if (rr == 0 && cc == 1) { n10x = nx; n10y = ny; n10z = nz; }
                    else if (rr == 1 && cc == 0) { n01x = nx; n01y = ny; n01z = nz; }
                    else { n11x = nx; n11y = ny; n11z = nz; }
                }
            }
            {
                float s00 = t->shade ? (float)t->shade[r * n + c] * (1.f / 224.f) : 1.f;
                float s10 = t->shade ? (float)t->shade[r * n + c + 1] * (1.f / 224.f) : 1.f;
                float s01 = t->shade ? (float)t->shade[(r + 1) * n + c] * (1.f / 224.f) : 1.f;
                float s11 = t->shade ? (float)t->shade[(r + 1) * n + c + 1] * (1.f / 224.f) : 1.f;
                if (s00 < 0.72f) s00 = 0.72f;
                if (s00 > 1.15f) s00 = 1.15f;
                if (s10 < 0.72f) s10 = 0.72f;
                if (s10 > 1.15f) s10 = 1.15f;
                if (s01 < 0.72f) s01 = 0.72f;
                if (s01 > 1.15f) s01 = 1.15f;
                if (s11 < 0.72f) s11 = 0.72f;
                if (s11 > 1.15f) s11 = 1.15f;
                push_vert(&verts[cursor++], &p00, u00, v00, n00x, n00y, n00z, s00, s00, s00);
                push_vert(&verts[cursor++], &p10, u10, v10, n10x, n10y, n10z, s10, s10, s10);
                push_vert(&verts[cursor++], &p11, u11, v11, n11x, n11y, n11z, s11, s11, s11);
                push_vert(&verts[cursor++], &p00, u00, v00, n00x, n00y, n00z, s00, s00, s00);
                push_vert(&verts[cursor++], &p11, u11, v11, n11x, n11y, n11z, s11, s11, s11);
                push_vert(&verts[cursor++], &p01, u01, v01, n01x, n01y, n01z, s01, s01, s01);
            }
        }
    }
    view->batches[0].first = 0;
    view->batches[0].count = cursor;
    view->batches[0].tex = view->textures[0];
    view->batches[0].kind = 0x8000;
    view->nbatches = 1;
    view->is_terrain = 1;
    view->cx = 0.f;
    view->cy = (miny + maxy) * 0.5f;
    view->cz = 0.f;
    view->extent = half * 2.f;
    view->terrain_span = half * 2.f;
    glBindBuffer(GL_ARRAY_BUFFER, view->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)cursor * sizeof *verts), verts, GL_STATIC_DRAW);
    free(verts);

    /* Upload coarse outer horizon terrain ring (skipping quads fully inside patch). */
    if (t->outer_size >= 2 && t->outer_h && t->outer_rgb) {
        int osz = t->outer_size, ost = t->outer_stride;
        uint32_t ototal = (uint32_t)(osz - 1) * (uint32_t)(osz - 1) * 6u;
        Vert *ov = malloc((size_t)ototal * sizeof *ov);
        if (ov) {
            float pcx = (float)t->origin_x * cs + half;
            float pcz = (float)t->origin_y * cs + half;
            int ix0 = t->origin_x, iy0 = t->origin_y;
            int ix1 = t->origin_x + n - 1, iy1 = t->origin_y + n - 1;
            uint32_t oc = 0;
            for (r = 0; r < osz - 1; r++) {
                for (c = 0; c < osz - 1; c++) {
                    int gc0 = t->outer_ox + c * ost;
                    int gr0 = t->outer_oy + r * ost;
                    int gc1 = gc0 + ost;
                    int gr1 = gr0 + ost;
                    float x0, x1, z0, z1, h00, h10, h01, h11;
                    float c00[3], c10[3], c01[3], c11[3];
                    float nx00, ny00, nz00;
                    int k, rr, cc;
                    float nrm[4][3];
                    TdgVec p00, p10, p01, p11;
                    if (gc0 < ix1 && gc1 > ix0 && gr0 < iy1 && gr1 > iy0) {
                        continue;
                    }
                    /* Weld the +X/+Z outer boundary column/row flush onto ix1/iy1
                       so there is zero 1-cell gap when (size - 1) is not a multiple of ost. */
                    if (gc0 > ix1 && gc0 < ix1 + ost) {
                        gc0 = ix1;
                    }
                    if (gr0 > iy1 && gr0 < iy1 + ost) {
                        gr0 = iy1;
                    }
                    x0 = (float)gc0 * cs - pcx; x1 = (float)gc1 * cs - pcx;
                    z0 = (float)gr0 * cs - pcz; z1 = (float)gr1 * cs - pcz;
                    h00 = (float)t->outer_h[r * osz + c] - 0.5f;
                    h10 = (float)t->outer_h[r * osz + c + 1] - 0.5f;
                    h01 = (float)t->outer_h[(r + 1) * osz + c] - 0.5f;
                    h11 = (float)t->outer_h[(r + 1) * osz + c + 1] - 0.5f;
                    for (k = 0; k < 3; k++) {
                        c00[k] = (float)t->outer_rgb[(r * osz + c) * 3 + k] * (1.f / 255.f);
                        c10[k] = (float)t->outer_rgb[(r * osz + c + 1) * 3 + k] * (1.f / 255.f);
                        c01[k] = (float)t->outer_rgb[((r + 1) * osz + c) * 3 + k] * (1.f / 255.f);
                        c11[k] = (float)t->outer_rgb[((r + 1) * osz + c + 1) * 3 + k] * (1.f / 255.f);
                    }
                    for (rr = 0; rr < 2; rr++) {
                        for (cc = 0; cc < 2; cc++) {
                            int gr = r + rr, gc = c + cc;
                            int gl = gc > 0 ? gc - 1 : gc;
                            int gR = gc + 1 < osz ? gc + 1 : gc;
                            int gu = gr > 0 ? gr - 1 : gr;
                            int gd = gr + 1 < osz ? gr + 1 : gr;
                            nx00 = (float)(t->outer_h[gr * osz + gl] - t->outer_h[gr * osz + gR]);
                            ny00 = cs * (float)ost * 2.f;
                            nz00 = (float)(t->outer_h[gu * osz + gc] - t->outer_h[gd * osz + gc]);
                            nrm[rr * 2 + cc][0] = nx00;
                            nrm[rr * 2 + cc][1] = ny00;
                            nrm[rr * 2 + cc][2] = nz00;
                        }
                    }
                    p00.x = x0; p00.y = h00; p00.z = z0;
                    p10.x = x1; p10.y = h10; p10.z = z0;
                    p01.x = x0; p01.y = h01; p01.z = z1;
                    p11.x = x1; p11.y = h11; p11.z = z1;
                    push_vert(&ov[oc++], &p00, 0, 0, nrm[0][0], nrm[0][1], nrm[0][2], c00[0], c00[1], c00[2]);
                    push_vert(&ov[oc++], &p10, 0, 0, nrm[1][0], nrm[1][1], nrm[1][2], c10[0], c10[1], c10[2]);
                    push_vert(&ov[oc++], &p11, 0, 0, nrm[3][0], nrm[3][1], nrm[3][2], c11[0], c11[1], c11[2]);
                    push_vert(&ov[oc++], &p00, 0, 0, nrm[0][0], nrm[0][1], nrm[0][2], c00[0], c00[1], c00[2]);
                    push_vert(&ov[oc++], &p11, 0, 0, nrm[3][0], nrm[3][1], nrm[3][2], c11[0], c11[1], c11[2]);
                    push_vert(&ov[oc++], &p01, 0, 0, nrm[2][0], nrm[2][1], nrm[2][2], c01[0], c01[1], c01[2]);
                }
            }
            if (oc > 0) {
                glGenVertexArrays(1, &view->outer_vao);
                glGenBuffers(1, &view->outer_vbo);
                glBindVertexArray(view->outer_vao);
                glBindBuffer(GL_ARRAY_BUFFER, view->outer_vbo);
                setup_vao_attribs();
                glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)oc * sizeof *ov), ov, GL_STATIC_DRAW);
                glBindVertexArray(0);
                view->nouter_verts = (int)oc;
            }
            free(ov);
        }
    }

    /* Build road overlay mesh from NCAPE.RDU 4x4 sub-cell LSB row-major masks. */
    if (t->roads) {
        size_t nbits = 0, rc = 0;
        for (r = 0; r < n - 1; r++) {
            for (c = 0; c < n - 1; c++) {
                uint16_t m = t->roads[r * n + c];
                if (!m) continue;
                while (m) { nbits += (m & 1u); m >>= 1; }
            }
        }
        if (nbits > 0) {
            Vert *rv = malloc(nbits * 6u * sizeof *rv);
            if (rv) {
                const float rr_c = 0.44f, rg_c = 0.41f, rb_c = 0.36f;
                for (r = 0; r < n - 1; r++) {
                    for (c = 0; c < n - 1; c++) {
                        uint16_t m = t->roads[r * n + c];
                        float x0, z0, h00, h10, h01, h11;
                        int sr, sc;
                        if (!m) continue;
                        x0 = (float)c * cs - half;
                        z0 = (float)r * cs - half;
                        h00 = (float)t->height[r * n + c];
                        h10 = (float)t->height[r * n + c + 1];
                        h01 = (float)t->height[(r + 1) * n + c];
                        h11 = (float)t->height[(r + 1) * n + c + 1];
                        for (sr = 0; sr < 4; sr++) {
                            for (sc = 0; sc < 4; sc++) {
                                float u0, u1, v0, v1;
                                TdgVec p00, p10, p11, p01;
                                if (!(m & (1u << (sr * 4 + sc)))) continue;
                                u0 = (float)sc * 0.25f;
                                u1 = (float)(sc + 1) * 0.25f;
                                v0 = (float)sr * 0.25f;
                                v1 = (float)(sr + 1) * 0.25f;
                                p00.x = x0 + u0 * cs; p00.z = z0 + v0 * cs;
                                p10.x = x0 + u1 * cs; p10.z = z0 + v0 * cs;
                                p11.x = x0 + u1 * cs; p11.z = z0 + v1 * cs;
                                p01.x = x0 + u0 * cs; p01.z = z0 + v1 * cs;
                                p00.y = (1-u0)*(1-v0)*h00 + u0*(1-v0)*h10 + (1-u0)*v0*h01 + u0*v0*h11 + 0.45f;
                                p10.y = (1-u1)*(1-v0)*h00 + u1*(1-v0)*h10 + (1-u1)*v0*h01 + u1*v0*h11 + 0.45f;
                                p11.y = (1-u1)*(1-v1)*h00 + u1*(1-v1)*h10 + (1-u1)*v1*h01 + u1*v1*h11 + 0.45f;
                                p01.y = (1-u0)*(1-v1)*h00 + u0*(1-v1)*h10 + (1-u0)*v1*h01 + u0*v1*h11 + 0.45f;
                                push_vert(&rv[rc++], &p00, 0, 0, 0, 1, 0, rr_c, rg_c, rb_c);
                                push_vert(&rv[rc++], &p10, 0, 0, 0, 1, 0, rr_c, rg_c, rb_c);
                                push_vert(&rv[rc++], &p11, 0, 0, 0, 1, 0, rr_c, rg_c, rb_c);
                                push_vert(&rv[rc++], &p00, 0, 0, 0, 1, 0, rr_c, rg_c, rb_c);
                                push_vert(&rv[rc++], &p11, 0, 0, 0, 1, 0, rr_c, rg_c, rb_c);
                                push_vert(&rv[rc++], &p01, 0, 0, 0, 1, 0, rr_c, rg_c, rb_c);
                            }
                        }
                    }
                }
                if (rc > 0) {
                    glGenVertexArrays(1, &view->road_vao);
                    glGenBuffers(1, &view->road_vbo);
                    glBindVertexArray(view->road_vao);
                    glBindBuffer(GL_ARRAY_BUFFER, view->road_vbo);
                    setup_vao_attribs();
                    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(rc * sizeof *rv), rv, GL_STATIC_DRAW);
                    glBindVertexArray(0);
                    view->nroad_verts = (int)rc;
                }
                free(rv);
            }
        }
    }

    if (world && world->nmodels > 0 && world->ninstances > 0) {
        int i;
        view->models = calloc((size_t)world->nmodels, sizeof *view->models);
        view->instances = calloc((size_t)world->ninstances, sizeof *view->instances);
        if (view->models && view->instances) {
            view->nmodels = world->nmodels;
            for (i = 0; i < world->nmodels; i++) {
                GlModel *gm = &view->models[i];
                if (!world->models[i].valid) continue;
                glGenVertexArrays(1, &gm->vao);
                glGenBuffers(1, &gm->vbo);
                glBindVertexArray(gm->vao);
                glBindBuffer(GL_ARRAY_BUFFER, gm->vbo);
                setup_vao_attribs();
                upload_mesh_buffers(&world->models[i].mesh, world->models[i].textures,
                                    gm->vbo, &gm->textures, &gm->ntex,
                                    &gm->batches, &gm->nbatches);
                glBindVertexArray(0);
                upload_mesh_extras(&world->models[i].mesh,
                                   &gm->lvao, &gm->lvbo, &gm->nlverts,
                                   gm->l_first, gm->l_count,
                                   &gm->pvao, &gm->pvbo, &gm->npverts);
                memcpy(gm->spinners, world->models[i].mesh.spinners, sizeof gm->spinners);
                gm->nspinners = (int)world->models[i].mesh.nspinners;
            }
            view->ninstances = world->ninstances;
            for (i = 0; i < world->ninstances; i++) {
                view->instances[i].model_idx = world->instances[i].model_idx;
                view->instances[i].x = world->instances[i].x;
                view->instances[i].y = world->instances[i].y;
                view->instances[i].z = world->instances[i].z;
                view->instances[i].rot[0] = world->instances[i].rot[0];
                view->instances[i].rot[1] = world->instances[i].rot[1];
                view->instances[i].rot[2] = world->instances[i].rot[2];
                view->instances[i].has_mat = world->instances[i].has_mat;
                if (world->instances[i].has_mat) {
                    memcpy(view->instances[i].mat, world->instances[i].mat, sizeof view->instances[i].mat);
                }
            }
        }
        if (world->nlines > 0 && world->lines) {
            Vert *lv = calloc((size_t)world->nlines * 2u, sizeof *lv);
            if (lv) {
                for (i = 0; i < world->nlines; i++) {
                    const WorldLine *wl = &world->lines[i];
                    TdgVec a = {wl->x0, wl->y0, wl->z0};
                    TdgVec b = {wl->x1, wl->y1, wl->z1};
                    push_vert(&lv[i * 2], &a, 0, 0, 0, 1, 0, wl->r, wl->g, wl->b);
                    push_vert(&lv[i * 2 + 1], &b, 0, 0, 0, 1, 0, wl->r, wl->g, wl->b);
                }
                glGenVertexArrays(1, &view->line_vao);
                glGenBuffers(1, &view->line_vbo);
                glBindVertexArray(view->line_vao);
                glBindBuffer(GL_ARRAY_BUFFER, view->line_vbo);
                setup_vao_attribs();
                glBufferData(GL_ARRAY_BUFFER,
                             (GLsizeiptr)((size_t)world->nlines * 2u * sizeof *lv),
                             lv, GL_STATIC_DRAW);
                glBindVertexArray(0);
                view->nline_verts = world->nlines * 2;
                free(lv);
            }
        }
        if (world->has_focus) {
            view->cx = world->focus_x;
            view->cy = world->focus_y;
            view->cz = world->focus_z;
            view->extent = world->focus_extent;
        }
    }
}

void gl_update_instances(GlView *view, const WorldScene *world) {
    int i, n;
    if (!view || !world || !view->instances || !world->instances) {
        return;
    }
    n = view->ninstances < world->ninstances ? view->ninstances : world->ninstances;
    for (i = 0; i < n; i++) {
        view->instances[i].x = world->instances[i].x;
        view->instances[i].y = world->instances[i].y;
        view->instances[i].z = world->instances[i].z;
        view->instances[i].rot[0] = world->instances[i].rot[0];
        view->instances[i].rot[1] = world->instances[i].rot[1];
        view->instances[i].rot[2] = world->instances[i].rot[2];
        view->instances[i].has_mat = world->instances[i].has_mat;
        if (world->instances[i].has_mat) {
            memcpy(view->instances[i].mat, world->instances[i].mat, sizeof view->instances[i].mat);
        }
    }
}

void gl_set_sim_time(GlView *view, float sim_time_sec) {
    if (view) view->sim_time = sim_time_sec;
}

static float clamp01(float x) {
    return x < 0.f ? 0.f : (x > 1.f ? 1.f : x);
}

static float lerpf(float a, float b, float t) {
    return a + (b - a) * t;
}

void gl_set_atmosphere(GlView *view, int has_env, int hour, int min, int weather) {
    /* Default crisp Arctic daylight (matches standalone terrain preview). */
    float hr[3] = {0.76f, 0.83f, 0.92f};
    float zn[3] = {0.32f, 0.46f, 0.82f};
    float oc[3] = {18.f / 255.f, 24.f / 255.f, 36.f / 255.f};
    float ld[3] = {0.4f, 0.8f, 0.45f};
    float amb = 0.44f, dif = 0.56f, fog_mul = 1.0f;
    int k;
    if (!view) return;
    if (has_env) {
        const float pi = 3.14159265358979323846f;
        float tod = (float)hour + (float)min / 60.f;
        float ang = (tod - 6.f) / 12.f * pi;
        float elev = sinf(ang); /* -1 midnight .. 0 dawn/dusk .. +1 noon */
        float az = cosf(ang);
        /* Smooth day/twilight/night weights. */
        float day = clamp01((elev + 0.08f) / 0.42f);
        float twi = clamp01(1.f - fabsf(elev) / 0.28f) * (1.f - day * 0.65f);
        /* Night palette (deep Arctic indigo, moonlit contrast) */
        const float n_hr[3] = {0.10f, 0.13f, 0.22f};
        const float n_zn[3] = {0.03f, 0.05f, 0.11f};
        /* Dawn/dusk golden-peach horizon, steel-blue zenith */
        const float t_hr[3] = {0.88f, 0.55f, 0.36f};
        const float t_zn[3] = {0.20f, 0.24f, 0.48f};
        /* Clear midday sky */
        const float d_hr[3] = {0.76f, 0.83f, 0.92f};
        const float d_zn[3] = {0.32f, 0.46f, 0.82f};
        for (k = 0; k < 3; k++) {
            hr[k] = lerpf(n_hr[k], d_hr[k], day);
            zn[k] = lerpf(n_zn[k], d_zn[k], day);
            hr[k] = lerpf(hr[k], t_hr[k], twi * 0.78f);
            zn[k] = lerpf(zn[k], t_zn[k], twi * 0.55f);
        }
        ld[0] = az * 0.85f;
        ld[1] = fmaxf(0.18f, elev > 0.f ? elev : 0.45f);
        ld[2] = 0.42f;
        amb = lerpf(0.24f, 0.44f, day) + twi * 0.05f;
        dif = lerpf(0.26f, 0.56f, day) + twi * 0.12f;

        /* Apply SMF weather preset (0 clear, 1 fair, 2 overcast, 3 foul, 4 storm). */
        if (weather == 1) {
            fog_mul = 0.90f;
            for (k = 0; k < 3; k++) {
                float lum = hr[0] * 0.3f + hr[1] * 0.59f + hr[2] * 0.11f;
                hr[k] = lerpf(hr[k], lum, 0.18f);
                zn[k] = lerpf(zn[k], lum * 0.72f, 0.18f);
            }
        } else if (weather == 2) {
            float grey_h = lerpf(0.12f, 0.68f, day);
            float grey_z = lerpf(0.06f, 0.48f, day);
            fog_mul = 0.68f;
            for (k = 0; k < 3; k++) {
                hr[k] = lerpf(hr[k], grey_h, 0.65f);
                zn[k] = lerpf(zn[k], grey_z, 0.65f);
            }
            amb = lerpf(amb, lerpf(0.22f, 0.62f, day), 0.5f);
            dif *= 0.55f;
        } else if (weather == 3 || weather == 4) {
            float w = (weather == 4) ? 0.88f : 0.78f;
            float grey_h = lerpf(0.08f, 0.46f, day);
            float grey_z = lerpf(0.04f, 0.28f, day);
            fog_mul = (weather == 4) ? 0.42f : 0.50f;
            for (k = 0; k < 3; k++) {
                hr[k] = lerpf(hr[k], grey_h, w);
                zn[k] = lerpf(zn[k], grey_z, w);
            }
            amb = lerpf(amb, lerpf(0.18f, 0.48f, day), 0.6f);
            dif *= 0.35f;
        }
        /* Match ocean base color subtly to sky brightness. */
        oc[0] = lerpf(0.025f, 18.f / 255.f, day) * (weather >= 3 ? 0.75f : 1.f);
        oc[1] = lerpf(0.035f, 24.f / 255.f, day) * (weather >= 3 ? 0.80f : 1.f);
        oc[2] = lerpf(0.065f, 36.f / 255.f, day) * (weather >= 3 ? 0.85f : 1.f);
    }
    for (k = 0; k < 3; k++) {
        view->sky_horizon[k] = hr[k];
        view->sky_zenith[k] = zn[k];
        view->light_dir[k] = ld[k];
        view->ocean_rgb[k] = oc[k];
    }
    view->ambient = amb;
    view->diffuse = dif;
    view->fog_mul = fog_mul;
    glUseProgram(view->program);
    glUniform3f(view->u_sky_horizon, hr[0], hr[1], hr[2]);
    glUniform3f(view->u_sky_zenith, zn[0], zn[1], zn[2]);
    glUniform3f(view->u_light_dir, ld[0], ld[1], ld[2]);
    glUniform2f(view->u_light_params, amb, dif);
}

void gl_set_sky_colors(GlView *view, const float horizon[3], const float zenith[3]) {
    int k;
    if (!view || !horizon || !zenith) return;
    for (k = 0; k < 3; k++) {
        view->sky_horizon[k] = horizon[k];
        view->sky_zenith[k] = zenith[k];
    }
    glUseProgram(view->program);
    glUniform3f(view->u_sky_horizon, horizon[0], horizon[1], horizon[2]);
    glUniform3f(view->u_sky_zenith, zenith[0], zenith[1], zenith[2]);
}

void gl_set_focus(GlView *view, float x, float y, float z, float extent) {
    if (!view) return;
    view->cx = x;
    view->cy = y;
    view->cz = z;
    view->extent = extent > 1.f ? extent : 1.f;
}

void gl_set_image(GlView *view, const Image *image) {
    drop_assets(view);
    view->is_picture = 1;
    if (!image || !image->rgba) {
        return;
    }
    view->picture = upload_texture(image);
    view->pic_w = image->w;
    view->pic_h = image->h;
}

static void upload_picture_quad(GlView *view) {
    float sx, sy, fit, hw, hh;
    Vert quad[6];
    memset(quad, 0, sizeof quad);
    if (view->pic_w <= 0 || view->pic_h <= 0 || view->width <= 0 || view->height <= 0) {
        return;
    }
    sx = (float)view->width / (float)view->pic_w;
    sy = (float)view->height / (float)view->pic_h;
    fit = sx < sy ? sx : sy;
    hw = (float)view->pic_w * fit / (float)view->width;
    hh = (float)view->pic_h * fit / (float)view->height;
    /* The PCX loader stores row 0 at the top. glTexImage2D puts that row
       at texture v = 0, so the top of the picture uses v = 0. */
    quad[0].x = -hw; quad[0].y = -hh; quad[0].u = 0; quad[0].v = 1;
    quad[1].x = hw;  quad[1].y = -hh; quad[1].u = 1; quad[1].v = 1;
    quad[2].x = hw;  quad[2].y = hh;  quad[2].u = 1; quad[2].v = 0;
    quad[3].x = -hw; quad[3].y = -hh; quad[3].u = 0; quad[3].v = 1;
    quad[4].x = hw;  quad[4].y = hh;  quad[4].u = 1; quad[4].v = 0;
    quad[5].x = -hw; quad[5].y = hh;  quad[5].u = 0; quad[5].v = 0;
    glBindBuffer(GL_ARRAY_BUFFER, view->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof quad, quad, GL_STATIC_DRAW);
}

static void apply_spin_xform(const GlView *view, const TdgSpinner *sp,
                             const float base_pos[3], const float base_rot[9]) {
    float ang = view->sim_time * (sp->slot == 5 ? 3.1f : 1.8f);
    float ca = cosf(ang), sa = sinf(ang);
    float ox = sp->x - (ca * sp->x + sa * sp->z);
    float oz = sp->z - (-sa * sp->x + ca * sp->z);
    float nm[9];
    nm[0] = base_rot[0] * ca - base_rot[6] * sa;
    nm[1] = base_rot[1] * ca - base_rot[7] * sa;
    nm[2] = base_rot[2] * ca - base_rot[8] * sa;
    nm[3] = base_rot[3];
    nm[4] = base_rot[4];
    nm[5] = base_rot[5];
    nm[6] = base_rot[0] * sa + base_rot[6] * ca;
    nm[7] = base_rot[1] * sa + base_rot[7] * ca;
    nm[8] = base_rot[2] * sa + base_rot[8] * ca;
    glUniform3f(view->u_obj_pos,
                base_pos[0] + base_rot[0] * ox + base_rot[6] * oz,
                base_pos[1] + base_rot[1] * ox + base_rot[7] * oz,
                base_pos[2] + base_rot[2] * ox + base_rot[8] * oz);
    glUniformMatrix3fv(view->u_obj_rot, 1, GL_FALSE, nm);
}

static void draw_spin_lines(const GlView *view, GLuint lvao,
                            const int l_first[9], const int l_count[9],
                            const TdgSpinner *spinners, int nspinners,
                            const float base_pos[3], const float base_rot[9]) {
    int b;
    glUniform1i(view->u_use_tex, 0);
    glBindVertexArray(lvao);
    for (b = 0; b < 9; b++) {
        int spun = 0;
        if (l_count[b] <= 0) continue;
        if (b > 0 && spinners && (b - 1) < nspinners && view->sim_time != 0.f) {
            apply_spin_xform(view, &spinners[b - 1], base_pos, base_rot);
            spun = 1;
        }
        glDrawArrays(GL_LINES, l_first[b], l_count[b]);
        if (spun) {
            glUniform3f(view->u_obj_pos, base_pos[0], base_pos[1], base_pos[2]);
            glUniformMatrix3fv(view->u_obj_rot, 1, GL_FALSE, base_rot);
        }
    }
}

static void draw_batches(const GlView *view, const Batch *batches, int nbatches,
                         int which, int wire,
                         const TdgSpinner *spinners, int nspinners,
                         const float base_pos[3], const float base_rot[9]) {
    int i, pass, has_glass = 0;
    for (pass = 0; pass < 2; pass++) {
        if (pass == 1) {
            if (!has_glass || wire) break;
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
            glUniform1f(view->u_alpha, 0.42f);
        } else {
            glUniform1f(view->u_alpha, 1.f);
        }
        for (i = 0; i < nbatches; i++) {
            const Batch *batch = &batches[i];
            int spun = 0;
            if (batch->kind == 0x504) {
                if (pass == 0) { has_glass = 1; continue; }
                if (!(which & 2)) continue;
            } else if (pass == 1) {
                continue;
            }
            if ((batch->kind == 0x8001 || batch->kind == 0x8000) && !(which & 1)) {
                continue;
            }
            if ((batch->kind == 0x300 || batch->kind == 0x301 || batch->kind == 0xf00) &&
                !(which & 2)) {
                continue;
            }
            if (batch->tex && !wire) {
                glUniform1i(view->u_use_tex, 1);
                glBindTexture(GL_TEXTURE_2D, batch->tex);
            } else {
                glUniform1i(view->u_use_tex, 0);
            }
            if (spinners && batch->spin_idx >= 0 && batch->spin_idx < nspinners &&
                view->sim_time != 0.f) {
                apply_spin_xform(view, &spinners[batch->spin_idx], base_pos, base_rot);
                spun = 1;
            }
            glDrawArrays(GL_TRIANGLES, (GLint)batch->first, (GLsizei)batch->count);
            if (spun) {
                glUniform3f(view->u_obj_pos, base_pos[0], base_pos[1], base_pos[2]);
                glUniformMatrix3fv(view->u_obj_rot, 1, GL_FALSE, base_rot);
            }
        }
        if (pass == 1) {
            glUniform1f(view->u_alpha, 1.f);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
        }
    }
}

/* Column-major 3x3 rotation matrix for NCAPE.INS instances.
   rot[2] is heading/yaw around +Y (verified on the E-W runway at 2000,2496,
   where all ARUN01B segments have rot=(0,0,90 deg) and step along +X).
   rot[0] is pitch around X and rot[1] is roll around Z. */
static void euler_mat3(const float rot[3], float m[9]) {
    float cx = cosf(rot[0]), sx = sinf(rot[0]);
    float cz = cosf(rot[1]), sz = sinf(rot[1]);
    float cy = cosf(rot[2]), sy = sinf(rot[2]);
    /* R = Ry(yaw) * Rx(pitch) * Rz(roll), stored column-major */
    m[0] = cy * cz + sy * sx * sz;
    m[1] = cx * sz;
    m[2] = -sy * cz + cy * sx * sz;
    m[3] = -cy * sz + sy * sx * cz;
    m[4] = cx * cz;
    m[5] = sy * sz + cy * sx * cz;
    m[6] = sy * cx;
    m[7] = -sx;
    m[8] = cy * cx;
}

static void draw_sky_quad(const GlView *view, float pitch) {
    /* Static fullscreen triangle pair in NDC for the Arctic sky gradient,
       with the horizon band tracking camera pitch (fov/2 = 0.4537856 rad). */
    static const Vert SKY[6] = {
        {-1, -1, 0, 0, 0.0f, 0, 1, 0, 1, 1, 1},
        { 1, -1, 0, 1, 0.0f, 0, 1, 0, 1, 1, 1},
        { 1,  1, 0, 1, 1.0f, 0, 1, 0, 1, 1, 1},
        {-1, -1, 0, 0, 0.0f, 0, 1, 0, 1, 1, 1},
        { 1,  1, 0, 1, 1.0f, 0, 1, 0, 1, 1, 1},
        {-1,  1, 0, 0, 1.0f, 0, 1, 0, 1, 1, 1},
    };
    float f = 1.0f / tanf(0.4537856f);
    float yh = tanf(pitch) * f;
    GLuint vao, vbo;
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof SKY, SKY, GL_STREAM_DRAW);
    setup_vao_attribs();
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glUniform1i(view->u_mode, 3);
    glUniform2f(view->u_fog_range, yh, 0.f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDepthMask(GL_TRUE);
    glBindVertexArray(0);
    glDeleteBuffers(1, &vbo);
    glDeleteVertexArrays(1, &vao);
}

static void draw_ocean_quad(const GlView *view, float cx, float cz, float half_span) {
    /* Infinite-feeling deep ocean plane at y = -0.35 matching NCAPE.TIL water. */
    Vert quad[6];
    float x0 = cx - half_span, x1 = cx + half_span;
    float z0 = cz - half_span, z1 = cz + half_span;
    float r = view->ocean_rgb[0], g = view->ocean_rgb[1], b = view->ocean_rgb[2];
    TdgVec a = {x0, -0.35f, z0}, c = {x1, -0.35f, z0};
    TdgVec d = {x1, -0.35f, z1}, e = {x0, -0.35f, z1};
    GLuint vao, vbo;
    push_vert(&quad[0], &a, 0, 0, 0, 1, 0, r, g, b);
    push_vert(&quad[1], &c, 0, 0, 0, 1, 0, r, g, b);
    push_vert(&quad[2], &d, 0, 0, 0, 1, 0, r, g, b);
    push_vert(&quad[3], &a, 0, 0, 0, 1, 0, r, g, b);
    push_vert(&quad[4], &d, 0, 0, 0, 1, 0, r, g, b);
    push_vert(&quad[5], &e, 0, 0, 0, 1, 0, r, g, b);
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof quad, quad, GL_STREAM_DRAW);
    setup_vao_attribs();
    glUniform1i(view->u_use_tex, 0);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(4.0f, 8.0f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glBindVertexArray(0);
    glDeleteBuffers(1, &vbo);
    glDeleteVertexArrays(1, &vao);
}

static void draw_terrain_scene(GlView *view, float cx, float cy, float cz,
                               float cam_d, float yaw, float pitch, float roll, int which, int wire) {
    static const float IDENT[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    float far_fog = (fmaxf(view->terrain_span * 0.52f, 17500.f) + cam_d * 1.1f) * view->fog_mul;
    float near_fog = fmaxf(far_fog * 0.15f, cam_d * 0.95f * view->fog_mul);
    float ocean_span = fmaxf(far_fog * 6.f / fmaxf(0.3f, view->fog_mul), cam_d * 8.f);
    int i;
    glUniform3f(view->u_sky_horizon, view->sky_horizon[0], view->sky_horizon[1], view->sky_horizon[2]);
    glUniform3f(view->u_sky_zenith, view->sky_zenith[0], view->sky_zenith[1], view->sky_zenith[2]);
    glUniform3f(view->u_light_dir, view->light_dir[0], view->light_dir[1], view->light_dir[2]);
    glUniform2f(view->u_light_params, view->ambient, view->diffuse);
    glUniform1f(view->u_roll, roll);
    glUniform2f(view->u_view, (float)view->width, (float)view->height);
    if (!wire) {
        draw_sky_quad(view, pitch);
    }
    glUniform1i(view->u_mode, 2);
    glUniform3f(view->u_center, cx, cy, cz);
    glUniform1f(view->u_yaw, yaw);
    glUniform1f(view->u_pitch, pitch);
    glUniform1f(view->u_scale, 1.f);
    glUniform2f(view->u_view, (float)view->width, (float)view->height);
    glUniform1f(view->u_extent, cam_d);
    glUniform2f(view->u_fog_range, near_fog, far_fog);
    if (wire) {
        glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
        glDisable(GL_DEPTH_TEST);
    } else {
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
    }
    if (!wire) {
        draw_ocean_quad(view, cx, cz, ocean_span);
    }
    if (view->outer_vao && view->nouter_verts > 0) {
        glUniform1i(view->u_use_tex, 0);
        glBindVertexArray(view->outer_vao);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(3.0f, 6.0f);
        glDrawArrays(GL_TRIANGLES, 0, view->nouter_verts);
        glDisable(GL_POLYGON_OFFSET_FILL);
    }
    glBindVertexArray(view->vao);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.0f, 2.0f);
    {
        static const float ZERO[3] = {0, 0, 0};
        draw_batches(view, view->batches, view->nbatches, which, wire, NULL, 0, ZERO, IDENT);
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    if (view->road_vao && view->nroad_verts > 0 && !wire) {
        glUniform1i(view->u_use_tex, 0);
        glBindVertexArray(view->road_vao);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(-2.0f, -4.0f);
        glDrawArrays(GL_TRIANGLES, 0, view->nroad_verts);
        glDisable(GL_POLYGON_OFFSET_FILL);
    }
    for (i = 0; i < view->ninstances; i++) {
        const GlInstance *inst = &view->instances[i];
        const GlModel *gm;
        float m[9];
        if (inst->model_idx < 0 || inst->model_idx >= view->nmodels) continue;
        gm = &view->models[inst->model_idx];
        if (!gm->vao || (!gm->nbatches && !gm->nlverts && !gm->npverts)) continue;
        if (inst->has_mat) {
            memcpy(m, inst->mat, sizeof m);
        } else {
            euler_mat3(inst->rot, m);
        }
        glUniform3f(view->u_obj_pos, inst->x, inst->y, inst->z);
        glUniformMatrix3fv(view->u_obj_rot, 1, GL_FALSE, m);
        if (gm->nbatches) {
            float pos3[3] = {inst->x, inst->y, inst->z};
            glBindVertexArray(gm->vao);
            draw_batches(view, gm->batches, gm->nbatches, which, wire,
                         gm->spinners, gm->nspinners, pos3, m);
        }
        if (gm->lvao && gm->nlverts > 0) {
            float pos3[3] = {inst->x, inst->y, inst->z};
            draw_spin_lines(view, gm->lvao, gm->l_first, gm->l_count,
                            gm->spinners, gm->nspinners, pos3, m);
        }
        if (gm->pvao && gm->npverts > 0 && !wire) {
            /* Draw 0x100 lights emissively (full brightness, larger glow at night). */
            float night = clamp01((0.44f - view->ambient) / 0.20f);
            glUniform1i(view->u_use_tex, 0);
            glUniform2f(view->u_light_params, 1.0f, 0.0f);
            glPointSize(lerpf(1.25f, 2.75f, night));
            glBindVertexArray(gm->pvao);
            glDrawArrays(GL_POINTS, 0, gm->npverts);
            glUniform2f(view->u_light_params, view->ambient, view->diffuse);
        }
    }
    if (view->line_vao && view->nline_verts > 0) {
        glUniform3f(view->u_obj_pos, 0.f, 0.f, 0.f);
        glUniformMatrix3fv(view->u_obj_rot, 1, GL_FALSE, IDENT);
        glUniform1i(view->u_use_tex, 0);
        glBindVertexArray(view->line_vao);
        glDrawArrays(GL_LINES, 0, view->nline_verts);
    }
    glBindVertexArray(0);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
}

void gl_draw_free(GlView *view, float cam_x, float cam_y, float cam_z,
                  float yaw, float pitch, float roll, int which, int wire) {
    static const float IDENT[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    if (!view || !view->fbo || !view->program || !view->is_terrain) {
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, view->fbo);
    glViewport(0, 0, view->width, view->height);
    glDisable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glClearColor(0.76f, 0.83f, 0.92f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUseProgram(view->program);
    glActiveTexture(GL_TEXTURE0);
    glUniform3f(view->u_obj_pos, 0.f, 0.f, 0.f);
    glUniformMatrix3fv(view->u_obj_rot, 1, GL_FALSE, IDENT);
    draw_terrain_scene(view, cam_x, cam_y, cam_z, 0.f, yaw, pitch, roll, which, wire);
}

void gl_draw(GlView *view, float yaw, float pitch, float zoom, int which, int wire) {
    static const float IDENT[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    float extent, scale;
    if (!view || !view->fbo || !view->program) {
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, view->fbo);
    glViewport(0, 0, view->width, view->height);
    glDisable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    if (view->is_terrain) {
        glClearColor(0.76f, 0.83f, 0.92f, 1.f);
    } else {
        glClearColor(236.f / 255.f, 236.f / 255.f, 232.f / 255.f, 1.f);
    }
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUseProgram(view->program);
    glActiveTexture(GL_TEXTURE0);
    glUniform3f(view->u_obj_pos, 0.f, 0.f, 0.f);
    glUniformMatrix3fv(view->u_obj_rot, 1, GL_FALSE, IDENT);
    glUniform1f(view->u_roll, 0.f);
    glUniform2f(view->u_fog_range, 0.f, 0.f);
    if (view->is_picture) {
        if (!view->picture) {
            return;
        }
        upload_picture_quad(view);
        glDisable(GL_DEPTH_TEST);
        glUniform1i(view->u_mode, 1);
        glUniform1i(view->u_use_tex, 1);
        glBindTexture(GL_TEXTURE_2D, view->picture);
        glBindVertexArray(view->vao);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glBindVertexArray(0);
        return;
    }
    extent = view->extent > 1e-6f ? view->extent : 1.f;
    if (view->is_terrain) {
        float cam_d = extent * 0.85f / (zoom > 0.05f ? zoom : 0.05f);
        draw_terrain_scene(view, view->cx, view->cy, view->cz, cam_d, yaw, pitch, 0.f, which, wire);
        return;
    }
    scale = (float)(view->width < view->height ? view->width : view->height) * 0.42f / extent * zoom;
    glUniform1i(view->u_mode, 0);
    glUniform3f(view->u_center, view->cx, view->cy, view->cz);
    glUniform1f(view->u_yaw, yaw);
    glUniform1f(view->u_pitch, pitch);
    glUniform1f(view->u_scale, scale);
    glUniform2f(view->u_view, (float)view->width, (float)view->height);
    glUniform1f(view->u_extent, extent);
    if (wire) {
        glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
        glDisable(GL_DEPTH_TEST);
    } else {
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
    }
    glBindVertexArray(view->vao);
    {
        static const float ZERO[3] = {0, 0, 0};
        draw_batches(view, view->batches, view->nbatches, which, wire,
                     view->spinners, view->nspinners, ZERO, IDENT);
    }
    if (view->mesh_lvao && view->mesh_nlverts > 0) {
        static const float ZERO[3] = {0, 0, 0};
        draw_spin_lines(view, view->mesh_lvao, view->mesh_l_first, view->mesh_l_count,
                        view->spinners, view->nspinners, ZERO, IDENT);
    }
    if (view->mesh_pvao && view->mesh_npverts > 0 && !wire) {
        glUniform1i(view->u_use_tex, 0);
        glPointSize(2.5f);
        glBindVertexArray(view->mesh_pvao);
        glDrawArrays(GL_POINTS, 0, view->mesh_npverts);
    }
    if (view->ninstances > 0 && view->models) {
        int i;
        for (i = 0; i < view->ninstances; i++) {
            const GlInstance *inst = &view->instances[i];
            const GlModel *gm;
            float m[9];
            if (inst->model_idx < 0 || inst->model_idx >= view->nmodels) continue;
            gm = &view->models[inst->model_idx];
            if (!gm->vao || (!gm->nbatches && !gm->nlverts && !gm->npverts)) continue;
            if (inst->has_mat) {
                memcpy(m, inst->mat, sizeof m);
            } else {
                euler_mat3(inst->rot, m);
            }
            glUniform3f(view->u_obj_pos, inst->x, inst->y, inst->z);
            glUniformMatrix3fv(view->u_obj_rot, 1, GL_FALSE, m);
            if (gm->nbatches) {
                float pos3[3] = {inst->x, inst->y, inst->z};
                glBindVertexArray(gm->vao);
                draw_batches(view, gm->batches, gm->nbatches, which, wire,
                             gm->spinners, gm->nspinners, pos3, m);
            }
            if (gm->lvao && gm->nlverts > 0) {
                glUniform1i(view->u_use_tex, 0);
                glBindVertexArray(gm->lvao);
                glDrawArrays(GL_LINES, 0, gm->nlverts);
            }
            if (gm->pvao && gm->npverts > 0 && !wire) {
                glUniform1i(view->u_use_tex, 0);
                glPointSize(2.f);
                glBindVertexArray(gm->pvao);
                glDrawArrays(GL_POINTS, 0, gm->npverts);
            }
        }
        glUniform3f(view->u_obj_pos, 0.f, 0.f, 0.f);
        glUniformMatrix3fv(view->u_obj_rot, 1, GL_FALSE, IDENT);
    }
    glBindVertexArray(0);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
}

int gl_load_hud_font(GlView *view, const char *fnt_path) {
    FILE *f;
    long len;
    uint8_t *buf;
    uint32_t bsize, i;
    if (!view || !fnt_path) return -1;
    f = fopen(fnt_path, "rb");
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) || (len = ftell(f)) < 0x868 || fseek(f, 0, SEEK_SET)) {
        fclose(f);
        return -1;
    }
    buf = malloc((size_t)len);
    if (!buf || fread(buf, 1, (size_t)len, f) != (size_t)len) {
        free(buf);
        fclose(f);
        return -1;
    }
    fclose(f);
    if (memcmp(buf, "BBF2", 4) != 0) {
        free(buf);
        return -1;
    }
    memcpy(&bsize, buf + 0x60, 4);
    if (bsize == 0 || 0x868u + (size_t)bsize > (size_t)len) {
        free(buf);
        return -1;
    }
    free(view->hud_bits);
    view->hud_bits = malloc(bsize);
    if (!view->hud_bits) {
        free(buf);
        return -1;
    }
    memcpy(view->hud_bits, buf + 0x868, bsize);
    memcpy(view->hud_w, buf + 0x064, 256);
    memcpy(view->hud_h, buf + 0x164, 256);
    for (i = 0; i < 256; i++) {
        memcpy(&view->hud_off[i], buf + 0x464 + i * 4u, 4);
    }
    memcpy(&view->hud_line_h, buf + 0x50, 4);
    if (view->hud_line_h < 1 || view->hud_line_h > 32) view->hud_line_h = 7;
    view->hud_bsize = bsize;
    view->has_hud_font = 1;
    free(buf);
    return 0;
}

typedef struct {
    Vert *v;
    int n, cap;
    float w, h;
} HudBuf;

static void hud_reserve(HudBuf *hb, int add) {
    if (hb->n + add <= hb->cap) return;
    int next = hb->cap ? hb->cap * 2 : 512;
    while (next < hb->n + add) next *= 2;
    Vert *g = realloc(hb->v, (size_t)next * sizeof *g);
    if (g) { hb->v = g; hb->cap = next; }
}

static void hud_rect(HudBuf *hb, float x0, float y0, float x1, float y1,
                     float r, float g, float b) {
    float nx0 = x0 * 2.f / hb->w - 1.f;
    float nx1 = x1 * 2.f / hb->w - 1.f;
    float ny0 = 1.f - y0 * 2.f / hb->h;
    float ny1 = 1.f - y1 * 2.f / hb->h;
    TdgVec a = {nx0, ny0, 0}, c = {nx1, ny0, 0}, d = {nx1, ny1, 0}, e = {nx0, ny1, 0};
    hud_reserve(hb, 6);
    if (hb->n + 6 > hb->cap) return;
    push_vert(&hb->v[hb->n++], &a, 0, 0, 0, 1, 0, r, g, b);
    push_vert(&hb->v[hb->n++], &c, 0, 0, 0, 1, 0, r, g, b);
    push_vert(&hb->v[hb->n++], &d, 0, 0, 0, 1, 0, r, g, b);
    push_vert(&hb->v[hb->n++], &a, 0, 0, 0, 1, 0, r, g, b);
    push_vert(&hb->v[hb->n++], &d, 0, 0, 0, 1, 0, r, g, b);
    push_vert(&hb->v[hb->n++], &e, 0, 0, 0, 1, 0, r, g, b);
}

static void hud_seg(HudBuf *hb, float x0, float y0, float x1, float y1,
                    float thick, float r, float g, float b) {
    float dx = x1 - x0, dy = y1 - y0;
    float len = hypotf(dx, dy);
    if (len < 0.5f) return;
    float px = -dy / len * (thick * 0.5f);
    float py = dx / len * (thick * 0.5f);
    TdgVec a = {(x0 + px) * 2.f / hb->w - 1.f, 1.f - (y0 + py) * 2.f / hb->h, 0};
    TdgVec c = {(x1 + px) * 2.f / hb->w - 1.f, 1.f - (y1 + py) * 2.f / hb->h, 0};
    TdgVec d = {(x1 - px) * 2.f / hb->w - 1.f, 1.f - (y1 - py) * 2.f / hb->h, 0};
    TdgVec e = {(x0 - px) * 2.f / hb->w - 1.f, 1.f - (y0 - py) * 2.f / hb->h, 0};
    hud_reserve(hb, 6);
    if (hb->n + 6 > hb->cap) return;
    push_vert(&hb->v[hb->n++], &a, 0, 0, 0, 1, 0, r, g, b);
    push_vert(&hb->v[hb->n++], &c, 0, 0, 0, 1, 0, r, g, b);
    push_vert(&hb->v[hb->n++], &d, 0, 0, 0, 1, 0, r, g, b);
    push_vert(&hb->v[hb->n++], &a, 0, 0, 0, 1, 0, r, g, b);
    push_vert(&hb->v[hb->n++], &d, 0, 0, 0, 1, 0, r, g, b);
    push_vert(&hb->v[hb->n++], &e, 0, 0, 0, 1, 0, r, g, b);
}

static void hud_box(HudBuf *hb, float x0, float y0, float x1, float y1,
                    float t, float r, float g, float b) {
    hud_rect(hb, x0, y0, x1, y0 + t, r, g, b);
    hud_rect(hb, x0, y1 - t, x1, y1, r, g, b);
    hud_rect(hb, x0, y0, x0 + t, y1, r, g, b);
    hud_rect(hb, x1 - t, y0, x1, y1, r, g, b);
}

static float hud_text_w(const GlView *view, const char *s, float scale) {
    float x = 0.f;
    for (; *s; s++) {
        uint8_t ch = (uint8_t)*s;
        int gw = view->hud_w[ch];
        if (ch == ' ') gw = 3;
        x += (float)(gw + 1) * scale;
    }
    return x;
}

static void hud_text(const GlView *view, HudBuf *hb, float x, float y,
                     const char *s, float scale, float r, float g, float b) {
    if (!view->has_hud_font || !view->hud_bits) return;
    for (; *s; s++) {
        uint8_t ch = (uint8_t)*s;
        int gw = view->hud_w[ch];
        int gh = view->hud_h[ch];
        uint32_t go = view->hud_off[ch];
        if (ch == ' ' || gw == 0 || gh == 0) {
            x += (float)((ch == ' ' ? 3 : gw) + 1) * scale;
            continue;
        }
        {
            int rb = (gw + 7) >> 3;
            int py, px;
            for (py = 0; py < gh; py++) {
                uint32_t ro = go + (uint32_t)(py * rb);
                if (ro + (uint32_t)rb > view->hud_bsize) break;
                for (px = 0; px < gw; px++) {
                    if (view->hud_bits[ro + (uint32_t)(px >> 3)] & (0x80u >> (px & 7))) {
                        hud_rect(hb, x + (float)px * scale, y + (float)py * scale,
                                 x + (float)(px + 1) * scale, y + (float)(py + 1) * scale,
                                 r, g, b);
                    }
                }
            }
        }
        x += (float)(gw + 1) * scale;
    }
}

void gl_draw_hud(GlView *view, const HudData *hud) {
    HudBuf hb;
    const float hr = 0.14f, hg = 1.0f, hb_c = 0.30f;
    float w, h, cx, cy, sc = 2.f;
    char buf[96];
    GLuint vao, vbo;
    if (!view || !hud || !view->fbo || !view->program) return;
    w = (float)view->width;
    h = (float)view->height;
    cx = w * 0.5f;
    cy = h * 0.5f;
    memset(&hb, 0, sizeof hb);
    hb.w = w; hb.h = h;

    /* Heading tape at top */
    {
        float ty = 34.f, half_w = 135.f;
        float hdg = fmodf(hud->hdg_deg + 3600.f, 360.f);
        int base = ((int)floorf(hdg) / 5) * 5;
        int d;
        hud_seg(&hb, cx - half_w, ty + 14.f, cx + half_w, ty + 14.f, 1.5f, hr, hg, hb_c);
        for (d = base - 25; d <= base + 25; d += 5) {
            float diff = (float)d - hdg;
            float tx = cx + diff * 5.2f;
            int maj = ((d % 10) == 0);
            if (tx < cx - half_w || tx > cx + half_w) continue;
            hud_seg(&hb, tx, ty + 14.f, tx, ty + (maj ? 4.f : 9.f), 1.5f, hr, hg, hb_c);
            if (maj) {
                int lbl = ((d % 360) + 360) % 360;
                snprintf(buf, sizeof buf, "%03d", lbl);
                hud_text(view, &hb, tx - hud_text_w(view, buf, 1.5f) * 0.5f, ty - 11.f,
                         buf, 1.5f, hr, hg, hb_c);
            }
        }
        hud_seg(&hb, cx, ty + 16.f, cx - 5.f, ty + 23.f, 1.5f, hr, hg, hb_c);
        hud_seg(&hb, cx, ty + 16.f, cx + 5.f, ty + 23.f, 1.5f, hr, hg, hb_c);
        /* Waypoint steering caret along heading tape */
        if (hud->has_wp) {
            float d = hud->wp_brg_deg - hdg;
            float bx;
            while (d > 180.f) d -= 360.f;
            while (d < -180.f) d += 360.f;
            if (d < -26.f) d = -26.f;
            if (d > 26.f) d = 26.f;
            bx = cx + d * 5.2f;
            hud_seg(&hb, bx, ty + 13.f, bx - 4.f, ty + 6.f, 1.5f, hr, hg, hb_c);
            hud_seg(&hb, bx, ty + 13.f, bx + 4.f, ty + 6.f, 1.5f, hr, hg, hb_c);
            hud_seg(&hb, bx - 4.f, ty + 6.f, bx + 4.f, ty + 6.f, 1.5f, hr, hg, hb_c);
        }
        snprintf(buf, sizeof buf, "%03d", (int)(hdg + 0.5f) % 360);
        hud_box(&hb, cx - 22.f, ty + 25.f, cx + 22.f, ty + 46.f, 1.5f, hr, hg, hb_c);
        hud_text(view, &hb, cx - hud_text_w(view, buf, sc) * 0.5f, ty + 29.f,
                 buf, sc, hr, hg, hb_c);
    }

    /* Airspeed (left) and Altitude (right) boxes */
    {
        float lx = w * 0.16f, rx = w * 0.84f, by = cy - 12.f;
        snprintf(buf, sizeof buf, "%d", (int)(hud->speed_kts + 0.5f));
        hud_box(&hb, lx - 36.f, by - 4.f, lx + 28.f, by + 22.f, 1.5f, hr, hg, hb_c);
        hud_text(view, &hb, lx + 22.f - hud_text_w(view, buf, sc), by + 2.f, buf, sc, hr, hg, hb_c);
        hud_text(view, &hb, lx - 34.f, by + 26.f, "KTS", 1.5f, hr, hg, hb_c);

        snprintf(buf, sizeof buf, "%d", (int)(hud->alt_ft + 0.5f));
        hud_box(&hb, rx - 32.f, by - 4.f, rx + 50.f, by + 22.f, 1.5f, hr, hg, hb_c);
        hud_text(view, &hb, rx + 44.f - hud_text_w(view, buf, sc), by + 2.f, buf, sc, hr, hg, hb_c);
        hud_text(view, &hb, rx - 30.f, by + 26.f, "FT", 1.5f, hr, hg, hb_c);
    }

    /* Center waterline reticle & pitch ladder for aircraft */
    if (hud->is_air) {
        float cr = cosf(hud->roll_deg * 0.0174532925f);
        float sr = sinf(hud->roll_deg * 0.0174532925f);
        int deg;
        /* Authentic F/A-18E flight-path marker (velocity vector) circle + wings + tail. */
        {
            const float rad = 6.f;
            int k;
            for (k = 0; k < 12; k++) {
                float a0 = (float)k * (6.2831853f / 12.f);
                float a1 = (float)(k + 1) * (6.2831853f / 12.f);
                hud_seg(&hb, cx + cosf(a0) * rad, cy + sinf(a0) * rad,
                        cx + cosf(a1) * rad, cy + sinf(a1) * rad, 1.5f, hr, hg, hb_c);
            }
            hud_seg(&hb, cx - 18.f, cy, cx - rad, cy, 1.5f, hr, hg, hb_c);
            hud_seg(&hb, cx + rad, cy, cx + 18.f, cy, 1.5f, hr, hg, hb_c);
            hud_seg(&hb, cx, cy - rad, cx, cy - 12.f, 1.5f, hr, hg, hb_c);
        }
        /* Bank-angle indicator arc at bottom of HUD center (ticks at 0, +/-10, 20, 30, 45). */
        {
            static const int TICKS[9] = {-45, -30, -20, -10, 0, 10, 20, 30, 45};
            const float arc_r = 112.f;
            int ti;
            float rrad = hud->roll_deg * 0.0174532925f;
            for (ti = 0; ti < 9; ti++) {
                float a = ((float)TICKS[ti] + 90.f) * 0.0174532925f;
                float tl = (TICKS[ti] == 0 || TICKS[ti] == -30 || TICKS[ti] == 30) ? 8.f : 5.f;
                hud_seg(&hb, cx + cosf(a) * arc_r, cy + sinf(a) * arc_r,
                        cx + cosf(a) * (arc_r + tl), cy + sinf(a) * (arc_r + tl),
                        1.2f, hr, hg, hb_c);
            }
            {
                float ba = rrad + 1.5707963f;
                float px = cx + cosf(ba) * (arc_r - 2.f);
                float py = cy + sinf(ba) * (arc_r - 2.f);
                hud_seg(&hb, px, py, px - cosf(ba) * 6.f - sinf(ba) * 4.f,
                        py - sinf(ba) * 6.f + cosf(ba) * 4.f, 1.5f, hr, hg, hb_c);
                hud_seg(&hb, px, py, px - cosf(ba) * 6.f + sinf(ba) * 4.f,
                        py - sinf(ba) * 6.f - cosf(ba) * 4.f, 1.5f, hr, hg, hb_c);
            }
        }
        for (deg = -20; deg <= 20; deg += 5) {
            float dy = (hud->pitch_deg - (float)deg) * 5.f;
            float inner = (deg == 0) ? 30.f : 26.f;
            float outer = (deg == 0) ? 105.f : 62.f;
            float tick = (deg == 0) ? 0.f : (deg > 0 ? 7.f : -7.f);
            if (fabsf(dy) > 105.f) continue;
            float xl0 = -outer, xl1 = -inner, xr0 = inner, xr1 = outer;
            hud_seg(&hb, cx + xl0 * cr - dy * sr, cy + xl0 * sr + dy * cr,
                    cx + xl1 * cr - dy * sr, cy + xl1 * sr + dy * cr, 1.2f, hr, hg, hb_c);
            hud_seg(&hb, cx + xr0 * cr - dy * sr, cy + xr0 * sr + dy * cr,
                    cx + xr1 * cr - dy * sr, cy + xr1 * sr + dy * cr, 1.2f, hr, hg, hb_c);
            if (deg != 0) {
                hud_seg(&hb, cx + xl1 * cr - dy * sr, cy + xl1 * sr + dy * cr,
                        cx + xl1 * cr - (dy + tick) * sr, cy + xl1 * sr + (dy + tick) * cr, 1.2f, hr, hg, hb_c);
                hud_seg(&hb, cx + xr0 * cr - dy * sr, cy + xr0 * sr + dy * cr,
                        cx + xr0 * cr - (dy + tick) * sr, cy + xr0 * sr + (dy + tick) * cr, 1.2f, hr, hg, hb_c);
            }
        }
    }

    /* Bottom telemetry strip + waypoint nav block */
    {
        int tsec = (int)(hud->sim_time + 0.5f);
        int mm = tsec / 60, ss = tsec % 60;
        snprintf(buf, sizeof buf, "T+%02d:%02d  %s", mm, ss, hud->label);
        hud_text(view, &hb, 18.f, h - 26.f, buf, 1.8f, hr, hg, hb_c);
        if (hud->has_wp) {
            float rx = w * 0.84f;
            snprintf(buf, sizeof buf, "WP %d/%d", hud->wp_idx, hud->wp_total);
            hud_text(view, &hb, rx - 30.f, cy + 44.f, buf, 1.5f, hr, hg, hb_c);
            snprintf(buf, sizeof buf, "%.1f NM", hud->wp_dist_nm);
            hud_text(view, &hb, rx - 30.f, cy + 60.f, buf, 1.5f, hr, hg, hb_c);
        }
        if (hud->has_clock) {
            snprintf(buf, sizeof buf, "%02d:%02d:%02dZ",
                     hud->clock_h, hud->clock_m, hud->clock_s);
            hud_text(view, &hb, 18.f, h - 46.f, buf, 1.5f, hr, hg, hb_c);
        }
        if (hud->area_name[0]) {
            snprintf(buf, sizeof buf, "%s %.1f NM", hud->area_name, hud->area_dist_nm);
            hud_text(view, &hb, w - 18.f - hud_text_w(view, buf, 1.5f), h - 44.f,
                     buf, 1.5f, hr, hg, hb_c);
        }
        if (hud->loadout[0]) {
            hud_text(view, &hb, w - 18.f - hud_text_w(view, hud->loadout, 1.5f), h - 24.f,
                     hud->loadout, 1.5f, hr, hg, hb_c);
        }
    }

    if (hb.n > 0) {
        glBindFramebuffer(GL_FRAMEBUFFER, view->fbo);
        glViewport(0, 0, view->width, view->height);
        glUseProgram(view->program);
        glUniform1i(view->u_mode, 4);
        glUniform1f(view->u_alpha, 0.90f);
        glDisable(GL_DEPTH_TEST);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glGenVertexArrays(1, &vao);
        glGenBuffers(1, &vbo);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        setup_vao_attribs();
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)hb.n * sizeof *hb.v),
                     hb.v, GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, hb.n);
        glBindVertexArray(0);
        glDeleteBuffers(1, &vbo);
        glDeleteVertexArrays(1, &vao);
        glDisable(GL_BLEND);
        glUniform1f(view->u_alpha, 1.f);
    }
    free(hb.v);
}

int gl_read_rgb(const GlView *view, uint8_t *rgb) {
    int y, w, h;
    uint8_t *tmp;
    if (!view || !view->fbo || view->width < 1 || view->height < 1) {
        return -1;
    }
    w = view->width;
    h = view->height;
    tmp = malloc((size_t)w * (size_t)h * 3);
    if (!tmp) {
        return -1;
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, view->fbo);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, tmp);
    for (y = 0; y < h; y++) {
        memcpy(rgb + (size_t)(h - 1 - y) * (size_t)w * 3,
               tmp + (size_t)y * (size_t)w * 3,
               (size_t)w * 3);
    }
    free(tmp);
    return 0;
}

void gl_present(const GlView *view, int window_w, int window_h) {
    if (!view || !view->fbo || window_w < 1 || window_h < 1) {
        return;
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, view->fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, view->width, view->height,
                      0, 0, window_w, window_h,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
