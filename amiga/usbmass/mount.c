/* SPDX-License-Identifier: GPL-2.0-or-later
 * usbmass.boot: the RDB partitions of the USB drives and hard disk files that are there when the Amiga starts, handed to
 * DOS before it starts itself. Every partition of every drive; file systems from the RDB when the ROM has none.
 * A partition that says so can be started from, but never comes before the SD card's by itself: its priority is held at
 * -5, except on the drive the start-up menu or a file called boot.hdf has picked (2, below the floppy's 5). */
#include <resources/filesysres.h>
#include <libraries/filehandler.h>
#include <devices/hardblocks.h>
#include <proto/expansion.h>
#ifndef ADNF_STARTPROC
#define ADNF_STARTPROC 1
#endif

struct Mount {
    struct ExecBase *sys; struct ExpansionBase *exp; struct ConfigDev *board;
    struct MsgPort *port; struct IOStdReq *io; ULONG *b; ULONG unit, flags, blocks, count;
    volatile struct frf_um_boot *say;
};
static int m_read(struct Mount *m, ULONG block, ULONG id)       /* one block, checked when it has an id */
{
    struct IOStdReq *io = m->io;
    ULONG sum = 0;
    if (block >= m->blocks) return 0;
    io->io_Command = TD_READ64; io->io_Data = m->b; io->io_Length = 512;
    io->io_Offset = block << 9; io->io_Actual = block >> 23;
    if (DoIO((struct IORequest *)io)) return 0;
    if (!id) return 1;
    if (m->b[0] != id || m->b[1] < 3 || m->b[1] > 128) return 0;
    for (ULONG i = 0; i < m->b[1]; i++) sum += m->b[i];
    return !sum;
}
static struct FileSysEntry *fs_find(struct FileSysResource *r, ULONG type)
{
    struct FileSysEntry *e = (struct FileSysEntry *)r->fsr_FileSysEntries.lh_Head;
    for (; e->fse_Node.ln_Succ; e = (struct FileSysEntry *)e->fse_Node.ln_Succ) if (e->fse_DosType == type) return e;
    return 0;
}
/* a load file in memory to a seglist */
static BPTR hunks(const ULONG *p, ULONG n)
{
    const ULONG *end = p + n;
    ULONG first, last, cur, k, done = 0, *at = 0;
    ULONG **seg;
    if (n < 6 || *p++ != 1011 || *p++) return 0;
    p++; first = *p++; last = *p++;
    if (last < first || last - first > 63 || p + (last - first + 1) > end) return 0;
    k = last - first + 1;
    seg = AllocMem(k * 4, MEMF_PUBLIC | MEMF_CLEAR);
    if (!seg) return 0;
    for (ULONG i = 0; i < k; i++) {
        ULONG v = *p++, l = (v & 0x3fffffffu) * 4u + 8u;
        if ((v >> 30) == 3u) p++;
        seg[i] = AllocMem(l, ((v >> 30) == 1u ? MEMF_CHIP : 0) | MEMF_PUBLIC | MEMF_CLEAR);
        if (!seg[i]) goto bad;
        seg[i][0] = l; seg[i]++;
        if (i) seg[i - 1][0] = (ULONG)seg[i] >> 2;
    }
    for (cur = 0; cur < k && p < end; ) {
        ULONG t = *p++ & 0x3fffffffu, l;
        switch (t) {
        case 1001: case 1002:                                   /* code, data */
            l = *p++ & 0x3fffffffu; at = seg[cur] + 1;
            if (p + l > end || l * 4u + 8u > seg[cur][-1]) goto bad;
            for (ULONG i = 0; i < l; i++) at[i] = p[i];
            p += l; break;
        case 1003: p++; at = seg[cur] + 1; break;               /* bss */
        case 1004:                                              /* reloc32 */
            while (p < end && (l = *p++)) {
                ULONG h = *p++;
                if (h >= k || p + l > end || !at) goto bad;
                while (l--) { ULONG o = *p++; if (o + 12u > seg[cur][-1]) goto bad; *(ULONG *)((UBYTE *)at + o) += (ULONG)(seg[h] + 1); }
            }
            break;
        case 1015: case 1020: {                                 /* the same with words */
            const UWORD *w = (const UWORD *)p;
            while ((const ULONG *)w < end && (l = *w++)) {
                ULONG h = *w++;
                if (h >= k || (const ULONG *)(w + l) > end || !at) goto bad;
                while (l--) { ULONG o = *w++; if (o + 12u > seg[cur][-1]) goto bad; *(ULONG *)((UBYTE *)at + o) += (ULONG)(seg[h] + 1); }
            }
            p = (const ULONG *)(((ULONG)w + 3u) & ~3u); break; }
        case 1008: while (p < end && (l = *p++)) p += l + 1; break;             /* symbols */
        case 1009: l = *p++; p += l; break;                     /* debug */
        case 1010: cur++; at = 0; done = cur; break;            /* end */
        default: goto bad;
        }
    }
    if (done == k || (done == k - 1 && at)) {
        BPTR s = (ULONG)seg[0] >> 2;
        FreeMem(seg, k * 4); CacheClearU();
        return s;
    }
bad:
    for (ULONG i = 0; i < k; i++) if (seg[i]) FreeMem(seg[i] - 1, seg[i][-1]);
    FreeMem(seg, k * 4);
    return 0;
}
/* the file system of this type out of the RDB, into FileSystem.resource */
static struct FileSysEntry *fs_load(struct Mount *m, struct FileSysResource *r, ULONG head, ULONG type)
{
    for (ULONG guard = 0; head != 0xffffffffu && guard < 32 && m_read(m, head, IDNAME_FILESYSHEADER); guard++) {
        struct FileSysHeaderBlock *h = (struct FileSysHeaderBlock *)m->b;
        ULONG next = h->fhb_Next;
        if (h->fhb_DosType == type) {
            struct FileSysEntry *e = AllocMem(sizeof *e, MEMF_PUBLIC | MEMF_CLEAR);
            ULONG seg = (ULONG)h->fhb_SegListBlocks, n = 0, max = 131072, *buf;
            if (!e) return 0;
            e->fse_Node.ln_Name = (char *)name;
            e->fse_DosType = type; e->fse_Version = h->fhb_Version; e->fse_PatchFlags = h->fhb_PatchFlags;
            e->fse_Type = h->fhb_Type; e->fse_Task = h->fhb_Task; e->fse_Lock = h->fhb_Lock; e->fse_Handler = h->fhb_Handler;
            e->fse_StackSize = h->fhb_StackSize; e->fse_Priority = h->fhb_Priority; e->fse_Startup = h->fhb_Startup;
            e->fse_GlobalVec = h->fhb_GlobalVec;
            buf = AllocMem(max * 4, MEMF_PUBLIC);
            if (buf) {
                while (seg != 0xffffffffu && n + 123 <= max && m_read(m, seg, IDNAME_LOADSEG)) {
                    ULONG l = m->b[1] - 5;
                    for (ULONG i = 0; i < l; i++) buf[n + i] = m->b[5 + i];
                    n += l; seg = m->b[4];
                }
                if (seg == 0xffffffffu) e->fse_SegList = hunks(buf, n);
                FreeMem(buf, max * 4);
            }
            if (!e->fse_SegList) { FreeMem(e, sizeof *e); return 0; }
            Forbid(); AddHead(&r->fsr_FileSysEntries, &e->fse_Node); Permit();
            return e;
        }
        head = next;
    }
    return 0;
}
static int same_name(const UBYTE *a, const UBYTE *b)            /* BCPL names, capitals or not */
{
    if (a[0] != b[0]) return 0;
    for (ULONG i = 1; i <= a[0]; i++) if ((a[i] | 32) != (b[i] | 32)) return 0;
    return 1;
}
static int name_taken(struct Mount *m, const UBYTE *n)
{
    struct BootNode *b = (struct BootNode *)m->exp->MountList.lh_Head;
    for (; b->bn_Node.ln_Succ; b = (struct BootNode *)b->bn_Node.ln_Succ) {
        struct DeviceNode *d = b->bn_DeviceNode;
        if (d && same_name(BADDR(d->dn_Name), n)) return 1;
    }
    return 0;
}
static void partition(struct Mount *m, struct FileSysResource *r, ULONG filesystems)
{
    struct PartitionBlock *p = (struct PartitionBlock *)m->b;
    struct ExpansionBase *ExpansionBase = m->exp;
    ULONG par[4 + 20], n, type, boot = p->pb_Flags & PBFF_BOOTABLE; LONG pri;
    UBYTE nm[36]; char txt[36];
    struct DeviceNode *dn; struct FileSysEntry *e;
    if (p->pb_Flags & PBFF_NOMOUNT) return;
    n = p->pb_Environment[DE_TABLESIZE];
    if (n < DE_UPPERCYL || p->pb_Environment[DE_UPPERCYL] < p->pb_Environment[DE_LOWCYL]) return;
    if (n > 19) n = 19;
    for (ULONG i = 0; i < 24; i++) par[i] = 0;
    for (ULONG i = 0; i <= n; i++) par[4 + i] = p->pb_Environment[i];
    par[4] = n;
    type = n >= DE_DOSTYPE ? par[4 + DE_DOSTYPE] : 0x444f5300u;
    pri = n >= DE_BOOTPRI ? (LONG)par[4 + DE_BOOTPRI] : 0;
    n = p->pb_DriveName[0]; if (n > 28) n = 28;
    if (!n) return;
    for (ULONG i = 0; i <= n; i++) nm[i] = p->pb_DriveName[i];
    nm[0] = (UBYTE)n;
    /* DH0 of a second drive becomes DH0.1 */
    for (ULONG k = 1; name_taken(m, nm); k++) {
        if (k > 9) return;
        nm[0] = (UBYTE)(n + 2); nm[n + 1] = '.'; nm[n + 2] = (UBYTE)('0' + k);
    }
    for (ULONG i = 0; i < nm[0]; i++) txt[i] = (char)nm[1 + i];
    txt[nm[0]] = 0;
    par[0] = (ULONG)txt; par[1] = (ULONG)name; par[2] = m->unit; par[3] = 0;
    e = r ? fs_find(r, type) : 0;                               /* from here on m->b is another block */
    if (r && !e) e = fs_load(m, r, filesystems, type);
    if (!e && (type >> 8) != 0x444f53u) return;                 /* nobody here can read it */
    dn = MakeDosNode((APTR)par);
    if (!dn) return;
    if (e) {
        const ULONG *from = &e->fse_Type; ULONG *to = &dn->dn_Type;
        for (ULONG f = e->fse_PatchFlags, i = 0; f && i < 9; f >>= 1, i++) if (f & 1) to[i] = from[i];
    }
    if (m->flags & FRF_UM_UNIT_BOOT) pri = pri > -128 && boot ? 2 : -128;
    else if (!boot) pri = -128;
    else if (pri > -5) pri = -5;
    if (AddBootNode(pri, ADNF_STARTPROC, dn, m->board)) m->count++;
}
static void unit_mount(struct Mount *m)
{
    struct FileSysResource *r = OpenResource("FileSystem.resource");
    ULONG at, part, fs;
    for (at = 0; at < RDB_LOCATION_LIMIT; at++) if (m_read(m, at, IDNAME_RIGIDDISK)) break;
    if (at == RDB_LOCATION_LIMIT) return;
    part = ((struct RigidDiskBlock *)m->b)->rdb_PartitionList;
    fs = ((struct RigidDiskBlock *)m->b)->rdb_FileSysHeaderList;
    for (ULONG guard = 0; part != 0xffffffffu && guard < 64 && m_read(m, part, IDNAME_PARTITION); guard++) {
        part = ((struct PartitionBlock *)m->b)->pb_Next;
        partition(m, r, fs);
    }
}
/* a FAT drive, for the folders on it. It is called USB0 to USB7 like in the DOSDrivers, so that it is not mounted twice */
static void fat_mount(struct Mount *m)
{
    struct FileSysResource *r = OpenResource("FileSystem.resource");
    struct ExpansionBase *ExpansionBase = m->exp;
    struct FileSysEntry *e; struct DeviceNode *dn;
    ULONG par[4 + 20]; char txt[8]; UBYTE nm[8];
    if (!r) return;
    e = (struct FileSysEntry *)r->fsr_FileSysEntries.lh_Head;
    for (; e->fse_Node.ln_Succ; e = (struct FileSysEntry *)e->fse_Node.ln_Succ) if ((e->fse_DosType >> 8) == 0x464154u && e->fse_SegList) break;
    if (!e->fse_Node.ln_Succ) return;                           /* a ROM without fat95 */
    txt[0] = 'U'; txt[1] = 'S'; txt[2] = 'B'; txt[3] = (char)('0' + m->unit); txt[4] = 0;
    nm[0] = 4; for (ULONG i = 0; i < 4; i++) nm[1 + i] = (UBYTE)txt[i];
    if (name_taken(m, nm)) return;
    for (ULONG i = 0; i < 24; i++) par[i] = 0;
    par[0] = (ULONG)txt; par[1] = (ULONG)name; par[2] = m->unit;
    par[4] = 16; par[4 + DE_SIZEBLOCK] = 128; par[4 + DE_NUMHEADS] = 1; par[4 + DE_SECSPERBLK] = 1; par[4 + DE_BLKSPERTRACK] = 1;
    par[4 + DE_NUMBUFFERS] = 80; par[4 + DE_BUFMEMTYPE] = 1; par[4 + DE_MAXTRANSFER] = 0x2000; par[4 + DE_MASK] = 0xfffffffeu;
    par[4 + DE_BOOTPRI] = (ULONG)-128; par[4 + DE_DOSTYPE] = 0x46415401u;
    dn = MakeDosNode((APTR)par);
    if (!dn) return;
    dn->dn_SegList = e->fse_SegList; dn->dn_GlobalVec = -1; dn->dn_StackSize = 8192; dn->dn_Priority = 5; dn->dn_Handler = 0; dn->dn_Task = 0;
    if (AddBootNode(-128, ADNF_STARTPROC, dn, m->board)) m->count++;
}
void *__attribute__((used)) bootInit(struct ExecBase *sys asm("a6"))
{
    struct Mount m; struct CurrentBinding cb; struct ConfigDev *cfg; struct USBMassDevice *d;
    struct ExpansionBase *ExpansionBase;
    ULONG last = 0, still = 0;
    if (sys->LibNode.lib_Version < 37) return 0;
    for (ULONG i = 0; i < sizeof m; i++) ((UBYTE *)&m)[i] = 0;
    m.exp = ExpansionBase = (struct ExpansionBase *)OpenLibrary("expansion.library", 37);
    if (!m.exp) return 0;
    cfg = FindConfigDev(NULL, FRF_UM_VENDOR, FRF_UM_PRODUCT);
    if (!cfg || !cfg->cd_BoardAddr) goto out;
    cb.cb_ConfigDev = 0; GetCurrentBinding(&cb, sizeof cb); m.board = cb.cb_ConfigDev;
    m.say = (volatile struct frf_um_boot *)((UBYTE *)cfg->cd_BoardAddr + FRF_UM_BOOT_OFFSET);
    /* the ARM side decides when all drives have been seen; it counts on as long as it is there */
    while (m.say->magic != FRF_UM_BOOT_MAGIC || !m.say->ready) {
        ULONG t = m.say->ms;
        if (t != last) { last = t; still = 0; }
        else if (++still > 4000000u) goto out;
    }
    m.port = CreateMsgPort(); if (!m.port) goto out;
    m.io = (struct IOStdReq *)CreateIORequest(m.port, sizeof *m.io);
    m.b = AllocMem(512, MEMF_PUBLIC);
    if (m.io && m.b) for (m.unit = 0; m.unit < FRF_UM_MAX_UNITS; m.unit++) {
        ULONG before = m.count;
        if (OpenDevice((STRPTR)name, m.unit, (struct IORequest *)m.io, 0)) continue;
        d = (struct USBMassDevice *)m.io->io_Device;
        { ULONG phys = d->logical[m.unit].physical;
          m.flags = extended(d) ? ext(d->shared)->units[phys].flags : 0; m.blocks = capacity_for(d, phys); }
        if (m.flags & FRF_UM_UNIT_RDB) unit_mount(&m);
        if (m.flags & FRF_UM_UNIT_FAT) fat_mount(&m);
        /* a mounted unit stays open: it must go on meaning the same drive */
        if (m.count == before) CloseDevice((struct IORequest *)m.io);
    }
    m.say->mounted = m.count;
    if (m.b) FreeMem(m.b, 512);
    if (m.io) DeleteIORequest((struct IORequest *)m.io);
    DeleteMsgPort(m.port);
out:
    CloseLibrary((struct Library *)ExpansionBase);
    return 0;
}
extern const UBYTE endOfBoot;
static const char bootname[] = "usbmass.boot";
static struct Resident const bootres __attribute__((used)) = {
    RTC_MATCHWORD, (struct Resident *)&bootres, (APTR)&endOfBoot, RTF_COLDSTART, 9, NT_UNKNOWN, 5, (APTR)bootname, (APTR)bootname, (APTR)bootInit
};
__asm__(".section .text\n.globl _endOfBoot\n_endOfBoot:\n");
