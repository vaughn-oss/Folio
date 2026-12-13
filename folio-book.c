/* Folio — the manuscript, on screen. */
#include <gtk/gtk.h>
#include <cairo.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static GtkWidget *main_window;
static GtkWidget *ledger_list;
static GtkTextBuffer *body_buf;

static const char *CSS =
    "window, dialog, box, list, list row, textview, textview text, scrolledwindow {"
    "  background-color: #f4efe4;"
    "  color: #1a1612;"
    "}"
    "label { color: #1a1612; }"
    "entry {"
    "  background-color: #fffdf8;"
    "  color: #1a1612;"
    "  border: 1px solid #d1432a;"
    "  border-radius: 0;"
    "  padding: 6px;"
    "}"
    "button {"
    "  background-color: #1a1612;"
    "  color: #f4efe4;"
    "  border-radius: 0;"
    "  border: none;"
    "  padding: 8px 14px;"
    "}"
    "button:hover { background-color: #d1432a; color: #f4efe4; }"
    "button:disabled { background-color: #c8c0b4; color: #f4efe4; }"
    "checkbutton {"
    "  background-color: #f4efe4;"
    "  color: #1a1612;"
    "  padding: 0;"
    "  border: none;"
    "}"
    "checkbutton label { color: #1a1612; }"
    "list row:selected { background-color: #d1432a; }"
    "list row:selected label { color: #f4efe4; }"
    "progressbar trough { background-color: #e4dccb; border-radius: 0; }"
    "progressbar progress { background-color: #d1432a; border-radius: 0; }"
    "textview.folio-mono text {"
    "  font-family: \"DejaVu Sans Mono\";"
    "  font-size: 10pt;"
    "}";

typedef struct {
    int n;
    char *title;
    char *time;
    char *body;
} Entry;

typedef struct {
    GtkWidget *status;
    GtkWidget *button;
    GtkWidget *bar;
    guint pulse;
    char *logfile;
    char *secret;
    char *keep_user;
} PressWatch;

static void apply_css(void) {
    GtkCssProvider *provider = gtk_css_provider_new();
    gtk_css_provider_load_from_data(provider, CSS, -1, NULL);
    gtk_style_context_add_provider_for_screen(
        gdk_screen_get_default(),
        GTK_STYLE_PROVIDER(provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
}

static gboolean draw_spine(GtkWidget *widget, cairo_t *cr, gpointer data) {
    int height = gtk_widget_get_allocated_height(widget);
    const char *letters = "FOLIO";
    int i;
    (void)data;
    cairo_set_source_rgb(cr, 209.0 / 255.0, 67.0 / 255.0, 42.0 / 255.0);
    cairo_paint(cr);
    cairo_set_source_rgb(cr, 244.0 / 255.0, 239.0 / 255.0, 228.0 / 255.0);
    cairo_select_font_face(cr, "DejaVu Serif", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 18);
    for (i = 0; letters[i]; i++) {
        char s[2] = {letters[i], 0};
        cairo_move_to(cr, 22, 48 + i * 28);
        cairo_show_text(cr, s);
    }
    cairo_set_font_size(cr, 12);
    cairo_select_font_face(cr, "DejaVu Serif", CAIRO_FONT_SLANT_ITALIC, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_move_to(cr, 14, height - 22);
    cairo_show_text(cr, "13.1");
    return TRUE;
}

static void entry_free(gpointer p) {
    Entry *e = p;
    g_free(e->title);
    g_free(e->time);
    g_free(e->body);
    g_free(e);
}

static Entry *entry_from_file(const char *path) {
    gchar *text = NULL;
    Entry *e;
    char *p;
    char *end;
    char *body;
    char *save = NULL;
    char *line;

    if (!g_file_get_contents(path, &text, NULL, NULL))
        return NULL;
    e = g_new0(Entry, 1);
    e->title = g_strdup(path);
    e->time = g_strdup("");
    e->body = g_strdup("");
    p = text;
    if (g_str_has_prefix(p, "---\n")) {
        p += 4;
        end = strstr(p, "\n---");
        if (end) {
            *end = 0;
            body = end + 4;
            if (*body == '\n')
                body++;
            g_free(e->body);
            e->body = g_strdup(body);
            for (line = strtok_r(p, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
                if (g_str_has_prefix(line, "title: ")) {
                    g_free(e->title);
                    e->title = g_strdup(line + 7);
                } else if (g_str_has_prefix(line, "time: ")) {
                    g_free(e->time);
                    e->time = g_strdup(line + 6);
                } else if (g_str_has_prefix(line, "n: ")) {
                    e->n = atoi(line + 3);
                }
            }
        }
    } else {
        g_free(e->body);
        e->body = g_strdup(text);
    }
    g_free(text);
    return e;
}

static int cmp_entry(gconstpointer a, gconstpointer b) {
    const Entry *ea = *(Entry *const *)a;
    const Entry *eb = *(Entry *const *)b;
    return ea->n - eb->n;
}

static void on_row(GtkListBox *box, GtkListBoxRow *row, gpointer data) {
    Entry *e;
    char *heading;
    (void)box;
    (void)data;
    if (!row)
        return;
    e = g_object_get_data(G_OBJECT(row), "entry");
    if (!e)
        return;
    heading = g_strdup_printf("%s\n%s\n\n%s", e->title, e->time, e->body ? e->body : "");
    gtk_text_buffer_set_text(body_buf, heading, -1);
    g_free(heading);
}

static void reload_ledger(void) {
    GDir *dir;
    const char *name;
    GPtrArray *entries;
    GList *children;
    GList *c;
    guint i;

    children = gtk_container_get_children(GTK_CONTAINER(ledger_list));
    for (c = children; c; c = c->next)
        gtk_widget_destroy(GTK_WIDGET(c->data));
    g_list_free(children);

    entries = g_ptr_array_new();
    dir = g_dir_open("/var/lib/folio/ledger", 0, NULL);
    if (dir) {
        while ((name = g_dir_read_name(dir)) != NULL) {
            gchar *path;
            Entry *e;
            if (!g_str_has_suffix(name, ".md"))
                continue;
            path = g_build_filename("/var/lib/folio/ledger", name, NULL);
            e = entry_from_file(path);
            g_free(path);
            if (e)
                g_ptr_array_add(entries, e);
        }
        g_dir_close(dir);
    }
    g_ptr_array_sort(entries, cmp_entry);
    if (entries->len == 0) {
        gtk_text_buffer_set_text(body_buf,
            "The ledger is empty.\n\nA recorded change is kept, and is never rewritten.", -1);
    }
    for (i = 0; i < entries->len; i++) {
        Entry *e = g_ptr_array_index(entries, i);
        GtkWidget *row = gtk_list_box_row_new();
        GtkWidget *lab = gtk_label_new(NULL);
        gchar *text = g_strdup_printf("%04d    %s", e->n, e->title);
        gtk_label_set_text(GTK_LABEL(lab), text);
        g_free(text);
        gtk_label_set_xalign(GTK_LABEL(lab), 0);
        gtk_widget_set_margin_start(lab, 10);
        gtk_widget_set_margin_end(lab, 10);
        gtk_widget_set_margin_top(lab, 8);
        gtk_widget_set_margin_bottom(lab, 8);
        gtk_container_add(GTK_CONTAINER(row), lab);
        g_object_set_data_full(G_OBJECT(row), "entry", e, entry_free);
        gtk_container_add(GTK_CONTAINER(ledger_list), row);
    }
    g_ptr_array_free(entries, TRUE);
    gtk_widget_show_all(ledger_list);
    if (gtk_list_box_get_row_at_index(GTK_LIST_BOX(ledger_list), 0))
        gtk_list_box_select_row(GTK_LIST_BOX(ledger_list),
            gtk_list_box_get_row_at_index(GTK_LIST_BOX(ledger_list), 0));
}

static void show_note(GtkWindow *parent, const char *text) {
    GtkWidget *dlg = gtk_message_dialog_new(parent, GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        GTK_MESSAGE_OTHER, GTK_BUTTONS_CLOSE, "%s", text);
    gtk_window_set_title(GTK_WINDOW(dlg), "Folio");
    gtk_dialog_run(GTK_DIALOG(dlg));
    gtk_widget_destroy(dlg);
}

static void on_record(GtkWidget *button, gpointer data) {
    GtkWidget *dlg;
    GtkWidget *box;
    GtkWidget *title_e;
    GtkWidget *body_v;
    GtkTextBuffer *buf;
    (void)button;
    dlg = gtk_dialog_new_with_buttons("Record a change", GTK_WINDOW(main_window),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        "Cancel", GTK_RESPONSE_CANCEL, "Record", GTK_RESPONSE_ACCEPT, NULL);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 520, 360);
    box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);
    gtk_widget_set_margin_top(box, 12);
    gtk_widget_set_margin_bottom(box, 12);
    title_e = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(title_e), "Title");
    body_v = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(body_v), GTK_WRAP_WORD);
    buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(body_v));
    gtk_box_pack_start(GTK_BOX(box), title_e, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), body_v, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), box, TRUE, TRUE, 0);
    gtk_widget_show_all(dlg);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        const char *title = gtk_entry_get_text(GTK_ENTRY(title_e));
        GtkTextIter a, b;
        gchar *body;
        gchar *argv[] = {"sudo", "-n", "/usr/local/sbin/folio-record", (gchar *)title, NULL, NULL};
        gchar *err_s = NULL;
        gint status = 0;
        GError *err = NULL;
        gtk_text_buffer_get_bounds(buf, &a, &b);
        body = gtk_text_buffer_get_text(buf, &a, &b, FALSE);
        argv[4] = body;
        if (title[0] == 0) {
            show_note(GTK_WINDOW(dlg), "A page needs a title.");
        } else if (!g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, &err_s, &status, &err)) {
            show_note(GTK_WINDOW(main_window), err->message);
            g_error_free(err);
        } else if (status != 0) {
            show_note(GTK_WINDOW(main_window),
                err_s && err_s[0] ? err_s : "The ledger did not take the page.");
        } else {
            reload_ledger();
        }
        g_free(body);
        g_free(err_s);
    }
    gtk_widget_destroy(dlg);
    (void)data;
}

static void wipe(char *s) {
    volatile char *p;
    if (!s)
        return;
    for (p = s; *p; p++)
        *p = 0;
    g_free(s);
}

static char *ask_password(GtkWindow *parent) {
    GtkWidget *dlg;
    GtkWidget *box;
    GtkWidget *label;
    GtkWidget *entry;
    char *pw = NULL;
    dlg = gtk_dialog_new_with_buttons("Sign the press", parent,
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        "Cancel", GTK_RESPONSE_CANCEL, "Press", GTK_RESPONSE_ACCEPT, NULL);
    box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);
    gtk_widget_set_margin_top(box, 12);
    gtk_widget_set_margin_bottom(box, 12);
    label = gtk_label_new("This password authorizes the press once. It is not written to the ledger.");
    gtk_label_set_line_wrap(GTK_LABEL(label), TRUE);
    gtk_widget_set_halign(label, GTK_ALIGN_START);
    entry = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(entry), FALSE);
    gtk_entry_set_input_purpose(GTK_ENTRY(entry), GTK_INPUT_PURPOSE_PASSWORD);
    gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), entry, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), box, TRUE, TRUE, 0);
    gtk_widget_show_all(dlg);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        const char *t = gtk_entry_get_text(GTK_ENTRY(entry));
        if (t && t[0])
            pw = g_strdup(t);
        gtk_entry_set_text(GTK_ENTRY(entry), "");
    }
    gtk_widget_destroy(dlg);
    return pw;
}

static void set_view_text(GtkWidget *view, const char *text) {
    GtkTextBuffer *buf;
    if (!GTK_IS_TEXT_VIEW(view))
        return;
    buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
    gtk_text_buffer_set_text(buf, text ? text : "", -1);
}

static gboolean pulse_bar(gpointer data) {
    gtk_progress_bar_pulse(GTK_PROGRESS_BAR(data));
    return G_SOURCE_CONTINUE;
}

static void on_press_done(GPid pid, gint status, gpointer data) {
    PressWatch *w = data;
    int code = 1;
    gchar *log = NULL;
    const char *msg = "The press stopped before it finished.";
    g_spawn_close_pid(pid);
    if (w->pulse)
        g_source_remove(w->pulse);
    if (GTK_IS_WIDGET(w->button))
        gtk_widget_set_sensitive(w->button, TRUE);
    if (GTK_IS_WIDGET(w->bar))
        gtk_widget_hide(w->bar);
    if (WIFEXITED(status))
        code = WEXITSTATUS(status);
    g_file_get_contents(w->logfile, &log, NULL, NULL);
    if (code == 0) {
        msg = (log && strstr(log, "desk")) ? log : "The press finished.";
        reload_ledger();
    } else if (log && (strstr(log, "sorry") || strstr(log, "incorrect password") ||
                       strstr(log, "a password is required") || strstr(log, "authentication failure"))) {
        msg = "The password was refused. Nothing was pressed.";
    } else if (log && log[0]) {
        size_t n = strlen(log);
        msg = n > 1400 ? log + (n - 1400) : log;
    }
    if (GTK_IS_WIDGET(w->status))
        set_view_text(w->status, msg);
    g_free(log);
    g_free(w->logfile);
    if (w->secret) {
        unlink(w->secret);
        g_free(w->secret);
    }
    g_free(w->keep_user);
    g_free(w);
}

static void drop_owned(char *secret, char *keep_user) {
    if (secret) {
        unlink(secret);
        g_free(secret);
    }
    g_free(keep_user);
}

static void start_press(GtkWidget *status, GtkWidget *button, GtkWidget *bar, char **argv, const char *password, char *secret, char *keep_user) {
    int inpipe[2];
    int logfd;
    pid_t pid;
    PressWatch *watch;
    const char *logpath = "/tmp/folio-last.log";

    if (!password || !password[0]) {
        set_view_text(status, "The press was not signed.");
        drop_owned(secret, keep_user);
        return;
    }
    if (pipe(inpipe) != 0) {
        set_view_text(status, "The press could not be started.");
        drop_owned(secret, keep_user);
        return;
    }
    logfd = open(logpath, O_CREAT | O_TRUNC | O_WRONLY, 0600);
    if (logfd < 0) {
        close(inpipe[0]);
        close(inpipe[1]);
        set_view_text(status, "The press could not be started.");
        drop_owned(secret, keep_user);
        return;
    }
    pid = fork();
    if (pid < 0) {
        close(inpipe[0]);
        close(inpipe[1]);
        close(logfd);
        set_view_text(status, "The press could not be started.");
        drop_owned(secret, keep_user);
        return;
    }
    if (pid == 0) {
        dup2(inpipe[0], STDIN_FILENO);
        dup2(logfd, STDOUT_FILENO);
        dup2(logfd, STDERR_FILENO);
        if (inpipe[0] > 2)
            close(inpipe[0]);
        if (inpipe[1] > 2)
            close(inpipe[1]);
        if (logfd > 2)
            close(logfd);
        execvp(argv[0], argv);
        _exit(127);
    }
    close(inpipe[0]);
    close(logfd);
    {
        size_t n = strlen(password);
        size_t off = 0;
        while (off < n) {
            ssize_t wrote = write(inpipe[1], password + off, n - off);
            if (wrote < 0)
                break;
            off += (size_t)wrote;
        }
        if (write(inpipe[1], "\n", 1) < 0) {
        }
    }
    close(inpipe[1]);
    watch = g_new0(PressWatch, 1);
    watch->status = status;
    watch->button = button;
    watch->bar = bar;
    watch->logfile = g_strdup(logpath);
    watch->secret = secret;
    watch->keep_user = keep_user;
    gtk_widget_set_sensitive(button, FALSE);
    gtk_widget_show(bar);
    gtk_progress_bar_pulse(GTK_PROGRESS_BAR(bar));
    watch->pulse = g_timeout_add(120, pulse_bar, bar);
    set_view_text(status, "Pressing. This can take a long time. A log is kept at /tmp/folio-last.log.");
    g_child_watch_add(pid, on_press_done, watch);
}

static void find_root_disk(char *out, size_t n) {
    FILE *f;
    char line[1024];
    out[0] = 0;
    f = fopen("/proc/self/mountinfo", "r");
    if (!f)
        return;
    while (fgets(line, sizeof line, f)) {
        int maj, min;
        char mnt[256];
        char path[128];
        char buf[512];
        char *mark;
        ssize_t len;
        if (sscanf(line, "%*d %*d %d:%d %*s %255s", &maj, &min, mnt) != 3)
            continue;
        if (strcmp(mnt, "/") != 0)
            continue;
        snprintf(path, sizeof path, "/sys/dev/block/%d:%d", maj, min);
        len = readlink(path, buf, sizeof buf - 1);
        if (len < 0)
            break;
        buf[len] = 0;
        mark = strstr(buf, "/block/");
        if (!mark)
            break;
        mark += 7;
        {
            char *slash = strchr(mark, '/');
            if (slash)
                *slash = 0;
        }
        snprintf(out, n, "%s", mark);
        break;
    }
    fclose(f);
}

static int real_disk_name(const char *name) {
    return name && (g_str_has_prefix(name, "sd") || g_str_has_prefix(name, "vd") ||
        g_str_has_prefix(name, "hd") || g_str_has_prefix(name, "nvme") ||
        g_str_has_prefix(name, "mmcblk"));
}

static GHashTable *refused_set(void) {
    static GHashTable *set;
    gchar *out = NULL;
    gint status = -1;
    char root[64];
    if (set)
        return set;
    set = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    {
        gchar *argv[] = {"/usr/local/sbin/folio-accounts", "running-disks", NULL};
        if (g_spawn_sync(NULL, argv, NULL, 0, NULL, NULL, &out, NULL, &status, NULL)
            && WIFEXITED(status) && WEXITSTATUS(status) == 0 && out) {
            gchar **lines = g_strsplit(out, "\n", -1);
            int i;
            for (i = 0; lines && lines[i]; i++) {
                if (lines[i][0])
                    g_hash_table_insert(set, g_strdup(lines[i]), GINT_TO_POINTER(1));
            }
            g_strfreev(lines);
        }
    }
    g_free(out);
    find_root_disk(root, sizeof root);
    if (real_disk_name(root))
        g_hash_table_insert(set, g_strdup(root), GINT_TO_POINTER(1));
    return set;
}

static int account_name_ok(const char *name) {
    const char *p;
    size_t n;
    if (!name)
        return 0;
    n = strlen(name);
    if (n < 1 || n > 32 || name[0] < 'a' || name[0] > 'z')
        return 0;
    if (!strcmp(name, "root") || !strcmp(name, "bin") || !strcmp(name, "daemon") ||
        !strcmp(name, "nobody") || !strcmp(name, "nfsnobody"))
        return 0;
    for (p = name; *p; p++) {
        if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_' || *p == '-'))
            return 0;
    }
    return 1;
}

static char *write_secret(const char *password) {
    char path[] = "/tmp/folio-account-XXXXXX";
    int fd;
    size_t n;
    size_t off = 0;
    fd = mkstemp(path);
    if (fd < 0)
        return NULL;
    if (fchmod(fd, 0600) != 0) {
        close(fd);
        unlink(path);
        return NULL;
    }
    n = strlen(password);
    while (off < n) {
        ssize_t wrote = write(fd, password + off, n - off);
        if (wrote < 0) {
            close(fd);
            unlink(path);
            return NULL;
        }
        off += (size_t)wrote;
    }
    if (close(fd) != 0) {
        unlink(path);
        return NULL;
    }
    return g_strdup(path);
}

static void format_bytes(char *out, size_t n, unsigned long long bytes) {
    const char *u[] = {"B", "K", "M", "G", "T"};
    int i = 0;
    unsigned long long frac = 0;
    while (bytes >= 1024 && i < 4) {
        frac = (bytes % 1024) * 10 / 1024;
        bytes /= 1024;
        i++;
    }
    snprintf(out, n, "%llu.%llu%s", bytes, frac, u[i]);
}

static void on_disk_row(GtkListBox *box, GtkListBoxRow *row, gpointer win) {
    const char *dev;
    const char *plain;
    int refused;
    GtkWidget *button;
    (void)box;
    if (!row)
        return;
    dev = g_object_get_data(G_OBJECT(row), "dev");
    plain = g_object_get_data(G_OBJECT(row), "plain");
    refused = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "refused"));
    g_object_set_data_full(G_OBJECT(win), "dev", g_strdup(dev ? dev : ""), g_free);
    g_object_set_data_full(G_OBJECT(win), "plain", g_strdup(plain ? plain : ""), g_free);
    g_object_set_data(G_OBJECT(win), "refused", GINT_TO_POINTER(refused));
    button = g_object_get_data(G_OBJECT(win), "press");
    if (GTK_IS_WIDGET(button))
        gtk_widget_set_sensitive(button, !refused && dev && dev[0]);
}

static int format_for_me(GtkWidget *win) {
    GtkWidget *check = g_object_get_data(G_OBJECT(win), "format");
    return GTK_IS_TOGGLE_BUTTON(check) &&
        gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(check));
}

static void on_format_toggled(GtkToggleButton *check, gpointer win) {
    GtkWidget *confirm = g_object_get_data(G_OBJECT(win), "confirm");
    GtkWidget *button = g_object_get_data(G_OBJECT(win), "press");
    int on = gtk_toggle_button_get_active(check);
    if (GTK_IS_WIDGET(confirm))
        gtk_widget_set_visible(confirm, !on);
    if (GTK_IS_WIDGET(button))
        gtk_button_set_label(GTK_BUTTON(button), on ? "Erase and install" : "Press");
}

static int confirm_format(GtkWindow *parent, const char *plain) {
    GtkWidget *dlg;
    GtkWidget *box;
    GtkWidget *label;
    gchar *text;
    int ok;
    text = g_strdup_printf(
        "Folio will erase this disk and format it for you.\n\n%s\n\n"
        "Boot area, so the computer can start.\n"
        "Swap.\n"
        "The rest of the disk for Folio.\n\n"
        "The account you type is created on this disk. "
        "The account on this machine is not copied. "
        "The disk this manuscript is using stays untouched.\n\n"
        "Everything on the chosen disk will be deleted.",
        plain && plain[0] ? plain : "The disk you selected");
    dlg = gtk_dialog_new_with_buttons("Format this disk", parent,
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        "Go back", GTK_RESPONSE_CANCEL,
        "Erase and install", GTK_RESPONSE_ACCEPT, NULL);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 460, -1);
    box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);
    gtk_widget_set_margin_top(box, 12);
    gtk_widget_set_margin_bottom(box, 12);
    label = gtk_label_new(text);
    gtk_label_set_line_wrap(GTK_LABEL(label), TRUE);
    gtk_widget_set_halign(label, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), box, TRUE, TRUE, 0);
    gtk_widget_show_all(dlg);
    ok = gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT;
    gtk_widget_destroy(dlg);
    g_free(text);
    return ok;
}

static void on_press_disk(GtkWidget *button, gpointer win) {
    const char *dev = g_object_get_data(G_OBJECT(win), "dev");
    int refused = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(win), "refused"));
    GtkWidget *confirm = g_object_get_data(G_OBJECT(win), "confirm");
    GtkWidget *status = g_object_get_data(G_OBJECT(win), "status");
    GtkWidget *bar = g_object_get_data(G_OBJECT(win), "bar");
    GtkWidget *user_entry = g_object_get_data(G_OBJECT(win), "account");
    GtkWidget *pass_entry = g_object_get_data(G_OBJECT(win), "account-pass");
    GtkWidget *again_entry = g_object_get_data(G_OBJECT(win), "account-again");
    const char *typed;
    char *again;
    char *user;
    char *account_pw;
    char *secret = NULL;
    char *pw;
    char *argv[13];
    if (!dev || !dev[0]) {
        set_view_text(status, "Choose a disk.");
        return;
    }
    if (refused) {
        set_view_text(status, "That disk is this manuscript. Folio will not press it.");
        return;
    }
    user = g_strdup(gtk_entry_get_text(GTK_ENTRY(user_entry)));
    account_pw = g_strdup(gtk_entry_get_text(GTK_ENTRY(pass_entry)));
    again = g_strdup(gtk_entry_get_text(GTK_ENTRY(again_entry)));
    gtk_entry_set_text(GTK_ENTRY(pass_entry), "");
    gtk_entry_set_text(GTK_ENTRY(again_entry), "");
    if (!account_name_ok(user)) {
        set_view_text(status, "Use a short account name: a letter, then letters, digits, _ or -.");
        wipe(account_pw);
        wipe(again);
        g_free(user);
        return;
    }
    if (!account_pw[0] || strcmp(account_pw, again) != 0) {
        set_view_text(status, "Type the account password twice, and make them match.");
        wipe(account_pw);
        wipe(again);
        g_free(user);
        return;
    }
    wipe(again);
    if (format_for_me(win)) {
        const char *plain = g_object_get_data(G_OBJECT(win), "plain");
        if (!confirm_format(GTK_WINDOW(win), plain)) {
            wipe(account_pw);
            g_free(user);
            return;
        }
    } else {
        typed = gtk_entry_get_text(GTK_ENTRY(confirm));
        if (!typed || strcmp(typed, dev) != 0) {
            set_view_text(status, "Type the device name exactly to confirm.");
            wipe(account_pw);
            g_free(user);
            return;
        }
    }
    secret = write_secret(account_pw);
    wipe(account_pw);
    if (!secret) {
        set_view_text(status, "The account password could not be stored for the press.");
        g_free(user);
        return;
    }
    pw = ask_password(GTK_WINDOW(win));
    if (!pw) {
        unlink(secret);
        g_free(secret);
        g_free(user);
        return;
    }
    argv[0] = "sudo";
    argv[1] = "-S";
    argv[2] = "-p";
    argv[3] = "";
    argv[4] = "--";
    argv[5] = "/usr/local/sbin/folio-press";
    argv[6] = "--yes";
    argv[7] = "--user";
    argv[8] = user;
    argv[9] = "--password-file";
    argv[10] = secret;
    argv[11] = (char *)dev;
    argv[12] = NULL;
    start_press(status, button, bar, argv, pw, secret, user);
    wipe(pw);
}

static void open_disk(void) {
    GtkWidget *win;
    GtkWidget *page;
    GtkWidget *intro;
    GtkWidget *banner;
    GtkWidget *list;
    GtkWidget *scroll;
    GtkWidget *format;
    GtkWidget *hint;
    GtkWidget *confirm;
    GtkWidget *account_label;
    GtkWidget *account;
    GtkWidget *account_pass;
    GtkWidget *account_again;
    GtkWidget *status;
    GtkWidget *bar;
    GtkWidget *press;
    GtkWidget *buttons;
    DIR *dir;
    struct dirent *de;
    GHashTable *refused_names;
    int named;
    int any_other = 0;
    int any = 0;
    char banner_text[320];

    win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "Press a disk");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(main_window));
    gtk_window_set_default_size(GTK_WINDOW(win), 720, 760);
    page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(page), 18);
    intro = gtk_label_new("Type the account for this computer. This machine's account is not copied. Format this disk for me erases the chosen disk and sets it up.");
    gtk_label_set_line_wrap(GTK_LABEL(intro), TRUE);
    gtk_widget_set_halign(intro, GTK_ALIGN_START);
    banner = gtk_label_new("");
    gtk_label_set_line_wrap(GTK_LABEL(banner), TRUE);
    gtk_widget_set_halign(banner, GTK_ALIGN_START);
    list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(list), GTK_SELECTION_BROWSE);
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_container_add(GTK_CONTAINER(scroll), list);
    format = gtk_check_button_new_with_label("Format this disk for me");
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(format), TRUE);
    hint = gtk_label_new("Folio erases the whole disk, then creates a boot area, swap, and the system. Leave this on. Turn it off only to type the device name.");
    gtk_label_set_line_wrap(GTK_LABEL(hint), TRUE);
    gtk_widget_set_halign(hint, GTK_ALIGN_START);
    confirm = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(confirm), "Type /dev/sdX to confirm");
    account_label = gtk_label_new("Account on this computer");
    gtk_widget_set_halign(account_label, GTK_ALIGN_START);
    account = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(account), "Username");
    account_pass = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(account_pass), FALSE);
    gtk_entry_set_input_purpose(GTK_ENTRY(account_pass), GTK_INPUT_PURPOSE_PASSWORD);
    gtk_entry_set_placeholder_text(GTK_ENTRY(account_pass), "Password for this account");
    account_again = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(account_again), FALSE);
    gtk_entry_set_input_purpose(GTK_ENTRY(account_again), GTK_INPUT_PURPOSE_PASSWORD);
    gtk_entry_set_placeholder_text(GTK_ENTRY(account_again), "Type the password again");
    status = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(status), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(status), GTK_WRAP_WORD);
    gtk_widget_set_size_request(status, -1, 72);
    bar = gtk_progress_bar_new();
    gtk_widget_set_no_show_all(bar, TRUE);
    buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    press = gtk_button_new_with_label("Erase and install");
    gtk_widget_set_sensitive(press, FALSE);
    gtk_box_pack_end(GTK_BOX(buttons), press, FALSE, FALSE, 0);
    g_object_set_data(G_OBJECT(win), "confirm", confirm);
    g_object_set_data(G_OBJECT(win), "account", account);
    g_object_set_data(G_OBJECT(win), "account-pass", account_pass);
    g_object_set_data(G_OBJECT(win), "account-again", account_again);
    g_object_set_data(G_OBJECT(win), "format", format);
    g_object_set_data(G_OBJECT(win), "status", status);
    g_object_set_data(G_OBJECT(win), "bar", bar);
    g_object_set_data(G_OBJECT(win), "press", press);
    g_signal_connect(list, "row-selected", G_CALLBACK(on_disk_row), win);
    g_signal_connect(format, "toggled", G_CALLBACK(on_format_toggled), win);
    g_signal_connect(press, "clicked", G_CALLBACK(on_press_disk), win);

    refused_names = refused_set();
    named = g_hash_table_size(refused_names) > 0;
    dir = opendir("/sys/block");
    if (dir) {
        while ((de = readdir(dir)) != NULL) {
            const char *name = de->d_name;
            char sizepath[256];
            char mpath[256];
            gchar *sz = NULL;
            gchar *model = NULL;
            unsigned long long sectors;
            char human[32];
            int refused;
            GtkWidget *row;
            GtkWidget *lab;
            gchar *label;
            gchar *dev;
            if (name[0] == '.')
                continue;
            if (g_str_has_prefix(name, "loop") || g_str_has_prefix(name, "ram") ||
                g_str_has_prefix(name, "sr") || g_str_has_prefix(name, "fd") ||
                g_str_has_prefix(name, "nbd") || g_str_has_prefix(name, "zram"))
                continue;
            snprintf(sizepath, sizeof sizepath, "/sys/block/%s/size", name);
            if (!g_file_get_contents(sizepath, &sz, NULL, NULL))
                continue;
            sectors = g_ascii_strtoull(sz, NULL, 10);
            g_free(sz);
            if (sectors == 0)
                continue;
            format_bytes(human, sizeof human, sectors * 512ULL);
            snprintf(mpath, sizeof mpath, "/sys/block/%s/device/model", name);
            if (g_file_get_contents(mpath, &model, NULL, NULL))
                g_strstrip(model);
            refused = g_hash_table_lookup(refused_names, name) != NULL;
            if (!refused)
                any_other = 1;
            any = 1;
            dev = g_strdup_printf("/dev/%s", name);
            if (refused)
                label = g_strdup_printf("%s    %s    %s    this manuscript", dev, human, model ? model : "");
            else
                label = g_strdup_printf("%s    %s    %s", dev, human, model ? model : "");
            row = gtk_list_box_row_new();
            lab = gtk_label_new(label);
            gtk_label_set_xalign(GTK_LABEL(lab), 0);
            gtk_widget_set_margin_start(lab, 8);
            gtk_widget_set_margin_top(lab, 6);
            gtk_widget_set_margin_bottom(lab, 6);
            gtk_container_add(GTK_CONTAINER(row), lab);
            g_object_set_data_full(G_OBJECT(row), "dev", dev, g_free);
            g_object_set_data_full(G_OBJECT(row), "plain",
                g_strdup_printf("%s, %s  (%s)", model && model[0] ? model : "Disk", human, dev),
                g_free);
            g_object_set_data(G_OBJECT(row), "refused", GINT_TO_POINTER(refused ? 1 : 0));
            if (refused)
                gtk_widget_set_sensitive(row, FALSE);
            gtk_container_add(GTK_CONTAINER(list), row);
            g_free(label);
            g_free(model);
        }
        closedir(dir);
    }
    if (!any_other && named)
        snprintf(banner_text, sizeof banner_text,
            "The only disk is this manuscript. Attach another disk, and Folio can format it for you.");
    else if (!named)
        snprintf(banner_text, sizeof banner_text,
            "The disc is not one of these disks. Choose the disk to install onto. Format this disk for me is on.");
    else
        snprintf(banner_text, sizeof banner_text,
            "The disk this manuscript is using stays refused. Choose another. Format this disk for me is on.");
    if (!any)
        snprintf(banner_text, sizeof banner_text, "No disk could be named.");
    gtk_label_set_text(GTK_LABEL(banner), banner_text);

    gtk_box_pack_start(GTK_BOX(page), intro, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), banner, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), scroll, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(page), format, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), hint, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), account_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), account, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), account_pass, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), account_again, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), confirm, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), status, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), bar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), buttons, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(win), page);
    gtk_widget_show_all(win);
    gtk_widget_hide(confirm);
}

static void on_iso_check(GtkWidget *button, gpointer win) {
    GtkWidget *status = g_object_get_data(G_OBJECT(win), "status");
    gchar *out = NULL;
    gchar *err = NULL;
    gint code = 0;
    GError *error = NULL;
    gchar *argv[] = {"/usr/local/sbin/folio-iso", "--check", NULL};
    gchar *text;
    (void)button;
    set_view_text(status, "Reading the manuscript...");
    while (gtk_events_pending())
        gtk_main_iteration();
    if (!g_spawn_sync(NULL, argv, NULL, 0, NULL, NULL, &out, &err, &code, &error)) {
        set_view_text(status, error->message);
        g_error_free(error);
        return;
    }
    text = g_strdup_printf("%s%s", out ? out : "", err ? err : "");
    set_view_text(status, text);
    g_free(text);
    g_free(out);
    g_free(err);
}

static void on_press_iso(GtkWidget *button, gpointer win) {
    GtkWidget *status = g_object_get_data(G_OBJECT(win), "status");
    GtkWidget *bar = g_object_get_data(G_OBJECT(win), "bar");
    char *pw;
    char *argv[] = {"sudo", "-S", "-p", "", "--", "/usr/local/sbin/folio-iso", "--yes", NULL};
    pw = ask_password(GTK_WINDOW(win));
    if (!pw)
        return;
    start_press(status, button, bar, argv, pw, NULL, NULL);
    wipe(pw);
}

static int desk_name_ok(const char *id) {
    const char *p;
    if (!id || !id[0])
        return 0;
    for (p = id; *p; p++) {
        if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_' || *p == '-'))
            return 0;
    }
    return 1;
}

static void on_install_desk(GtkWidget *button, gpointer win) {
    GtkWidget *entry = g_object_get_data(G_OBJECT(win), "desk");
    GtkWidget *status = g_object_get_data(G_OBJECT(win), "status");
    GtkWidget *bar = g_object_get_data(G_OBJECT(win), "bar");
    const char *id;
    char *pw;
    char *copy;
    char *argv[9];
    id = gtk_entry_get_text(GTK_ENTRY(entry));
    if (!desk_name_ok(id)) {
        set_view_text(status, "Type the desk name, such as xfce.");
        return;
    }
    pw = ask_password(GTK_WINDOW(win));
    if (!pw)
        return;
    copy = g_strdup(id);
    argv[0] = "sudo";
    argv[1] = "-S";
    argv[2] = "-p";
    argv[3] = "";
    argv[4] = "--";
    argv[5] = "/usr/local/bin/folio";
    argv[6] = "desktop";
    argv[7] = "install";
    argv[8] = copy;
    /* start_press expects a NULL-terminated list. The copy stays until the child execs. */
    {
        char *full[10];
        int i;
        for (i = 0; i < 9; i++)
            full[i] = argv[i];
        full[9] = NULL;
        start_press(status, button, bar, full, pw, NULL, NULL);
    }
    wipe(pw);
    g_free(copy);
}

static void open_desks(void) {
    GtkWidget *win;
    GtkWidget *page;
    GtkWidget *intro;
    GtkWidget *status;
    GtkWidget *scroll;
    GtkWidget *entry;
    GtkWidget *bar;
    GtkWidget *buttons;
    GtkWidget *install;
    gchar *out = NULL;
    gchar *err = NULL;
    gchar *argv[] = {"/usr/local/bin/folio", "desktop", NULL};
    gchar *text;

    win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "Desks");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(main_window));
    gtk_window_set_default_size(GTK_WINDOW(win), 640, 420);
    page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(page), 18);
    intro = gtk_label_new("Xfce comes with this install. To add another desk later, add a .desk file and an install script, then type its name here.");
    gtk_label_set_line_wrap(GTK_LABEL(intro), TRUE);
    gtk_widget_set_halign(intro, GTK_ALIGN_START);
    status = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(status), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(status), GTK_WRAP_WORD);
    gtk_style_context_add_class(gtk_widget_get_style_context(status), "folio-mono");
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_container_add(GTK_CONTAINER(scroll), status);
    entry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(entry), "xfce");
    bar = gtk_progress_bar_new();
    gtk_widget_set_no_show_all(bar, TRUE);
    buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    install = gtk_button_new_with_label("Install this desk");
    gtk_box_pack_end(GTK_BOX(buttons), install, FALSE, FALSE, 0);
    g_object_set_data(G_OBJECT(win), "desk", entry);
    g_object_set_data(G_OBJECT(win), "status", status);
    g_object_set_data(G_OBJECT(win), "bar", bar);
    g_signal_connect(install, "clicked", G_CALLBACK(on_install_desk), win);
    if (g_spawn_sync(NULL, argv, NULL, 0, NULL, NULL, &out, &err, NULL, NULL)) {
        text = g_strdup_printf("%s%s", out ? out : "", err ? err : "");
        set_view_text(status, text);
        g_free(text);
    } else {
        set_view_text(status, "The desk list could not be read.");
    }
    g_free(out);
    g_free(err);
    gtk_box_pack_start(GTK_BOX(page), intro, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), scroll, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(page), entry, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), bar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), buttons, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(win), page);
    gtk_widget_show_all(win);
}

static void open_iso(void) {
    GtkWidget *win;
    GtkWidget *page;
    GtkWidget *intro;
    GtkWidget *status;
    GtkWidget *scroll;
    GtkWidget *bar;
    GtkWidget *buttons;
    GtkWidget *check;
    GtkWidget *press;
    win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "Press an edition");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(main_window));
    gtk_window_set_default_size(GTK_WINDOW(win), 720, 560);
    page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(page), 18);
    intro = gtk_label_new(
        "A public edition leaves out personal homes, /sources, and package caches. "
        "This machine's account is not copied. The disc signs in as live, "
        "and the published password is folio.");
    gtk_label_set_line_wrap(GTK_LABEL(intro), TRUE);
    gtk_widget_set_halign(intro, GTK_ALIGN_START);
    status = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(status), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(status), GTK_WRAP_WORD);
    gtk_style_context_add_class(gtk_widget_get_style_context(status), "folio-mono");
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_container_add(GTK_CONTAINER(scroll), status);
    bar = gtk_progress_bar_new();
    gtk_widget_set_no_show_all(bar, TRUE);
    buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    check = gtk_button_new_with_label("Read the plan");
    press = gtk_button_new_with_label("Press the edition");
    gtk_box_pack_end(GTK_BOX(buttons), press, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(buttons), check, FALSE, FALSE, 0);
    g_object_set_data(G_OBJECT(win), "status", status);
    g_object_set_data(G_OBJECT(win), "bar", bar);
    g_signal_connect(check, "clicked", G_CALLBACK(on_iso_check), win);
    g_signal_connect(press, "clicked", G_CALLBACK(on_press_iso), win);
    set_view_text(status, "Read the plan before pressing. The running system is not the disc.");
    gtk_box_pack_start(GTK_BOX(page), intro, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), scroll, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(page), bar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), buttons, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(win), page);
    gtk_widget_show_all(win);
}

static void build_main(void) {
    GtkWidget *outer;
    GtkWidget *spine;
    GtkWidget *page;
    GtkWidget *title;
    GtkWidget *sub;
    GtkWidget *paned;
    GtkWidget *scroll_list;
    GtkWidget *scroll_body;
    GtkWidget *body;
    GtkWidget *buttons;
    GtkWidget *record;
    GtkWidget *disk;
    GtkWidget *iso;
    GtkWidget *note;

    main_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(main_window), "Folio");
    gtk_window_set_default_size(GTK_WINDOW(main_window), 980, 660);
    gtk_window_set_position(GTK_WINDOW(main_window), GTK_WIN_POS_CENTER);
    gtk_window_set_icon_from_file(GTK_WINDOW(main_window), "/usr/share/folio/icon.png", NULL);
    g_signal_connect(main_window, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    outer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    spine = gtk_drawing_area_new();
    gtk_widget_set_size_request(spine, 64, -1);
    g_signal_connect(spine, "draw", G_CALLBACK(draw_spine), NULL);

    page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(page, 26);
    gtk_widget_set_margin_end(page, 22);
    gtk_widget_set_margin_top(page, 18);
    gtk_widget_set_margin_bottom(page, 16);
    title = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(title),
        "<span font_family=\"DejaVu Serif\" size=\"36000\">Folio</span>");
    gtk_widget_set_halign(title, GTK_ALIGN_START);
    sub = gtk_label_new("manuscript    ·    edition 13.1");
    gtk_widget_set_halign(sub, GTK_ALIGN_START);

    paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_vexpand(paned, TRUE);
    ledger_list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(ledger_list), GTK_SELECTION_BROWSE);
    g_signal_connect(ledger_list, "row-selected", G_CALLBACK(on_row), NULL);
    scroll_list = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll_list), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_size_request(scroll_list, 300, -1);
    gtk_container_add(GTK_CONTAINER(scroll_list), ledger_list);
    body = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(body), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(body), GTK_WRAP_WORD);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(body), 14);
    gtk_text_view_set_right_margin(GTK_TEXT_VIEW(body), 14);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(body), 8);
    body_buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(body));
    scroll_body = gtk_scrolled_window_new(NULL, NULL);
    gtk_container_add(GTK_CONTAINER(scroll_body), body);
    gtk_paned_pack1(GTK_PANED(paned), scroll_list, FALSE, FALSE);
    gtk_paned_pack2(GTK_PANED(paned), scroll_body, TRUE, FALSE);

    buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    record = gtk_button_new_with_label("Record");
    disk = gtk_button_new_with_label("Press a disk");
    iso = gtk_button_new_with_label("Press an edition");
    {
        GtkWidget *desks = gtk_button_new_with_label("Desks");
        g_signal_connect(desks, "clicked", G_CALLBACK(open_desks), NULL);
        gtk_box_pack_start(GTK_BOX(buttons), desks, FALSE, FALSE, 0);
    }
    g_signal_connect(record, "clicked", G_CALLBACK(on_record), NULL);
    g_signal_connect(disk, "clicked", G_CALLBACK(open_disk), NULL);
    g_signal_connect(iso, "clicked", G_CALLBACK(open_iso), NULL);
    gtk_box_pack_start(GTK_BOX(buttons), record, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(buttons), disk, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(buttons), iso, FALSE, FALSE, 0);
    note = gtk_label_new("The running disk is never the target. Xfce comes with the install.");
    gtk_widget_set_halign(note, GTK_ALIGN_START);

    gtk_box_pack_start(GTK_BOX(page), title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), sub, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), paned, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(page), buttons, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), note, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(outer), spine, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(outer), page, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(main_window), outer);
}

int main(int argc, char **argv) {
    int want_disk = 0;
    int want_iso = 0;
    gtk_init(&argc, &argv);
    if (argc > 1 && strcmp(argv[1], "--disk") == 0)
        want_disk = 1;
    if (argc > 1 && strcmp(argv[1], "--iso") == 0)
        want_iso = 1;
    apply_css();
    build_main();
    reload_ledger();
    gtk_widget_show_all(main_window);
    if (want_disk)
        open_disk();
    if (want_iso)
        open_iso();
    gtk_main();
    return 0;
}
