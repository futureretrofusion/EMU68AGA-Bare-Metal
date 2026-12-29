/* SPDX-License-Identifier: GPL-2.0-or-later
 * Starting AmigaOS from a folder of a FAT USB drive. The kernel makes a small boot volume for each such folder; its
 * Startup-Sequence runs this, which reads where the folder is (":Folder"), makes it the system - SYS: and the assigns
 * DOS makes for a boot volume - and has the shell go on with the folder's own Startup-Sequence. */
#include <exec/types.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>
__asm__(".text\n\tjmp _begin\n");               /* first in the file: DOS starts there, and the texts come before the code */
int __attribute__((used)) begin(void)
{
    struct ExecBase *SysBase = *(struct ExecBase **)4UL;
    static const char *const dir[][2] = { { "C", "C" }, { "S", "S" }, { "L", "L" }, { "LIBS", "Libs" }, { "DEVS", "Devs" },
                                          { "FONTS", "Fonts" }, { "ENVARC", "Prefs/Env-Archive" } };
    struct DosLibrary *DOSBase = (struct DosLibrary *)OpenLibrary("dos.library", 37);
    struct Process *me = (struct Process *)SysBase->ThisTask;
    APTR window; UBYTE path[80]; BPTR f, sys = 0, l; LONG n, rc = 20;
    if (!DOSBase) return 20;
    window = me->pr_WindowPtr; me->pr_WindowPtr = (APTR)-1;
    f = Open(":Folder", MODE_OLDFILE);
    n = f ? Read(f, path, 79) : 0;
    if (f) Close(f);
    path[n < 0 ? 0 : n] = 0;
    for (n = 0; path[n] >= ' '; n++) ;
    path[n] = 0;
    for (n = 0; n < 60 && !(sys = Lock(path, ACCESS_READ)); n++) Delay(10);      /* the drive's file system is just starting */
    if (!sys) { PutStr("The folder cannot be found: "); PutStr(path); PutStr("\n"); goto out; }
    l = CurrentDir(sys);
    for (n = 0; n < (LONG)(sizeof dir / sizeof *dir); n++) {
        BPTR d = Lock((STRPTR)dir[n][1], ACCESS_READ);
        if (!d && n < 6) d = DupLock(sys);
        if (d && !AssignLock((STRPTR)dir[n][0], d)) UnLock(d);
    }
    CurrentDir(l);
    l = DupLock(sys);
    if (!AssignLock("SYS", sys)) { UnLock(sys); if (l) UnLock(l); PutStr("SYS: cannot be changed\n"); goto out; }
    if (l) { l = CurrentDir(l); if (l) UnLock(l); SetCurrentDirName("SYS:"); }
    f = Open("S:Startup-Sequence", MODE_OLDFILE);
    if (f && me->pr_CLI) {               /* the shell reads on from there, as it would have from a boot volume */
        struct CommandLineInterface *cli = BADDR(me->pr_CLI);
        BPTR old = cli->cli_CurrentInput;
        cli->cli_CurrentInput = f; f = 0;
        if (old && old != cli->cli_StandardInput) Close(old);
    }
    if (f) Close(f);
    rc = 0;
out:
    me->pr_WindowPtr = window;
    CloseLibrary((struct Library *)DOSBase);
    return rc;
}
