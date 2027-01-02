/* SPDX-License-Identifier: GPL-2.0-or-later
 * The menu's settings, kept on the SD card. They live in one block of 512 bytes inside the kernel's own file, which the
 * Pi loads at power-on anyway. The ARM side puts a new block into the shared board (struct frf_um_save); this task finds
 * the file in the card's FAT partition and writes the block over the old one, with the SD driver AmigaOS uses itself.
 * Nothing is written but a sector that was read just before and starts with this kernel's own mark. */
#include <devices/timer.h>
#include <dos/dosextens.h>

struct Save {
    struct IOStdReq *io;
    ULONG fat_at, part, spc, fat, root, data, clusters; int fat32;
    UBYTE *dir, *tab, *buf;             /* a sector each */
};
static ULONG le16(const UBYTE *p) { return p[0] | (ULONG)p[1] << 8; }
static ULONG le32(const UBYTE *p) { return le16(p) | le16(p + 2) << 16; }
static int s_io(struct Save *s, int write, ULONG lba, UBYTE *b)
{
    struct IOStdReq *io = s->io;
    io->io_Command = write ? TD_WRITE64 : TD_READ64;
    io->io_Data = b; io->io_Length = 512; io->io_Offset = lba << 9; io->io_Actual = lba >> 23;
    return DoIO((struct IORequest *)io);
}
static int s_same(const UBYTE *a, const volatile UBYTE *b, ULONG n) { while (n--) if (*a++ != *b++) return 0; return 1; }
static ULONG s_next(struct Save *s, ULONG c)            /* the cluster after c; 0: none */
{
    ULONG o = s->fat32 ? c * 4u : c * 2u, at = s->fat + (o >> 9), v;
    if (at != s->fat_at) { s->fat_at = 0; if (s_io(s, 0, at, s->tab)) return 0; s->fat_at = at; }
    v = s->fat32 ? le32(s->tab + (o & 511u)) & 0x0fffffffu : le16(s->tab + (o & 511u));
    return v >= 2 && v < s->clusters + 2 ? v : 0;
}
static int s_volume(struct Save *s, ULONG at)           /* a FAT16 or FAT32 file system of 512-byte sectors? */
{
    UBYTE *b = s->buf; ULONG rsv, n, ents, total, size;
    if (s_io(s, 0, at, b) || b[510] != 0x55 || b[511] != 0xaa || le16(b + 11) != 512) return 0;
    s->spc = b[13]; rsv = le16(b + 14); n = b[16]; ents = le16(b + 17);
    if (!s->spc || (s->spc & (s->spc - 1)) || !rsv || !n || n > 2) return 0;
    total = le16(b + 19); if (!total) total = le32(b + 32);
    size = le16(b + 22); s->fat32 = !size; if (!size) size = le32(b + 36);
    s->part = at; s->fat = at + rsv; s->fat_at = 0;
    s->data = s->fat + n * size + ((ents * 32u + 511u) >> 9);
    if (!size || total <= s->data - at) return 0;
    s->clusters = (total - (s->data - at)) / s->spc;
    if (!s->fat32 && s->clusters < 4085) return 0;      /* FAT12 */
    if ((s->clusters + 2) * (s->fat32 ? 4u : 2u) > size * 512u) return 0;
    s->root = s->fat32 ? le32(b + 44) : 0;
    return !s->fat32 || (s->root >= 2 && s->root < s->clusters + 2);
}
/* one file: is the sector at `off` our block? then the new one goes there. 0 no, 1 written, else what went wrong */
static ULONG s_file(struct Save *s, const UBYTE *e, volatile struct frf_um_save *w)
{
    ULONG c = le16(e + 26) | (s->fat32 ? le16(e + 20) << 16 : 0), sec = w->offset >> 9, n = sec / s->spc, at; BYTE err;
    if (c < 2 || c >= s->clusters + 2) return 0;
    while (n--) if (!(c = s_next(s, c))) return 0;
    at = s->data + (c - 2) * s->spc + (sec & (s->spc - 1));
    if (s_io(s, 0, at, s->buf)) return FRF_SAVE_IO;
    if (!s_same(s->buf, w->block, 64)) return 0;
    for (ULONG i = 0; i < 512; i++) s->buf[i] = w->block[i];
    err = s_io(s, 1, at, s->buf);
    if (err) return err == TDERR_WriteProt ? FRF_SAVE_LOCKED : FRF_SAVE_IO;
    s->io->io_Command = CMD_UPDATE; s->io->io_Length = 0; DoIO((struct IORequest *)s->io);
    for (ULONG i = 0; i < 512; i++) s->buf[i] = 0;
    if (s_io(s, 0, at, s->buf) || !s_same(s->buf, w->block, 512)) return FRF_SAVE_IO;
    return FRF_SAVE_OK;
}
/* The kernel can be in any folder (os_prefix= or kernel=folder/... in config.txt): all of them are looked through, the root
 * first, each one's folders after it. */
#define S_FOLDERS 256u
static ULONG s_files(struct Save *s, volatile struct frf_um_save *w, ULONG *todo)
{
    ULONG n = 1, k, r, best = 0;
    todo[0] = s->root;                                  /* 0: FAT16's own place for it, between the FATs and the data */
    for (k = 0; k < n; k++) {
        ULONG c = todo[k], first, left = s->spc, guard = 0, end = 0;
        if (!c) {
            if (s_io(s, 0, s->part, s->dir)) return FRF_SAVE_IO;
            left = (le16(s->dir + 17) * 32u + 511u) >> 9;
        }
        do {
            first = c ? s->data + (c - 2) * s->spc : s->data - left;
            for (ULONG i = 0; i < left && !end; i++) {
                if (s_io(s, 0, first + i, s->dir)) return FRF_SAVE_IO;
                for (const UBYTE *e = s->dir; e < s->dir + 512; e += 32) {
                    if (!e[0]) { end = 1; break; }
                    if (e[0] == 0xe5 || (e[11] & 0x08)) continue;
                    if (e[11] & 0x10) {
                        ULONG d = le16(e + 26) | (s->fat32 ? le16(e + 20) << 16 : 0);
                        if (e[0] != '.' && d >= 2 && d < s->clusters + 2 && n < S_FOLDERS) todo[n++] = d;
                        continue;
                    }
                    if (le32(e + 28) < w->offset + 512u) continue;
                    r = s_file(s, e, w);                /* a copy under another name gets it too */
                    if (r > FRF_SAVE_OK) return r;
                    if (r) best = r;
                }
            }
        } while (c && !end && ++guard < 4096 && (c = s_next(s, c)));
    }
    return best;
}
static ULONG s_save(volatile struct frf_um_save *w)
{
    static const char *const dev[2] = { "brcm-emmc.device", "brcm-sdhc.device" };
    struct Save s; struct MsgPort *port; UBYTE *mem; ULONG r = FRF_SAVE_NO_CARD, k;
    ULONG part[5];
    port = CreateMsgPort(); if (!port) return r;
    s.io = (struct IOStdReq *)CreateIORequest(port, sizeof *s.io);
    mem = AllocMem(2048 + S_FOLDERS * 4, MEMF_PUBLIC);
    if (s.io && mem) for (k = 0; k < 2; k++) {
        s.dir = (UBYTE *)(((ULONG)mem + 63u) & ~63u); s.tab = s.dir + 512; s.buf = s.tab + 512;
        if (OpenDevice((STRPTR)dev[k], 0, (struct IORequest *)s.io, 0)) continue;
        if (!s_io(&s, 0, 0, s.buf)) {
            r = FRF_SAVE_NO_FILE; part[0] = 0;
            for (ULONG i = 0; i < 4; i++) {
                const UBYTE *p = s.buf + 446 + 16 * i, t = p[4];
                part[i + 1] = t == 4 || t == 6 || t == 0xb || t == 0xc || t == 0xe ? le32(p + 8) : 0;
            }
            if (s.buf[510] != 0x55 || s.buf[511] != 0xaa) for (ULONG i = 1; i < 5; i++) part[i] = 0;
            for (ULONG i = 0; i < 5; i++) {
                ULONG v;
                if ((i && !part[i]) || !s_volume(&s, part[i])) continue;
                v = s_files(&s, w, (ULONG *)(mem + 2048));
                if (v) { r = v; break; }
            }
        }
        CloseDevice((struct IORequest *)s.io);
        if (r != FRF_SAVE_NO_CARD) break;
    }
    if (mem) FreeMem(mem, 2048 + S_FOLDERS * 4);
    if (s.io) DeleteIORequest((struct IORequest *)s.io);
    DeleteMsgPort(port);
    return r;
}
/* ---- the alerts: number, who, and the return addresses on the stack, for the menu ------------------------------ */
static void a_text(char *to, const UBYTE *from, ULONG n) { ULONG i = 0; for (; i < 27 && i < n && from[i]; i++) to[i] = (char)from[i]; to[i] = 0; }
static void __attribute__((used, noinline)) heard(ULONG *r asm("a0"), struct frf_um_alerts *w asm("a1"))
{
    struct ExecBase *SysBase = EXEC_BASE_NAME;          /* r: d0-d7, a0-a6, the return address, the stack */
    struct Task *t = SysBase->ThisTask;
    ULONG c = w->count, *sp = r + 15, n = 0;
    struct frf_um_alert *a = c ? &w->a[(c - 1) % FRF_ALERTS] : 0;
    if (w->magic != FRF_UM_ALERT_MAGIC) return;
    if (a && a->num == r[7] && a->task == (ULONG)t && a->pc[0] == sp[0]) { a->times++; return; }
    a = &w->a[c % FRF_ALERTS];
    a->num = r[7]; a->times = 1; a->task = (ULONG)t; a->a5 = r[13];
    a->name[0] = a->cmd[0] = 0;
    for (ULONG i = 0; i < 14; i++) a->pc[i] = 0;
    a->pc[n++] = sp[0];
    if (t) {
        const UWORD *p = (const UWORD *)(sp + 1), *end = (const UWORD *)t->tc_SPUpper;
        if ((ULONG)p >= (ULONG)t->tc_SPLower && p < end) {
            if (end > p + 512) end = p + 512;
            for (; p + 1 < end && n < 14; p++) {        /* what a jsr or bsr could have left there */
                ULONG v = *(const ULONG *)p; const UWORD *q;
                if ((v & 1) || v < 0x1000 || !TypeOfMem((APTR)v) && !(v >= 0xe00000 && v < 0x1000000)) continue;
                q = (const UWORD *)v;
                if ((q[-2] & 0xffc0) == 0x4e80 || (q[-3] & 0xffc0) == 0x4e80 || (q[-1] & 0xffc0) == 0x4e80 ||
                    (q[-1] & 0xff00) == 0x6100 || q[-2] == 0x6100) a->pc[n++] = v;
            }
        }
        if (t->tc_Node.ln_Name) a_text(a->name, (UBYTE *)t->tc_Node.ln_Name, 27);
        if (t->tc_Node.ln_Type == NT_PROCESS) {
            struct CommandLineInterface *cli = BADDR(((struct Process *)t)->pr_CLI);
            const UBYTE *b = cli ? BADDR(cli->cli_CommandName) : 0;
            if (b) a_text(a->cmd, b + 1, b[0]);
        }
    }
    w->count = c + 1;
}
static void listen_in(struct ExecBase *SysBase, struct frf_um_alerts *w)
{
    UWORD *p = AllocMem(32, MEMF_PUBLIC); ULONG old;
    if (!p) return;
    w->count = 0; w->magic = FRF_UM_ALERT_MAGIC;
    p[0] = 0x48e7; p[1] = 0xfffe;                       /* movem.l d0-d7/a0-a6,-(sp) */
    p[2] = 0x204f;                                      /* move.l sp,a0 */
    p[3] = 0x227c; *(ULONG *)(p + 4) = (ULONG)w;        /* move.l #w,a1 */
    p[6] = 0x4eb9; *(ULONG *)(p + 7) = (ULONG)heard;    /* jsr heard */
    p[9] = 0x4cdf; p[10] = 0x7fff;                      /* movem.l (sp)+,d0-d7/a0-a6 */
    p[11] = 0x4ef9;                                     /* jmp what was there */
    Forbid();
    old = (ULONG)SetFunction((struct Library *)SysBase, -108, (APTR)p);
    *(ULONG *)(p + 12) = old;
    CacheClearU();
    Permit();
}
#include "update.c"
static void __attribute__((used)) saveTask(void)
{
    struct MsgPort *port = CreateMsgPort(); struct timerequest *t; struct ConfigDev *cfg = 0;
    struct ExpansionBase *ExpansionBase; volatile struct frf_um_save *w;
    volatile struct frf_um_update *u; ULONG seen;
    if (!port) goto stop;
    t = (struct timerequest *)CreateIORequest(port, sizeof *t);
    if (!t || OpenDevice("timer.device", UNIT_VBLANK, (struct IORequest *)t, 0)) goto stop;
    ExpansionBase = (struct ExpansionBase *)OpenLibrary("expansion.library", 36);
    if (ExpansionBase) cfg = FindConfigDev(NULL, FRF_UM_VENDOR, FRF_UM_PRODUCT);
    if (!cfg || !cfg->cd_BoardAddr) goto stop;
    w = (volatile struct frf_um_save *)((UBYTE *)cfg->cd_BoardAddr + FRF_UM_SAVE_OFFSET);
    listen_in(EXEC_BASE_NAME, (struct frf_um_alerts *)((UBYTE *)cfg->cd_BoardAddr + FRF_UM_ALERT_OFFSET));
    u = (volatile struct frf_um_update *)((UBYTE *)cfg->cd_BoardAddr + FRF_UM_UPDATE_OFFSET);
    seen = u->magic == FRF_UM_UPDATE_MAGIC ? u->ask : 0;             /* asked before a reset: no longer */
    if (u->magic == FRF_UM_UPDATE_MAGIC && u->done != seen) { u->error = FRF_UPE_START; u->state = FRF_UP_FAILED; u->done = seen; }
    for (;;) {
        ULONG ask;
        t->tr_node.io_Command = TR_ADDREQUEST; t->tr_time.tv_secs = 0; t->tr_time.tv_micro = 250000;
        DoIO((struct IORequest *)t);
        update_look(u, &seen);
        if (w->magic != FRF_UM_SAVE_MAGIC || (ask = w->ask) == w->done) continue;
        w->result = s_save(w);
        w->done = ask;
    }
stop:
    Wait(0);
}
static void save_start(void)
{
    struct Task *t = AllocMem(sizeof *t + 8192, MEMF_PUBLIC | MEMF_CLEAR);
    if (!t) return;
    t->tc_Node.ln_Type = NT_TASK; t->tc_Node.ln_Name = "EMU68AGA settings";
    t->tc_SPLower = t + 1; t->tc_SPUpper = (UBYTE *)(t + 1) + 8192; t->tc_SPReg = t->tc_SPUpper;
    t->tc_MemEntry.lh_Head = (struct Node *)&t->tc_MemEntry.lh_Tail; t->tc_MemEntry.lh_TailPred = (struct Node *)&t->tc_MemEntry.lh_Head;
    AddTask(t, (APTR)saveTask, 0);
}
