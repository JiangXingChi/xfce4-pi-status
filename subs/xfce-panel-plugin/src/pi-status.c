/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 JiangXingChi
 *
 * pi-status.c - Xfce panel plugin showing local Pi session status.
 *
 * Reads state files written by the Pi status extension:
 *   <runtime-dir>/pi-status/<pid>.kv  (key=value lines)
 * and displays a vertical traffic light: green = busy, yellow = idle,
 * red = offline.
 */

#include <gtk/gtk.h>
#include <libxfce4panel/libxfce4panel.h>
#include <math.h>
#include <string.h>
#include <unistd.h>

typedef struct
{
    guint busy_count;
    guint total_count;
} PiStatusCounts;

typedef enum
{
    PI_STATUS_KIND_OFFLINE = 0,
    PI_STATUS_KIND_IDLE,
    PI_STATUS_KIND_BUSY
} PiStatusKind;

typedef struct
{
    XfcePanelPlugin *plugin;
    GtkWidget *area;
    guint timer_id;
    GFileMonitor *monitor;
    gboolean monitor_failure_logged;
    gchar *status_dir;
    PiStatusCounts counts;
    XfcePanelPluginMode mode;
} PiStatusPlugin;

/* ---- status directory and aggregation (independent of the panel) ---- */

static gchar *
pi_status_get_dir (void)
{
    const gchar *runtime_dir = g_getenv ("XDG_RUNTIME_DIR");

    if (runtime_dir != NULL && runtime_dir[0] != '\0')
        return g_build_filename (runtime_dir, "pi-status", NULL);

    return g_strdup_printf ("/tmp/pi-status-%u/pi-status", (guint) getuid ());
}

static gboolean
pi_status_pid_is_alive (gint pid)
{
    gchar *proc_path;
    gboolean alive;

    if (pid <= 0)
        return FALSE;

    proc_path = g_strdup_printf ("/proc/%d", pid);
    alive = g_file_test (proc_path, G_FILE_TEST_EXISTS);
    g_free (proc_path);

    return alive;
}

/*
 * The extension writes plain "key=value" lines without a group header, but
 * GKeyFile requires a group. Synthesize one when the file has none so both
 * formats load.
 */
static GKeyFile *
pi_status_load_key_file (const gchar *path)
{
    gchar *contents = NULL;
    gsize length = 0;
    gboolean has_group = FALSE;
    gchar *data;
    gsize i;
    GKeyFile *key_file;
    GError *error = NULL;

    if (!g_file_get_contents (path, &contents, &length, NULL))
        return NULL;

    for (i = 0; i < length; i++)
    {
        gchar c = contents[i];

        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
            continue;

        has_group = (c == '[');
        break;
    }

    if (has_group)
    {
        data = contents;
    }
    else
    {
        data = g_strconcat ("[pi-status]\n", contents, NULL);
        g_free (contents);
    }

    key_file = g_key_file_new ();
    if (!g_key_file_load_from_data (key_file, data, strlen (data),
                                    G_KEY_FILE_NONE, &error))
    {
        g_debug ("pi-status: ignoring malformed file %s: %s", path,
                 error != NULL ? error->message : "parse error");
        g_clear_error (&error);
        g_key_file_free (key_file);
        key_file = NULL;
    }

    g_free (data);
    return key_file;
}

/* Scan all .kv files in @dir_path, counting live busy/idle sessions only.
 * A missing or unreadable directory yields zero counts (offline). */
static void
pi_status_scan_dir (const gchar *dir_path, PiStatusCounts *counts)
{
    GDir *dir;
    const gchar *name;

    counts->busy_count = 0;
    counts->total_count = 0;

    if (dir_path == NULL || dir_path[0] == '\0')
        return;

    dir = g_dir_open (dir_path, 0, NULL);
    if (dir == NULL)
        return;

    while ((name = g_dir_read_name (dir)) != NULL)
    {
        gchar *path;
        GKeyFile *key_file;
        gchar *group;
        GError *error = NULL;
        gint pid;
        gchar *state;
        gboolean busy;

        if (!g_str_has_suffix (name, ".kv"))
            continue;

        path = g_build_filename (dir_path, name, NULL);
        key_file = pi_status_load_key_file (path);
        g_free (path);
        if (key_file == NULL)
            continue;

        group = g_key_file_get_start_group (key_file);
        if (group == NULL)
        {
            g_key_file_free (key_file);
            continue;
        }

        pid = g_key_file_get_integer (key_file, group, "pid", &error);
        if (error != NULL || !pi_status_pid_is_alive (pid))
        {
            g_clear_error (&error);
            g_free (group);
            g_key_file_free (key_file);
            continue;
        }

        state = g_key_file_get_string (key_file, group, "state", NULL);
        if (state == NULL
            || (g_strcmp0 (state, "busy") != 0
                && g_strcmp0 (state, "idle") != 0))
        {
            g_free (state);
            g_free (group);
            g_key_file_free (key_file);
            continue;
        }

        busy = (g_strcmp0 (state, "busy") == 0);
        g_free (state);

        counts->total_count++;
        if (busy)
            counts->busy_count++;

        g_free (group);
        g_key_file_free (key_file);
    }

    g_dir_close (dir);
}

/* Translate the current counts into the traffic-light kind and tooltip. */
static void
pi_status_format (const PiStatusCounts *counts,
                  PiStatusKind *kind,
                  gchar **tooltip)
{
    if (counts->busy_count > 0)
    {
        *kind = PI_STATUS_KIND_BUSY;
        *tooltip = g_strdup_printf ("Pi：工作中 %u / 共 %u 个会话",
                                    counts->busy_count, counts->total_count);
    }
    else if (counts->total_count > 0)
    {
        *kind = PI_STATUS_KIND_IDLE;
        *tooltip = g_strdup_printf ("Pi：空闲，共 %u 个会话", counts->total_count);
    }
    else
    {
        *kind = PI_STATUS_KIND_OFFLINE;
        *tooltip = g_strdup ("Pi：没有运行中的会话");
    }
}

/* ---- panel widget ---- */

static void
pi_status_plugin_update_display (PiStatusPlugin *self)
{
    PiStatusKind kind;
    gchar *tooltip = NULL;

    pi_status_format (&self->counts, &kind, &tooltip);
    gtk_widget_set_tooltip_text (self->area, tooltip);
    gtk_widget_queue_draw (self->area);

    g_free (tooltip);
}

/* Rescan the status directory and refresh tooltip and lamp drawing. */
static void
pi_status_plugin_refresh (PiStatusPlugin *self)
{
    pi_status_scan_dir (self->status_dir, &self->counts);
    pi_status_plugin_update_display (self);
}

static void
pi_status_plugin_apply_mode (PiStatusPlugin *self, XfcePanelPluginMode mode)
{
    self->mode = mode;

    if (self->area != NULL)
        gtk_widget_queue_draw (self->area);
}

static void
pi_status_plugin_monitor_cb (GFileMonitor *monitor,
                             GFile *file,
                             GFile *other_file,
                             GFileMonitorEvent event_type,
                             gpointer user_data)
{
    PiStatusPlugin *self = user_data;

    (void) monitor;
    (void) file;
    (void) other_file;
    (void) event_type;

    pi_status_plugin_refresh (self);
}

/* Watch the status directory for immediate rescans. Creation is retried from
 * the timer callback until the directory exists (e.g. after the first Pi
 * session starts); failures are only logged once to avoid noise. */
static void
pi_status_plugin_ensure_monitor (PiStatusPlugin *self)
{
    GFile *dir_file;
    GError *error = NULL;

    if (self->monitor != NULL || self->status_dir == NULL)
        return;

    dir_file = g_file_new_for_path (self->status_dir);
    self->monitor = g_file_monitor_directory (dir_file, G_FILE_MONITOR_NONE, NULL, &error);
    g_object_unref (dir_file);

    if (self->monitor == NULL)
    {
        /* Directory may not exist until the first Pi session starts. */
        if (!self->monitor_failure_logged)
        {
            g_debug ("pi-status: cannot monitor %s: %s", self->status_dir,
                     error != NULL ? error->message : "unknown error");
            self->monitor_failure_logged = TRUE;
        }
        g_clear_error (&error);
        return;
    }

    self->monitor_failure_logged = FALSE;
    g_clear_error (&error);
    g_signal_connect (self->monitor, "changed",
                      G_CALLBACK (pi_status_plugin_monitor_cb), self);
}

static gboolean
pi_status_plugin_timer_cb (gpointer user_data)
{
    PiStatusPlugin *self = user_data;

    pi_status_plugin_ensure_monitor (self);
    pi_status_plugin_refresh (self);

    return G_SOURCE_CONTINUE;
}

static gboolean
pi_status_plugin_size_changed (XfcePanelPlugin *plugin,
                               gint size,
                               gpointer user_data)
{
    PiStatusPlugin *self = user_data;

    (void) plugin;
    (void) size;

    if (self->area != NULL)
        gtk_widget_queue_draw (self->area);

    return TRUE;
}

/* ---- traffic light drawing ---- */

static void
pi_status_draw_lamp (cairo_t *cr,
                     gdouble cx,
                     gdouble cy,
                     gdouble radius,
                     gdouble red,
                     gdouble green,
                     gdouble blue,
                     gboolean active)
{
    cairo_pattern_t *pattern;

    if (active)
    {
        /* Soft glow ring around the lit lamp. */
        cairo_set_source_rgba (cr, red, green, blue, 0.28);
        cairo_arc (cr, cx, cy, radius * 1.4, 0, 2 * M_PI);
        cairo_fill (cr);

        pattern = cairo_pattern_create_radial (cx - radius * 0.3,
                                               cy - radius * 0.3,
                                               radius * 0.15,
                                               cx, cy, radius);
        cairo_pattern_add_color_stop_rgb (pattern, 0.0,
                                          MIN (1.0, red + 0.25),
                                          MIN (1.0, green + 0.25),
                                          MIN (1.0, blue + 0.25));
        cairo_pattern_add_color_stop_rgb (pattern, 0.65, red, green, blue);
        cairo_pattern_add_color_stop_rgb (pattern, 1.0,
                                          red * 0.75, green * 0.75, blue * 0.75);
        cairo_set_source (cr, pattern);
        cairo_arc (cr, cx, cy, radius, 0, 2 * M_PI);
        cairo_fill (cr);
        cairo_pattern_destroy (pattern);
    }
    else
    {
        cairo_set_source_rgba (cr, red, green, blue, 0.22);
        cairo_arc (cr, cx, cy, radius, 0, 2 * M_PI);
        cairo_fill (cr);
    }
}

static gboolean
pi_status_plugin_draw (GtkWidget *widget,
                       cairo_t *cr,
                       gpointer user_data)
{
    PiStatusPlugin *self = user_data;
    PiStatusKind kind;
    gchar *tooltip = NULL;
    gdouble width, height, margin, gap, diameter, radius, x, cy, top;
    gint i;

    width = gtk_widget_get_allocated_width (widget);
    height = gtk_widget_get_allocated_height (widget);
    /* Pick the state again so drawing always matches the latest counts. */
    pi_status_format (&self->counts, &kind, &tooltip);
    g_free (tooltip);

    /* Housing */
    margin = 1.0;
    gap = 2.0;
    cairo_set_source_rgba (cr, 0.10, 0.11, 0.13, 0.55);
    cairo_new_sub_path (cr);
    cairo_arc (cr, width - margin - 4.0, margin + 4.0, 4.0, -M_PI / 2, 0);
    cairo_arc (cr, width - margin - 4.0, height - margin - 4.0, 4.0, 0, M_PI / 2);
    cairo_arc (cr, margin + 4.0, height - margin - 4.0, 4.0, M_PI / 2, M_PI);
    cairo_arc (cr, margin + 4.0, margin + 4.0, 4.0, M_PI, 3 * M_PI / 2);
    cairo_close_path (cr);
    cairo_fill (cr);

    /* Lamps: green top (busy), yellow middle (idle), red bottom (offline). */
    diameter = MIN ((width - 2.0 * margin - 4.0),
                    (height - 2.0 * margin - 2.0 * gap - 4.0) / 3.0);
    if (diameter <= 1.0)
        return TRUE;

    radius = diameter / 2.0;
    x = width / 2.0;
    top = (height - (3.0 * diameter + 2.0 * gap)) / 2.0 + radius;

    for (i = 0; i < 3; i++)
    {
        gdouble r = (i == 0) ? 0.19 : ((i == 1) ? 0.78 : 0.87);
        gdouble g = (i == 0) ? 0.76 : ((i == 1) ? 0.76 : 0.10);
        gdouble b = (i == 0) ? 0.47 : ((i == 1) ? 0.12 : 0.10);
        gboolean active = FALSE;

        if (i == 0)
            active = (kind == PI_STATUS_KIND_BUSY);
        else if (i == 1)
            active = (kind == PI_STATUS_KIND_IDLE);
        else
            active = (kind == PI_STATUS_KIND_OFFLINE);

        cy = top + i * (diameter + gap);
        pi_status_draw_lamp (cr, x, cy, radius, r, g, b, active);
    }

    return TRUE;
}

static void
pi_status_plugin_mode_changed (XfcePanelPlugin *plugin,
                               XfcePanelPluginMode mode,
                               gpointer user_data)
{
    PiStatusPlugin *self = user_data;

    (void) plugin;

    pi_status_plugin_apply_mode (self, mode);
}

static void
pi_status_plugin_about (XfcePanelPlugin *plugin, gpointer user_data)
{
    (void) plugin;
    (void) user_data;

    gtk_show_about_dialog (NULL,
                           "program-name", "Pi 状态",
                           "comment", "显示本机 Pi 的工作状态",
                           "logo-icon-name", "utilities-system-monitor",
                           "version", "1.0",
                           NULL);
}

static void
pi_status_plugin_free_data (XfcePanelPlugin *plugin, gpointer user_data)
{
    PiStatusPlugin *self = user_data;

    if (self == NULL)
        return;

    /* Detaches every handler that carries @self, including this free-data
     * handler, so a repeated emission cannot reach freed user_data. */
    g_signal_handlers_disconnect_by_data (plugin, self);

    g_clear_handle_id (&self->timer_id, g_source_remove);

    if (self->monitor != NULL)
    {
        g_signal_handlers_disconnect_by_func (self->monitor,
                                              pi_status_plugin_monitor_cb,
                                              self);
        g_file_monitor_cancel (self->monitor);
        g_clear_object (&self->monitor);
    }

    g_clear_pointer (&self->status_dir, g_free);
    g_free (self);
}

static void
pi_status_construct (XfcePanelPlugin *plugin)
{
    PiStatusPlugin *self = g_new0 (PiStatusPlugin, 1);

    self->plugin = plugin;
    self->status_dir = pi_status_get_dir ();
    self->mode = xfce_panel_plugin_get_mode (plugin);

    self->area = gtk_drawing_area_new ();
    gtk_widget_set_size_request (self->area, 18, 32);
    g_signal_connect (self->area, "draw",
                      G_CALLBACK (pi_status_plugin_draw), self);

    gtk_container_add (GTK_CONTAINER (plugin), self->area);
    xfce_panel_plugin_add_action_widget (plugin, self->area);
    gtk_widget_set_has_tooltip (self->area, TRUE);
    gtk_widget_show_all (self->area);

    pi_status_plugin_apply_mode (self, self->mode);

    g_signal_connect (plugin, "free-data", G_CALLBACK (pi_status_plugin_free_data), self);
    g_signal_connect (plugin, "size-changed", G_CALLBACK (pi_status_plugin_size_changed), self);
    g_signal_connect (plugin, "mode-changed", G_CALLBACK (pi_status_plugin_mode_changed), self);
    g_signal_connect (plugin, "about", G_CALLBACK (pi_status_plugin_about), self);

    xfce_panel_plugin_menu_show_about (plugin);

    self->timer_id = g_timeout_add_seconds (1, pi_status_plugin_timer_cb, self);
    pi_status_plugin_ensure_monitor (self);
    pi_status_plugin_refresh (self);
}

XFCE_PANEL_PLUGIN_REGISTER (pi_status_construct)
