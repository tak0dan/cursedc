/* Stub of the TempleOS API names that Sunshine's Temple sources use, so translated HolyC can be compiled (not run) on a host.
   SPDX-License-Identifier: LGPL-3.0-or-later. Only declarations; semantics are Temple's. */
#ifndef TEMPLE_API_H
#define TEMPLE_API_H
#include "cursed.h"

/* Types: only the members Sunshine's sources touch. Layouts are NOT Temple's; this file is for compile checks, never for running. */
typedef struct CTask CTask;
struct CTask { I64 display_flags, task_flags, win_top, win_bottom, win_left, win_right, win_inhibit; CTask *next_task, *parent_task; void *code_heap; };
typedef struct CFifoI64 CFifoI64;
typedef struct CDirEntry CDirEntry;
struct CDirEntry { CDirEntry *next, *sub; U8 *name, *full_name; I64 attr, size; };
typedef struct CQue { struct CQue *next, *last; } CQue;
typedef struct CDevGlobals { CQue pci_head; I64 uncached_alias; I64 mp_apic_ids[8]; } CDevGlobals;
typedef struct CCounts { I64 jiffies; } CCounts;
extern CDevGlobals dev;  extern CCounts cnts;  extern F64 tS;  extern I64 sys_pci_busses;
extern CTask *sys_focus_task, *sys_winmgr_task;
enum { JIFFY_FREQ = 1000, TEXT_COLS = 80, TEXT_ROWS = 60,   /* values nominal */
  INT_DEST_CPU = 0, FUF_JUST_FILES = 1, FUF_JUST_DIRS = 2, SCF_SHIFT = 4, SCF_CTRL = 8, SCF_ALT = 16,
  DISPLAYf_SHOW = 1, TASKf_IDLE = 2, TASKf_KILL_TASK = 3, WIf_SELF_FOCUS = 4,
  IDTET_IRQ = 5, IOAPIC_REG = 6, IOAPIC_DATA = 7, IOREDTAB = 8, LAPIC_EOI = 9 };
#define TEMPLE_FN(ret, name) extern ret name()   /* unprototyped: HolyC callers may omit default arguments */
TEMPLE_FN(U0, Sleep);  TEMPLE_FN(CTask *, Spawn);  TEMPLE_FN(U0, Kill);  TEMPLE_FN(Bool, TaskValidate);
TEMPLE_FN(CFifoI64 *, FifoI64New);  TEMPLE_FN(Bool, FifoI64Ins);  TEMPLE_FN(Bool, FifoI64Rem);
TEMPLE_FN(I64, Bt);  TEMPLE_FN(I64, LBts);  TEMPLE_FN(I64, LBtr);
TEMPLE_FN(I64, InU16);  TEMPLE_FN(I64, InU32);  TEMPLE_FN(U0, OutU32);
TEMPLE_FN(I64, PCIReadU8);  TEMPLE_FN(I64, PCIReadU16);  TEMPLE_FN(I64, PCIReadU32);
TEMPLE_FN(U0, PCIWriteU16);  TEMPLE_FN(U0, PCIWriteU32);  TEMPLE_FN(U0, PCIWriteU8);
TEMPLE_FN(U0, IntEntrySet);  TEMPLE_FN(U16, RandU16);  TEMPLE_FN(U32, RandU32);
TEMPLE_FN(I64, Str2I64);  TEMPLE_FN(I64, StrICmp);  TEMPLE_FN(I64, StrNCmp);  TEMPLE_FN(I64, StrNICmp);
TEMPLE_FN(U8 *, StrFind);  TEMPLE_FN(U8 *, StrFirstOcc);  TEMPLE_FN(U8 *, StrLastOcc);  TEMPLE_FN(U8 *, StrIMatch);
TEMPLE_FN(U8 *, StrScan);  TEMPLE_FN(U8 *, StrPrintJoin);  TEMPLE_FN(U8 *, MStrPrint);  TEMPLE_FN(U0, StreamPrint);  TEMPLE_FN(U0, ExePrint);  TEMPLE_FN(U0, ExePutS);
TEMPLE_FN(I64, ToUpper);  TEMPLE_FN(U8, ScanCode2Char);
TEMPLE_FN(U8 *, FileRead);  TEMPLE_FN(I64, FileWrite);  TEMPLE_FN(Bool, FileFind);  TEMPLE_FN(CDirEntry *, FilesFind);
TEMPLE_FN(U0, DirTreeDel);  TEMPLE_FN(I64, Del);  TEMPLE_FN(U0, Type);
TEMPLE_FN(U0, WinToTop);  TEMPLE_FN(U0, WinHorz);  TEMPLE_FN(U0, WinVert);  TEMPLE_FN(U0, CtrlAltCBSet);
TEMPLE_FN(U0, Yield);  TEMPLE_FN(U0, WinZBufUpdate);  TEMPLE_FN(U0, UserCmdLine);  TEMPLE_FN(U0, OnceExe);  TEMPLE_FN(U0, TipOfDay);
TEMPLE_FN(Bool, DirMk);  TEMPLE_FN(U0, Adam);    TEMPLE_FN(I64, UrlGet);
/* Sunshine function from the Net module (Url.HC), loaded at run time, so not visible to Pkg.HC when it is compiled */

extern CTask *Fs, *Gs;
#endif
