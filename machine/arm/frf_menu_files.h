/* The menu's list of ADF files on a USB drive: in place of the window's content,
 * as the help. SPDX-License-Identifier: GPL-2.0-only
 * Included by frf_menu.h. The reading is frf_files.c's, on the USB core. */
#include "../Emu68/src/frf_usb/tinyusb/frf_files.h"
#include <string.h>

#define FL_ROWS 13
#define FL_Y    (LY + 13)                       /* the list; above it where it is, below it two buttons */
#define FL_W    (MW - 2 * LX - 20)
#define FL_H    (FL_ROWS * LROW + 4)
#define FL_SX   (LX + FL_W + 2)                 /* the scroller */
#define FL_BY   (FL_Y + FL_H + 5)
#define FL_BW   112
enum { G_FILE = 96, G_FUP = 120, G_FDOWN, G_FBAR, G_FPARENT, G_FCANCEL };

static volatile int fl_open;
static int fl_row, fl_top, fl_next, fl_wait, fl_known, fl_kept[FRF_FILES_DEEP];
static uint32_t fl_media;
static const char *fl_msg;

static int fl_busy(void) { return __atomic_load_n(&frf_files.busy, __ATOMIC_ACQUIRE) || fl_wait; }
static void fl_see(void)
{
    int n = frf_files.n;
    fl_row = fl_row >= n ? n - 1 : fl_row; if (fl_row < 0) fl_row = 0;
    if (fl_row < fl_top) fl_top = fl_row;
    if (fl_row >= fl_top + FL_ROWS) fl_top = fl_row - FL_ROWS + 1;
    if (fl_top > n - FL_ROWS) fl_top = n - FL_ROWS;
    if (fl_top < 0) fl_top = 0;
}
static void fl_ask(int question, int index, int row_after)
{
    if (fl_busy() || !frf_files_ask(question, (uint32_t)index, 0)) return;
    fl_msg = 0; fl_next = row_after; fl_wait = 1;
}
static void fl_scan(void) { fl_known = 1; fl_media = frf_files.media; fl_ask(FQ_SCAN, 0, 0); }
static void fl_want(int hdf) { if (!fl_busy() && frf_files.want != hdf) { frf_files.want = (uint8_t)hdf; fl_known = 0; } }
static void fl_show(void)
{
    fl_open = 1; fl_msg = 0;
    if (!fl_busy() && (!fl_known || fl_media != frf_files.media || frf_files.error)) fl_scan();
}
/* now and then, on the core that has the menu; 1: something to draw. `load`: what became of a file (aga_file_service) */
static int fl_service(int load)
{
    if (load == 1) { if (fl_open) { fl_open = 0; osd_row = 0; } return 1; }
    if (load == 2) fl_msg = "Unsaved writes in the drive: not changed.";
    if (load == 3) fl_msg = "That disk could not be inserted.";
    if (__atomic_load_n(&frf_files.busy, __ATOMIC_ACQUIRE)) return 0;
    if (fl_wait) { fl_wait = 0; fl_row = fl_next; fl_top = 0; fl_see(); return 1; }
    if (fl_open && fl_media != frf_files.media) { fl_scan(); return 1; }
    return load != 0;
}
static void fl_step(int d)
{
    int n = frf_files.n;
    if (fl_busy() || !n) return;
    fl_msg = 0;
    if (d == 1 || d == -1) fl_row = (fl_row + d + n) % n;
    else { fl_row += d; fl_row = fl_row < 0 ? 0 : fl_row >= n ? n - 1 : fl_row; }
    fl_see();
}
static void fl_scroll(int top)                 /* the mouse: the bar stays in sight */
{
    if (fl_busy()) return;
    int most = frf_files.n - FL_ROWS;
    fl_top = top > most ? most : top;
    if (fl_top < 0) fl_top = 0;
    if (fl_row < fl_top) fl_row = fl_top;
    if (fl_row >= fl_top + FL_ROWS) fl_row = fl_top + FL_ROWS - 1;
}
static int fl_has_parent(void) { return !frf_files.error && (frf_files.depth || (frf_files.volumes > 1 && frf_files.path[0])); }
static void fl_parent(void)
{
    if (fl_busy()) return;
    if (!fl_has_parent()) { fl_open = 0; return; }
    fl_ask(FQ_UP, 0, frf_files.depth ? fl_kept[frf_files.depth] : 0);
}
static void fl_choose(void)
{
    if (fl_busy()) return;
    if (!frf_files.n) { fl_scan(); return; }
    int k = frf_files.f[fl_row].kind;
    if (k == FK_HDF) { fl_msg = 0; if (frf_files_ask(FQ_ATTACH, (uint32_t)fl_row, 0)) { fl_next = fl_row; fl_wait = 1; } return; }
    if (k == FK_ADF) { fl_msg = 0; osd_apply(OI_FILE, 1); return; }
    if (k == FK_DIR && frf_files.depth + 1 < FRF_FILES_DEEP) fl_kept[frf_files.depth + 1] = fl_row;
    if (k == FK_VOLUME) fl_kept[1] = 0;
    fl_ask(FQ_ENTER, fl_row, 0);
}
/* a file's name in few characters: what it starts with, and which disk it is */
static void fl_short(char *o, const char *s, int max)
{
    int n = osd_len(s), from = n, len = 0, k = 0;
    if (n > max) {
        for (int i = 1; i + 5 < n; i++)
            if ((s[i] | 32) == 'd' && (s[i + 1] | 32) == 'i' && (s[i + 2] | 32) == 's' && (s[i + 3] | 32) == 'k' && s[i + 4] == ' ' && s[i + 5] >= '0' && s[i + 5] <= '9') {
                from = i; len = 6;
                if (i + 6 < n && s[i + 6] >= '0' && s[i + 6] <= '9') len = 7;
                break;
            }
        if (!len) { len = 6; from = n - len; }
        n = max - len - 1;
        if (from < n) n = from;
    }
    for (; k < n; k++) o[k] = s[k];
    if (len) { o[k++] = '~'; for (int i = 0; i < len; i++) o[k++] = s[from + i]; }
    o[k] = 0;
}

static int fl_attached(const struct frf_file *e)
{
    for (int k = 0; k < FRF_FILES_HDFS; k++) if (frf_files.hdf[k].on && frf_files.hdf[k].cluster == e->cluster && !strcmp(frf_files.hdf[k].name, e->name)) return 1;
    return 0;
}
static void fl_draw(const struct canvas *c)
{
    static const uint16_t up[5] = { 0x0C00, 0x1E00, 0x3F00, 0x7F80, 0xFFC0 }, dn[5] = { 0xFFC0, 0x7F80, 0x3F00, 0x1E00, 0x0C00 };
    const struct frf_files *f = &frf_files;
    const int busy = fl_busy(), loading = busy && f->asked == FQ_LOAD, there = !busy || loading;
    char t[80], *p = t;
    *p = 0;
    if (there) osd_text(c, LX + 2, LY + 1, f->path[0] ? f->path : f->n ? "USB drives" : "", PEN_BLACK);
    wb_box(c, LX, FL_Y, FL_W, FL_H, 0, PEN_GREY);
    if (there) for (int r = 0; r < FL_ROWS && fl_top + r < f->n; r++) {
        const struct frf_file *e = &f->f[fl_top + r];
        const char *k = e->kind == FK_DIR ? "Drawer" : e->kind == FK_ADF && e->size > 901120u ? "HD" : e->kind == FK_HDF && fl_attached(e) ? "In use" : "";
        int y = FL_Y + 2 + r * LROW, on = fl_top + r == fl_row, kl = osd_len(k);
        if (on) cv_rect(c, LX + 4, y, FL_W - 8, LROW, PEN_BLUE);
        wb_textn(c, LX + 10, y + 2, e->name, (FL_W - 20) / 8 - (kl ? kl + 1 : 0), on || (e->kind != FK_ADF && e->kind != FK_HDF) ? PEN_WHITE : PEN_BLACK);
        osd_text(c, LX + FL_W - 10 - kl * 8, y + 2, k, on ? PEN_WHITE : PEN_BLACK);
    }
    /* the scroller: arrows as buttons, the knob as long as what is seen of it */
    wb_box(c, FL_SX, FL_Y, 18, 11, osd_press != G_FUP, PEN_GREY);              cv_bits(c, FL_SX + 4, FL_Y + 3, up, 10, 5, PEN_BLACK);
    wb_box(c, FL_SX, FL_Y + FL_H - 11, 18, 11, osd_press != G_FDOWN, PEN_GREY); cv_bits(c, FL_SX + 4, FL_Y + FL_H - 8, dn, 10, 5, PEN_BLACK);
    wb_box(c, FL_SX, FL_Y + 11, 18, FL_H - 22, 0, PEN_GREY);
    {
        int room = FL_H - 26, n = there ? f->n : 0, h = n > FL_ROWS ? room * FL_ROWS / n : room;
        if (h < 9) h = 9;
        int at = n > FL_ROWS ? (room - h) * fl_top / (n - FL_ROWS) : 0;
        wb_box(c, FL_SX + 4, FL_Y + 13 + at, 10, h, 1, osd_press == G_FBAR ? PEN_BLUE : PEN_GREY);
    }
    wb_button(c, LX, FL_BY, FL_BW, "Parent", osd_press == G_FPARENT, 0);
    wb_button(c, LX + FL_BW + 12, FL_BY, FL_BW, "Cancel", osd_press == G_FCANCEL, 0);
    const char *note = osd_no_rtg_note();
    if (loading) { p = osd_cat(p, "Loading "); p = osd_num(p, (int)(f->done / 9012u / (f->n && f->f[fl_row].size > 901120u ? 2u : 1u))); osd_cat(p, "%"); note = t; }
    else if (busy) note = "Reading the USB drive...";
    else if (fl_msg) note = fl_msg;
    else if (f->error) note = frf_files_error_text(f->error);
    else if (note) ;
    else if (f->other && !f->n) note = "Only .adf files of 880 KB or 1.76 MB can be used.";
    else if (!f->n) note = f->want ? "No .hdf files here." : "No .adf files here.";
    else if (f->want) note = "Enter: use it as a drive, or not. Then reset the Amiga.";
    else note = "Enter: insert, write-protected. Backspace: parent drawer.";
    wb_textn(c, LX + 2, MH - 16, note, (MW - 2 * LX - 4) / 8, PEN_BLACK);
}
static int fl_hit(int x, int y)
{
    if (y >= FL_BY && y < FL_BY + GH) return x >= LX && x < LX + FL_BW ? G_FPARENT : x >= LX + FL_BW + 12 && x < LX + 2 * FL_BW + 12 ? G_FCANCEL : G_NONE;
    if (y < FL_Y || y >= FL_Y + FL_H) return G_NONE;
    if (x >= FL_SX && x < FL_SX + 18) return y < FL_Y + 11 ? G_FUP : y >= FL_Y + FL_H - 11 ? G_FDOWN : G_FBAR;
    int r = (y - FL_Y - 2) / LROW;
    return x >= LX && x < LX + FL_W && y >= FL_Y + 2 && r < FL_ROWS && fl_top + r < frf_files.n && !fl_busy() ? G_FILE + r : G_NONE;
}
static void fl_slide(int y)
{
    int n = frf_files.n, room = FL_H - 26, h, k;
    if (n <= FL_ROWS) return;
    h = room * FL_ROWS / n; if (h < 9) h = 9;
    k = y - FL_Y - 13 - h / 2;
    fl_scroll(k <= 0 ? 0 : (k * (n - FL_ROWS) + (room - h) / 2) / (room - h));
}
static void fl_mouse_down(int g, int y)
{
    if (g >= G_FILE && g < G_FILE + FL_ROWS) { fl_msg = 0; fl_row = fl_top + g - G_FILE; }
    else if (g == G_FUP) fl_scroll(fl_top - 1);
    else if (g == G_FDOWN) fl_scroll(fl_top + 1);
    else if (g == G_FBAR) fl_slide(y);
}
static void fl_mouse_up(int g)
{
    if (g >= G_FILE && g < G_FILE + FL_ROWS) fl_choose();
    else if (g == G_FPARENT) { if (fl_has_parent()) fl_parent(); }
    else if (g == G_FCANCEL) fl_open = 0;
}
