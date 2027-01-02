/* SPDX-License-Identifier: GPL-2.0-only
 *
 * FAT16, FAT32 and exFAT, reading only, for the menu's list of ADF files; see
 * frf_files.h. Written top to bottom, and picks up where it left off whenever a
 * sector has come (READ). tests/test_files.c runs it on disk images.
 */
#undef _FORTIFY_SOURCE
#include "frf_files.h"
#include <string.h>

struct frf_files frf_files;
struct volume { uint8_t unit, type, spc; uint32_t fat, data, root, root_secs, clusters; };      /* type 16, 32, 64: exFAT; spc: a shift */
struct place { uint32_t cluster, size; uint8_t contig; uint8_t cut; };
static struct {
    int line, reading;
    const uint8_t *b;                                   /* what the last READ brought */
    struct volume vol[8], *v;
    struct place at[FRF_FILES_DEEP];
    uint32_t cand[24]; int ncand, i, gpt;
    unsigned unit; uint32_t lba, n;
    uint32_t c, left, steps, sec, secs;                 /* the chain being followed */
    uint32_t fat_lba; uint8_t fat[512];
    char lfn[FRF_FILES_NAME]; int lfn_ok, lfn_len; uint8_t lfn_sum;
    struct frf_file x; int x_more, x_got, x_len;        /* an exFAT entry, coming in pieces */
    uint8_t fail, look, drives, autom, kept_want, rdb; int vk, j, slot; uint32_t type, blocks;
} w;

static uint32_t l16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t l32(const uint8_t *p) { return l16(p) | l16(p + 2) << 16; }
static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static int same(const char *a, const char *b) { while (*a && lower(*a) == lower(*b)) { a++; b++; } return !*a && !*b; }

const char *frf_files_error_text(int e)
{
    switch (e) {
    case FE_NO_DRIVE: return "No USB stick found. Plug one in.";
    case FE_NO_FS:    return "The USB stick has no FAT32 or exFAT partition.";
    case FE_READ:     return "The USB stick could not be read.";
    case FE_DAMAGED:  return "The stick's file system is damaged.";
    case FE_DEEP:     return "Too many folders inside each other.";
    case FE_PIECES:   return "The file is in too many pieces. Copy it to an empty stick.";
    case FE_NO_AMIGA: return "No Amiga hard disk in this file.";
    case FE_FULL:     return "Four are the most. Choose one of them to take it out.";
    }
    return 0;
}
int frf_files_ask(int question, uint32_t index, uint8_t *image)
{
    struct frf_files *f = &frf_files;
    if (f->busy) return 0;
    if ((question == FQ_ENTER || question == FQ_LOAD || question == FQ_ATTACH) && index >= (uint32_t)f->n) return 0;
    f->what = index; f->image = image; f->error = 0; f->done = 0; f->loaded = 0;
    f->asked = (uint8_t)question;
    __atomic_store_n(&f->busy, (uint8_t)1, __ATOMIC_RELEASE);
    return 1;
}

/* a boot sector: what kind of volume, and where its parts are */
static int volume_of(const uint8_t *b, unsigned unit, uint32_t at, struct volume *v)
{
    if (b[510] != 0x55 || b[511] != 0xaa) return 0;
    v->unit = (uint8_t)unit;
    if (!memcmp(b + 3, "EXFAT   ", 8)) {
        if (b[108] != 9 || b[109] > 16) return 0;
        v->type = 64; v->spc = b[109]; v->fat = at + l32(b + 80); v->data = at + l32(b + 88);
        v->clusters = l32(b + 92); v->root = l32(b + 96); v->root_secs = 0;
        return v->clusters && v->root >= 2;
    }
    uint32_t spc = b[13], res = l16(b + 14), nf = b[16], re = l16(b + 17), tot = l16(b + 19), spf = l16(b + 22);
    if (l16(b + 11) != 512 || !spc || (spc & (spc - 1)) || !res || !nf || nf > 2) return 0;
    if (!tot) tot = l32(b + 32);
    if (!spf) spf = l32(b + 36);
    uint32_t rs = (re * 32 + 511) / 512, sys = res + nf * spf + rs;
    if (!spf || tot <= sys) return 0;
    for (v->spc = 0; 1u << v->spc < spc; ) v->spc++;
    v->clusters = (tot - sys) >> v->spc;
    if (v->clusters < 4085) return 0;                   /* FAT12 */
    v->type = v->clusters < 65525 ? 16 : 32;
    v->fat = at + res; v->data = at + sys;
    v->root = v->type == 32 ? l32(b + 44) : at + res + nf * spf; v->root_secs = v->type == 32 ? 0 : rs;
    return 1;
}
static uint32_t cluster_lba(uint32_t c) { return w.v->data + ((c - 2) << w.v->spc); }
static int cluster_ok(uint32_t c) { return c >= 2 && c - 2 < w.v->clusters; }
static uint32_t fat_shift(void) { return w.v->type == 16 ? 8 : 7; }     /* entries in a sector */
static uint32_t fat_entry(uint32_t c)
{
    const uint8_t *p = w.fat + (w.v->type == 16 ? (c & 255) * 2 : (c & 127) * 4);
    uint32_t e = w.v->type == 16 ? l16(p) : l32(p);
    if (w.v->type == 32) e &= 0x0fffffff;
    return cluster_ok(e) ? e : 0;                       /* 0: the last one (or no sense) */
}

/* ---- the entries of a folder */
static struct { int mode, got, nd, k, ret; const char *seek; uint32_t from; struct frf_file hit; struct { char name[28]; uint32_t cluster; } dir[64]; } sf;
static void take(const struct frf_file *e)
{
    struct frf_files *f = &frf_files;
    if (sf.mode == 1) {                                                 /* the folders in a drive's root */
        if (e->kind == FK_DIR && e->name[0] != '.' && strlen(e->name) < sizeof sf.dir[0].name && sf.nd < 64) {
            strcpy(sf.dir[sf.nd].name, e->name); sf.dir[sf.nd++].cluster = e->cluster;
        }
        return;
    }
    if (sf.mode == 2) { if (!sf.got && same(e->name, sf.seek)) { sf.hit = *e; sf.got = 1; } return; }
    int l = (int)strlen(e->name);
    if (e->name[0] == '.' || f->n >= FRF_FILES_MAX) return;
    if (e->kind == FK_ADF) {
        if (l < 5 || !same(e->name + l - 4, f->want ? ".hdf" : ".adf")) return;
        if (f->want) { if (e->blocks < 128) { f->other++; return; } }
        else if (e->size != 901120u && e->size != 1802240u) { f->other++; return; }
    } else if (same(e->name, "System Volume Information") || same(e->name, "$RECYCLE.BIN")) return;
    f->f[f->n] = *e;
    if (e->kind == FK_ADF) { f->f[f->n].name[l - 4] = 0; if (f->want) f->f[f->n].kind = FK_HDF; }
    f->n++;
}
static char sayable(uint32_t u) { return u >= 32 && u < 127 ? (char)u : '_'; }
/* a name that is too long keeps its end: that is where .adf and "Disk 2" are */
static void put_name(char *d, int i, uint32_t u, int len)
{
    int room = FRF_FILES_NAME - 1, cut = len > room ? len - room : 0;
    if (cut) { if (i < 20) d[i] = sayable(u); else if (i == 20) d[20] = '~'; else if (i - cut > 20) d[i - cut] = sayable(u); }
    else if (i < room) d[i] = sayable(u);
}
static int fat_entries(const uint8_t *b, uint32_t bytes)                /* 1: the end */
{
    for (; bytes >= 32; bytes -= 32, b += 32) {
        if (!b[0]) return 1;
        if (b[0] == 0xe5) { w.lfn_ok = 0; continue; }
        if ((b[11] & 0x3f) == 0x0f) {                                   /* 13 characters of a long name, last piece first */
            static const uint8_t pos[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
            int seq = b[0] & 0x1f;
            if (b[0] & 0x40) {
                int k = 0; while (k < 13 && l16(b + pos[k])) k++;
                memset(w.lfn, 0, sizeof w.lfn);
                w.lfn_len = (seq - 1) * 13 + k; w.lfn_sum = b[13]; w.lfn_ok = seq;
            }
            if (!seq || w.lfn_ok != seq || b[13] != w.lfn_sum) { w.lfn_ok = 0; continue; }
            for (int k = 0; k < 13; k++) { int i = (seq - 1) * 13 + k; if (i < w.lfn_len) put_name(w.lfn, i, l16(b + pos[k]), w.lfn_len); }
            w.lfn_ok = seq == 1 ? 100 : seq - 1;                        /* 100: whole */
            continue;
        }
        struct frf_file e;
        uint8_t sum = 0;
        memset(&e, 0, sizeof e);
        for (int k = 0; k < 11; k++) sum = (uint8_t)((sum >> 1 | sum << 7) + b[k]);
        if (w.lfn_ok == 100 && sum == w.lfn_sum) memcpy(e.name, w.lfn, sizeof e.name);
        else {
            int o = 0;
            for (int k = 0; k < 8 && b[k] != ' '; k++) e.name[o++] = b[12] & 8 ? lower(sayable(b[k])) : sayable(b[k]);
            if (b[8] != ' ') e.name[o++] = '.';
            for (int k = 8; k < 11 && b[k] != ' '; k++) e.name[o++] = b[12] & 16 ? lower(sayable(b[k])) : sayable(b[k]);
        }
        w.lfn_ok = 0;
        if (b[11] & 0x0e) continue;                                     /* hidden, system, the volume's name */
        e.kind = b[11] & 0x10 ? FK_DIR : FK_ADF;
        e.cluster = l16(b + 26) | (w.v->type == 32 ? l16(b + 20) << 16 : 0); e.size = l32(b + 28); e.blocks = e.size >> 9;
        take(&e);
    }
    return 0;
}
static int exfat_entries(const uint8_t *b, uint32_t bytes)
{
    for (; bytes >= 32; bytes -= 32, b += 32) {
        if (!b[0]) return 1;
        if (b[0] == 0x85) {
            memset(&w.x, 0, sizeof w.x);
            w.x_more = b[1]; w.x_got = 0; w.x_len = 0;
            w.x.kind = l16(b + 4) & 0x10 ? FK_DIR : FK_ADF;
            if (l16(b + 4) & 6) w.x_more = 0;
        } else if (b[0] == 0xc0 && w.x_more) {
            w.x_len = b[3]; w.x.contig = b[1] >> 1 & 1; w.x.cluster = l32(b + 20);
            w.x.size = l32(b + 28) ? 0xffffffffu : l32(b + 24); w.x.blocks = l32(b + 28) >> 9 ? 0 : l32(b + 28) << 23 | l32(b + 24) >> 9;
            w.x_more--;
        } else if (b[0] == 0xc1 && w.x_more) {
            for (int k = 0; k < 15 && w.x_got < w.x_len; k++, w.x_got++) put_name(w.x.name, w.x_got, l16(b + 2 + 2 * k), w.x_len);
            if (!--w.x_more) take(&w.x);
        } else if (!(b[0] & 0x80)) w.x_more = 0;
    }
    return 0;
}
/* folders first, then by name; numbers in names by their value: Disk 2 before Disk 10 */
static int after(const struct frf_file *x, const struct frf_file *y)
{
    if (x->kind != y->kind) return x->kind > y->kind;
    const char *a = x->name, *b = y->name;
    while (*a && *b) {
        if (*a >= '0' && *a <= '9' && *b >= '0' && *b <= '9') {
            const char *p = a, *q = b; int la = 0, lb = 0;
            while (*p == '0') p++;
            while (*q == '0') q++;
            while (p[la] >= '0' && p[la] <= '9') la++;
            while (q[lb] >= '0' && q[lb] <= '9') lb++;
            if (la != lb) return la > lb;
            for (int i = 0; i < la; i++) if (p[i] != q[i]) return p[i] > q[i];
            a = p + la; b = q + lb;
            continue;
        }
        if (lower(*a) != lower(*b)) return lower(*a) > lower(*b);
        a++; b++;
    }
    return *a != 0 && !*b;
}
static void sort(void)
{
    struct frf_files *f = &frf_files;
    for (int gap = f->n / 2; gap > 0; gap /= 2)
        for (int i = gap; i < f->n; i++) {
            struct frf_file t = f->f[i];
            int j = i;
            for (; j >= gap && after(&f->f[j - gap], &t); j -= gap) f->f[j] = f->f[j - gap];
            f->f[j] = t;
        }
}
static void path_add(const char *s)
{
    char *p = frf_files.path;
    size_t n = strlen(p), l = strlen(s);
    if (n && n + 3 < sizeof frf_files.path) { p[n++] = ' '; p[n++] = '/'; p[n++] = ' '; }
    for (size_t i = 0; i < l && n < sizeof frf_files.path - 1; i++) p[n++] = s[i];
    p[n] = 0;
}
static void volume_name(int k, char *o)
{
    static const char *const kind[] = { "FAT16", "FAT32", "exFAT" };
    const char *s = kind[w.vol[k].type == 16 ? 0 : w.vol[k].type == 32 ? 1 : 2];
    uint32_t mb = w.vol[k].clusters >> (11 - (w.vol[k].spc > 11 ? 11 : w.vol[k].spc)), v = mb >= 10000 ? mb / 1000 : mb;
    char d[12]; int nd = 0;
    memcpy(o, "USB ", 4); o += 4; *o++ = (char)('1' + k); *o++ = ' '; *o++ = ' ';
    while (*s) *o++ = *s++;
    *o++ = ' '; *o++ = ' ';
    do d[nd++] = (char)('0' + v % 10); while (v /= 10);
    while (nd) *o++ = d[--nd];
    memcpy(o, mb >= 10000 ? " GB" : " MB", 4);
}

#define READ(u, l, k)  do { w.unit = (u); w.lba = (l); w.n = (k); w.reading = 1; w.line = __LINE__; return; case __LINE__: \
                            if (!w.b) FAIL(FE_READ); } while (0)
#define FAIL(e)        do { w.fail = (e); goto out; } while (0)
/* the FAT sector with c's entry */
#define NEXT(c_)       do { w.lba = w.v->fat + ((c_) >> fat_shift()); \
                            if (w.lba != w.fat_lba) { READ(w.v->unit, w.lba, 1); memcpy(w.fat, w.b, 512); w.fat_lba = w.lba; } \
                            (c_) = fat_entry(c_); } while (0)

static int hdf_slot(const struct frf_file *e)          /* its own one, one of that name whose drive has gone, a free one */
{
    struct frf_files *f = &frf_files;
    for (int k = 0; k < FRF_FILES_HDFS; k++) if (f->hdf[k].on && f->hdf[k].unit == w.v->unit && f->hdf[k].cluster == e->cluster) return k;
    for (int k = 0; k < FRF_FILES_HDFS; k++) if (!f->hdf[k].on && f->hdf[k].name[0] && same(f->hdf[k].name, e->name)) return k;
    for (int k = 0; k < FRF_FILES_HDFS; k++) if (!f->hdf[k].on && !f->hdf[k].name[0]) return k;
    for (int k = 0; k < FRF_FILES_HDFS; k++) if (!f->hdf[k].on) return k;
    return -1;
}
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static int amiga_fs(uint32_t t)                        /* DOS, PFS, PDS, SFS, muFS and their kin */
{
    uint32_t k = t >> 8;
    return k == 0x444f53 || k == 0x504653 || k == 0x504453 || k == 0x534653 || k == 0x6d7546 || k == 0x6d7550 || k == 0x414653;
}
static void run(void)
{
    struct frf_files *f = &frf_files;
    switch (w.line) {
    case 0:
        w.fail = 0; w.look = 0; w.autom = 0;
        if (f->asked == FQ_AUTO) { w.autom = 1; w.kept_want = f->want; f->want = 1; goto scan; }
        if (f->asked == FQ_SCAN) goto scan;
        if (!w.v && f->asked != FQ_ENTER) FAIL(FE_NO_DRIVE);
        if (f->asked == FQ_LOAD) goto load;
        if (f->asked == FQ_ATTACH) { w.j = (int)f->what; goto attach; }
        if (f->asked == FQ_UP) {
            if (!f->depth) { if (f->volumes > 1) goto volumes; goto list; }
            f->path[w.at[f->depth].cut] = 0;
            f->depth--;
            goto list;
        }
        if (f->f[f->what].kind == FK_VOLUME) { w.i = (int)f->f[f->what].cluster; goto open; }
        w.i = (int)f->what;
        goto enter;

scan:
        f->n = f->other = f->volumes = f->depth = 0; f->path[0] = 0; w.v = 0; w.fat_lba = 0xffffffffu; w.drives = 0;
        for (w.unit = 0; w.unit < 8; w.unit++) {
            if (!frf_msc_unit_sectors(w.unit)) continue;
            w.drives++; w.ncand = 0; w.gpt = 0;
            READ(w.unit, 0, 1);
            {
                struct volume t;
                if (volume_of(w.b, w.unit, 0, &t)) w.cand[w.ncand++] = 0;
                else if (w.b[510] == 0x55 && w.b[511] == 0xaa)
                    for (int k = 0; k < 4; k++) {
                        const uint8_t *e = w.b + 446 + 16 * k;
                        if (e[4] == 0xee) w.gpt = 1;
                        else if (e[4] && l32(e + 8)) w.cand[w.ncand++] = l32(e + 8);
                    }
            }
            if (w.gpt) {
                READ(w.unit, 1, 1);
                if (!memcmp(w.b, "EFI PART", 8) && l32(w.b + 84) == 128 && !l32(w.b + 76)) {
                    READ(w.unit, l32(w.b + 72), 4);
                    for (int k = 0; k < 16 && w.ncand < 20; k++) {
                        const uint8_t *e = w.b + 128 * k;
                        if (l32(e) | l32(e + 4)) if (!l32(e + 36)) w.cand[w.ncand++] = l32(e + 32);
                    }
                }
            }
            for (w.i = 0; w.i < w.ncand; w.i++) {
                if (w.cand[w.i] >= frf_msc_unit_sectors(w.unit)) continue;
                READ(w.unit, w.cand[w.i], 1);
                if (f->volumes < 8 && volume_of(w.b, w.unit, w.cand[w.i], &w.vol[f->volumes])) f->volumes++;
            }
        }
        if (!f->volumes) FAIL(w.drives ? FE_NO_FS : FE_NO_DRIVE);
        if (w.autom) { w.vk = 0; goto auto_volume; }
        if (f->volumes == 1) { w.i = 0; goto open; }
volumes:
        f->n = f->volumes; f->other = f->depth = 0; f->path[0] = 0; w.v = 0;
        for (int k = 0; k < f->volumes; k++) {
            f->f[k] = (struct frf_file){ .kind = FK_VOLUME, .cluster = (uint32_t)k };
            volume_name(k, f->f[k].name);
        }
        goto out;

open:                                                                   /* a volume; into its ADF folder when it has one */
        w.v = &w.vol[w.i]; w.fat_lba = 0xffffffffu;
        f->depth = 0; f->path[0] = 0;
        { char t[FRF_FILES_NAME]; volume_name(w.i, t); t[5] = 0; path_add(t); }
        w.at[0].cluster = w.v->root; w.at[0].contig = 0; w.at[0].size = 0xffffffffu;
        w.look = 1;
        goto list;

enter:
        if (f->depth + 1 >= FRF_FILES_DEEP) FAIL(FE_DEEP);
        if (!cluster_ok(f->f[w.i].cluster)) FAIL(FE_DAMAGED);
        f->depth++;
        w.at[f->depth].cluster = f->f[w.i].cluster; w.at[f->depth].contig = f->f[w.i].contig;
        w.at[f->depth].size = w.v->type == 64 ? f->f[w.i].size : 0xffffffffu;
        w.at[f->depth].cut = (uint8_t)strlen(f->path);
        path_add(f->f[w.i].name);

list:
        f->n = f->other = 0; w.lfn_ok = 0; w.x_more = 0; w.steps = 0;
        w.c = w.at[f->depth].cluster; w.left = w.at[f->depth].size;
        if (!f->depth && w.v->root_secs) {                              /* FAT16's root is not made of clusters */
            for (w.sec = 0; w.sec < w.v->root_secs; w.sec += w.n) {
                READ(w.v->unit, w.v->root + w.sec, w.v->root_secs - w.sec < 16 ? w.v->root_secs - w.sec : 16);
                if (fat_entries(w.b, w.n * 512)) break;
            }
        } else while (w.c) {
            if (!cluster_ok(w.c) || ++w.steps > 65536) FAIL(FE_DAMAGED);
            for (w.sec = 0; w.sec < 1u << w.v->spc && w.left; w.sec += w.n) {
                READ(w.v->unit, cluster_lba(w.c) + w.sec, (1u << w.v->spc) - w.sec < 16 ? (1u << w.v->spc) - w.sec : 16);
                if ((w.v->type == 64 ? exfat_entries : fat_entries)(w.b, w.n * 512)) { w.left = 0; break; }
                if (w.left != 0xffffffffu) w.left = w.left > w.n * 512 ? w.left - w.n * 512 : 0;
            }
            if (!w.left) break;
            if (w.at[f->depth].contig) w.c++; else NEXT(w.c);
        }
        if (w.look) {
            w.look = 0;
            for (w.i = 0; w.i < f->n; w.i++) if (f->f[w.i].kind == FK_DIR && same(f->f[w.i].name, f->want ? "HDF" : "ADF")) goto enter;
        }
        sort();
        if (w.autom) { if (f->depth) goto auto_folder; w.vk++; goto auto_volume; }
        goto out;

auto_volume:                                                            /* every .hdf in the HDF folder of each volume */
        if (w.vk >= f->volumes) { w.vk = 0; goto folders; }
        w.i = w.vk;
        goto open;
auto_folder:
        for (w.j = 0; w.j < f->n; w.j++) {
            if (f->f[w.j].kind != FK_HDF) continue;
            goto attach;
auto_next:  ;
        }
        w.vk++;
        goto auto_volume;

        /* folders AmigaOS can start from: those with S/Startup-Sequence in them. On the first FAT partition of a drive */
folders:
        sf.mode = 0;
        if (w.vk >= f->volumes) goto out;
        w.v = &w.vol[w.vk]; w.fat_lba = 0xffffffffu;
        if (w.v->type == 64 || (w.vk && w.vol[w.vk - 1].unit == w.v->unit)) goto folders_next;
        sf.nd = 0; sf.mode = 1; sf.from = w.v->root_secs ? 0 : w.v->root; sf.ret = 0;
        goto walk;
folders_known:
        for (sf.k = -1; sf.k < sf.nd; sf.k++) {
            sf.mode = 2; sf.seek = "S"; sf.from = sf.k < 0 ? (w.v->root_secs ? 0 : w.v->root) : sf.dir[sf.k].cluster; sf.ret = 1;
            goto walk;
folder_s:
            if (!sf.got || sf.hit.kind != FK_DIR) continue;
            sf.seek = "Startup-Sequence"; sf.from = sf.hit.cluster; sf.ret = 2;
            goto walk;
folder_script:
            if (sf.got && sf.hit.kind != FK_DIR && !frf_folder_add(w.v->unit, sf.k < 0 ? "" : sf.dir[sf.k].name)) break;
        }
folders_next:
        w.vk++;
        goto folders;
walk:                                                                   /* one folder's entries to take(); 0: FAT16's root */
        w.lfn_ok = 0; sf.got = 0; w.steps = 0;
        if (!sf.from) {
            for (w.sec = 0; w.sec < w.v->root_secs; w.sec += w.n) {
                READ(w.v->unit, w.v->root + w.sec, w.v->root_secs - w.sec < 16 ? w.v->root_secs - w.sec : 16);
                if (fat_entries(w.b, w.n * 512)) break;
            }
        } else for (w.c = sf.from; cluster_ok(w.c) && ++w.steps < 4096; ) {
            for (w.sec = 0, w.left = 1; w.sec < 1u << w.v->spc; w.sec += w.n) {
                READ(w.v->unit, cluster_lba(w.c) + w.sec, (1u << w.v->spc) - w.sec < 16 ? (1u << w.v->spc) - w.sec : 16);
                if (fat_entries(w.b, w.n * 512) || (sf.mode == 2 && sf.got)) { w.left = 0; break; }
            }
            if (!w.left) break;
            NEXT(w.c);
        }
        if (sf.ret == 0) goto folders_known;
        if (sf.ret == 1) goto folder_s;
        goto folder_script;

attach:
        if (f->f[w.j].kind != FK_HDF) FAIL(FE_DAMAGED);
        w.slot = hdf_slot(&f->f[w.j]);
        if (w.slot < 0) { if (w.autom) goto auto_next; FAIL(FE_FULL); }
        if (f->hdf[w.slot].on) {                                        /* once more: out with it */
            if (w.autom) goto auto_next;
            f->hdf[w.slot].on = 0; f->hdf[w.slot].name[0] = 0; frf_hdf_drop((unsigned)w.slot);
            goto out;
        }
        if (!frf_hdf_begin((unsigned)w.slot, w.v->unit)) goto bad_file;
        w.fail = 0; w.c = f->f[w.j].cluster; w.blocks = f->f[w.j].blocks; w.steps = 0;
        while (w.blocks) {
            if (!cluster_ok(w.c) || ++w.steps > 0x800000) { w.fail = FE_DAMAGED; goto bad_file; }
            w.secs = 1u << w.v->spc;
            if (w.secs > w.blocks) w.secs = w.blocks;
            if (!frf_hdf_add((unsigned)w.slot, cluster_lba(w.c), w.secs)) { w.fail = FE_PIECES; goto bad_file; }
            w.blocks -= w.secs;
            if (!w.blocks) break;
            if (f->f[w.j].contig) w.c++; else NEXT(w.c);
        }
        w.rdb = 0; w.type = 0;
        for (w.sec = 0; w.sec < 16 && !w.rdb; w.sec++) {
            READ(w.v->unit, frf_hdf_lba((unsigned)w.slot, w.sec), 1);
            if (!w.sec) w.type = be32(w.b);
            if (be32(w.b) == 0x5244534b) w.rdb = 1;
        }
        if (!w.rdb && !amiga_fs(w.type)) { w.fail = FE_NO_AMIGA; goto bad_file; }
        if (!f->hdf[w.slot].name[0] || !same(f->hdf[w.slot].name, f->f[w.j].name)) f->hdf[w.slot].boot = (uint8_t)same(f->f[w.j].name, "boot");
        if (!frf_hdf_end((unsigned)w.slot, w.rdb, w.type, f->hdf[w.slot].boot)) { w.fail = FE_FULL; goto bad_file; }
        memcpy(f->hdf[w.slot].name, f->f[w.j].name, FRF_FILES_NAME);
        f->hdf[w.slot].ro = (uint8_t)frf_hdf_kept_ro(f->hdf[w.slot].name); f->hdf[w.slot].todo = 0; frf_hdf_write((unsigned)w.slot, !f->hdf[w.slot].ro);
        f->hdf[w.slot].unit = w.v->unit; f->hdf[w.slot].cluster = f->f[w.j].cluster; f->hdf[w.slot].on = 1;
        if (w.autom) goto auto_next;
        goto out;
bad_file:                                                               /* the others can still be good */
        if (w.autom) { w.fail = 0; goto auto_next; }
        goto out;

load:
        w.i = (int)f->what; w.c = f->f[w.i].cluster; w.left = f->f[w.i].size; w.steps = 0;
        if (f->f[w.i].kind != FK_ADF || !f->image) FAIL(FE_DAMAGED);
        while (w.left) {
            if (!cluster_ok(w.c) || ++w.steps > 65536) FAIL(FE_DAMAGED);
            for (w.sec = 0; w.sec < 1u << w.v->spc && w.left; w.sec += w.n) {
                w.secs = (1u << w.v->spc) - w.sec;
                if (w.secs > 16) w.secs = 16;
                if (w.secs > w.left / 512) w.secs = w.left / 512;       /* an image is whole sectors */
                READ(w.v->unit, cluster_lba(w.c) + w.sec, w.secs);
                memcpy(f->image + f->done, w.b, w.n * 512);
                f->done += w.n * 512; w.left -= w.n * 512;
            }
            if (!w.left) break;
            if (f->f[w.i].contig) w.c++; else NEXT(w.c);
        }
        f->loaded = 1;
    }
out:
    sf.mode = 0;
    /* what was on the screen is no longer true (a folder too deep was not opened, and a file has its own message) */
    if (w.autom) { f->want = w.kept_want; f->n = f->other = f->depth = 0; f->path[0] = 0; w.v = 0; w.fail = 0; f->autodone = 1; f->media++; }
    else if (w.fail && w.fail != FE_DEEP && f->asked != FQ_LOAD && f->asked != FQ_ATTACH) { f->n = f->other = f->depth = 0; f->path[0] = 0; w.v = 0; }
    f->error = w.fail;
    w.line = 0;
    __atomic_store_n(&f->busy, (uint8_t)0, __ATOMIC_RELEASE);
}

/* What the menu wants of a hard disk file waits until nothing has been read or written for three seconds: a file system has
 * written by then what it had. */
static void hdf_todo(void)
{
    extern int frf_msc_quiet(void);
    static uint64_t since, hz; uint64_t now; int any = 0;
    for (int k = 0; k < FRF_FILES_HDFS; k++) any |= frf_files.hdf[k].todo;
    __asm__ volatile("mrs %0, CNTVCT_EL0" : "=r"(now));
    if (!hz) __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(hz));
    if (!any || !since || !frf_msc_quiet() || __atomic_load_n(&frf_files.busy, __ATOMIC_ACQUIRE)) { since = now; return; }
    if (now - since < 3u * hz) return;
    for (unsigned k = 0; k < FRF_FILES_HDFS; k++) {
        struct frf_hdf *h = &frf_files.hdf[k];
        const uint8_t what = __atomic_exchange_n(&h->todo, 0, __ATOMIC_ACQ_REL);
        if (!what || !h->on) continue;
        if (what == 1) frf_hdf_write(k, !h->ro);
        else { h->on = 0; h->name[0] = 0; h->boot = 0; frf_hdf_drop(k); }
    }
}

/* once per round of the USB core's loop */
void frf_files_service(void)
{
    hdf_todo();
    static uint32_t media; static int again;
    if (media != frf_msc_media()) {
        media = frf_msc_media(); frf_files.media++;
        for (int k = 0; k < FRF_FILES_HDFS; k++) if (frf_files.hdf[k].on && !frf_msc_unit_sectors(frf_files.hdf[k].unit)) { frf_files.hdf[k].on = 0; again = 1; }
    }
    /* a drive that was there at the start, or one that had hard disk files in use and is back */
    if ((!frf_files.autodone || again) && frf_msc_settled() && !__atomic_load_n(&frf_files.busy, __ATOMIC_ACQUIRE)) { again = 0; frf_files_ask(FQ_AUTO, 0, 0); }
    if (!__atomic_load_n(&frf_files.busy, __ATOMIC_ACQUIRE)) return;
    if (w.reading == 1) { if (frf_msc_host_read(w.unit, w.lba, w.n)) w.reading = 2; else if (!frf_msc_unit_sectors(w.unit)) { w.reading = 0; w.b = 0; run(); } return; }
    if (w.reading == 2) {
        const uint8_t *d = 0;
        int r = frf_msc_host_poll(&d);
        if (!r) return;
        w.reading = 0; w.b = r > 0 ? d : 0;
    }
    run();
}
