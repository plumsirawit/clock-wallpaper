// clock-wallpaper: Fraumünster clock as a live wlr-layer-shell background.
#define _GNU_SOURCE
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <errno.h>
#include <libgen.h>
#include <math.h>
#include <poll.h>
#include <png.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wayland-egl.h>
#include "fractional-scale-v1.h"
#include "viewporter.h"
#include "wlr-layer-shell-unstable-v1.h"

#define DEG (M_PI / 180)
#define die(...) do { fprintf(stderr, "clock-wallpaper: " __VA_ARGS__); fputc('\n', stderr); exit(1); } while (0)

// ---- scene settings (override on the command line) ----
static double lat = 47.3697, lon = 8.5414;  // Fraumünster, Zürich
static double heading = 272;                // compass direction the camera faces
static double zoom = 1.0, spot_gain = 1.0;
static const double PITCH = 30 * DEG, FOCAL = 1500, TOP = 45;  // sky camera; photo px of extra sky on top
static const double DIAL[9] = {62.090705, -21.93735, 985.564355, -9.725201, 34.655071, 711.29982, -0.007688, -0.023328, 1};

// ---- astronomy (low-precision almanac formulae; well under a degree) ----
typedef struct { double x, y, z; } V3;
static double wrap(double d) { return d - 360 * floor(d / 360); }
static double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static double sstep(double a, double b, double x) { x = fmin(fmax((x - a) / (b - a), 0), 1); return x * x * (3 - 2 * x); }

static void sun_eq(double d, double *ra, double *dec) {
    double g = wrap(357.529 + .98560028 * d) * DEG, q = 280.459 + .98564736 * d;
    double l = (q + 1.915 * sin(g) + .020 * sin(2 * g)) * DEG, e = 23.439 * DEG;
    *ra = atan2(cos(e) * sin(l), cos(l)); *dec = asin(sin(e) * sin(l));
}
static void moon_eq(double d, double *ra, double *dec) {
    double L = 218.316 + 13.176396 * d, M = (134.963 + 13.064993 * d) * DEG, F = (93.272 + 13.229350 * d) * DEG;
    double D = (297.850 + 12.190749 * d) * DEG, Ms = (357.529 + .98560028 * d) * DEG, e = 23.439 * DEG;
    double l = (L + 6.289 * sin(M) + 1.274 * sin(2 * D - M) + .658 * sin(2 * D) - .186 * sin(Ms)) * DEG;
    double b = (5.128 * sin(F) + .281 * sin(M + F) + .278 * sin(M - F)) * DEG;
    *ra = atan2(sin(l) * cos(e) - tan(b) * sin(e), cos(l)); *dec = asin(sin(b) * cos(e) + cos(b) * sin(e) * sin(l));
}
// "wall frame": x = image right, y = up, z = out of the tower towards the viewer
static V3 enu_to_wall(double e, double n, double u) {
    double a = heading * DEG;
    return (V3){e * cos(a) - n * sin(a), u, -(e * sin(a) + n * cos(a))};
}
static V3 eq_to_wall(double ra, double dec, double lst) {
    double h = lst - ra, p = lat * DEG;
    return enu_to_wall(-cos(dec) * sin(h), sin(dec) * cos(p) - cos(dec) * cos(h) * sin(p),
                       sin(dec) * sin(p) + cos(dec) * cos(h) * cos(p));
}

// ---- atmosphere: single scattering + approximate multiple scattering, ozone ----
#define LW 80
#define LH 56
static const double BOX[4] = {-300, -400, 2648, 1752};
static const double BR[3] = {5.8e-6, 13.5e-6, 33.1e-6}, BO[3] = {.65e-6, 1.88e-6, .085e-6}, BM = 3e-6;
static const double RE = 6360e3, RA = 6430e3;
static float lut[LH][LW][3];
static double sky_avg[3];

static double ray_top(double r, double mu) { return -r * mu + sqrt(r * r * (mu * mu - 1) + RA * RA); }
static void density(double h, double o[3]) {
    o[0] = exp(-h / 8000); o[1] = exp(-h / 1200); o[2] = fmax(0, 1 - fabs(h - 25e3) / 15e3);
}
static void trans(double r, double mu, double t[3]) {  // transmittance to space, soft at the earth's limb
    double lim = -sqrt(fmax(0, 1 - RE * RE / (r * r))), vis = sstep(lim - .012, lim + .012, mu);
    if (vis <= 0) { t[0] = t[1] = t[2] = 0; return; }
    double L = ray_top(r, mu), s[3] = {0}, o[3]; const int N = mu < .15 ? 28 : 10;
    for (int i = 0; i < N; i++) {      // grazing rays are densest mid-way, so sample those evenly
        double a = (double)i / N, b = (i + 1.) / N, x = (a * a + b * b) / 2 * L, dx = (b * b - a * a) * L;
        if (mu < .15) x = (i + .5) / N * L, dx = L / N;
        density(fmax(0, sqrt(r * r + x * x + 2 * r * x * mu) - RE), o);
        for (int k = 0; k < 3; k++) s[k] += o[k] * dx;
    }
    for (int k = 0; k < 3; k++) t[k] = vis * exp(-(BR[k] * s[0] + 1.1 * BM * s[1] + BO[k] * s[2]));
}
static void sky_lut(V3 sun) {
    double sum[3] = {0};
    for (int j = 0; j < LH; j++) for (int i = 0; i < LW; i++) {
        double cx = (BOX[0] + (i + .5) / LW * BOX[2] - 1024) / FOCAL, cy = (576 - BOX[1] - (j + .5) / LH * BOX[3]) / FOCAL;
        V3 d = {cx, cy * cos(PITCH) + sin(PITCH), -(cos(PITCH) - cy * sin(PITCH))};
        double l = sqrt(dot(d, d)); d.x /= l; d.y = fmax(d.y / l, .02); d.z /= l;
        double c = dot(d, sun), g = .76, pr = 3 / (16 * M_PI) * (1 + c * c);
        double pm = (1 - g * g) / (4 * M_PI * pow(1 + g * g - 2 * g * c, 1.5)), od[3] = {0}, out[3] = {0}, o[3], t[3];
        double r0 = RE + 500, L = ray_top(r0, d.y); const int N = 18;
        for (int s = 0; s < N; s++) {
            double a = (double)s / N, b = (s + 1.) / N, x = (a * a + b * b) / 2 * L, dx = (b * b - a * a) * L;
            double r = sqrt(r0 * r0 + x * x + 2 * r0 * x * d.y);
            density(r - RE, o); for (int k = 0; k < 3; k++) od[k] += o[k] * dx * .5;
            trans(r, (r0 * sun.y + x * c) / r, t);
            for (int k = 0; k < 3; k++) {
                double T = exp(-(BR[k] * od[0] + 1.1 * BM * od[1] + BO[k] * od[2]));
                out[k] += T * t[k] * dx * (BR[k] * o[0] * (pr + .035) + BM * o[1] * (pm + .03));
            }
            for (int k = 0; k < 3; k++) od[k] += o[k] * dx * .5;
        }
        for (int k = 0; k < 3; k++) { lut[j][i][k] = 20 * out[k]; sum[k] += lut[j][i][k]; }
    }
    for (int k = 0; k < 3; k++) sky_avg[k] = sum[k] / (LW * LH);
}

// ---- GL ----
static EGLDisplay dpy; static EGLContext ctx; static EGLConfig cfg;
static GLuint prog, sky_tex; static char dir[4096];
static int U(const char *n) { return glGetUniformLocation(prog, n); }

static GLuint texture(int unit, const char *file, int wrap_mode) {
    char p[4200]; snprintf(p, sizeof p, "%s/assets/%s", dir, file);
    png_image im = {.version = PNG_IMAGE_VERSION};
    if (!png_image_begin_read_from_file(&im, p)) die("%s: %s", p, im.message);
    int grey = !(im.format & PNG_FORMAT_FLAG_COLOR); im.format = grey ? PNG_FORMAT_GRAY : PNG_FORMAT_RGBA;
    void *b = malloc(PNG_IMAGE_SIZE(im)); if (!b || !png_image_finish_read(&im, NULL, b, 0, NULL)) die("%s: %s", p, im.message);
    GLuint t; glGenTextures(1, &t); glActiveTexture(GL_TEXTURE0 + unit); glBindTexture(GL_TEXTURE_2D, t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, grey ? GL_R8 : GL_RGBA8, im.width, im.height, 0, grey ? GL_RED : GL_RGBA, GL_UNSIGNED_BYTE, b);
    free(b); glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap_mode); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap_mode);
    return t;
}
static GLuint shader(GLenum type, const char *src) {
    GLuint s = glCreateShader(type); glShaderSource(s, 1, &src, NULL); glCompileShader(s);
    GLint ok; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char l[4096]; glGetShaderInfoLog(s, sizeof l, NULL, l); die("shader: %s", l); }
    return s;
}
static void gl_init(void) {
    char p[4200]; snprintf(p, sizeof p, "%s/src/scene.frag", dir);
    FILE *f = fopen(p, "r"); if (!f) die("cannot open %s", p);
    static char src[65536]; src[fread(src, 1, sizeof src - 1, f)] = 0; fclose(f);
    prog = glCreateProgram();
    glAttachShader(prog, shader(GL_VERTEX_SHADER, "#version 320 es\nvoid main(){vec2 p=vec2(gl_VertexID==1?3:-1,gl_VertexID==2?3:-1);gl_Position=vec4(p,0,1);}"));
    glAttachShader(prog, shader(GL_FRAGMENT_SHADER, src)); glLinkProgram(prog);
    GLint ok; glGetProgramiv(prog, GL_LINK_STATUS, &ok); if (!ok) die("shader link failed");
    glUseProgram(prog); GLuint vao; glGenVertexArrays(1, &vao); glBindVertexArray(vao);
    const char *n[] = {"tTower", "tMat", "tCloud", "tMinute", "tHour", "tSky", "tDial", "tNum"};
    const char *file[] = {"tower.png", "material.png", "clouds.png", "minute.png", "hour.png", NULL, "dial.png", "numerals.png"};
    for (int i = 0; i < 8; i++) glUniform1i(U(n[i]), i);
    for (int i = 0; i < 8; i++) if (file[i]) texture(i, file[i], i == 2 ? GL_MIRRORED_REPEAT : GL_CLAMP_TO_EDGE);
    glGenTextures(1, &sky_tex); glActiveTexture(GL_TEXTURE5); glBindTexture(GL_TEXTURE_2D, sky_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    double *m = (double *)DIAL, a = m[0], b = m[1], c = m[2], d = m[3], e = m[4], g = m[5], h = m[6], i = m[7], k = m[8];
    float inv[9] = {e*k-g*i, c*i-b*k, b*g-c*e, g*h-d*k, a*k-c*h, c*d-a*g, d*i-e*h, b*h-a*i, a*e-b*d};
    glUniformMatrix3fv(U("uDial"), 1, GL_TRUE, inv);
    glUniform4f(U("uSkyBox"), BOX[0], BOX[1], BOX[2], BOX[3]);
    glUniform1f(U("uPitch"), PITCH); glUniform1f(U("uFocal"), FOCAL);
}
static void u3(const char *n, double x, double y, double z) { glUniform3f(U(n), x, y, z); }

static void draw(int w, int h, struct timespec now) {
    double unix_t = now.tv_sec + now.tv_nsec * 1e-9, d = unix_t / 86400 + 2440587.5 - 2451545.0;
    double lst = wrap(280.46061837 + 360.98564736629 * d + lon) * DEG, ra, dec;
    sun_eq(d, &ra, &dec); V3 sun = eq_to_wall(ra, dec, lst); moon_eq(d, &ra, &dec); V3 moon = eq_to_wall(ra, dec, lst);
    double alt = asin(sun.y) / DEG;
    static double last = -1e9;
    if (fabs(unix_t - last) >= 10) {           // the sun moves 0.04 deg in 10 s
        last = unix_t; sky_lut(sun); glActiveTexture(GL_TEXTURE5);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB16F, LW, LH, 0, GL_RGB, GL_FLOAT, lut);
    }
    // eye-like adaptation: compress ~1e6:1 of real luminance into something displayable
    double Y = .25 * sky_avg[0] + .6 * sky_avg[1] + .15 * sky_avg[2] + 1e-9, day = pow(fmin(Y / .55, 3), .38);
    double expo = .30 * day / Y, night = sstep(-3, -13, alt), T[3], Tc[3];
    trans(RE + 500, sun.y, T); trans(RE + 9000, sun.y, Tc);
    double direct = sstep(-1, 5, alt) * day;
    double hue[3]; for (int k = 0; k < 3; k++) hue[k] = 1 + .45 * (sky_avg[k] / Y / (double[]){.62, 1.05, 1.75}[k] - 1);
    glUniform2f(U("uRes"), w, h);
    double s = fmax(w / 2048., h / 1152.) * zoom, vis_w = w / s;
    double ox = 1024 - vis_w / 2, oy = -TOP;
    if (zoom > 1) ox = 985 - vis_w / 2, oy = fmax(-TOP, fmin(712 - .55 * h / s, 1152 - h / s));  // frame the dial
    glUniform2f(U("uOrigin"), ox, oy); glUniform1f(U("uScale"), s);
    glUniform1f(U("uDrift"), fmod(unix_t, 86400 * 4)); glUniform1f(U("uExpo"), expo); glUniform1f(U("uNight"), night);
    glUniform1f(U("uBlue"), sstep(-1, -5, alt) * sstep(-15, -7, alt));
    glUniform1f(U("uStars"), sstep(-7, -14, alt)); glUniform1f(U("uSpot"), spot_gain * sstep(1.5, -6, alt));
    double phase = (1 - dot(sun, moon)) / 2; glUniform1f(U("uMoonLit"), phase * sstep(-.03, .1, moon.y) * night);
    u3("uSun", sun.x, sun.y, sun.z); u3("uMoon", moon.x, moon.y, moon.z);
    u3("uAmb", hue[0] * day, hue[1] * day, hue[2] * day);
    u3("uSunCol", 2.6 * T[0] * direct, 2.45 * T[1] * direct, 2.2 * T[2] * direct);
    u3("uSunDisc", 1.6 * T[0] * day, 1.6 * T[1] * day, 1.6 * T[2] * day);
    double cs = .80 * pow(day, .75);
    u3("uCloudSun", cs * Tc[0], cs * Tc[1], cs * Tc[2]);
    u3("uCloudAmb", .55 * expo * sky_avg[0], .5 * expo * sky_avg[1], .42 * expo * sky_avg[2]);
    // wall -> equatorial: rows are the equatorial axes seen in the wall frame
    V3 e[3] = {eq_to_wall(0, 0, lst), eq_to_wall(M_PI / 2, 0, lst), eq_to_wall(0, M_PI / 2, lst)};
    glUniformMatrix3fv(U("uEq"), 1, GL_TRUE, (float[]){e[0].x, e[0].y, e[0].z, e[1].x, e[1].y, e[1].z, e[2].x, e[2].y, e[2].z});
    struct tm tm; localtime_r(&now.tv_sec, &tm); double min = tm.tm_min + (tm.tm_sec + now.tv_nsec * 1e-9) / 60;
    glUniform2f(U("uAng"), min * 6 * DEG, (tm.tm_hour % 12 + min / 60) * 30 * DEG);
    glViewport(0, 0, w, h); glDrawArrays(GL_TRIANGLES, 0, 3);
}
static void egl_init(EGLenum platform, void *native, EGLint surf) {
    dpy = eglGetPlatformDisplay(platform, native, NULL); if (!eglInitialize(dpy, NULL, NULL)) die("EGL init failed");
    eglBindAPI(EGL_OPENGL_ES_API); EGLint n;
    EGLint a[] = {EGL_SURFACE_TYPE, surf, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 0, EGL_NONE};
    if (!eglChooseConfig(dpy, a, &cfg, 1, &n) || !n) die("no EGL config");
    ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, (EGLint[]){EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE});
    if (!ctx) die("no GLES 3.2 context");
}

// ---- wayland ----
struct out { struct wl_output *wo; uint32_t name; struct wl_surface *sf; struct zwlr_layer_surface_v1 *ls; struct wp_viewport *vp;
    struct wp_fractional_scale_v1 *fs; struct wl_egl_window *win; EGLSurface es; struct wl_callback *cb; int w, h, scale120; bool ready; struct out *next; };
static struct out *outs; static struct wl_display *wd; static struct wl_compositor *comp; static struct zwlr_layer_shell_v1 *shell;
static struct wp_viewporter *vper; static struct wp_fractional_scale_manager_v1 *fsm; static volatile sig_atomic_t quit;

static void render(struct out *o);
static void on_frame(void *p, struct wl_callback *cb, uint32_t t) { struct out *o = p; (void)t; wl_callback_destroy(cb); o->cb = NULL; }
static const struct wl_callback_listener frame_l = {on_frame};
static void render(struct out *o) {
    if (!o->ready || o->cb) return;           // hidden outputs get no frame callback, so we idle
    int w = (o->w * o->scale120 + 60) / 120, h = (o->h * o->scale120 + 60) / 120;
    if (!o->win) { o->win = wl_egl_window_create(o->sf, w, h); o->es = eglCreatePlatformWindowSurface(dpy, cfg, o->win, NULL); if (!o->es) die("EGL surface failed"); }
    else wl_egl_window_resize(o->win, w, h, 0, 0);
    eglMakeCurrent(dpy, o->es, o->es, ctx); eglSwapInterval(dpy, 0);
    if (!prog) gl_init();
    wp_viewport_set_destination(o->vp, o->w, o->h);
    struct timespec now; clock_gettime(CLOCK_REALTIME, &now); draw(w, h, now);
    o->cb = wl_surface_frame(o->sf); wl_callback_add_listener(o->cb, &frame_l, o); eglSwapBuffers(dpy, o->es);
}
static void drop(struct out *o) {
    for (struct out **p = &outs; *p; p = &(*p)->next) if (*p == o) { *p = o->next; break; }
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx);
    if (o->cb) wl_callback_destroy(o->cb);
    if (o->es) eglDestroySurface(dpy, o->es);
    if (o->win) wl_egl_window_destroy(o->win);
    if (o->fs) wp_fractional_scale_v1_destroy(o->fs);
    wp_viewport_destroy(o->vp); zwlr_layer_surface_v1_destroy(o->ls); wl_surface_destroy(o->sf); wl_output_destroy(o->wo); free(o);
}
static void ls_conf(void *p, struct zwlr_layer_surface_v1 *ls, uint32_t serial, uint32_t w, uint32_t h) {
    struct out *o = p; zwlr_layer_surface_v1_ack_configure(ls, serial); o->w = w; o->h = h; o->ready = w && h; render(o); }
static void ls_closed(void *p, struct zwlr_layer_surface_v1 *ls) { (void)ls; drop(p); }
static const struct zwlr_layer_surface_v1_listener ls_l = {ls_conf, ls_closed};
static void fs_scale(void *p, struct wp_fractional_scale_v1 *f, uint32_t s) { (void)f; ((struct out *)p)->scale120 = s; }
static const struct wp_fractional_scale_v1_listener fs_l = {fs_scale};

static void add_output(struct out *o) {
    o->sf = wl_compositor_create_surface(comp); o->vp = wp_viewporter_get_viewport(vper, o->sf);
    if (fsm) { o->fs = wp_fractional_scale_manager_v1_get_fractional_scale(fsm, o->sf); wp_fractional_scale_v1_add_listener(o->fs, &fs_l, o); }
    struct wl_region *r = wl_compositor_create_region(comp); wl_surface_set_input_region(o->sf, r); wl_region_destroy(r);
    o->ls = zwlr_layer_shell_v1_get_layer_surface(shell, o->sf, o->wo, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND, "clock-wallpaper");
    zwlr_layer_surface_v1_set_anchor(o->ls, 15); zwlr_layer_surface_v1_set_exclusive_zone(o->ls, -1);
    zwlr_layer_surface_v1_add_listener(o->ls, &ls_l, o); wl_surface_commit(o->sf);
}
static void reg_add(void *p, struct wl_registry *r, uint32_t name, const char *i, uint32_t v) {
    (void)p;
    if (!strcmp(i, wl_compositor_interface.name)) comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(i, zwlr_layer_shell_v1_interface.name)) shell = wl_registry_bind(r, name, &zwlr_layer_shell_v1_interface, 1);
    else if (!strcmp(i, wp_viewporter_interface.name)) vper = wl_registry_bind(r, name, &wp_viewporter_interface, 1);
    else if (!strcmp(i, wp_fractional_scale_manager_v1_interface.name)) fsm = wl_registry_bind(r, name, &wp_fractional_scale_manager_v1_interface, 1);
    else if (!strcmp(i, wl_output_interface.name)) {
        struct out *o = calloc(1, sizeof *o); o->wo = wl_registry_bind(r, name, &wl_output_interface, v < 3 ? v : 3);
        o->name = name; o->scale120 = 120; o->next = outs; outs = o;
        if (dpy) add_output(o);               // hot-plugged monitor
    }
}
static void reg_del(void *p, struct wl_registry *r, uint32_t name) { (void)p; (void)r; for (struct out *o = outs; o; o = o->next) if (o->name == name) { drop(o); return; } }
static const struct wl_registry_listener reg_l = {reg_add, reg_del};
static void on_sig(int s) { (void)s; quit = 1; }

static int offline(const char *path, const char *at, int w, int h) {
    struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts);
    if (at) { struct tm tm = {0}; char *e = strptime(at, "%Y-%m-%dT%H:%M", &tm); if (!e) die("--at wants YYYY-MM-DDTHH:MM[:SS]");
        if (*e == ':') tm.tm_sec = atoi(e + 1);
        tm.tm_isdst = -1; ts = (struct timespec){mktime(&tm), 0}; }
    egl_init(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, EGL_PBUFFER_BIT);
    if (!eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) die("cannot make context current");
    gl_init(); GLuint fb, rb; glGenFramebuffers(1, &fb); glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glGenRenderbuffers(1, &rb); glBindRenderbuffer(GL_RENDERBUFFER, rb); glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    draw(w, h, ts); GLenum err = glGetError(); if (err) die("GL error 0x%x", err);
    unsigned char *b = malloc((size_t)w * h * 4); glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, b);
    png_image im = {.version = PNG_IMAGE_VERSION, .width = w, .height = h, .format = PNG_FORMAT_RGBA, .flags = PNG_IMAGE_FLAG_FAST};
    if (!png_image_write_to_file(&im, path, 0, b, -w * 4, NULL)) die("%s: %s", path, im.message);
    free(b); return 0;
}

int main(int argc, char **argv) {
    char exe[4096]; ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1); if (n < 0) die("readlink"); exe[n] = 0;
    snprintf(dir, sizeof dir, "%s", dirname(exe));
    const char *png = NULL, *at = NULL; int w = 2880, h = 1800;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!v) goto usage;
        if (!strcmp(a, "--render")) png = v; else if (!strcmp(a, "--at")) at = v;
        else if (!strcmp(a, "--size")) { if (sscanf(v, "%dx%d", &w, &h) != 2) goto usage; }
        else if (!strcmp(a, "--lat")) lat = atof(v); else if (!strcmp(a, "--lon")) lon = atof(v);
        else if (!strcmp(a, "--heading")) heading = atof(v); else if (!strcmp(a, "--zoom")) zoom = fmax(1, atof(v));
        else if (!strcmp(a, "--spotlight")) spot_gain = atof(v); else goto usage;
        i++; continue;
    usage:
        fprintf(stderr, "usage: clock-wallpaper [--zoom 1.0] [--spotlight 1.0] [--lat DEG] [--lon DEG] [--heading DEG]\n"
                        "       clock-wallpaper --render out.png [--at 2026-06-21T18:30] [--size 2880x1800]\n"); return 2;
    }
    if (png) return offline(png, at, w, h);
    if (!(wd = wl_display_connect(NULL))) die("no Wayland display");
    struct wl_registry *reg = wl_display_get_registry(wd); wl_registry_add_listener(reg, &reg_l, NULL); wl_display_roundtrip(wd);
    if (!comp || !shell || !vper) die("compositor lacks wlr-layer-shell or viewporter");
    egl_init(EGL_PLATFORM_WAYLAND_KHR, wd, EGL_WINDOW_BIT);
    for (struct out *o = outs; o; o = o->next) add_output(o);
    struct sigaction sa = {.sa_handler = on_sig}; sigaction(SIGINT, &sa, NULL); sigaction(SIGTERM, &sa, NULL);
    int tfd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
    timerfd_settime(tfd, 0, &(struct itimerspec){{1, 0}, {1, 0}}, NULL);
    while (!quit) {
        while (wl_display_prepare_read(wd)) wl_display_dispatch_pending(wd);
        wl_display_flush(wd);
        struct pollfd f[2] = {{wl_display_get_fd(wd), POLLIN, 0}, {tfd, POLLIN, 0}};
        if (poll(f, 2, -1) < 0) { wl_display_cancel_read(wd); if (errno == EINTR) continue; break; }
        if (f[0].revents) { if (wl_display_read_events(wd) < 0) break; } else wl_display_cancel_read(wd);
        if (wl_display_dispatch_pending(wd) < 0) break;
        uint64_t x; if (read(tfd, &x, 8) == 8) for (struct out *o = outs; o; o = o->next) render(o);
    }
    return 0;
}
