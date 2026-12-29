/*
 * Standalone test for the aggregation/formatting logic in pi-status.c.
 * Includes the plugin source so the static helpers can be exercised
 * without a panel instance.
 */

#include "../src/pi-status.c"

#include <glib/gstdio.h>
#include <stdio.h>
#include <sys/wait.h>

static int failures = 0;

#define CHECK_STR(actual, expected, what)                                   \
    do                                                                      \
    {                                                                       \
        if (g_strcmp0 ((actual), (expected)) != 0)                          \
        {                                                                   \
            fprintf (stderr, "FAIL %s: got '%s', expected '%s'\n",          \
                     (what), (actual) ? (actual) : "(null)", (expected));   \
            failures++;                                                     \
        }                                                                   \
        else                                                                \
        {                                                                   \
            printf ("ok   %s = '%s'\n", (what), (actual));                  \
        }                                                                   \
    } while (0)

#define CHECK_UINT(actual, expected, what)                                  \
    do                                                                      \
    {                                                                       \
        if ((actual) != (expected))                                         \
        {                                                                   \
            fprintf (stderr, "FAIL %s: got %u, expected %u\n",              \
                     (what), (guint) (actual), (guint) (expected));         \
            failures++;                                                     \
        }                                                                   \
        else                                                                \
        {                                                                   \
            printf ("ok   %s = %u\n", (what), (guint) (actual));            \
        }                                                                   \
    } while (0)

static void
write_kv (const gchar *dir, const gchar *name, const gchar *content)
{
    gchar *path = g_build_filename (dir, name, NULL);

    if (!g_file_set_contents (path, content, -1, NULL))
    {
        fprintf (stderr, "FAIL could not write %s\n", path);
        failures++;
    }
    g_free (path);
}

static void
unlink_kv (const gchar *dir, const gchar *name)
{
    gchar *path = g_build_filename (dir, name, NULL);

    g_unlink (path);
    g_free (path);
}

static pid_t
dead_pid (void)
{
    pid_t pid = fork ();

    if (pid == 0)
        _exit (0);
    if (pid < 0)
    {
        fprintf (stderr, "FAIL fork for dead pid\n");
        failures++;
        return -1;
    }
    waitpid (pid, NULL, 0);
    return pid;
}

static void
test_get_dir (void)
{
    gchar *dir;

    g_setenv ("XDG_RUNTIME_DIR", "/run/user/1000", TRUE);
    dir = pi_status_get_dir ();
    CHECK_STR (dir, "/run/user/1000/pi-status", "get_dir with XDG_RUNTIME_DIR");
    g_free (dir);

    g_unsetenv ("XDG_RUNTIME_DIR");
    dir = pi_status_get_dir ();
    gchar *expected = g_strdup_printf ("/tmp/pi-status-%u/pi-status", (guint) getuid ());
    CHECK_STR (dir, expected, "get_dir fallback");
    g_free (expected);
    g_free (dir);

    g_setenv ("XDG_RUNTIME_DIR", "", TRUE);
    dir = pi_status_get_dir ();
    expected = g_strdup_printf ("/tmp/pi-status-%u/pi-status", (guint) getuid ());
    CHECK_STR (dir, expected, "get_dir empty XDG_RUNTIME_DIR");
    g_free (expected);
    g_free (dir);
}

static void
test_pid_alive (void)
{
    pid_t dead = dead_pid ();

    if (!pi_status_pid_is_alive ((gint) getpid ()))
    {
        fprintf (stderr, "FAIL live pid reported dead\n");
        failures++;
    }
    else
    {
        printf ("ok   live pid %d alive\n", (int) getpid ());
    }

    if (dead > 0)
    {
        if (pi_status_pid_is_alive ((gint) dead))
        {
            fprintf (stderr, "FAIL dead pid %d reported alive\n", (int) dead);
            failures++;
        }
        else
        {
            printf ("ok   dead pid %d ignored\n", (int) dead);
        }
    }

    if (pi_status_pid_is_alive (0) || pi_status_pid_is_alive (-1))
    {
        fprintf (stderr, "FAIL non-positive pid reported alive\n");
        failures++;
    }
    else
    {
        printf ("ok   pid 0 / -1 rejected\n");
    }
}

static void
test_format (void)
{
    PiStatusKind kind = PI_STATUS_KIND_OFFLINE;
    gchar *tooltip = NULL;
    PiStatusCounts counts;

    counts.busy_count = 2;
    counts.total_count = 3;
    pi_status_format (&counts, &kind, &tooltip);
    CHECK_UINT (kind, PI_STATUS_KIND_BUSY, "busy kind");
    CHECK_STR (tooltip, "Pi：工作中 2 / 共 3 个会话", "busy tooltip");
    g_free (tooltip);

    counts.busy_count = 0;
    counts.total_count = 2;
    pi_status_format (&counts, &kind, &tooltip);
    CHECK_UINT (kind, PI_STATUS_KIND_IDLE, "idle kind");
    CHECK_STR (tooltip, "Pi：空闲，共 2 个会话", "idle tooltip");
    g_free (tooltip);

    counts.busy_count = 0;
    counts.total_count = 0;
    pi_status_format (&counts, &kind, &tooltip);
    CHECK_UINT (kind, PI_STATUS_KIND_OFFLINE, "offline kind");
    CHECK_STR (tooltip, "Pi：没有运行中的会话", "offline tooltip");
    g_free (tooltip);
}

int
main (int argc, char **argv)
{
    const gchar *base = argc > 1 ? argv[1] : g_get_tmp_dir ();
    gchar *tmpl = g_build_filename (base, "pi-status-test-XXXXXX", NULL);
    gchar *dir;
    gchar *path;
    gchar *content;
    PiStatusCounts counts;
    pid_t dead;

    g_unsetenv ("G_MESSAGES_DEBUG");

    /* Nonexistent directory must not crash and must read as offline. */
    counts.busy_count = 99;
    counts.total_count = 99;
    pi_status_scan_dir ("/nonexistent/pi-status-test-dir", &counts);
    CHECK_UINT (counts.busy_count, 0, "missing dir busy_count");
    CHECK_UINT (counts.total_count, 0, "missing dir total_count");
    pi_status_scan_dir (NULL, &counts);
    CHECK_UINT (counts.total_count, 0, "NULL dir total_count");

    /* g_mkdtemp_full returns the modified template pointer itself. */
    if (g_mkdtemp_full (tmpl, 0700) == NULL)
    {
        fprintf (stderr, "FAIL g_mkdtemp_full(%s)\n", tmpl);
        g_free (tmpl);
        return 1;
    }
    dir = g_strdup (tmpl);
    g_free (tmpl);
    printf ("test dir: %s\n", dir);

    test_get_dir ();
    test_pid_alive ();
    test_format ();

    dead = dead_pid ();

    /* Live busy session in plain key=value format (as the extension writes). */
    content = g_strdup_printf ("state=busy\npid=%d\ncwd=/tmp\nsession=test\nupdated=1\n",
                               (int) getpid ());
    write_kv (dir, "live-busy.kv", content);
    g_free (content);
    pi_status_scan_dir (dir, &counts);
    CHECK_UINT (counts.busy_count, 1, "one busy session");
    CHECK_UINT (counts.total_count, 1, "one total session");

    /* Live idle session. */
    content = g_strdup_printf ("state=idle\npid=%d\ncwd=/tmp\nsession=test\nupdated=1\n",
                               (int) getpid ());
    write_kv (dir, "live-idle.kv", content);
    g_free (content);
    pi_status_scan_dir (dir, &counts);
    CHECK_UINT (counts.busy_count, 1, "busy + idle busy_count");
    CHECK_UINT (counts.total_count, 2, "busy + idle total_count");

    /* Stale pid must be ignored. */
    content = g_strdup_printf ("state=busy\npid=%d\n", (int) dead);
    write_kv (dir, "stale.kv", content);
    g_free (content);
    pi_status_scan_dir (dir, &counts);
    CHECK_UINT (counts.busy_count, 1, "stale pid busy_count");
    CHECK_UINT (counts.total_count, 2, "stale pid total_count");

    /* Non-.kv, malformed, and pid-less files must be ignored. */
    content = g_strdup_printf ("state=busy\npid=%d\n", (int) getpid ());
    write_kv (dir, "notes.txt", content);
    g_free (content);
    write_kv (dir, "malformed.kv", "this is not a key file\n");
    write_kv (dir, "no-pid.kv", "state=busy\n");
    pi_status_scan_dir (dir, &counts);
    CHECK_UINT (counts.busy_count, 1, "invalid files ignored busy_count");
    CHECK_UINT (counts.total_count, 2, "invalid files ignored total_count");

    /* Atomic-write temp files, invalid states, and missing states are ignored. */
    content = g_strdup_printf ("state=busy\npid=%d\n", (int) getpid ());
    write_kv (dir, "live-busy.kv.tmp", content);
    g_free (content);
    content = g_strdup_printf ("state=weird\npid=%d\n", (int) getpid ());
    write_kv (dir, "bad-state.kv", content);
    g_free (content);
    content = g_strdup_printf ("pid=%d\n", (int) getpid ());
    write_kv (dir, "missing-state.kv", content);
    g_free (content);
    pi_status_scan_dir (dir, &counts);
    CHECK_UINT (counts.busy_count, 1, "tmp/bad state ignored busy_count");
    CHECK_UINT (counts.total_count, 2, "tmp/bad state ignored total_count");

    /* File with an explicit group header should also parse. */
    content = g_strdup_printf ("[pi-status]\nstate=busy\npid=%d\n", (int) getpid ());
    write_kv (dir, "grouped.kv", content);
    g_free (content);
    pi_status_scan_dir (dir, &counts);
    CHECK_UINT (counts.busy_count, 2, "grouped busy_count");
    CHECK_UINT (counts.total_count, 3, "grouped total_count");

    /* Rewriting busy -> idle updates counts. */
    content = g_strdup_printf ("state=idle\npid=%d\n", (int) getpid ());
    write_kv (dir, "live-busy.kv", content);
    g_free (content);
    pi_status_scan_dir (dir, &counts);
    CHECK_UINT (counts.busy_count, 1, "busy->idle busy_count");
    CHECK_UINT (counts.total_count, 3, "busy->idle total_count");

    /* Empty directory reads as offline. */
    path = g_build_filename (dir, "empty", NULL);
    g_mkdir (path, 0700);
    pi_status_scan_dir (path, &counts);
    CHECK_UINT (counts.busy_count, 0, "empty dir busy_count");
    CHECK_UINT (counts.total_count, 0, "empty dir total_count");
    g_rmdir (path);
    g_free (path);

    /* Cleanup only our own files. */
    unlink_kv (dir, "live-busy.kv");
    unlink_kv (dir, "live-idle.kv");
    unlink_kv (dir, "stale.kv");
    unlink_kv (dir, "notes.txt");
    unlink_kv (dir, "malformed.kv");
    unlink_kv (dir, "no-pid.kv");
    unlink_kv (dir, "live-busy.kv.tmp");
    unlink_kv (dir, "bad-state.kv");
    unlink_kv (dir, "missing-state.kv");
    unlink_kv (dir, "grouped.kv");
    g_rmdir (dir);

    if (g_file_test (dir, G_FILE_TEST_EXISTS))
    {
        fprintf (stderr, "FAIL test dir still exists: %s\n", dir);
        failures++;
    }
    g_free (dir);

    if (failures > 0)
    {
        fprintf (stderr, "%d check(s) failed\n", failures);
        return 1;
    }

    printf ("ALL TESTS PASSED\n");
    return 0;
}
