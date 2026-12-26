#include "mango/draw/shader_bg.h"
#include "mango/common/log.h"
#include "mango/common/server.h"
#include "mango/layout/canvas.h"
#include "mango/manage/monitor.h"
#include "mango/script/wren.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h> // gles 2 calls, plus the gles 3 ones the async readback uses
#include <drm_fourcc.h>
#include <gbm.h>
#include <math.h>
#ifndef SHADER_DIR
#define SHADER_DIR "/usr/share/dragonfruit/shaders"
#endif

#include "mango/common/scenefx_compat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/render/allocator.h>
#include <wlr/render/drm_format_set.h>
#include <wlr/render/pass.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_scene.h>
#include <xf86drm.h>

// fullscreen triangle strip in clip space
// v_coords is made in here so user shaders just declare it
static const char *VERT_SRC = "attribute vec2 a_pos;\n"
							  "varying vec2 v_coords;\n"
							  "void main() {\n"
							  "  v_coords = a_pos * 0.5 + 0.5;\n"
							  "  gl_Position = vec4(a_pos, 0.0, 1.0);\n"
							  "}\n";

static GLuint program;
static GLuint vbo;
static GLint loc_pos, loc_size, loc_camera, loc_zoom;
static bool gl_ready;

// a DRAGONFRUIT_SHADER_* override: it wins over the canvas_shader_* keys of
// a .conf config (the test stick and the harnesses use it); config.wren is
// the whole config, so a Wren config ignores it
static const char *shader_env(const char *name) {
	return script_live() ? NULL : getenv(name);
}

static GLuint compile_stage(GLenum type, const char *src, const char *label) {
	GLuint sh = glCreateShader(type);
	if (!sh)
		return 0;
	glShaderSource(sh, 1, &src, NULL);
	glCompileShader(sh);

	GLint ok = GL_FALSE;
	glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
	if (!ok) {
		char log[1024] = {0};
		glGetShaderInfoLog(sh, sizeof(log) - 1, NULL, log);
		mango_error(true, WLR_ERROR, "shader_bg: %s failed to compile: %s",
					label, log);
		glDeleteShader(sh);
		return 0;
	}
	return sh;
}

static void gl_teardown(void) {
	if (program) {
		glDeleteProgram(program);
		program = 0;
	}
	if (vbo) {
		glDeleteBuffers(1, &vbo);
		vbo = 0;
	}
	gl_ready = false;
}

// gl only runs with the private context current so compile waits for the first
// shader_bg_update not config parse
static char *pending_src;
static bool pending_valid;

bool shader_bg_load(const char *path) {
	free(pending_src);
	pending_src = NULL;
	pending_valid = false;

	if (!path || !*path) {
		// disabling drops the program on the next update since thats when
		// theres a context only mark it if theres a program or every shaderless
		// session does a pointless pass
		pending_valid = program != 0;
		return true;
	}

	// no slash means stock shader name like grain dots plus
	// looked up in install dir after $DRAGONFRUIT_SHADER_DIR so build tree
	// works slash means its a path and used as is
	char *expanded = NULL;
	if (path[0] == '~' && path[1] == '/') {
		const char *home = getenv("HOME");
		if (home) {
			size_t n = strlen(home) + strlen(path);
			expanded = calloc(1, n);
			if (expanded)
				snprintf(expanded, n, "%s%s", home, path + 1);
		}
	}
	const char *real = expanded ? expanded : path;

	FILE *f = NULL;
	char stockbuf[1024];
	if (!strchr(real, '/')) {
		const char *dirs[3] = {shader_env("DRAGONFRUIT_SHADER_DIR"),
							   config.canvas_shader_dir, SHADER_DIR};
		for (size_t i = 0; i < 3 && !f; i++) {
			if (!dirs[i] || !*dirs[i])
				continue;
			snprintf(stockbuf, sizeof(stockbuf), "%s/%s.glsl", dirs[i], real);
			f = fopen(stockbuf, "rb");
			if (f)
				real = stockbuf;
		}
		if (!f) {
			mango_error(true, WLR_ERROR,
						"shader_bg: no stock shader named '%s' (looked in %s). "
						"Stock names: grain, dots, plus. Use a path with '/' "
						"for your own.",
						path, SHADER_DIR);
			free(expanded);
			return false;
		}
	} else {
		f = fopen(real, "rb");
	}
	if (!f) {
		mango_error(true, WLR_ERROR, "shader_bg: cannot open %s", real);
		free(expanded);
		return false;
	}
	fseek(f, 0, SEEK_END);
	long len = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (len <= 0 || len > (1 << 20)) {
		mango_error(true, WLR_ERROR,
					"shader_bg: %s is empty or implausibly large", real);
		fclose(f);
		free(expanded);
		return false;
	}
	char *src = calloc(1, (size_t)len + 1);
	if (!src || fread(src, 1, (size_t)len, f) != (size_t)len) {
		mango_error(true, WLR_ERROR, "shader_bg: failed reading %s", real);
		free(src);
		fclose(f);
		free(expanded);
		return false;
	}
	fclose(f);
	free(expanded);

	pending_src = src;
	pending_valid = true;
	return true;
}

// builds the program, needs a current gl context
static void gl_build_if_pending(void) {
	if (!pending_valid)
		return;
	pending_valid = false;

	gl_teardown();

	if (!pending_src)
		return; // off

	GLuint vs = compile_stage(GL_VERTEX_SHADER, VERT_SRC, "vertex shader");
	GLuint fs =
		compile_stage(GL_FRAGMENT_SHADER, pending_src, "background shader");
	free(pending_src);
	pending_src = NULL;
	if (!vs || !fs) {
		if (vs)
			glDeleteShader(vs);
		if (fs)
			glDeleteShader(fs);
		return;
	}

	program = glCreateProgram();
	glAttachShader(program, vs);
	glAttachShader(program, fs);
	glBindAttribLocation(program, 0, "a_pos");
	glLinkProgram(program);
	glDeleteShader(vs);
	glDeleteShader(fs);
	// the glsl compiler keeps its built-in function library while this context
	// holds it, about 0.8 MiB. the next compile (a reload) takes it again
	glReleaseShaderCompiler();

	GLint ok = GL_FALSE;
	glGetProgramiv(program, GL_LINK_STATUS, &ok);
	if (!ok) {
		char log[1024] = {0};
		glGetProgramInfoLog(program, sizeof(log) - 1, NULL, log);
		mango_error(true, WLR_ERROR, "shader_bg: link failed: %s", log);
		glDeleteProgram(program);
		program = 0;
		return;
	}

	loc_pos = glGetAttribLocation(program, "a_pos");
	loc_size = glGetUniformLocation(program, "size");
	loc_camera = glGetUniformLocation(program, "u_camera");
	loc_zoom = glGetUniformLocation(program, "u_zoom");

	static const GLfloat quad[] = {-1, -1, 1, -1, -1, 1, 1, 1};
	glGenBuffers(1, &vbo);
	glBindBuffer(GL_ARRAY_BUFFER, vbo);
	glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
	glBindBuffer(GL_ARRAY_BUFFER, 0);

	gl_ready = true;
	mango_error(true, WLR_INFO, "shader_bg: background shader ready");
}

bool shader_bg_active(void) {
	return (pending_valid && pending_src) || (gl_ready && program);
}

void shader_bg_mark_dirty(void) {
	Monitor *m = NULL;
	wl_list_for_each(m, &server.monitors, link) { m->bg_dirty = true; }
}

// two ways to get the shader output into the scene, picked once per run:
// direct: render into a gbm buffer inside a scenefx pass, the scene samples it
// copy: render in a private egl context and hand the scene a cpu copy
// the nvidia blob (its userspace, open kernel module or not) leaked vram on
// every scenefx pass into the gbm buffer and never showed it, so it gets copy
// copy stalls on glReadPixels once per redraw (camera moves only)
static bool use_copy(void) {
	static int copy = -1;
	if (copy < 0) {
		const char *e = shader_env("DRAGONFRUIT_SHADER_COPY"); // 0/1 overrides
		drmVersion *v = drmGetVersion(wlr_renderer_get_drm_fd(server.renderer));
		copy = e && *e ? *e == '1'
			   : config.canvas_shader_copy >= 0
				   ? config.canvas_shader_copy
				   : v && !strcmp(v->name, "nvidia-drm");
		drmFreeVersion(v);
#ifndef MANGO_SCENEFX
		// without scenefx the renderer can be vulkan or pixman, and the
		// direct path needs gl inside the render pass
		if (!wlr_renderer_is_gles2(server.renderer))
			copy = 1;
#endif
		mango_error(true, WLR_INFO, "shader_bg: %s path",
					copy ? "copy (nvidia)" : "direct");
	}
	return copy;
}

struct cpu_buffer {
	struct wlr_buffer base;
	uint8_t *data;
};

static void cpu_buffer_destroy(struct wlr_buffer *wlr_buffer) {
	struct cpu_buffer *buf = wl_container_of(wlr_buffer, buf, base);
	free(buf->data);
	free(buf);
}

static bool cpu_buffer_begin(struct wlr_buffer *wlr_buffer, uint32_t flags,
							 void **data, uint32_t *format, size_t *stride) {
	struct cpu_buffer *buf = wl_container_of(wlr_buffer, buf, base);
	if (flags & WLR_BUFFER_DATA_PTR_ACCESS_WRITE)
		return false;
	*data = buf->data;
	*format = DRM_FORMAT_ABGR8888; // GL_RGBA bytes
	*stride = (size_t)wlr_buffer->width * 4;
	return true;
}

static void cpu_buffer_end(struct wlr_buffer *wlr_buffer) {}

static const struct wlr_buffer_impl cpu_buffer_impl = {
	.destroy = cpu_buffer_destroy,
	.begin_data_ptr_access = cpu_buffer_begin,
	.end_data_ptr_access = cpu_buffer_end,
};

// a gl render target for the copy path: the monitor's own fields, or the
// scratch one views draw into
struct gl_target {
	unsigned int *fbo, *tex;
	int32_t *w, *h;
};

static struct gl_target mon_target(Monitor *m) {
	return (struct gl_target){&m->bg_fbo, &m->bg_tex, &m->bg_w, &m->bg_h};
}

// workspace overview cells are smaller than the screen and change size while
// it animates. Drawn into the monitor's target, every cell resized it and the
// next screen update resized it back, two reallocations and a full screen
// readback per frame
static unsigned int view_fbo, view_tex;
static int32_t view_w, view_h;
static const struct gl_target view_target = {&view_fbo, &view_tex, &view_w,
											 &view_h};

// needs the private context current
static void gl_free_target(struct gl_target t) {
	if (*t.fbo)
		glDeleteFramebuffers(1, t.fbo);
	if (*t.tex)
		glDeleteTextures(1, t.tex);
	*t.fbo = *t.tex = 0;
	*t.w = *t.h = 0;
}

// needs the private context current
static bool gl_ensure_target(struct gl_target t, int32_t w, int32_t h) {
	if (*t.fbo && *t.w == w && *t.h == h)
		return true;
	gl_free_target(t);
	mango_error(true, WLR_DEBUG, "shader_bg: copy target %dx%d", w, h);
	glGenTextures(1, t.tex);
	glBindTexture(GL_TEXTURE_2D, *t.tex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE,
				 NULL);
	glBindTexture(GL_TEXTURE_2D, 0);
	glGenFramebuffers(1, t.fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, *t.fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
						   *t.tex, 0);
	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
		mango_error(true, WLR_ERROR, "shader_bg: %dx%d framebuffer incomplete",
					w, h);
		gl_free_target(t);
		gl_teardown(); // turn the shader off instead of retrying every frame
		return false;
	}
	*t.w = w;
	*t.h = h;
	return true;
}

// the shader gets its own egl context on its own gbm device, nothing is shared
// with scenefx (the output is a cpu copy anyway). borrowing scenefx's context
// meant a render pass on a gbm buffer per redraw, and the nvidia blob leaks
// ~8 MiB/s of vram on every such pass no matter what is drawn
static struct gbm_device *gbm;
static EGLDisplay egl_dpy = EGL_NO_DISPLAY;
static EGLContext egl_ctx = EGL_NO_CONTEXT;
static bool ctx_failed; // dont retry every frame

struct egl_saved {
	EGLDisplay dpy;
	EGLContext ctx;
	EGLSurface draw, read;
};

static bool ctx_es3; // the context is gles 3, the async readback needs it

// DRAGONFRUIT_SHADER_ASYNC=0 keeps the gles 2 context and the synchronous
// readback of the copy path, as it was before the async one
static bool async_wanted(void) {
	static int want = -1;
	if (want < 0) {
		const char *e = shader_env("DRAGONFRUIT_SHADER_ASYNC");
		want = e && *e ? *e != '0' : config.canvas_shader_async;
	}
	return want;
}

static bool ctx_create(void) {
	int fd = wlr_renderer_get_drm_fd(server.renderer);
	if (fd < 0 || !(gbm = gbm_create_device(fd))) {
		mango_error(true, WLR_ERROR,
					"shader_bg: no gbm device for the renderer");
		return false;
	}
	static const EGLint es3[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
	static const EGLint es2[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
	egl_dpy = eglGetPlatformDisplay(EGL_PLATFORM_GBM_KHR, gbm, NULL);
	if (egl_dpy == EGL_NO_DISPLAY || !eglInitialize(egl_dpy, NULL, NULL) ||
		!eglBindAPI(EGL_OPENGL_ES_API)) {
		mango_error(true, WLR_ERROR, "shader_bg: egl display failed (0x%x)",
					eglGetError());
		return false;
	}
	if (async_wanted())
		egl_ctx =
			eglCreateContext(egl_dpy, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, es3);
	ctx_es3 = egl_ctx != EGL_NO_CONTEXT;
	if (!ctx_es3)
		egl_ctx =
			eglCreateContext(egl_dpy, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, es2);
	if (egl_ctx == EGL_NO_CONTEXT) {
		mango_error(true, WLR_ERROR, "shader_bg: egl context failed (0x%x)",
					eglGetError());
		return false;
	}
	mango_error(true, WLR_INFO, "shader_bg: %s readback",
				ctx_es3 ? "async" : "synchronous");
	return true;
}

static void ctx_destroy(void) {
	if (egl_ctx != EGL_NO_CONTEXT)
		eglDestroyContext(egl_dpy, egl_ctx);
	if (egl_dpy != EGL_NO_DISPLAY)
		eglTerminate(egl_dpy);
	if (gbm)
		gbm_device_destroy(gbm);
	egl_ctx = EGL_NO_CONTEXT;
	egl_dpy = EGL_NO_DISPLAY;
	gbm = NULL;
}

// makes the private context current, ctx_end puts back whatever was current
static bool ctx_begin(struct egl_saved *sv) {
	sv->dpy = eglGetCurrentDisplay();
	sv->ctx = eglGetCurrentContext();
	sv->draw = eglGetCurrentSurface(EGL_DRAW);
	sv->read = eglGetCurrentSurface(EGL_READ);
	if (egl_ctx == EGL_NO_CONTEXT && !ctx_failed && !ctx_create()) {
		ctx_destroy();
		ctx_failed = true;
		return false;
	}
	return egl_ctx != EGL_NO_CONTEXT &&
		   eglMakeCurrent(egl_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, egl_ctx);
}

static void ctx_end(struct egl_saved *sv) {
	if (sv->dpy != EGL_NO_DISPLAY)
		eglMakeCurrent(sv->dpy, sv->draw, sv->read, sv->ctx);
	else
		eglMakeCurrent(egl_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
}

static bool ensure_buffer(Monitor *m, int32_t w, int32_t h) {
	if (m->bg_buf && m->bg_w == w && m->bg_h == h)
		return true;

	if (m->bg_buf) {
		wlr_buffer_drop(m->bg_buf);
		m->bg_buf = NULL;
	}

	// wlroots 0.20 has no way to ask for render formats so the format is
	// hardcoded modifier list cant be empty or the gbm allocator asserts len >
	// 0 and the whole compositor dies DRM_FORMAT_MOD_INVALID is how you say
	// implicit
	uint64_t mods[] = {DRM_FORMAT_MOD_INVALID};
	struct wlr_drm_format fmt = {
		.format = DRM_FORMAT_ARGB8888,
		.len = 1,
		.capacity = 0,
		.modifiers = mods,
	};

	m->bg_buf = wlr_allocator_create_buffer(server.allocator, w, h, &fmt);
	if (!m->bg_buf) {
		mango_error(true, WLR_ERROR,
					"shader_bg: could not allocate a %dx%d buffer", w, h);
		return false;
	}
	m->bg_w = w;
	m->bg_h = h;
	m->bg_dirty = true;
	return true;
}

static void release_buffer(Monitor *m) {
	if (m->bg_node) {
		wlr_scene_buffer_set_buffer(m->bg_node, NULL);
		wlr_scene_node_set_enabled(&m->bg_node->node, false);
	}
	if (m->bg_buf) {
		wlr_buffer_drop(m->bg_buf);
		m->bg_buf = NULL;
	}
	m->bg_w = m->bg_h = 0;
}

// caller binds the target fbo
static void draw(Monitor *m, int32_t w, int32_t h) {
	glViewport(0, 0, w, h);
	glDisable(GL_BLEND);
	glClearColor(0.f, 0.f, 0.f, 0.f);
	glClear(GL_COLOR_BUFFER_BIT);

	glUseProgram(program);
	if (loc_size >= 0)
		glUniform2f(loc_size, (GLfloat)w, (GLfloat)h);
	if (loc_camera >= 0)
		glUniform2f(loc_camera, (GLfloat)m->cam_x, (GLfloat)m->cam_y);
	if (loc_zoom >= 0)
		glUniform1f(loc_zoom, (GLfloat)(m->zoom > 0.0 ? m->zoom : 1.0));

	glBindBuffer(GL_ARRAY_BUFFER, vbo);
	glEnableVertexAttribArray((GLuint)loc_pos);
	glVertexAttribPointer((GLuint)loc_pos, 2, GL_FLOAT, GL_FALSE, 0, NULL);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glDisableVertexAttribArray((GLuint)loc_pos);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glUseProgram(0);
}

// returns m->bg_buf, still owned by the monitor
static struct wlr_buffer *render_direct(Monitor *m, int32_t w, int32_t h) {
	if (!server.allocator || !ensure_buffer(m, w, h))
		return NULL;
	// the pass makes the gl context current and binds this buffers fbo
	// all the gl below needs that including the deferred compile
	struct wlr_render_pass *pass =
		wlr_renderer_begin_buffer_pass(server.renderer, m->bg_buf, NULL);
	if (!pass)
		return NULL;
	gl_build_if_pending();
	if (gl_ready && program) {
		glBindFramebuffer(GL_FRAMEBUFFER, fx_renderer_get_buffer_fbo(
											  server.renderer, m->bg_buf));
		draw(m, w, h);
	}
	wlr_render_pass_submit(pass);
	return m->bg_buf;
}

// returns a new cpu buffer, caller drops it
static struct wlr_buffer *render_copy(Monitor *m, struct gl_target t, int32_t w,
									  int32_t h) {
	// all the gl below needs the context including the deferred compile
	struct egl_saved sv;
	if (!ctx_begin(&sv)) {
		pending_valid = false; // no context, no shader
		return NULL;
	}
	gl_build_if_pending();

	struct cpu_buffer *out = NULL;
	if (gl_ready && program && gl_ensure_target(t, w, h) &&
		(out = calloc(1, sizeof(*out))) &&
		(out->data = malloc((size_t)w * h * 4))) {
		glBindFramebuffer(GL_FRAMEBUFFER, *t.fbo);
		draw(m, w, h);
		// gl row 0 is the bottom, it was the first row of the direct path
		// buffer too so orientation matches what the shaders were written for
		glPixelStorei(GL_PACK_ALIGNMENT, 4);
		glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, out->data);
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		wlr_buffer_init(&out->base, &cpu_buffer_impl, w, h);
	} else if (out) {
		free(out);
		out = NULL;
	}
	if (!gl_ready || !program) {
		gl_free_target(t);
		gl_free_target(view_target);
	}
	ctx_end(&sv);
	return out ? &out->base : NULL;
}

// async readback of the screen background on the copy path. The shader is
// drawn and read into one of these pixel buffers without waiting, and shown
// once its fence has signalled, usually at the next frame. glReadPixels into
// client memory waited for the gpu and the pcie copy on every pan frame
#define RING_LEN 3
struct ring_slot {
	GLuint pbo;
	GLsync fence;			   // set while the readback is in flight
	int32_t w, h;			   // size of the pbo, or of the shown frame
	double cam_x, cam_y, zoom; // camera it was drawn at
};
struct shader_bg_ring {
	struct ring_slot slot[RING_LEN];
	int next;				// slot the next draw uses, the oldest one
	struct ring_slot shown; // camera and size of the frame on screen
};

static bool ring_busy(const Monitor *m) {
	for (int i = 0; m->bg_ring && i < RING_LEN; i++)
		if (m->bg_ring->slot[i].fence)
			return true;
	return false;
}

// needs the private context current
static void ring_free(Monitor *m) {
	struct shader_bg_ring *r = m->bg_ring;
	for (int i = 0; r && i < RING_LEN; i++) {
		if (r->slot[i].fence)
			glDeleteSync(r->slot[i].fence);
		if (r->slot[i].pbo)
			glDeleteBuffers(1, &r->slot[i].pbo);
	}
	free(r);
	m->bg_ring = NULL;
}

// the newest finished readback as a cpu buffer, NULL when none finished yet.
// older finished ones are only freed. needs the private context current
static struct wlr_buffer *ring_collect(struct shader_bg_ring *r) {
	int newest = -1;
	for (int k = 0; k < RING_LEN; k++) {
		struct ring_slot *s = &r->slot[(r->next + k) % RING_LEN];
		if (!s->fence)
			continue;
		GLenum st = glClientWaitSync(s->fence, 0, 0);
		if (st == GL_TIMEOUT_EXPIRED)
			break; // the ones after it were queued after it
		glDeleteSync(s->fence);
		s->fence = NULL;
		if (st == GL_WAIT_FAILED)
			mango_error(true, WLR_ERROR, "shader_bg: readback fence failed");
		else
			newest = (r->next + k) % RING_LEN;
	}
	if (newest < 0)
		return NULL;

	struct ring_slot *s = &r->slot[newest];
	size_t len = (size_t)s->w * s->h * 4;
	struct cpu_buffer *out = calloc(1, sizeof(*out));
	void *p = NULL;
	if (out && (out->data = malloc(len))) {
		glBindBuffer(GL_PIXEL_PACK_BUFFER, s->pbo);
		p = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, (GLsizeiptr)len,
							 GL_MAP_READ_BIT);
		if (p) {
			memcpy(out->data, p, len);
			glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
		}
		glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
	}
	if (!p) {
		if (out)
			free(out->data);
		free(out);
		return NULL;
	}
	wlr_buffer_init(&out->base, &cpu_buffer_impl, s->w, s->h);
	r->shown = *s;
	r->shown.pbo = 0;
	r->shown.fence = NULL;
	return &out->base;
}

// draws the screen background and starts its readback into the next slot.
// false when that slot is still in flight. needs the private context current
static bool ring_submit(Monitor *m, struct shader_bg_ring *r, int32_t w,
						int32_t h) {
	struct ring_slot *s = &r->slot[r->next];
	if (s->fence || !gl_ensure_target(mon_target(m), w, h))
		return false;
	if (!s->pbo)
		glGenBuffers(1, &s->pbo);
	glBindBuffer(GL_PIXEL_PACK_BUFFER, s->pbo);
	if (s->w != w || s->h != h) {
		glBufferData(GL_PIXEL_PACK_BUFFER, (GLsizeiptr)w * h * 4, NULL,
					 GL_STREAM_READ);
		s->w = w;
		s->h = h;
	}
	glBindFramebuffer(GL_FRAMEBUFFER, m->bg_fbo);
	draw(m, w, h);
	glPixelStorei(GL_PACK_ALIGNMENT, 4);
	// same rows as the synchronous path, with a pack buffer bound the last
	// argument is an offset into it
	glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	s->fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
	glFlush(); // start the copy now, not at the first fence check
	s->cam_x = m->cam_x;
	s->cam_y = m->cam_y;
	s->zoom = m->zoom;
	r->next = (r->next + 1) % RING_LEN;
	return s->fence != NULL;
}

static bool ensure_node(Monitor *m) {
	if (m->bg_node)
		return true;
	m->bg_node = wlr_scene_buffer_create(&server.scene->tree, NULL);
	if (!m->bg_node)
		return false;
	// goes above the wallpaper layer and below the rest
	// these shaders are see through so they have to draw over the wallpaper
	// under LyrBg swaybg would just cover it
	// use the wrapper not layers[LyrBg] because place_above needs a sibling
	// since mango fa9a0877
	wlr_scene_node_place_above(&m->bg_node->node,
							   &server.layers_wrap[LyrBg]->node);
	return true;
}

// places the shown async frame for the current camera. A frame drawn at an
// older camera moves by the camera change in whole pixels, so it stays lined
// up with the windows. The part that would leave the monitor is cropped so it
// never shows on a neighbour. The strip it uncovers at the leading edge has
// no shader for that frame.
static void ring_place(Monitor *m, const struct ring_slot *f, int32_t w,
					   int32_t h) {
	int dx = 0, dy = 0;
	if (f->w == w && f->h == h && f->zoom == m->zoom) {
		dx = (int)lround((f->cam_x - m->cam_x) * m->zoom);
		dy = (int)lround((f->cam_y - m->cam_y) * m->zoom);
		if (abs(dx) >= w || abs(dy) >= h)
			dx = dy = 0; // a jump this big shows the old frame unmoved once
	}
	int x0 = dx < 0 ? -dx : 0, y0 = dy < 0 ? -dy : 0;
	int cw = w - abs(dx), ch = h - abs(dy);
	if (dx || dy)
		wlr_scene_buffer_set_source_box(m->bg_node,
										&(struct wlr_fbox){x0, y0, cw, ch});
	else
		wlr_scene_buffer_set_source_box(m->bg_node, NULL);
	wlr_scene_buffer_set_dest_size(m->bg_node, cw, ch);
	wlr_scene_node_set_position(&m->bg_node->node, m->m.x + x0 + dx,
								m->m.y + y0 + dy);
}

// the copy path with async readback. Returns -1 when the context has no
// gles 3, then the synchronous path runs instead
static int update_async(Monitor *m, int32_t w, int32_t h, bool need) {
	struct egl_saved sv;
	if (!ctx_begin(&sv)) {
		pending_valid = false; // no context, no shader
		release_buffer(m);
		m->bg_dirty = false;
		return false;
	}
	if (!ctx_es3) {
		ctx_end(&sv);
		return -1;
	}
	gl_build_if_pending();
	if (!gl_ready || !program) {
		// shader got disabled or failed so drop the old frame
		ring_free(m);
		gl_free_target(mon_target(m));
		gl_free_target(view_target);
		ctx_end(&sv);
		release_buffer(m);
		m->bg_dirty = false;
		return false;
	}
	if (!m->bg_ring)
		m->bg_ring = calloc(1, sizeof(*m->bg_ring));
	struct shader_bg_ring *r = m->bg_ring;
	struct wlr_buffer *out = r ? ring_collect(r) : NULL;
	bool submitted = r && need && ring_submit(m, r, w, h);
	bool busy = ring_busy(m);
	ctx_end(&sv);

	if (out) {
		if (ensure_node(m)) {
			wlr_scene_buffer_set_buffer_with_damage(m->bg_node, out, NULL);
			wlr_scene_node_set_enabled(&m->bg_node->node, true);
		}
		wlr_buffer_drop(out); // the scene holds its own lock
	}
	if (r && m->bg_node && m->bg_node->buffer && r->shown.w > 0)
		ring_place(m, &r->shown, w, h);
	if (submitted) {
		m->bg_cam_x = m->cam_x;
		m->bg_cam_y = m->cam_y;
		m->bg_zoom = m->zoom;
		m->bg_dirty = false;
	}
	// a readback in flight or a draw that found no free slot needs another
	// frame. Nothing in flight and nothing to draw asks for none, so an idle
	// canvas stays at zero frames
	if (busy || (need && !submitted))
		wlr_output_schedule_frame(m->wlr_output);
	return out != NULL;
}

struct wlr_buffer *shader_bg_render_view(Monitor *m, int32_t w, int32_t h,
										 double cam_x, double cam_y,
										 double zoom) {
	if (!m || !server.renderer || w <= 0 || h <= 0 ||
		!(pending_valid || (gl_ready && program)))
		return NULL;
	double sx = m->cam_x, sy = m->cam_y, sz = m->zoom;
	m->cam_x = cam_x, m->cam_y = cam_y, m->zoom = zoom;
	struct wlr_buffer *out = NULL;
	if (use_copy()) {
		// a target of its own, the monitor's one keeps the screen size
		out = render_copy(m, view_target, w, h);
	} else {
		// a buffer of its own the monitors one stays on screen
		struct wlr_buffer *live = m->bg_buf;
		int32_t lw = m->bg_w, lh = m->bg_h;
		m->bg_buf = NULL;
		bool drew = render_direct(m, w, h) != NULL;
		out = m->bg_buf;
		if (!drew && out) {
			wlr_buffer_drop(out);
			out = NULL;
		}
		m->bg_buf = live, m->bg_w = lw, m->bg_h = lh;
	}
	m->cam_x = sx, m->cam_y = sy, m->zoom = sz;
	if (out && !(gl_ready && program)) {
		wlr_buffer_drop(out);
		out = NULL;
	}
	return out;
}

bool shader_bg_direct(void) { return !use_copy(); }

bool shader_bg_draw_in_pass(Monitor *m, struct wlr_buffer *buffer, int32_t w,
							int32_t h, double cam_x, double cam_y,
							double zoom) {
	if (!m || !buffer || use_copy() || !shader_bg_active())
		return false;
	// the pass made the context current and bound this buffer's fbo
	gl_build_if_pending();
	GLuint fbo = fx_renderer_get_buffer_fbo(server.renderer, buffer);
	if (!gl_ready || !program || !fbo)
		return false;
	double sx = m->cam_x, sy = m->cam_y, sz = m->zoom;
	m->cam_x = cam_x, m->cam_y = cam_y, m->zoom = zoom;
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	draw(m, w, h);
	// w x h can be a corner of the buffer, the rest of the pass needs all of it
	glViewport(0, 0, buffer->width, buffer->height);
	m->cam_x = sx, m->cam_y = sy, m->zoom = sz;
	return true;
}

static bool shader_bg_update_at(Monitor *m);

// draws at the camera canvas_bg_camera gives, the live one unless the
// background is still gliding after a tag switch
bool shader_bg_update(Monitor *m) {
	if (!m || !m->wlr_output || !server.renderer)
		return false;
	double x, y, z, sx = m->cam_x, sy = m->cam_y, sz = m->zoom;
	bool glide = canvas_bg_camera(m, &x, &y, &z);
	m->cam_x = x, m->cam_y = y, m->zoom = z;
	bool drew = shader_bg_update_at(m);
	m->cam_x = sx, m->cam_y = sy, m->zoom = sz;
	if (glide)
		wlr_output_schedule_frame(m->wlr_output);
	return drew;
}

static bool shader_bg_update_at(Monitor *m) {

	// no shader and none pending means nothing to draw so no buffer and no pass
	// it used to allocate a full buffer anyway and run an empty pass every
	// frame after the first pan
	if (!pending_valid && !(gl_ready && program)) {
		if (m->bg_node && m->bg_node->buffer)
			release_buffer(m);
		m->bg_dirty = false;
		return false;
	}

	int32_t w = m->m.width, h = m->m.height;
	if (w <= 0 || h <= 0)
		return false;

	bool cam_moved = m->bg_cam_x != m->cam_x || m->bg_cam_y != m->cam_y ||
					 m->bg_zoom != m->zoom;
	bool need = m->bg_dirty || cam_moved || m->bg_w != w || m->bg_h != h ||
				pending_valid;
	bool copy = use_copy();
	if (copy && async_wanted() && (need || ring_busy(m)) &&
		!(egl_ctx != EGL_NO_CONTEXT && !ctx_es3)) {
		int r = update_async(m, w, h, need);
		if (r >= 0)
			return r;
	}
	if (!need)
		return false;

	struct wlr_buffer *out =
		copy ? render_copy(m, mon_target(m), w, h) : render_direct(m, w, h);

	if (!gl_ready || !program) {
		// shader got disabled or failed so drop the old frame
		if (out && copy)
			wlr_buffer_drop(out);
		release_buffer(m);
		m->bg_dirty = false;
		return false;
	}
	if (!out)
		return false;

	if (!ensure_node(m)) {
		if (copy)
			wlr_buffer_drop(out);
		return false;
	}

	wlr_scene_buffer_set_buffer_with_damage(m->bg_node, out, NULL);
	if (copy)
		wlr_buffer_drop(out); // the scene holds its own lock
	wlr_scene_buffer_set_dest_size(m->bg_node, w, h);
	wlr_scene_node_set_position(&m->bg_node->node, m->m.x, m->m.y);
	wlr_scene_node_set_enabled(&m->bg_node->node, true);

	m->bg_cam_x = m->cam_x;
	m->bg_cam_y = m->cam_y;
	m->bg_zoom = m->zoom;
	m->bg_dirty = false;
	return true;
}

void shader_bg_finish_monitor(Monitor *m) {
	if (!m)
		return;
	if (m->bg_node) {
		wlr_scene_node_destroy(&m->bg_node->node);
		m->bg_node = NULL;
	}
	if (m->bg_buf) {
		wlr_buffer_drop(m->bg_buf);
		m->bg_buf = NULL;
	}
	struct egl_saved sv;
	if ((m->bg_fbo || m->bg_ring) && egl_ctx != EGL_NO_CONTEXT &&
		ctx_begin(&sv)) {
		ring_free(m);
		gl_free_target(mon_target(m));
		ctx_end(&sv);
	}
	free(m->bg_ring); // only left when the context could not be made current
	m->bg_ring = NULL;
	m->bg_w = m->bg_h = 0;
}

void shader_bg_finish(void) {
	struct egl_saved sv;
	if (egl_ctx == EGL_NO_CONTEXT)
		gl_teardown(); // direct path, as before
	else if (ctx_begin(&sv)) {
		gl_free_target(view_target);
		gl_teardown();
		ctx_end(&sv);
	}
	ctx_destroy();
	free(pending_src);
	pending_src = NULL;
	pending_valid = false;
}
