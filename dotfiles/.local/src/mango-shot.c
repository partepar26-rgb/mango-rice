/*
 * mango-shot - fast screenshot utility for MangoWM.
 *
 * Modes:
 *   region   Capture the whole desktop (all monitors), show a fullscreen
 *            overlay toplevel on every monitor with the frozen frame, drag a
 *            region (possibly across monitors) -> save PNG + copy to clipboard.
 *   window   Capture the focused window -> save PNG + copy to clipboard.
 *
 * Overlay windows are regular xdg toplevels matched by a Mango window_rule
 * (overlay + fullscreen + stay_focused). That makes them the focused client,
 * releasing pointer locks held by fullscreen games, and puts them above them.
 *
 * Compile:
 *   gcc -O2 -Wall -o ~/.local/bin/mango-shot mango-shot.c \
 *       $(pkg-config --cflags --libs gtk+-3.0 pangocairo) -lm
 */

#define _GNU_SOURCE
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <gtk/gtk.h>
#include <gdk/gdk.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <pango/pangocairo.h>

#define MMSG "/usr/bin/mmsg"
#define MMSG_EXT "/usr/local/bin/mmsg"
#define OVERLAY_TITLE "mango-shot-overlay"
#define OVERLAY_APP_ID "mango-shot-overlay"
#define DEFAULT_ACCENT_R (0x8A / 255.0)
#define DEFAULT_ACCENT_G (0x9F / 255.0)
#define DEFAULT_ACCENT_B (0xAD / 255.0)

typedef struct {
    char *name;
    int x, y, width, height;
    double scale;
} Monitor;

typedef struct {
    GdkPixbuf *pixbuf;
    Monitor *monitors;
    int n_monitors;
    int origin_x, origin_y;
    int width, height;
    double px_sx, px_sy;
    double accent_r, accent_g, accent_b;
    gboolean has_start, has_end, dragging, done;
    double start_x, start_y, end_x, end_y;
    gboolean has_result;
    GdkPixbuf *result;
    GPtrArray *windows;
    /* While capturing, the mapped overlays are fully transparent with a blank
     * cursor so the compositor outputs a cursor-free frozen frame. */
    gboolean capturing;
    guint capture_timeout_id;
    guint capture_safety_timeout_id;
    int mapped_count;
    gboolean pointer_entered;
    gboolean capture_failed;
    char *capture_err;
} OverlayState;

typedef struct {
    GtkWidget *window;
    GtkWidget *area;
    OverlayState *state;
    int ox, oy, mw, mh;
    char *title;
    /* Pre-rendered monitor slices (physical pixels) so dragging does not
     * rescale the whole desktop pixbuf on every motion event. */
    cairo_surface_t *bright;
    cairo_surface_t *dim;
    int surf_w, surf_h;
    PangoLayout *label_layout;
    PangoFontDescription *label_font;
    gboolean mapped;
} OverlayWin;

/* ---------- logging / notifications ---------- */

static void log_error_msg(const char *msg) {
    const char *runtime = g_getenv("XDG_RUNTIME_DIR");
    char *dir = (runtime && *runtime) ? g_strdup(runtime) : g_strdup(g_get_tmp_dir());
    char *path = g_build_filename(dir, "mango-shot.log", NULL);
    FILE *f = fopen(path, "a");
    if (f) {
        GDateTime *now = g_date_time_new_now_local();
        char *ts = g_date_time_format(now, "%Y-%m-%dT%H:%M:%S");
        fprintf(f, "[%s] %s\n", ts ? ts : "?", msg);
        g_free(ts);
        g_date_time_unref(now);
        fclose(f);
    }
    g_free(path);
    g_free(dir);
}

static void notify_error_msg(const char *msg) {
    char *argv[] = {
        "notify-send", "-a", "mango-shot", "-u", "critical", "mango-shot",
        (char *)msg, NULL
    };
    g_spawn_async(NULL, argv, NULL, G_SPAWN_DEFAULT, NULL, NULL, NULL, NULL);
}

/* ---------- subprocess capture ---------- */

typedef struct {
    gboolean ok;
    GBytes *out;
    gchar *err;
    int status;
} CmdResult;

static CmdResult run_cmd(const gchar *const *argv) {
    CmdResult r = {0};
    GError *error = NULL;
    GSubprocess *proc = g_subprocess_newv(
        argv, G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_PIPE, &error);
    if (!proc) {
        r.err = g_strdup(error ? error->message : "spawn failed");
        g_clear_error(&error);
        return r;
    }

    GBytes *out = NULL, *errb = NULL;
    if (!g_subprocess_communicate(proc, NULL, NULL, &out, &errb, &error)) {
        r.err = g_strdup(error ? error->message : "communicate failed");
        g_clear_error(&error);
    } else if (!g_subprocess_get_if_exited(proc)) {
        r.err = g_strdup("process terminated by signal");
    } else {
        int status = g_subprocess_get_exit_status(proc);
        r.status = status;
        if (status == 0) {
            r.ok = TRUE;
            r.out = out ? g_bytes_ref(out) : g_bytes_new(NULL, 0);
        } else {
            gsize n = 0;
            const char *ed = errb ? g_bytes_get_data(errb, &n) : NULL;
            if (ed && n > 0) {
                char *tmp = g_strndup(ed, n);
                g_strstrip(tmp);
                r.err = g_strdup_printf("exit %d: %s", status, tmp);
                g_free(tmp);
            } else {
                r.err = g_strdup_printf("exit %d", status);
            }
        }
    }

    if (out) g_bytes_unref(out);
    if (errb) g_bytes_unref(errb);
    g_object_unref(proc);
    return r;
}

static void cmd_result_clear(CmdResult *r) {
    if (r->out) g_bytes_unref(r->out);
    g_free(r->err);
    r->out = NULL;
    r->err = NULL;
}

typedef enum {
    BACKEND_UNKNOWN = 0,
    BACKEND_UPSTREAM,
    BACKEND_EXT,
} MmsgBackend;

static MmsgBackend get_backend(void) {
    static MmsgBackend backend = BACKEND_UNKNOWN;
    if (backend != BACKEND_UNKNOWN) return backend;

    const char *explicit_backend = g_getenv("MANGO_SHOT_BACKEND");
    if (explicit_backend && *explicit_backend) {
        if (g_ascii_strcasecmp(explicit_backend, "ext") == 0) {
            backend = BACKEND_EXT;
            return backend;
        }
        if (g_ascii_strcasecmp(explicit_backend, "mango") == 0) {
            backend = BACKEND_UPSTREAM;
            return backend;
        }
    }

    const char *sig = g_getenv("MANGO_INSTANCE_SIGNATURE");
    backend = (sig && *sig) ? BACKEND_UPSTREAM : BACKEND_EXT;
    return backend;
}

static const char *resolve_mmsg(void) {
    return get_backend() == BACKEND_EXT ? MMSG_EXT : MMSG;
}

static const char *resolve_wlr_randr(void) {
    static char *cached = NULL;
    if (cached) return cached;
    char *found = g_find_program_in_path("wlr-randr");
    cached = found ? found : g_strdup("/usr/bin/wlr-randr");
    return cached;
}

static char *cmd_stdout(const gchar *const *argv, char **err_out) {
    CmdResult r = run_cmd(argv);
    if (!r.ok || !r.out) {
        if (err_out) *err_out = g_strdup(r.err ? r.err : "ошибка команды");
        cmd_result_clear(&r);
        return NULL;
    }
    gsize n = 0;
    const char *data = g_bytes_get_data(r.out, &n);
    char *out = g_strndup(data ? data : "", n);
    cmd_result_clear(&r);
    return out;
}

/* ---------- minimal JSON field helpers (mmsg output) ---------- */

static char *json_get_string_range(const char *start, const char *end, const char *key) {
    char *needle = g_strdup_printf("\"%s\"", key);
    const char *p = start;
    char *result = NULL;
    while (p < end) {
        const char *found = g_strstr_len(p, (gssize)(end - p), needle);
        if (!found) break;
        const char *q = found + strlen(needle);
        while (q < end && g_ascii_isspace(*q)) q++;
        if (q < end && *q == ':') {
            q++;
            while (q < end && g_ascii_isspace(*q)) q++;
            if (q < end && *q == '"') {
                q++;
                const char *s = q;
                GString *val = g_string_new(NULL);
                while (q < end && *q != '"') {
                    if (*q == '\\' && q + 1 < end) {
                        q++;
                        switch (*q) {
                        case 'n': g_string_append_c(val, '\n'); break;
                        case 't': g_string_append_c(val, '\t'); break;
                        case 'r': g_string_append_c(val, '\r'); break;
                        default: g_string_append_c(val, *q); break;
                        }
                    } else {
                        g_string_append_c(val, *q);
                    }
                    q++;
                }
                (void)s;
                result = g_string_free(val, FALSE);
                break;
            }
        }
        p = found + strlen(needle);
    }
    g_free(needle);
    return result;
}

static gboolean json_get_number_range(const char *start, const char *end, const char *key,
                                      double *out) {
    char *needle = g_strdup_printf("\"%s\"", key);
    const char *p = start;
    gboolean found_ok = FALSE;
    while (p < end) {
        const char *found = g_strstr_len(p, (gssize)(end - p), needle);
        if (!found) break;
        const char *q = found + strlen(needle);
        while (q < end && g_ascii_isspace(*q)) q++;
        if (q < end && *q == ':') {
            q++;
            while (q < end && g_ascii_isspace(*q)) q++;
            if (q < end && (g_ascii_isdigit(*q) || *q == '-' || *q == '+')) {
                char *endptr = NULL;
                double v = g_ascii_strtod(q, &endptr);
                if (endptr && endptr != q && endptr <= end) {
                    *out = v;
                    found_ok = TRUE;
                    break;
                }
            }
        }
        p = found + strlen(needle);
    }
    g_free(needle);
    return found_ok;
}

static gboolean json_get_bool_range(const char *start, const char *end, const char *key,
                                    gboolean *out) {
    char *needle = g_strdup_printf("\"%s\"", key);
    const char *p = start;
    gboolean found_ok = FALSE;
    while (p < end) {
        const char *found = g_strstr_len(p, (gssize)(end - p), needle);
        if (!found) break;
        const char *q = found + strlen(needle);
        while (q < end && g_ascii_isspace(*q)) q++;
        if (q < end && *q == ':') {
            q++;
            while (q < end && g_ascii_isspace(*q)) q++;
            if (q + 4 <= end && strncmp(q, "true", 4) == 0) {
                *out = TRUE;
                found_ok = TRUE;
                break;
            }
            if (q + 5 <= end && strncmp(q, "false", 5) == 0) {
                *out = FALSE;
                found_ok = TRUE;
                break;
            }
        }
        p = found + strlen(needle);
    }
    g_free(needle);
    return found_ok;
}

static Monitor *parse_monitors(const char *json, int *count_out, char **err_out) {
    const char *mkey = strstr(json, "\"monitors\"");
    if (!mkey) {
        if (err_out) *err_out = g_strdup("all-monitors: нет поля monitors");
        return NULL;
    }
    const char *arr = strchr(mkey, '[');
    if (!arr) {
        if (err_out) *err_out = g_strdup("all-monitors: нет массива monitors");
        return NULL;
    }

    GPtrArray *list = g_ptr_array_new();
    const char *p = arr + 1;
    const char *json_end = json + strlen(json);
    while (p < json_end) {
        while (p < json_end && *p != '{' && *p != ']') p++;
        if (p >= json_end || *p == ']') break;

        const char *obj_start = p;
        int depth = 0;
        gboolean in_str = FALSE, esc = FALSE;
        const char *q = p;
        for (; q < json_end; q++) {
            char c = *q;
            if (in_str) {
                if (esc) esc = FALSE;
                else if (c == '\\') esc = TRUE;
                else if (c == '"') in_str = FALSE;
            } else {
                if (c == '"') in_str = TRUE;
                else if (c == '{') depth++;
                else if (c == '}') {
                    depth--;
                    if (depth == 0) {
                        q++;
                        break;
                    }
                }
            }
        }
        if (depth != 0) break;

        char *name = json_get_string_range(obj_start, q, "name");
        double x = 0, y = 0, w = 0, h = 0, scale = 1.0;
        gboolean have_x = json_get_number_range(obj_start, q, "x", &x);
        gboolean have_y = json_get_number_range(obj_start, q, "y", &y);
        gboolean have_w = json_get_number_range(obj_start, q, "width", &w);
        gboolean have_h = json_get_number_range(obj_start, q, "height", &h);
        if (!json_get_number_range(obj_start, q, "scale", &scale) || scale <= 0) scale = 1.0;

        if (name && have_x && have_y && have_w && have_h && w > 0 && h > 0) {
            Monitor *m = g_new0(Monitor, 1);
            m->name = name;
            m->x = (int)llround(x);
            m->y = (int)llround(y);
            m->width = (int)llround(w);
            m->height = (int)llround(h);
            m->scale = scale;
            g_ptr_array_add(list, m);
        } else {
            g_free(name);
        }
        p = q;
    }

    int n = (int)list->len;
    if (n == 0) {
        g_ptr_array_free(list, TRUE);
        if (err_out) *err_out = g_strdup("Нет доступных мониторов");
        return NULL;
    }
    Monitor *monitors = g_new0(Monitor, n);
    for (int i = 0; i < n; i++) {
        Monitor *m = g_ptr_array_index(list, i);
        monitors[i] = *m;
        g_free(m);
    }
    g_ptr_array_free(list, TRUE);
    *count_out = n;
    return monitors;
}

static Monitor *parse_monitors_wlr_randr(const char *json, int *count_out, char **err_out) {
    const char *json_end = json + strlen(json);
    GPtrArray *list = g_ptr_array_new();
    const char *p = json;

    while (p < json_end) {
        while (p < json_end && *p != '{' && *p != ']') p++;
        if (p >= json_end || *p == ']') break;

        const char *obj_start = p;
        int depth = 0;
        gboolean in_str = FALSE, esc = FALSE;
        const char *q = p;
        for (; q < json_end; q++) {
            char c = *q;
            if (in_str) {
                if (esc) esc = FALSE;
                else if (c == '\\') esc = TRUE;
                else if (c == '"') in_str = FALSE;
            } else {
                if (c == '"') in_str = TRUE;
                else if (c == '{') depth++;
                else if (c == '}') {
                    depth--;
                    if (depth == 0) {
                        q++;
                        break;
                    }
                }
            }
        }
        if (depth != 0) break;

        char *name = json_get_string_range(obj_start, q, "name");
        gboolean enabled = TRUE;
        if (!json_get_bool_range(obj_start, q, "enabled", &enabled)) enabled = TRUE;

        double px = 0, py = 0, scale = 1.0;
        gboolean have_pos = FALSE;
        const char *poskey = g_strstr_len(obj_start, (gssize)(q - obj_start), "\"position\"");
        if (poskey) {
            const char *brace = memchr(poskey, '{', (size_t)(q - poskey));
            if (brace) {
                const char *bend = memchr(brace, '}', (size_t)(q - brace));
                if (bend && json_get_number_range(brace, bend + 1, "x", &px) &&
                    json_get_number_range(brace, bend + 1, "y", &py)) {
                    have_pos = TRUE;
                }
            }
        }
        if (!json_get_number_range(obj_start, q, "scale", &scale) || scale <= 0) scale = 1.0;

        double mw = 0, mh = 0;
        gboolean have_mode = FALSE;
        const char *modeskey = g_strstr_len(obj_start, (gssize)(q - obj_start), "\"modes\"");
        if (modeskey) {
            const char *arr = memchr(modeskey, '[', (size_t)(q - modeskey));
            if (arr) {
                const char *mp = arr + 1;
                while (mp < q) {
                    while (mp < q && *mp != '{' && *mp != ']') mp++;
                    if (mp >= q || *mp == ']') break;

                    const char *mo_start = mp;
                    int mdepth = 0;
                    gboolean min_str = FALSE, mesc = FALSE;
                    const char *mq = mp;
                    for (; mq < q; mq++) {
                        char c = *mq;
                        if (min_str) {
                            if (mesc) mesc = FALSE;
                            else if (c == '\\') mesc = TRUE;
                            else if (c == '"') min_str = FALSE;
                        } else {
                            if (c == '"') min_str = TRUE;
                            else if (c == '{') mdepth++;
                            else if (c == '}') {
                                mdepth--;
                                if (mdepth == 0) {
                                    mq++;
                                    break;
                                }
                            }
                        }
                    }
                    if (mdepth != 0) break;

                    gboolean current = FALSE;
                    if (json_get_bool_range(mo_start, mq, "current", &current) && current) {
                        double w = 0, h = 0;
                        if (json_get_number_range(mo_start, mq, "width", &w) &&
                            json_get_number_range(mo_start, mq, "height", &h)) {
                            mw = w;
                            mh = h;
                            have_mode = TRUE;
                            break;
                        }
                    }
                    mp = mq;
                }
            }
        }

        char *transform = json_get_string_range(obj_start, q, "transform");
        if (transform && (strstr(transform, "90") || strstr(transform, "270"))) {
            double tmp = mw;
            mw = mh;
            mh = tmp;
        }
        g_free(transform);

        if (name && enabled && have_pos && have_mode && mw > 0 && mh > 0) {
            Monitor *m = g_new0(Monitor, 1);
            m->name = name;
            m->x = (int)llround(px);
            m->y = (int)llround(py);
            m->width = (int)llround(mw);
            m->height = (int)llround(mh);
            m->scale = scale;
            g_ptr_array_add(list, m);
        } else {
            g_free(name);
        }
        p = q;
    }

    int n = (int)list->len;
    if (n == 0) {
        g_ptr_array_free(list, TRUE);
        if (err_out) *err_out = g_strdup("Нет доступных мониторов");
        return NULL;
    }
    Monitor *monitors = g_new0(Monitor, n);
    for (int i = 0; i < n; i++) {
        Monitor *m = g_ptr_array_index(list, i);
        monitors[i] = *m;
        g_free(m);
    }
    g_ptr_array_free(list, TRUE);
    *count_out = n;
    return monitors;
}

/* ---------- pixbuf / paths / palette ---------- */

static GdkPixbuf *pixbuf_from_png_bytes(GBytes *bytes, char **err_out) {
    GError *error = NULL;
    GdkPixbufLoader *loader = gdk_pixbuf_loader_new_with_type("png", &error);
    if (!loader) {
        if (err_out) *err_out = g_strdup(error ? error->message : "PNG loader failed");
        g_clear_error(&error);
        return NULL;
    }
    gsize size = 0;
    const guint8 *data = g_bytes_get_data(bytes, &size);
    if (!data || size == 0 || !gdk_pixbuf_loader_write(loader, data, size, &error)) {
        if (err_out) *err_out = g_strdup(error ? error->message : "не удалось прочитать PNG");
        g_clear_error(&error);
        g_object_unref(loader);
        return NULL;
    }
    if (!gdk_pixbuf_loader_close(loader, &error)) {
        if (err_out) *err_out = g_strdup(error ? error->message : "не удалось декодировать PNG");
        g_clear_error(&error);
        g_object_unref(loader);
        return NULL;
    }
    GdkPixbuf *pb = gdk_pixbuf_loader_get_pixbuf(loader);
    if (!pb) {
        if (err_out) *err_out = g_strdup("Пустой PNG");
        g_object_unref(loader);
        return NULL;
    }
    g_object_ref(pb);
    g_object_unref(loader);
    return pb;
}

static const char *resolve_grim(void) {
    static char *cached = NULL;
    if (cached) return cached;

    const char *env = g_getenv("MANGO_SHOT_GRIM");
    if (env && *env) {
        cached = g_strdup(env);
        return cached;
    }

    char exe[4096];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n > 0) {
        exe[n] = '\0';
        char *dir = g_path_get_dirname(exe);
        char *cand = g_build_filename(dir, "grim-mango-shot", NULL);
        if (g_file_test(cand, G_FILE_TEST_IS_EXECUTABLE)) {
            cached = cand;
            g_free(dir);
            return cached;
        }
        g_free(cand);
        g_free(dir);
    }

    char *found = g_find_program_in_path("grim");
    if (found) {
        cached = found;
        return cached;
    }
    cached = g_strdup("/usr/bin/grim");
    return cached;
}

static const char *resolve_wl_copy(void) {
    static char *cached = NULL;
    if (cached) return cached;
    char *found = g_find_program_in_path("wl-copy");
    cached = found ? found : g_strdup("/usr/bin/wl-copy");
    return cached;
}

static gboolean parse_hex_color(const char *s, double *r, double *g, double *b) {
    if (!s) return FALSE;
    while (*s && g_ascii_isspace(*s)) s++;
    if (*s == '#') {
        s++;
    } else if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
    }
    char hex[7];
    for (int i = 0; i < 6; i++) {
        if (!g_ascii_isxdigit(s[i])) return FALSE;
        hex[i] = s[i];
    }
    hex[6] = '\0';
    long v = strtol(hex, NULL, 16);
    *r = ((v >> 16) & 0xFF) / 255.0;
    *g = ((v >> 8) & 0xFF) / 255.0;
    *b = (v & 0xFF) / 255.0;
    return TRUE;
}

static void load_accent(double *r, double *g, double *b) {
    *r = DEFAULT_ACCENT_R;
    *g = DEFAULT_ACCENT_G;
    *b = DEFAULT_ACCENT_B;

    char *path = g_build_filename(g_get_home_dir(), ".cache", "wal", "colors.json", NULL);
    gchar *data = NULL;
    gsize len = 0;
    if (g_file_get_contents(path, &data, &len, NULL)) {
        const char *key = strstr(data, "\"color8\"");
        if (key) {
            const char *colon = strchr(key + strlen("\"color8\""), ':');
            if (colon) {
                const char *hash = strchr(colon + 1, '#');
                if (hash && parse_hex_color(hash, r, g, b)) {
                    g_free(data);
                    g_free(path);
                    return;
                }
            }
        }
        g_free(data);
        data = NULL;
    }
    g_free(path);

    path = g_build_filename(g_get_home_dir(), ".cache", "wal", "colors-mango.conf", NULL);
    if (g_file_get_contents(path, &data, &len, NULL)) {
        const char *key = strstr(data, "focus_color=");
        if (key && parse_hex_color(key + strlen("focus_color="), r, g, b)) {
            g_free(data);
            g_free(path);
            return;
        }
        g_free(data);
    }
    g_free(path);
}

static char *fork_focused_output(void) {
    const gchar *argv[] = { MMSG_EXT, "-g", "-o", NULL };
    char *out = cmd_stdout(argv, NULL);
    if (!out) return NULL;

    char *result = NULL;
    char **lines = g_strsplit(out, "\n", -1);
    for (int i = 0; lines[i]; i++) {
        const char *line = lines[i];
        const char *marker = g_strrstr(line, " selmon ");
        if (!marker) continue;
        if (strcmp(marker + strlen(" selmon "), "1") == 0) {
            result = g_strndup(line, (gsize)(marker - line));
            break;
        }
    }
    g_strfreev(lines);
    g_free(out);
    return result;
}

static gboolean fork_focused_geometry(int *x_out, int *y_out, int *w_out, int *h_out,
                                      char **err_out) {
    char *output = fork_focused_output();
    if (!output) {
        if (err_out) *err_out = g_strdup("mmsg: не удалось определить активный монитор");
        return FALSE;
    }

    const gchar *argv[] = { MMSG_EXT, "-o", output, "-g", "-x", NULL };
    char *out = cmd_stdout(argv, err_out);
    g_free(output);
    if (!out) return FALSE;

    int x = 0, y = 0, w = 0, h = 0;
    gboolean have_x = FALSE, have_y = FALSE, have_w = FALSE, have_h = FALSE;
    char **lines = g_strsplit(out, "\n", -1);
    for (int i = 0; lines[i]; i++) {
        const char *line = lines[i];
        if (g_str_has_prefix(line, "x ")) {
            x = atoi(line + 2);
            have_x = TRUE;
        } else if (g_str_has_prefix(line, "y ")) {
            y = atoi(line + 2);
            have_y = TRUE;
        } else if (g_str_has_prefix(line, "width ")) {
            w = atoi(line + 6);
            have_w = TRUE;
        } else if (g_str_has_prefix(line, "height ")) {
            h = atoi(line + 7);
            have_h = TRUE;
        }
    }
    g_strfreev(lines);
    g_free(out);

    if (!have_x || !have_y || !have_w || !have_h || w <= 0 || h <= 0) {
        if (err_out) *err_out = g_strdup("Нет активного окна");
        return FALSE;
    }
    *x_out = x;
    *y_out = y;
    *w_out = w;
    *h_out = h;
    return TRUE;
}

static int get_focusing_client_id(void) {
    if (get_backend() == BACKEND_EXT) return 0;
    const gchar *argv[] = { resolve_mmsg(), "get", "focusing-client", NULL };
    CmdResult r = run_cmd(argv);
    if (!r.ok || !r.out) {
        cmd_result_clear(&r);
        return 0;
    }
    gsize n = 0;
    const char *data = g_bytes_get_data(r.out, &n);
    char *json = g_strndup(data ? data : "", n);
    double id = 0;
    int result = 0;
    if (json_get_number_range(json, json + strlen(json), "id", &id) && id > 0)
        result = (int)llround(id);
    g_free(json);
    cmd_result_clear(&r);
    return result;
}

static void restore_focus(int client_id) {
    if (get_backend() == BACKEND_EXT || client_id <= 0) return;
    char *arg = g_strdup_printf("focusid,client,%d", client_id);
    const gchar *argv[] = { resolve_mmsg(), "dispatch", arg, NULL };
    CmdResult r = run_cmd(argv);
    if (!r.ok && r.err) {
        char *msg = g_strdup_printf("focusid: %s", r.err);
        log_error_msg(msg);
        g_free(msg);
    }
    cmd_result_clear(&r);
    g_free(arg);
}

static char *next_screenshot_path(void) {
    const char *env = g_getenv("MANGO_SHOT_DIR");
    char *dir;
    if (env && *env) {
        dir = g_strdup(env);
    } else {
        dir = g_build_filename(g_get_home_dir(), "Pictures", "Screenshots", NULL);
    }
    g_mkdir_with_parents(dir, 0755);

    GDateTime *now = g_date_time_new_now_local();
    char *stamp = g_date_time_format(now, "%Y-%m-%d_%H-%M-%S");
    char *path = g_strdup_printf("%s/%s.png", dir, stamp);
    for (int n = 1; g_file_test(path, G_FILE_TEST_EXISTS); n++) {
        g_free(path);
        path = g_strdup_printf("%s/%s-%d.png", dir, stamp, n);
    }
    g_free(stamp);
    g_date_time_unref(now);
    g_free(dir);
    return path;
}

static gboolean save_and_copy(GdkPixbuf *pb, char **path_out, char **err_out) {
    char *path = next_screenshot_path();
    GError *error = NULL;
    if (!gdk_pixbuf_save(pb, path, "png", &error, "compression", "3", NULL)) {
        if (err_out) *err_out = g_strdup(error ? error->message : "Не удалось сохранить PNG");
        g_clear_error(&error);
        g_free(path);
        return FALSE;
    }

    gchar *data = NULL;
    gsize len = 0;
    if (g_file_get_contents(path, &data, &len, &error)) {
        const gchar *argv[] = { resolve_wl_copy(), "--type", "image/png", NULL };
        GSubprocess *proc = g_subprocess_newv(
            argv,
            G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_SILENCE |
                G_SUBPROCESS_FLAGS_STDERR_SILENCE,
            &error);
        if (proc) {
            GBytes *in = g_bytes_new_take(data, len);
            data = NULL;
            if (!g_subprocess_communicate(proc, in, NULL, NULL, NULL, &error)) {
                char *msg = g_strdup_printf("wl-copy: %s", error ? error->message : "ошибка");
                log_error_msg(msg);
                g_free(msg);
                g_clear_error(&error);
            }
            g_bytes_unref(in);
            g_object_unref(proc);
        } else {
            char *msg = g_strdup_printf("wl-copy: %s", error ? error->message : "не запущен");
            log_error_msg(msg);
            g_free(msg);
            g_clear_error(&error);
        }
    } else {
        char *msg = g_strdup_printf("wl-copy: %s", error ? error->message : "нет файла");
        log_error_msg(msg);
        g_free(msg);
        g_clear_error(&error);
    }
    g_free(data);

    if (path_out) *path_out = path;
    else g_free(path);
    return TRUE;
}

static GdkPixbuf *capture_desktop(char **err_out) {
    const gchar *argv[] = { resolve_grim(), "-l", "0", "-", NULL };
    CmdResult r = run_cmd(argv);
    if (!r.ok || !r.out || g_bytes_get_size(r.out) == 0) {
        char *msg = g_strdup_printf("grim: %s", r.err ? r.err : "пустой ответ");
        if (err_out) *err_out = msg;
        else g_free(msg);
        cmd_result_clear(&r);
        return NULL;
    }
    GdkPixbuf *pb = pixbuf_from_png_bytes(r.out, err_out);
    cmd_result_clear(&r);
    return pb;
}

static GdkPixbuf *capture_window(char **err_out) {
    if (get_backend() == BACKEND_EXT) {
        int x = 0, y = 0, w = 0, h = 0;
        if (!fork_focused_geometry(&x, &y, &w, &h, err_out)) return NULL;
        char *geom = g_strdup_printf("%d,%d %dx%d", x, y, w, h);
        const gchar *gargv[] = { resolve_grim(), "-l", "0", "-g", geom, "-", NULL };
        CmdResult gr = run_cmd(gargv);
        g_free(geom);
        GdkPixbuf *pb = NULL;
        char *gerr = NULL;
        if (gr.ok && gr.out && g_bytes_get_size(gr.out) > 0) {
            pb = pixbuf_from_png_bytes(gr.out, &gerr);
        } else if (!gerr) {
            gerr = g_strdup(gr.err ? gr.err : "grim: пустой ответ");
        }
        cmd_result_clear(&gr);
        if (!pb) {
            if (err_out) *err_out = gerr;
            else g_free(gerr);
            return NULL;
        }
        g_free(gerr);
        return pb;
    }

    const gchar *margv[] = { resolve_mmsg(), "get", "focusing-client", NULL };
    CmdResult mr = run_cmd(margv);
    if (!mr.ok || !mr.out) {
        char *msg = g_strdup_printf("mmsg: %s", mr.err ? mr.err : "ошибка");
        if (err_out) *err_out = msg;
        else g_free(msg);
        cmd_result_clear(&mr);
        return NULL;
    }
    gsize msize = 0;
    const char *mdata = g_bytes_get_data(mr.out, &msize);
    char *json = g_strndup(mdata ? mdata : "", msize);
    cmd_result_clear(&mr);

    const char *end = json + strlen(json);
    char *id = json_get_string_range(json, end, "foreign_toplevel_id");
    if (!id) {
        if (err_out) *err_out = g_strdup("Нет активного окна");
        g_free(json);
        return NULL;
    }

    GdkPixbuf *pb = NULL;
    char *gerr = NULL;
    {
        const gchar *gargv[] = { resolve_grim(), "-l", "0", "-T", id, "-", NULL };
        CmdResult gr = run_cmd(gargv);
        if (gr.ok && gr.out && g_bytes_get_size(gr.out) > 0) {
            pb = pixbuf_from_png_bytes(gr.out, &gerr);
        } else if (!gerr) {
            gerr = g_strdup(gr.err ? gr.err : "grim: пустой ответ");
        }
        cmd_result_clear(&gr);
    }

    if (!pb) {
        double x = 0, y = 0, w = 0, h = 0;
        if (json_get_number_range(json, end, "x", &x) &&
            json_get_number_range(json, end, "y", &y) &&
            json_get_number_range(json, end, "width", &w) &&
            json_get_number_range(json, end, "height", &h) && w > 0 && h > 0) {
            char *geom = g_strdup_printf("%d,%d %dx%d", (int)llround(x), (int)llround(y),
                                         (int)llround(w), (int)llround(h));
            const gchar *gargv[] = { resolve_grim(), "-l", "0", "-g", geom, "-", NULL };
            CmdResult gr = run_cmd(gargv);
            g_free(geom);
            if (gr.ok && gr.out && g_bytes_get_size(gr.out) > 0) {
                char *gerr2 = NULL;
                pb = pixbuf_from_png_bytes(gr.out, &gerr2);
                if (!pb) {
                    g_free(gerr);
                    gerr = gerr2;
                } else {
                    g_free(gerr2);
                }
            } else if (gr.err) {
                g_free(gerr);
                gerr = g_strdup(gr.err);
            }
            cmd_result_clear(&gr);
        }
    }
    g_free(id);
    g_free(json);

    if (!pb) {
        if (err_out) *err_out = gerr ? gerr : g_strdup("grim: не удалось снять окно");
        else g_free(gerr);
        return NULL;
    }
    g_free(gerr);
    return pb;
}

/* ---------- overlay ---------- */

static void overlay_hide_all(OverlayState *st) {
    if (!st->windows) return;
    for (guint i = 0; i < st->windows->len; i++) {
        OverlayWin *win = g_ptr_array_index(st->windows, i);
        if (win && win->window) gtk_widget_hide(win->window);
    }
}

static gboolean overlay_rect_hits_monitor(const OverlayWin *win, double x, double y,
                                          double w, double h) {
    /* The size label can stick out of the selection by its own size. */
    const double pad = 160.0;
    return x + w + pad > win->ox && x - pad < win->ox + win->mw &&
           y + h + pad > win->oy && y - pad < win->oy + win->mh;
}

static void overlay_queue_draw_changed(OverlayState *st, gboolean had_old,
                                       double ox, double oy, double ow, double oh,
                                       double nx, double ny, double nw, double nh) {
    if (!st->windows) return;
    for (guint i = 0; i < st->windows->len; i++) {
        OverlayWin *win = g_ptr_array_index(st->windows, i);
        if (!win || !win->area) continue;
        if (overlay_rect_hits_monitor(win, nx, ny, nw, nh) ||
            (had_old && overlay_rect_hits_monitor(win, ox, oy, ow, oh)))
            gtk_widget_queue_draw(win->area);
    }
}

static void overlay_cancel(OverlayState *st) {
    if (st->done) return;
    st->done = TRUE;
    if (st->capture_timeout_id) {
        g_source_remove(st->capture_timeout_id);
        st->capture_timeout_id = 0;
    }
    if (st->capture_safety_timeout_id) {
        g_source_remove(st->capture_safety_timeout_id);
        st->capture_safety_timeout_id = 0;
    }
    overlay_hide_all(st);
    gtk_main_quit();
}

static gboolean overlay_selection(const OverlayState *st, double *x, double *y,
                                  double *w, double *h) {
    if (!st->has_start || !st->has_end) return FALSE;
    double x1 = st->start_x, x2 = st->end_x;
    double y1 = st->start_y, y2 = st->end_y;
    *x = fmin(x1, x2);
    *y = fmin(y1, y2);
    *w = fabs(x2 - x1);
    *h = fabs(y2 - y1);
    return TRUE;
}

static void overlay_finish(OverlayState *st, double x, double y, double w, double h) {
    if (st->done) return;
    st->done = TRUE;
    GdkPixbuf *pb = st->pixbuf;
    int pw = gdk_pixbuf_get_width(pb);
    int ph = gdk_pixbuf_get_height(pb);
    int px1 = (int)llround(x * st->px_sx);
    int py1 = (int)llround(y * st->px_sy);
    int px2 = (int)llround((x + w) * st->px_sx);
    int py2 = (int)llround((y + h) * st->px_sy);
    px1 = CLAMP(px1, 0, pw);
    py1 = CLAMP(py1, 0, ph);
    px2 = CLAMP(px2, 0, pw);
    py2 = CLAMP(py2, 0, ph);
    int crop_w = MAX(1, px2 - px1);
    int crop_h = MAX(1, py2 - py1);

    GdkPixbuf *sub = gdk_pixbuf_new_subpixbuf(pb, px1, py1, crop_w, crop_h);
    if (!sub) {
        char *msg = g_strdup("Не удалось вырезать область");
        log_error_msg(msg);
        notify_error_msg(msg);
        g_free(msg);
        overlay_hide_all(st);
        gtk_main_quit();
        return;
    }
    st->result = sub;
    st->has_result = TRUE;
    overlay_hide_all(st);
    gtk_main_quit();
}

static gboolean overlay_global_from_local(OverlayWin *win, double lx, double ly,
                                          double *gx, double *gy) {
    OverlayState *st = win->state;
    int aw = gtk_widget_get_allocated_width(win->area);
    int ah = gtk_widget_get_allocated_height(win->area);
    if (aw < 1) aw = 1;
    if (ah < 1) ah = 1;
    double x = win->ox + lx * (win->mw / (double)aw);
    double y = win->oy + ly * (win->mh / (double)ah);
    *gx = CLAMP(x, 0.0, (double)st->width);
    *gy = CLAMP(y, 0.0, (double)st->height);
    return TRUE;
}

static gboolean on_press(GtkWidget *widget, GdkEventButton *event, gpointer data) {
    OverlayWin *win = data;
    OverlayState *st = win->state;
    if (event->type != GDK_BUTTON_PRESS) return FALSE;
    if (st->capturing) return TRUE;
    if (event->button == 3) {
        overlay_cancel(st);
        return TRUE;
    }
    if (event->button == 1) {
        double old_x = 0, old_y = 0, old_w = 0, old_h = 0;
        gboolean had_old = overlay_selection(st, &old_x, &old_y, &old_w, &old_h);
        double gx, gy;
        overlay_global_from_local(win, event->x, event->y, &gx, &gy);
        st->start_x = st->end_x = gx;
        st->start_y = st->end_y = gy;
        st->has_start = st->has_end = TRUE;
        st->dragging = TRUE;
        overlay_queue_draw_changed(st, had_old, old_x, old_y, old_w, old_h,
                                   gx, gy, 0.0, 0.0);
        (void)widget;
        return TRUE;
    }
    return FALSE;
}

static gboolean on_motion(GtkWidget *widget, GdkEventMotion *event, gpointer data) {
    OverlayWin *win = data;
    OverlayState *st = win->state;
    if (st->capturing || !st->dragging) return FALSE;
    double old_x = 0, old_y = 0, old_w = 0, old_h = 0;
    gboolean had_old = overlay_selection(st, &old_x, &old_y, &old_w, &old_h);
    double gx, gy;
    overlay_global_from_local(win, event->x, event->y, &gx, &gy);
    st->end_x = gx;
    st->end_y = gy;
    st->has_end = TRUE;
    double new_x = 0, new_y = 0, new_w = 0, new_h = 0;
    overlay_selection(st, &new_x, &new_y, &new_w, &new_h);
    overlay_queue_draw_changed(st, had_old, old_x, old_y, old_w, old_h,
                               new_x, new_y, new_w, new_h);
    (void)widget;
    return TRUE;
}

static gboolean on_release(GtkWidget *widget, GdkEventButton *event, gpointer data) {
    OverlayWin *win = data;
    OverlayState *st = win->state;
    if (st->capturing || !st->dragging || event->button != 1) return FALSE;
    st->dragging = FALSE;
    double gx, gy;
    overlay_global_from_local(win, event->x, event->y, &gx, &gy);
    st->end_x = gx;
    st->end_y = gy;
    st->has_end = TRUE;
    double x, y, w, h;
    if (!overlay_selection(st, &x, &y, &w, &h) || w < 5.0 || h < 5.0) {
        overlay_cancel(st);
        return TRUE;
    }
    overlay_finish(st, x, y, w, h);
    (void)widget;
    return TRUE;
}

static gboolean on_key(GtkWidget *widget, GdkEventKey *event, gpointer data) {
    OverlayState *st = data;
    if (event->keyval == GDK_KEY_Escape) {
        overlay_cancel(st);
        return TRUE;
    }
    (void)widget;
    return FALSE;
}

static gboolean on_delete(GtkWidget *widget, GdkEvent *event, gpointer data) {
    overlay_cancel(data);
    (void)widget;
    (void)event;
    return TRUE;
}

static void widget_set_cursor(GtkWidget *widget, gboolean blank) {
    GdkWindow *gw = gtk_widget_get_window(widget);
    if (!gw) return;
    GdkDisplay *display = gdk_window_get_display(gw);
    GdkCursor *cursor = NULL;
    if (blank) {
        /* Fully transparent 1x1 cursor: nothing for the compositor to draw
         * into the output frame while we capture it. */
        GdkPixbuf *px = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, 1, 1);
        if (!px) return;
        gdk_pixbuf_fill(px, 0x00000000);
        cursor = gdk_cursor_new_from_pixbuf(display, px, 0, 0);
        g_object_unref(px);
    } else {
        cursor = gdk_cursor_new_from_name(display, "crosshair");
    }
    if (cursor) {
        gdk_window_set_cursor(gw, cursor);
        g_object_unref(cursor);
    }
}

static void overlay_update_cursor(OverlayWin *win) {
    gboolean blank = win->state->capturing;
    widget_set_cursor(win->area, blank);
    widget_set_cursor(win->window, blank);
}

static void on_overlay_realize(GtkWidget *widget, gpointer data) {
    (void)widget;
    OverlayWin *win = data;
    overlay_update_cursor(win);
}

static gboolean overlay_capture_timeout(gpointer data);
static gboolean overlay_prepare_surfaces(OverlayWin *win);

/* The pointer must actually enter one of the transparent overlays so GDK
 * sends wl_pointer.set_cursor with the blank cursor, then the compositor
 * needs at least one frame to drop the old software cursor from its output.
 * 25 ms was measured as the threshold on 60 Hz; keep a small margin. */
#define CAPTURE_AFTER_ENTER_MS 40
#define CAPTURE_SAFETY_MS 250

static void overlay_schedule_enter_capture(OverlayState *st) {
    if (st->done || st->capture_timeout_id) return;
    st->capture_timeout_id = g_timeout_add(CAPTURE_AFTER_ENTER_MS,
                                           overlay_capture_timeout, st);
}

static gboolean on_overlay_enter(GtkWidget *widget, GdkEvent *event, gpointer data) {
    (void)widget;
    (void)event;
    OverlayWin *win = data;
    OverlayState *st = win->state;
    if (st->done || !st->capturing) return FALSE;
    if (!st->pointer_entered) st->pointer_entered = TRUE;
    /* Wait for every overlay to be mapped as well: only then the whole
     * desktop is covered by our transparent input surfaces. */
    if (st->mapped_count >= st->n_monitors)
        overlay_schedule_enter_capture(st);
    return FALSE;
}

static void on_overlay_map(GtkWidget *widget, GdkEvent *event, gpointer data) {
    (void)widget;
    (void)event;
    OverlayWin *win = data;
    OverlayState *st = win->state;
    if (win->mapped) return;
    win->mapped = TRUE;
    st->mapped_count++;
    if (st->mapped_count >= st->n_monitors) {
        if (st->pointer_entered) overlay_schedule_enter_capture(st);
        if (!st->capture_safety_timeout_id)
            st->capture_safety_timeout_id =
                g_timeout_add(CAPTURE_SAFETY_MS, overlay_capture_timeout, st);
    }
}

static gboolean overlay_capture_timeout(gpointer data) {
    OverlayState *st = data;
    if (st->capture_timeout_id) {
        g_source_remove(st->capture_timeout_id);
        st->capture_timeout_id = 0;
    }
    if (st->capture_safety_timeout_id) {
        g_source_remove(st->capture_safety_timeout_id);
        st->capture_safety_timeout_id = 0;
    }
    if (st->done || !st->capturing) return G_SOURCE_REMOVE;

    char *err = NULL;
    GdkPixbuf *pb = capture_desktop(&err);
    if (!pb) {
        st->capture_failed = TRUE;
        st->capture_err = err ? err : g_strdup("неизвестная ошибка");
        st->done = TRUE;
        overlay_hide_all(st);
        gtk_main_quit();
        return G_SOURCE_REMOVE;
    }

    st->pixbuf = pb;
    st->px_sx = gdk_pixbuf_get_width(pb) / (double)st->width;
    st->px_sy = gdk_pixbuf_get_height(pb) / (double)st->height;
    for (guint i = 0; i < st->windows->len; i++) {
        OverlayWin *win = g_ptr_array_index(st->windows, i);
        if (!win || !win->window) continue;
        overlay_prepare_surfaces(win);
    }
    st->capturing = FALSE;
    for (guint i = 0; i < st->windows->len; i++) {
        OverlayWin *win = g_ptr_array_index(st->windows, i);
        if (!win || !win->window) continue;
        overlay_update_cursor(win);
        if (win->area) gtk_widget_queue_draw(win->area);
    }
    return G_SOURCE_REMOVE;
}

static gboolean overlay_prepare_surfaces(OverlayWin *win) {
    OverlayState *st = win->state;
    GdkPixbuf *pb = st->pixbuf;
    int pw = gdk_pixbuf_get_width(pb);
    int ph = gdk_pixbuf_get_height(pb);
    int sx1 = (int)llround(win->ox * st->px_sx);
    int sy1 = (int)llround(win->oy * st->px_sy);
    int sx2 = (int)llround((win->ox + win->mw) * st->px_sx);
    int sy2 = (int)llround((win->oy + win->mh) * st->px_sy);
    sx1 = CLAMP(sx1, 0, MAX(0, pw - 1));
    sy1 = CLAMP(sy1, 0, MAX(0, ph - 1));
    sx2 = CLAMP(sx2, sx1 + 1, pw);
    sy2 = CLAMP(sy2, sy1 + 1, ph);
    int sw = sx2 - sx1;
    int sh = sy2 - sy1;

    cairo_surface_t *bright =
        cairo_image_surface_create(CAIRO_FORMAT_RGB24, sw, sh);
    cairo_surface_t *dim =
        cairo_image_surface_create(CAIRO_FORMAT_RGB24, sw, sh);
    if (cairo_surface_status(bright) != CAIRO_STATUS_SUCCESS ||
        cairo_surface_status(dim) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(bright);
        cairo_surface_destroy(dim);
        return FALSE;
    }

    int nc = gdk_pixbuf_get_n_channels(pb);
    int rs = gdk_pixbuf_get_rowstride(pb);
    const guchar *src = gdk_pixbuf_get_pixels(pb);
    guchar *bd = cairo_image_surface_get_data(bright);
    guchar *dd = cairo_image_surface_get_data(dim);
    int bs = cairo_image_surface_get_stride(bright);
    int ds = cairo_image_surface_get_stride(dim);
    if (nc != 3 && nc != 4) {
        cairo_surface_destroy(bright);
        cairo_surface_destroy(dim);
        return FALSE;
    }

    for (int y = 0; y < sh; y++) {
        const guchar *s = src + (size_t)(sy1 + y) * rs + (size_t)sx1 * nc;
        guchar *b = bd + (size_t)y * bs;
        guchar *d = dd + (size_t)y * ds;
        for (int x = 0; x < sw; x++, s += nc, b += 4, d += 4) {
            guchar r = s[0], g = s[1], bl = s[2];
            b[0] = bl; b[1] = g; b[2] = r; b[3] = 0;
            d[0] = bl >> 1; d[1] = g >> 1; d[2] = r >> 1; d[3] = 0;
        }
    }
    cairo_surface_mark_dirty(bright);
    cairo_surface_mark_dirty(dim);
    win->bright = bright;
    win->dim = dim;
    win->surf_w = sw;
    win->surf_h = sh;
    return TRUE;
}

static void draw_size_label(OverlayWin *win, cairo_t *cr, const char *text,
                            double x, double y, double w, double h, int aw, int ah) {
    if (!win->label_layout) {
        win->label_layout = gtk_widget_create_pango_layout(win->area, "");
        win->label_font = pango_font_description_from_string("Sans 10");
        pango_layout_set_font_description(win->label_layout, win->label_font);
    }
    pango_layout_set_text(win->label_layout, text, -1);
    int tw = 0, th = 0;
    pango_layout_get_pixel_size(win->label_layout, &tw, &th);
    const int pad = 5;
    double bx = x + 6;
    double by = y + 6;
    if (bx + tw + pad * 2 > aw) bx = MAX(2, aw - tw - pad * 2 - 2);
    if (w < tw + pad * 2 + 4 || h < th + pad * 2 + 4) by = y - th - pad * 2 - 4;
    if (by < 2) by = MIN(ah - th - pad * 2 - 2, y + h + 4);
    if (by < 2) by = 2;

    cairo_set_source_rgba(cr, 0.08, 0.09, 0.11, 0.88);
    cairo_rectangle(cr, bx, by, tw + pad * 2, th + pad * 2);
    cairo_fill(cr);
    cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 1.0);
    cairo_move_to(cr, bx + pad, by + pad);
    pango_cairo_show_layout(cr, win->label_layout);
}

static gboolean on_draw(GtkWidget *widget, cairo_t *cr, gpointer data) {
    OverlayWin *win = data;
    OverlayState *st = win->state;
    int aw = gtk_widget_get_allocated_width(widget);
    int ah = gtk_widget_get_allocated_height(widget);
    if (aw < 1) aw = 1;
    if (ah < 1) ah = 1;

    if (st->capturing) {
        cairo_save(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
        cairo_set_source_rgba(cr, 0, 0, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
        return FALSE;
    }

    double wx = aw / (double)win->mw;
    double wy = ah / (double)win->mh;
    double scx = (win->bright && win->surf_w > 0) ? aw / (double)win->surf_w : 1.0;
    double scy = (win->bright && win->surf_h > 0) ? ah / (double)win->surf_h : 1.0;

    if (win->bright && win->dim) {
        /* Pre-scaled dimmed monitor slice (single 1:1 blit). */
        cairo_save(cr);
        cairo_scale(cr, scx, scy);
        cairo_set_source_surface(cr, win->dim, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
    } else {
        /* Fallback if pre-rendering failed. */
        GdkPixbuf *pb = st->pixbuf;
        cairo_save(cr);
        cairo_translate(cr, -win->ox * wx, -win->oy * wy);
        cairo_scale(cr, wx / st->px_sx, wy / st->px_sy);
        gdk_cairo_set_source_pixbuf(cr, pb, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
        cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.5);
        cairo_paint(cr);
    }

    double sel_x, sel_y, sel_w, sel_h;
    if (overlay_selection(st, &sel_x, &sel_y, &sel_w, &sel_h) &&
        sel_w >= 0.5 && sel_h >= 0.5) {
        double lx = (sel_x - win->ox) * wx;
        double ly = (sel_y - win->oy) * wy;
        double lw = sel_w * wx;
        double lh = sel_h * wy;

        /* Bright selection area from the cached monitor slice. */
        cairo_save(cr);
        cairo_rectangle(cr, lx, ly, lw, lh);
        cairo_clip(cr);
        if (win->bright) {
            cairo_scale(cr, scx, scy);
            cairo_set_source_surface(cr, win->bright, 0, 0);
            cairo_paint(cr);
        } else {
            GdkPixbuf *pb = st->pixbuf;
            cairo_translate(cr, -win->ox * wx, -win->oy * wy);
            cairo_scale(cr, wx / st->px_sx, wy / st->px_sy);
            gdk_cairo_set_source_pixbuf(cr, pb, 0, 0);
            cairo_paint(cr);
        }
        cairo_restore(cr);

        /* Accent border (pywal color8) with a thin dark outline. */
        cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.65);
        cairo_set_line_width(cr, 4.0);
        cairo_rectangle(cr, lx + 1.0, ly + 1.0, MAX(0.0, lw - 2.0), MAX(0.0, lh - 2.0));
        cairo_stroke(cr);
        cairo_set_source_rgba(cr, st->accent_r, st->accent_g, st->accent_b, 1.0);
        cairo_set_line_width(cr, 2.0);
        cairo_rectangle(cr, lx + 1.0, ly + 1.0, MAX(0.0, lw - 2.0), MAX(0.0, lh - 2.0));
        cairo_stroke(cr);

        /* Size label only on the monitor containing the top-left corner. */
        if (sel_x >= win->ox && sel_x < win->ox + win->mw &&
            sel_y >= win->oy && sel_y < win->oy + win->mh) {
            int px_w = (int)llround(sel_w * st->px_sx);
            int px_h = (int)llround(sel_h * st->px_sy);
            char label[64];
            g_snprintf(label, sizeof(label), "%d × %d", px_w, px_h);
            draw_size_label(win, cr, label, lx, ly, lw, lh, aw, ah);
        }
    }
    return FALSE;
}

static OverlayWin *overlay_win_new(OverlayState *st, const Monitor *mon) {
    OverlayWin *win = g_new0(OverlayWin, 1);
    win->state = st;
    win->ox = mon->x - st->origin_x;
    win->oy = mon->y - st->origin_y;
    win->mw = MAX(1, mon->width);
    win->mh = MAX(1, mon->height);
    win->title = g_strdup_printf(OVERLAY_TITLE "@%s", mon->name);

    GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    win->window = window;
    gtk_window_set_title(GTK_WINDOW(window), win->title);
    gtk_window_set_decorated(GTK_WINDOW(window), FALSE);
    gtk_window_set_resizable(GTK_WINDOW(window), FALSE);
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(window), TRUE);
    gtk_window_set_skip_pager_hint(GTK_WINDOW(window), TRUE);
    gtk_window_set_keep_above(GTK_WINDOW(window), TRUE);
    gtk_widget_set_app_paintable(window, TRUE);
    GdkVisual *visual = gdk_screen_get_rgba_visual(gdk_screen_get_default());
    if (visual) gtk_widget_set_visual(window, visual);
    gtk_window_set_default_size(GTK_WINDOW(window), win->mw, win->mh);

    GtkWidget *area = gtk_drawing_area_new();
    win->area = area;
    gtk_widget_set_can_focus(area, TRUE);
    gtk_widget_add_events(area, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK |
                                    GDK_POINTER_MOTION_MASK | GDK_BUTTON1_MOTION_MASK |
                                    GDK_KEY_PRESS_MASK);
    gtk_container_add(GTK_CONTAINER(window), area);

    g_signal_connect(area, "draw", G_CALLBACK(on_draw), win);
    g_signal_connect(area, "button-press-event", G_CALLBACK(on_press), win);
    g_signal_connect(area, "button-release-event", G_CALLBACK(on_release), win);
    g_signal_connect(area, "motion-notify-event", G_CALLBACK(on_motion), win);
    g_signal_connect(area, "realize", G_CALLBACK(on_overlay_realize), win);
    g_signal_connect(window, "realize", G_CALLBACK(on_overlay_realize), win);
    g_signal_connect(area, "enter-notify-event", G_CALLBACK(on_overlay_enter), win);
    g_signal_connect(window, "enter-notify-event", G_CALLBACK(on_overlay_enter), win);
    g_signal_connect(window, "map-event", G_CALLBACK(on_overlay_map), win);
    g_signal_connect(area, "key-press-event", G_CALLBACK(on_key), st);
    g_signal_connect(window, "key-press-event", G_CALLBACK(on_key), st);
    g_signal_connect(window, "delete-event", G_CALLBACK(on_delete), st);

    g_ptr_array_add(st->windows, win);
    gtk_window_fullscreen(GTK_WINDOW(window));
    gtk_widget_show_all(window);
    gtk_widget_grab_focus(area);
    return win;
}

/* ---------- modes ---------- */

static int fail_with(const char *prefix, const char *detail) {
    char *msg = detail ? g_strdup_printf("%s: %s", prefix, detail)
                       : g_strdup(prefix);
    log_error_msg(msg);
    notify_error_msg(msg);
    g_printerr("%s\n", msg);
    g_free(msg);
    return 1;
}

static int run_region(int argc, char **argv) {
    (void)argc;
    char *err = NULL;
    char *json = NULL;
    int n_monitors = 0;
    Monitor *monitors = NULL;

    if (get_backend() == BACKEND_EXT) {
        const gchar *wargv[] = { resolve_wlr_randr(), "--json", NULL };
        char *werr = NULL;
        json = cmd_stdout(wargv, &werr);
        if (!json) {
            int rc = fail_with("Не удалось получить список мониторов", werr);
            g_free(werr);
            return rc;
        }
        g_free(werr);
        monitors = parse_monitors_wlr_randr(json, &n_monitors, &err);
    } else {
        const gchar *margv[] = { resolve_mmsg(), "get", "all-monitors", NULL };
        CmdResult mr = run_cmd(margv);
        if (!mr.ok || !mr.out) {
            char *msg = g_strdup(mr.err ? mr.err : "ошибка mmsg");
            cmd_result_clear(&mr);
            int rc = fail_with("Не удалось получить список мониторов", msg);
            g_free(msg);
            return rc;
        }
        gsize msize = 0;
        const char *mdata = g_bytes_get_data(mr.out, &msize);
        json = g_strndup(mdata ? mdata : "", msize);
        cmd_result_clear(&mr);
        monitors = parse_monitors(json, &n_monitors, &err);
    }
    g_free(json);
    if (!monitors) {
        int rc = fail_with("Не удалось определить мониторы", err);
        g_free(err);
        return rc;
    }

    OverlayState *st = g_new0(OverlayState, 1);
    st->monitors = monitors;
    st->n_monitors = n_monitors;
    st->windows = g_ptr_array_new();
    st->capturing = TRUE;

    st->origin_x = monitors[0].x;
    st->origin_y = monitors[0].y;
    int max_x = monitors[0].x + monitors[0].width;
    int max_y = monitors[0].y + monitors[0].height;
    for (int i = 1; i < n_monitors; i++) {
        st->origin_x = MIN(st->origin_x, monitors[i].x);
        st->origin_y = MIN(st->origin_y, monitors[i].y);
        max_x = MAX(max_x, monitors[i].x + monitors[i].width);
        max_y = MAX(max_y, monitors[i].y + monitors[i].height);
    }
    st->width = MAX(1, max_x - st->origin_x);
    st->height = MAX(1, max_y - st->origin_y);
    load_accent(&st->accent_r, &st->accent_g, &st->accent_b);
    int prev_focus_id = get_focusing_client_id();

    g_set_prgname(OVERLAY_APP_ID);
    g_set_application_name(OVERLAY_TITLE);
    int gtk_argc = 1;
    char *gtk_argv_arr[] = { argv[0], NULL };
    char **gtk_argv = gtk_argv_arr;
    gtk_init(&gtk_argc, &gtk_argv);

    /* Overlays stay fully transparent until the cursor-free frame is ready. */
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        "window, drawingarea { background-color: transparent; }", -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(),
        GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);

    for (int i = 0; i < n_monitors; i++) {
        overlay_win_new(st, &monitors[i]);
    }

    gtk_main();

    GdkDisplay *display = gdk_display_get_default();
    if (display) gdk_display_sync(display);
    restore_focus(prev_focus_id);

    int rc = 0;
    if (st->capture_failed) {
        rc = fail_with("Не удалось снять экран", st->capture_err);
        g_free(st->capture_err);
    } else if (st->has_result && st->result) {
        char *path = NULL;
        char *save_err = NULL;
        if (save_and_copy(st->result, &path, &save_err)) {
            g_free(path);
        } else {
            rc = fail_with("Не удалось сохранить скриншот", save_err);
            g_free(save_err);
        }
        g_object_unref(st->result);
    }

    if (st->windows) {
        for (guint i = 0; i < st->windows->len; i++) {
            OverlayWin *win = g_ptr_array_index(st->windows, i);
            if (!win) continue;
            if (win->label_layout) g_object_unref(win->label_layout);
            if (win->label_font) pango_font_description_free(win->label_font);
            if (win->bright) cairo_surface_destroy(win->bright);
            if (win->dim) cairo_surface_destroy(win->dim);
            g_free(win->title);
            g_free(win);
        }
        g_ptr_array_free(st->windows, TRUE);
    }
    for (int i = 0; i < n_monitors; i++) g_free(monitors[i].name);
    g_free(monitors);
    if (st->pixbuf) g_object_unref(st->pixbuf);
    g_free(st);
    return rc;
}

static int run_window(void) {
    char *err = NULL;
    GdkPixbuf *pixbuf = capture_window(&err);
    if (!pixbuf) {
        int rc = fail_with("Не удалось снять активное окно", err);
        g_free(err);
        return rc;
    }
    char *path = NULL;
    char *save_err = NULL;
    if (!save_and_copy(pixbuf, &path, &save_err)) {
        int rc = fail_with("Не удалось сохранить скриншот", save_err);
        g_free(save_err);
        g_object_unref(pixbuf);
        return rc;
    }
    g_print("%s\n", path);
    g_free(path);
    g_object_unref(pixbuf);
    return 0;
}

int main(int argc, char **argv) {
    const char *mode = argc > 1 ? argv[1] : "region";
    if (strcmp(mode, "region") == 0) {
        return run_region(argc, argv);
    }
    if (strcmp(mode, "window") == 0) {
        return run_window();
    }
    g_printerr("Usage: mango-shot [region|window]\n");
    return 2;
}
