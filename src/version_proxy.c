/*
 * version.dll proxy for SA-MP Map Construction (editor.exe, 1 310 720 bytes, md5 bdde354101733b90ff2c3499dab2ddbc).
 *
 * Put this DLL next to the ORIGINAL editor.exe. Windows loads it instead of the system version.dll
 * before the editor starts; it patches the editor in memory and forwards every version.dll
 * function to the real system DLL. Delete the DLL to get stock behaviour back.
 *
 * Fixes:
 *  1. "You cannot use the editor while game is running" - the editor probes models\gta3.img with an
 *     exclusive read/write CreateFile and quits if it fails. The failure branch is skipped.
 *  2. Delphi SysUtils.FileOpen share-mode table: fmShareCompat / fmShareExclusive mean "share nothing".
 *     Both become FILE_SHARE_READ|FILE_SHARE_WRITE, so loading works while GTA (or anything else)
 *     has the files open.
 *  3. Editor in its own folder: game dir = folder of editor.exe if it contains data\gta.dat,
 *     otherwise its parent folder. The editor's own files (gta_shapes\ cache, PrefabPics\) are
 *     built from the editor folder instead of the game folder.
 *  4. Visible SA-MP effect objects (fire, smoke, explosions, water...): their DFFs contain only a 1 mm
 *     triangle plus a particle 2dEffect, so the editor shows nothing. The editor shows their particles as
 *     the game plays them (models\effects.fxp, effectsPC.txd; fx.cpp), and a small coloured dot at the
 *     point of the effect: when it reads such a model from an IMG (GTAINTERFACE.dll IMGExportBuffer), it
 *     gets the dot model instead; the colour depends on the particle name. Game files are not touched.
 *  5. The world as SA-MP has it:
 *     - IPLs of the archives that are no streamed part of a text IPL are loaded only when SA-MP's main.scm
 *       asks for them (REQUEST_IPL): crack (the lab inside the San Fierro factory) yes; carter, truthsfarm,
 *       barriers1/2 no. The editor used to load them all.
 *     - SAMP\SAMP.ipl is loaded: SA-MP's gta.dat (from samp.saa) adds it after the game's IPLs.
 *     - The 74 objects SA-MP's main.scm makes as the game starts (cranes with their LODs, doors, portakabins,
 *       the searchlights of Area 51...) are loaded as one more IPL (scm_objects_ipl.h).
 *     - What that main.scm hides with SET_VISIBILITY_OF_CLOSEST_OBJECT_OF_TYPE (the burnt shell of the San
 *       Fierro crack factory and its LOD) is hidden, and never exported as RemoveBuildingForPlayer.
 *  6. Closing one editor no longer terminates every editor.exe.
 *  7. "Point camera at these Coords" with only "x, y" keeps the camera height instead of failing.
 *  8. <INSERT> refuses an object ID that no loaded IDE defines (it used to break every redraw).
 *  9. The placed objects are backed up to backups\objects_<session start>.pwn next to the editor.
 * 10. UNDO after "Next"/"Prev" changed the model of an object no longer makes the object vanish.
 * 11. Pasting "2508, −1530" (Unicode minus, en/em dash) into a text field gives "2508, -1530", not "?1530".
 * 12. No "contains unusual number of textures" box for a TXD with 201..255 textures.
 * 13. A DFF/TXD name two archives have comes from the one SA-MP lists first (gta3.img before gta_int.img).
 * 14. GTAINTERFACE.dll reads files that lie past 2 GB of an IMG (up to 4 GB), instead of the archive's head.
 * 15. DXT5 textures (and DXT2/DXT4) are loaded; they were left empty, their models white.
 * 16. A lit model is blended by the alpha of its materials, as in the game, not by that of its vertex colours,
 *     which made some models invisible.
 * 17. Textures with alpha are blended whether or not the material names a mask; without a mask it depended on
 *     the models drawn before.
 * 18. The searches the editor repeated for every object it draws (selection, model, IDE definition) are fast,
 *     unloaded models and textures are reused, models stream in after every frame, and a texture that is being
 *     loaded can no longer be freed by the timer (a random access violation, for example on "Add").
 *
 * If the bytes at any patch site differ from the expected ones (another editor build), nothing is patched.
 * Fix 14 checks the bytes of GTAINTERFACE.dll on its own and works with any editor build.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fx.h"
#include "marker_dff.h"
#include "scm_objects_ipl.h"

/* ---------- forwarding to the real version.dll ----------
 * Every export of the system version.dll must exist here: once this module is loaded as "version.dll",
 * every other DLL in the process (e.g. the OpenGL driver, which uses the W/Ex functions) binds to it.
 * A missing export makes the graphics driver fail to load and OpenGL falls back to "GDI Generic".
 * Each stub resolves its target on first call and jumps there with the caller's stack untouched.
 * VerLanguageNameA/W are forwarded straight to KERNEL32 in version.def, like the system DLL does. */

static HMODULE g_real;
static FARPROC g_targets[15];
static const char *const g_names[15] = {
    "GetFileVersionInfoA", "GetFileVersionInfoByHandle", "GetFileVersionInfoExA", "GetFileVersionInfoExW",
    "GetFileVersionInfoSizeA", "GetFileVersionInfoSizeExA", "GetFileVersionInfoSizeExW", "GetFileVersionInfoSizeW",
    "GetFileVersionInfoW", "VerFindFileA", "VerFindFileW", "VerInstallFileA", "VerInstallFileW",
    "VerQueryValueA", "VerQueryValueW",
};

static DWORD WINAPI fail_stub(void) { SetLastError(ERROR_PROC_NOT_FOUND); return 0; }

static FARPROC WINAPI resolve(int i)
{
    if (!g_targets[i]) {
        FARPROC p = NULL;
        if (!g_real) {
            char path[MAX_PATH];
            UINT n = GetSystemDirectoryA(path, MAX_PATH);   /* SysWOW64 for a 32-bit process */
            if (n && n < MAX_PATH - 14) {
                memcpy(path + n, "\\version.dll", sizeof "\\version.dll");
                g_real = LoadLibraryA(path);
            }
        }
        if (g_real) p = GetProcAddress(g_real, g_names[i]);
        /* fail_stub returns 0 without cleaning arguments: only reached if the system DLL is broken */
        g_targets[i] = p ? p : (FARPROC)fail_stub;
    }
    return g_targets[i];
}

#define STUB(i, name) __declspec(naked) void proxy_##name(void) { __asm { push i } __asm { call resolve } __asm { jmp eax } }
STUB(0,  GetFileVersionInfoA)
STUB(1,  GetFileVersionInfoByHandle)
STUB(2,  GetFileVersionInfoExA)
STUB(3,  GetFileVersionInfoExW)
STUB(4,  GetFileVersionInfoSizeA)
STUB(5,  GetFileVersionInfoSizeExA)
STUB(6,  GetFileVersionInfoSizeExW)
STUB(7,  GetFileVersionInfoSizeW)
STUB(8,  GetFileVersionInfoW)
STUB(9,  VerFindFileA)
STUB(10, VerFindFileW)
STUB(11, VerInstallFileA)
STUB(12, VerInstallFileW)
STUB(13, VerQueryValueA)
STUB(14, VerQueryValueW)

/* ---------- editor addresses (image base 0x400000, no ASLR) ---------- */

#define VA(x) ((BYTE *)(x))

#define GAME_DIR          0x578DD4   /* global AnsiString: game folder */
#define PROBE_JNE         0x4E4380   /* jne <error message> after the gta3.img probe */
#define SHARE_TABLE       0x4FD14C   /* SysUtils.FileOpen ShareMode[] */
#define HOOK_SITE         0x4E562E   /* GameDir := ExtractFileDir(Application.ExeName) */
#define HOOK_BACK         0x4E563B
#define FN_LSTRASG        0x40425C   /* System.@LStrAsg(var dest; src) */
#define FN_LSTRCAT3       0x404514   /* System.@LStrCat3(var dest; s1, s2) */
#define FN_FILEEXISTS     0x409228   /* SysUtils.FileExists */
#define FN_EXTRACTFILEDIR 0x409444   /* SysUtils.ExtractFileDir */
#define STR_GTA_DAT       0x4E5148   /* '\data\gta.dat' */

/* instructions that read GameDir to build gta_shapes\ and PrefabPics\ paths (address of the imm32) */
static const DWORD g_editor_refs[] = {
    0x4E808E, 0x4E8864, 0x4EB3C8, 0x4EB403, 0x4EB45A, 0x4EB495,
    0x4ED57C, 0x4ED5D2, 0x4ED64A, 0x4ED6A0,
    0x4F3B25, 0x4F3B5C, 0x4F3DA3, 0x4F4393, 0x4F43B8, 0x4F4752, 0x4F490E,
};

static const BYTE HOOK_ORIG[13]   = {0x8B,0x55,0xC4, 0xB8,0xD4,0x8D,0x57,0x00, 0xE8,0x21,0xEC,0xF1,0xFF};
static const BYTE PROBE_ORIG[2]   = {0x75,0x0B};
static const BYTE SHARE_ORIG[20]  = {0,0,0,0, 0,0,0,0, 1,0,0,0, 2,0,0,0, 3,0,0,0};

static char *g_editor_dir;         /* Delphi AnsiString (nil = '') - the editor's own folder */
static HINSTANCE g_self;

/* The IPL loading of TForm1.LoadMap: the loop over the archives' IPLs not loaded yet (as a stream part of
   a text IPL), then "Processing LOD hierarchy" */
#define BINIPL_JNE        0x4E4882   /* jne <next> when the IPL was loaded already                       */
#define BINIPL_NEXT       0x4E4941
#define BINIPL_LOAD       0x4E4888   /* loads it: [ebp-0C4h] holds its name                                */
#define AFTER_IPLS        0x4E494D   /* mov edx,'Processing LOD hierarchy'                               */
#define AFTER_IPLS_BACK   0x4E4952
#define STR_LOD_HIERARCHY 0x4E5428
#define FN_LOADIPL        0x4FA8AC   /* TMap.LoadIPL(Self, Kind, Path: AnsiString; Binary: Boolean)     */
#define STR_IPL           0x4E541C   /* 'IPL'                                                             */
#define MAP_PTR           0x578EF4   /* the map: +0x3C dynamic array of IPLs, each +8 array of instances */

static const BYTE BINIPL_ORIG[6]  = {0x0F,0x85,0xB9,0x00,0x00,0x00};
static const BYTE AFTER_ORIG[5]   = {0xBA,0x28,0x54,0x4E,0x00};

/* TForm1.FormClose (0x4E7DF4): after saving bookmarks/views it calls OpenProcess+TerminateProcess on an
   uninitialised PID, then KillTask(ExtractFileName(ExeName)) (0x4DCF10), which walks a Toolhelp snapshot
   and terminates every process named editor.exe - every other open editor too. Replaced by terminating
   only this process (the editor got there itself, when the walk reached it), after a last backup of
   the placed objects (editor_exit). */
#define CLOSE_KILL        0x4E7E22   /* mov eax,[ebp-0Ch]; push eax; push 0; push 401h; call OpenProcess  */

static const BYTE CLOSE_ORIG[11]  = {0x8B,0x45,0xF4, 0x50, 0x6A,0x00, 0x68,0x01,0x04,0x00,0x00};

/* TForm1.btn_camerahereClick ("Point camera at these Coords", 0x4E9948) splits the coordinates field and
   reads three numbers with GetFloat(i) (0x4999D4), which checks "Count >= i" instead of "Count > i": with
   only "x, y" it raises "List index out of bounds (2)" after the camera X/Y were written, leaving the
   camera half-moved. Its six GetFloat calls go through a stub: a missing number is the current look-at
   coordinate, so "x, y" keeps the camera's height. */
#define FN_GETFLOAT       0x4999D4   /* GetFloat(Index): Single, from the list SplitCoords filled           */
#define COORD_LIST        0x500C6C   /* that TStringList                                                   */
#define CAM_LOOKAT        0x578F04   /* camera look-at X, Y, Z (Single)                                    */

static const DWORD g_camerahere_calls[6] = {0x4E9982, 0x4E999B, 0x4E99B4, 0x4E99CA, 0x4E99DB, 0x4E99EC};

/* <INSERT> "Add object" (0x4EA8EC) takes any number from "Enter IDE number" and calls
   TForm1.insertobject(ID, x, y, z) (0x4EA594), which adds the instance to the map unchecked. With an ID
   that no IDE defines (111111) every redraw then fails with "Range check error", the message box comes
   back at once and the editor can only be killed. The call goes through a stub that refuses such IDs. */
#define ADDOBJ_CALL       0x4EAA78   /* call TForm1.insertobject; edx = ID, x/y/z pushed                  */
#define FN_INSERTOBJECT   0x4EA594   /* register (Self, ID) + 3 stack args, ret 0Ch                         */
#define IDE_BY_ID         0x57A5B8   /* array[0..19999] of the IDE definition, nil when not defined        */
#define IDE_MAX_ID        19999

/* UNDO (btn_undoClick, 0x4F2A94; Ctrl+Z) writes back the fields of an instance its record keeps, the model ID
   (+4) among them, but not +8, the index of the loaded model the instance is drawn with. After "Next"/"Prev"
   of the object editor changed the model, undo gave the old ID back while +8 still named the new model; the
   drawing (0x4E11E8) skips an instance whose +8 model is not its ID, so the object vanished (an effect object
   kept its particles, its dot was gone). When undo changes the ID, +8 becomes -1: the drawing then looks the
   model up by its ID again (0x4E1AA7), loading it if needed. */
#define UNDO_SET_MODEL    0x4F2BED   /* mov [edx+4],eax; lea edx,[ebp-24h] - 6 bytes                       */
#define UNDO_SET_BACK     0x4F2BF3

static const BYTE UNDO_SET_ORIG[6] = {0x89,0x42,0x04, 0x8D,0x55,0xDC};

/* Particles of the effect objects (fx.cpp): the view is taken right after the scene's gluLookAt (the
   5-byte "mov eax,[slot]" before "mov eax,[eax]; call eax" loads the address of fx_look_at_slot instead),
   the particles are drawn at the end of the scene drawing, before the selection is read */
#define LOOKAT_LOAD       0x4E1E94   /* mov eax,[4FF568h]; mov eax,[eax]; call eax  (gluLookAt)          */
#define SCENE_END         0x4E3D1C   /* cmp byte [4FF28Ch],1 (picking?) - 7 bytes, then jne / call 4DDCB4 */
#define SCENE_END_BACK    0x4E3D23

static const BYTE LOOKAT_ORIG[9]    = {0xA1,0x68,0xF5,0x4F,0x00, 0x8B,0x00, 0xFF,0xD0};
static const BYTE SCENE_END_ORIG[7] = {0x80,0x3D,0x8C,0xF2,0x4F,0x00,0x01};


/* ---------- helpers ---------- */

static BOOL write_mem(void *dst, const void *src, SIZE_T n)
{
    DWORD old;
    if (!VirtualProtect(dst, n, PAGE_EXECUTE_READWRITE, &old)) return FALSE;
    memcpy(dst, src, n);
    VirtualProtect(dst, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), dst, n);
    return TRUE;
}

typedef struct { BYTE *p; BYTE *base; } emitter;
static void e_bytes(emitter *e, const void *b, int n) { memcpy(e->p, b, n); e->p += n; }
static void e_u32(emitter *e, DWORD v) { memcpy(e->p, &v, 4); e->p += 4; }
static void e_rel(emitter *e, BYTE op, DWORD target)   /* call/jmp rel32 */
{
    *e->p++ = op;
    e_u32(e, target - (DWORD)(e->p + 4));
}

static BOOL editor_matches(void)
{
    BYTE *exe = (BYTE *)GetModuleHandleA(NULL);
    DWORD gd = GAME_DIR;
    size_t i;
    if (exe != (BYTE *)0x400000) return FALSE;
    if (memcmp(VA(HOOK_SITE), HOOK_ORIG, sizeof HOOK_ORIG)) return FALSE;
    if (memcmp(VA(PROBE_JNE), PROBE_ORIG, sizeof PROBE_ORIG)) return FALSE;
    if (memcmp(VA(SHARE_TABLE), SHARE_ORIG, sizeof SHARE_ORIG)) return FALSE;
    if (memcmp(VA(BINIPL_JNE), BINIPL_ORIG, sizeof BINIPL_ORIG)) return FALSE;
    if (memcmp(VA(AFTER_IPLS), AFTER_ORIG, sizeof AFTER_ORIG)) return FALSE;
    if (memcmp(VA(CLOSE_KILL), CLOSE_ORIG, sizeof CLOSE_ORIG)) return FALSE;
    for (i = 0; i < sizeof g_camerahere_calls / sizeof g_camerahere_calls[0]; i++) {
        BYTE *c = VA(g_camerahere_calls[i]);
        if (c[0] != 0xE8 || g_camerahere_calls[i] + 5 + *(DWORD *)(c + 1) != FN_GETFLOAT) return FALSE;
    }
    if (VA(ADDOBJ_CALL)[0] != 0xE8 || ADDOBJ_CALL + 5 + *(DWORD *)VA(ADDOBJ_CALL + 1) != FN_INSERTOBJECT)
        return FALSE;
    for (i = 0; i < sizeof g_editor_refs / sizeof g_editor_refs[0]; i++)
        if (memcmp(VA(g_editor_refs[i]), &gd, 4)) return FALSE;
    return TRUE;
}

/* Replacement for "GameDir := ExtractFileDir(ExeName)"; runs inside the editor's FormCreate frame,
   where [ebp-0x3C] holds ExtractFileDir(ExeName) and [ebp-0x40] is a free string temp. */
static BYTE *build_stub(void)
{
    BYTE *mem = (BYTE *)VirtualAlloc(NULL, 128, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    emitter e;
    BYTE *jne_at;
    DWORD ed = (DWORD)&g_editor_dir;
    if (!mem) return NULL;
    e.p = e.base = mem;

    e_bytes(&e, "\x8B\x55\xC4", 3);                       /* mov edx,[ebp-3Ch]            */
    *e.p++ = 0xB8; e_u32(&e, ed);                         /* mov eax,&EditorDir           */
    e_rel(&e, 0xE8, FN_LSTRASG);                          /* EditorDir := exe folder      */

    e_bytes(&e, "\x8D\x45\xC0", 3);                       /* lea eax,[ebp-40h]            */
    e_bytes(&e, "\x8B\x15", 2); e_u32(&e, ed);            /* mov edx,[EditorDir]          */
    *e.p++ = 0xB9; e_u32(&e, STR_GTA_DAT);                /* mov ecx,'\data\gta.dat'      */
    e_rel(&e, 0xE8, FN_LSTRCAT3);                         /* tmp := EditorDir+'\data\gta.dat' */
    e_bytes(&e, "\x8B\x45\xC0", 3);                       /* mov eax,[ebp-40h]            */
    e_rel(&e, 0xE8, FN_FILEEXISTS);
    e_bytes(&e, "\x84\xC0", 2);                           /* test al,al                   */
    jne_at = e.p; e_bytes(&e, "\x75\x00", 2);             /* jne have_game                */

    e_bytes(&e, "\x8D\x55\xC4", 3);                       /* lea edx,[ebp-3Ch]            */
    *e.p++ = 0xA1; e_u32(&e, ed);                         /* mov eax,[EditorDir]          */
    e_rel(&e, 0xE8, FN_EXTRACTFILEDIR);                   /* [ebp-3Ch] := parent folder   */

    jne_at[1] = (BYTE)(e.p - (jne_at + 2));               /* have_game:                   */
    e_bytes(&e, "\x8B\x55\xC4", 3);                       /* mov edx,[ebp-3Ch]            */
    *e.p++ = 0xB8; e_u32(&e, GAME_DIR);                   /* mov eax,&GameDir             */
    e_rel(&e, 0xE8, FN_LSTRASG);                          /* GameDir := ...               */
    e_rel(&e, 0xE9, HOOK_BACK);                           /* back to the editor           */

    FlushInstructionCache(GetCurrentProcess(), mem, e.p - mem);
    return mem;
}

/* ---------- effect objects -> marker models ---------- */

#define IAT_IMGEXPORTBUFFER 0x58E994      /* editor.exe import slot for GTAINTERFACE.IMGExportBuffer */
#define FX_MAX_RADIUS       0.005f        /* effect DFFs have a 1 mm dummy triangle */

typedef void (WINAPI *IMGExportBuffer_t)(int index, void *buf);
typedef void (WINAPI *IMGGetThisFile_t)(void *rec, int index);   /* rec: {offset, sectors, name[24]} */

static IMGExportBuffer_t g_img_export;
static IMGGetThisFile_t  g_img_getfile;

static DWORD rd32(const BYTE *p) { DWORD v; memcpy(&v, p, 4); return v; }

typedef struct { BOOL has_geom; float max_radius; char fx[25]; float fx_pos[3]; } dff_scan;

/* Walks the RenderWare chunk tree in [pos, end): records geometry bounding radii and the first particle 2dEffect. */
static void scan_chunks(const BYTE *b, DWORD pos, DWORD end, dff_scan *s, int depth)
{
    while (depth < 8 && pos + 12 <= end) {
        DWORD type = rd32(b + pos), size = rd32(b + pos + 4), p = pos + 12;
        if (size > end - p) return;
        if (type == 0x0F && size >= 28) {                         /* Geometry: Struct header + fixed part */
            DWORD sp = p + 12, fmt = rd32(b + sp), nt = rd32(b + sp + 4), nv = rd32(b + sp + 8);
            DWORD flags = fmt & 0xFFFF, nuv = (fmt >> 16) & 0xFF, q;
            if (!nuv) nuv = (flags & 0x80) ? 2 : (flags & 0x04) ? 1 : 0;
            if (nv < 0x10000 && nt < 0x10000) {
                q = sp + 16 + ((flags & 0x08) ? 4 * nv : 0) + 8 * nv * nuv + 8 * nt;
                if (q + 16 <= p + size) {
                    float r; memcpy(&r, b + q + 12, 4);
                    if (!s->has_geom || r > s->max_radius) s->max_radius = r;
                    s->has_geom = TRUE;
                }
            }
        } else if (type == 0x253F2F8 && size >= 4 && !s->fx[0]) {  /* 2dEffect: count, then entries */
            DWORD n = rd32(b + p), q = p + 4, i;
            for (i = 0; i < n && q + 20 <= p + size; i++) {
                DWORD etype = rd32(b + q + 12), dsz = rd32(b + q + 16);
                if (etype == 1 && dsz >= 24 && q + 20 + 24 <= p + size) {   /* particle: position, char name[24] */
                    memcpy(s->fx_pos, b + q, 12);
                    memcpy(s->fx, b + q + 20, 24); s->fx[24] = 0; break;
                }
                if (dsz > p + size - q - 20) break;
                q += 20 + dsz;
            }
        }
        if (type == 0x10 || type == 0x1A || type == 0x0F || type == 0x03 || type == 0x0E || type == 0x14)
            scan_chunks(b, p, p + size, s, depth + 1);
        pos = p + size;
    }
}

static BOOL has(const char *s, const char *sub) { return strstr(s, sub) != NULL; }

/* Marker colour (R,G,B) by particle name. */
static DWORD fx_colour(const char *name)
{
    char s[25]; int i;
    for (i = 0; i < 24 && name[i]; i++) s[i] = (char)((name[i] >= 'A' && name[i] <= 'Z') ? name[i] + 32 : name[i]);
    s[i] = 0;
    if (has(s, "explosion") || has(s, "wallbust"))                                         return RGB(235, 40, 30);
    if (has(s, "fire") || has(s, "flame") || has(s, "molotov") || has(s, "jetthrust") ||
        has(s, "gunflash") || has(s, "camflash") || has(s, "shootlight"))                   return RGB(255, 130, 0);
    if (has(s, "water") || has(s, "splash") || has(s, "bubble") || has(s, "wake") || has(s, "swim") ||
        has(s, "boat") || has(s, "carwash") || has(s, "extinguisher"))                      return RGB(40, 150, 255);
    if (has(s, "spark") || has(s, "glass") || has(s, "debris") || has(s, "gunshell") || has(s, "nitro") ||
        has(s, "overheat") || has(s, "jetpack") || has(s, "petrol") || has(s, "spraycan"))  return RGB(255, 225, 0);
    if (has(s, "blood") || has(s, "puke") || has(s, "coke"))                               return RGB(210, 0, 130);
    if (has(s, "smoke") || has(s, "exhale") || has(s, "puff") || has(s, "cloud") || has(s, "teargas") ||
        has(s, "vent") || has(s, "dust") || has(s, "cement") || has(s, "sand") || has(s, "dirt") ||
        has(s, "insects") || has(s, "tree_hit"))                                            return RGB(160, 160, 160);
    return RGB(0, 220, 110);
}

static void write_marker(BYTE *buf, DWORD colour)
{
    BYTE r = GetRValue(colour), g = GetGValue(colour), bl = GetBValue(colour);
    BYTE *pre = buf + MARKER_PRELIT_OFFSET;
    int i;
    memcpy(buf, marker_dff, MARKER_DFF_SIZE);
    for (i = 0; i < MARKER_VERTS; i++) {                       /* prelit RGBA with baked face shading */
        pre[i * 4 + 0] = (BYTE)(r * marker_shade[i] / 255);
        pre[i * 4 + 1] = (BYTE)(g * marker_shade[i] / 255);
        pre[i * 4 + 2] = (BYTE)(bl * marker_shade[i] / 255);
        pre[i * 4 + 3] = 255;
    }
    buf[MARKER_MATCOL_OFFSET + 0] = r;                          /* material colour RGBA */
    buf[MARKER_MATCOL_OFFSET + 1] = g;
    buf[MARKER_MATCOL_OFFSET + 2] = bl;
    buf[MARKER_MATCOL_OFFSET + 3] = 255;
}

/* ---------- frames of simple objects, as the game has them ----------
 * The game loads a model of an objs/tobj IDE section as atomics only: every atomic is taken out of the
 * DFF's clump and given a new identity frame (CFileLoader::SetRelatedModelInfoCB), so the frame
 * transforms in the DFF do nothing. The editor applies them. Most DFFs have identity frames, but some
 * don't: lhouse_barrier1/2/3 (996/994/997) shift their geometry by 1.6-3.4 m along X, 0.5 m along Y and
 * -0.6..+0.2 m in height, each by a different amount, so barriers lined up in the editor stand apart in
 * the game. Each DFF the editor reads from an IMG gets identity frames, unless its model comes from
 * another section (anim, peds, cars, hier, weap), where the game keeps the hierarchy too. Those names are
 * noted as the editor's IDE loader reads them (hook at 0x4FC2D9, where the definition has its name). */

#define IDE_SECTION_HOOK  0x4FC2D9   /* mov eax,[ebp-18h] (section); mov edx,'objs' - 8 bytes            */
#define IDE_SECTION_BACK  0x4FC2E1
#define STR_OBJS          0x4FC52C

static const BYTE IDE_SECTION_ORIG[8] = {0x8B,0x45,0xE8, 0xBA,0x2C,0xC5,0x4F,0x00};

static BOOL __cdecl is_vehicle(int id);   /* the vehicles, below */
static void note_vehicle(int id);

static BOOL g_frames_patched;        /* the IDE loader hook is in, so g_keep_frames is filled */
static char (*g_keep_frames)[24];    /* lower-case model names whose DFF keeps its frames */
static int g_keep_count, g_keep_cap;

static void lower_name(char *dst, const char *src, int n)
{
    int i;
    for (i = 0; i < n - 1 && src[i] && src[i] != '.'; i++)
        dst[i] = (char)((src[i] >= 'A' && src[i] <= 'Z') ? src[i] + 32 : src[i]);
    dst[i] = 0;
}

static BOOL keeps_frames(const char *dffname)
{
    char n[24];
    int i;
    lower_name(n, dffname, sizeof n);
    for (i = 0; i < g_keep_count; i++)
        if (!strcmp(g_keep_frames[i], n)) return TRUE;
    return FALSE;
}

/* called from the IDE loader for every definition: section and model name are Delphi strings */
static void __stdcall ide_definition(const char *section, const BYTE *def)
{
    const char *name = *(const char **)(def + 8);
    if (!section || !name) return;
    if (!lstrcmpiA(section, "objs") || !lstrcmpiA(section, "tobj")) return;
    if (!lstrcmpiA(section, "cars")) note_vehicle(*(const int *)(def + 4));
    if (keeps_frames(name)) return;
    if (g_keep_count == g_keep_cap) {
        int cap = g_keep_cap ? g_keep_cap * 2 : 256;
        void *p = realloc(g_keep_frames, cap * sizeof *g_keep_frames);
        if (!p) return;
        g_keep_frames = (char (*)[24])p;
        g_keep_cap = cap;
    }
    lower_name(g_keep_frames[g_keep_count++], name, 24);
}

static BYTE *build_ide_section_stub(void)
{
    BYTE *mem = (BYTE *)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    emitter e;
    if (!mem) return NULL;
    e.p = e.base = mem;
    e_bytes(&e, "\x60", 1);                               /* pushad                       */
    e_bytes(&e, "\xFF\x75\xE0", 3);                       /* push [ebp-20h]  (definition) */
    e_bytes(&e, "\xFF\x75\xE8", 3);                       /* push [ebp-18h]  (section)    */
    e_rel(&e, 0xE8, (DWORD)ide_definition);
    e_bytes(&e, "\x61", 1);                               /* popad                        */
    e_bytes(&e, IDE_SECTION_ORIG, sizeof IDE_SECTION_ORIG);/* mov eax,[ebp-18h]; mov edx,'objs' */
    e_rel(&e, 0xE9, IDE_SECTION_BACK);
    FlushInstructionCache(GetCurrentProcess(), mem, e.p - mem);
    return mem;
}

/* every frame of the clump's frame list: identity rotation, zero position (parents stay) */
static void reset_frames(BYTE *b, DWORD size)
{
    DWORD pos = 12, end = 12 + rd32(b + 4);
    if (end > size) return;
    while (pos + 12 <= end) {
        DWORD type = rd32(b + pos), csize = rd32(b + pos + 4), p = pos + 12;
        if (csize > end - p) return;
        if (type == 0x0E && csize >= 16 && rd32(b + p) == 1) {   /* Frame List: Struct {count, frames} */
            DWORD n = rd32(b + p + 12), i;
            static const float ident[12] = {1,0,0, 0,1,0, 0,0,1, 0,0,0};
            if (16 + n * 56 > csize) return;
            for (i = 0; i < n; i++) memcpy(b + p + 16 + i * 56, ident, sizeof ident);
            return;
        }
        pos = p + csize;
    }
}

/* ---------- alpha of lit models, as the game draws it ----------
 * The game lights a geometry with rpGEOMETRYLIGHT, and D3D9 then takes the alpha of a vertex from the
 * material (RwD3D9SetSurfaceProperties), not from the vertex colours. The editor blends by the vertex colours,
 * so a model whose colours have alpha 0 is invisible in it. Every lit geometry the editor reads from an IMG gets
 * the alpha the game draws with, in its day and night colours. */

/* [pos, end): the children of one Geometry chunk */
static void lit_alpha_geometry(BYTE *b, DWORD pos, DWORD end)
{
    DWORD day = 0, night = 0, faces = 0, mats = 0, mats_end = 0, flags = 0, nt = 0, nv = 0, nm = 0, i, k;
    BYTE *alpha, *mat_alpha;

    while (pos + 12 <= end) {
        DWORD type = rd32(b + pos), size = rd32(b + pos + 4), p = pos + 12;
        if (size > end - p) return;
        if (type == 0x01 && !day) {
            if (size < 16) return;
            flags = rd32(b + p); nt = rd32(b + p + 4); nv = rd32(b + p + 8);
            if ((flags & 0x01000028) != 0x28) return;           /* lit, with vertex colours, not native data */
            if (!nv || nv > 0x10000 || nt > 0x100000) return;
            day = p + 16;
            if (rd32(b + pos + 8) < 0x10000) day += 12;         /* before RW 3.4: ambient, diffuse, specular */
            faces = day + 4 * nv + 8 * nv * ((flags >> 16) & 0xFF);
            if (faces + 8 * nt > p + size) return;
        } else if (type == 0x08) {
            mats = p; mats_end = p + size;
        } else if (type == 0x03) {
            DWORD q = p, qend = p + size;
            while (q + 12 <= qend && rd32(b + q + 4) <= qend - q - 12) {
                if (rd32(b + q) == 0x253F2F9 && rd32(b + q + 4) >= 4 + 4 * nv && rd32(b + q + 12))
                    night = q + 16;                             /* night colours: a flag, then the colours */
                q += 12 + rd32(b + q + 4);
            }
        }
        pos = p + size;
    }
    if (!day) return;

    alpha = (BYTE *)calloc(nv + 0x10000, 1);                    /* by vertex, then by material */
    if (!alpha) return;
    mat_alpha = alpha + nv;
    if (flags & 0x40)                                           /* rpGEOMETRYMODULATEMATERIALCOLOR */
        while (mats + 12 <= mats_end && rd32(b + mats + 4) <= mats_end - mats - 12) {
            if (rd32(b + mats) == 0x07 && rd32(b + mats + 4) >= 20 && nm < 0x10000)
                mat_alpha[nm++] = b[mats + 24 + 7];             /* Struct: flags, colour RGBA */
            mats += 12 + rd32(b + mats + 4);
        }
    for (i = 0; i < nt; i++) {                                  /* a shared vertex takes the most opaque material */
        WORD f[4];                                              /* vertex 2, vertex 1, material, vertex 3 */
        BYTE a;
        memcpy(f, b + faces + i * 8, sizeof f);
        a = f[2] < nm ? mat_alpha[f[2]] : 255;
        for (k = 0; k < 4; k++)
            if (k != 2 && f[k] < nv && alpha[f[k]] < a) alpha[f[k]] = a;
    }
    for (i = 0; i < nv; i++) {
        b[day + i * 4 + 3] = alpha[i];
        if (night) b[night + i * 4 + 3] = alpha[i];
    }
    free(alpha);
}

static void lit_alpha(BYTE *b, DWORD pos, DWORD end)
{
    while (pos + 12 <= end) {
        DWORD type = rd32(b + pos), size = rd32(b + pos + 4), p = pos + 12;
        if (size > end - p) return;
        if (type == 0x10 || type == 0x1A) lit_alpha(b, p, p + size);   /* Clump, Geometry List */
        else if (type == 0x0F) lit_alpha_geometry(b, p, p + size);
        pos = p + size;
    }
}

static void WINAPI hook_IMGExportBuffer(int index, void *buf)
{
    BYTE rec[32];
    DWORD size;
    dff_scan s;

    if (!g_img_export) {
        HMODULE gi = GetModuleHandleA("GTAINTERFACE.dll");
        if (gi) {
            g_img_export  = (IMGExportBuffer_t)GetProcAddress(gi, "IMGExportBuffer");
            g_img_getfile = (IMGGetThisFile_t)GetProcAddress(gi, "IMGGetThisFile");
        }
        if (!g_img_export) return;
    }
    g_img_export(index, buf);
    if (!g_img_getfile || !buf) return;

    g_img_getfile(rec, index);
    size = rd32(rec + 4) * 2048;                               /* the editor allocates exactly this much */
    if (size < MARKER_DFF_SIZE) return;
    if (rd32((BYTE *)buf) != 0x10) return;                      /* not a clump */

    memset(&s, 0, sizeof s);
    scan_chunks((const BYTE *)buf, 0, size, &s, 0);
    if (s.fx[0] && s.has_geom && s.max_radius < FX_MAX_RADIUS) {
        write_marker((BYTE *)buf, fx_colour(s.fx));
        fx_note_model((const char *)rec + 8, s.fx, s.fx_pos);   /* its particles are drawn by fx.cpp */
    }
    else {
        if (g_frames_patched && !keeps_frames((const char *)rec + 8))
            reset_frames((BYTE *)buf, size);
        lit_alpha((BYTE *)buf, 0, size);
    }
}

/* ---------- the world as SA-MP has it ---------- */

/* An instance of an IPL as the editor keeps it */
#define INST_MODEL   0x04   /* int                                                                   */
#define INST_POS     0x18   /* float x, y, z                                                         */
#define INST_MADE    0x3A   /* byte: made in the editor (0 = of the map)                             */
#define INST_GONE    0x3B   /* byte: 0 shown; 1 removed (exported as RemoveBuildingForPlayer, "new
                               map" brings it back); drawing, picking and the IPL export skip any non-0 */
#define INST_HIDDEN  2      /* ours: hidden like a removed one, neither exported nor brought back    */

/* SA-MP's main.scm (R3), SET_VISIBILITY_OF_CLOSEST_OBJECT_OF_TYPE at 0xC3DE-0xC42C (again at 0xC4A8): the
   crack factory of San Fierro whole, its burnt shell (CF_EXT_DEM_SFS) and the shell's LOD hidden */
static const struct { int model; float x, y, z, radius; BOOL visible; } g_script_visibility[] = {
    {11012, -2166.86f, -236.5f,  40.86f, 40.0f, TRUE},    /* CRACKFACT_SFS    */
    {11088, -2185.49f, -215.55f, 34.31f, 40.0f, FALSE},   /* CF_EXT_DEM_SFS   */
    {11270, -2166.86f, -236.5f,  40.86f, 40.0f, TRUE},    /* LODCRACKFACT_SFS */
    {11282, -2185.49f, -215.55f, 34.31f, 40.0f, FALSE},   /* LODEXT_DEM_SFS   */
};

static int dyn_len(void *arr) { return arr ? ((int *)arr)[-1] : 0; }   /* Delphi dynamic array */

/* The instance of the model closest to a point within a radius (3D), as the script command finds it */
static void set_visibility_of_closest(int model, float x, float y, float z, float radius, BOOL visible)
{
    BYTE *map = *(BYTE **)MAP_PTR, *best = NULL;
    BYTE **ipls;
    float min = radius * radius;
    int i, j;
    if (!map) return;
    ipls = *(BYTE ***)(map + 0x3C);
    for (i = 0; i < dyn_len(ipls); i++) {
        BYTE **inst = *(BYTE ***)(ipls[i] + 8);
        for (j = 0; j < dyn_len(inst); j++) {
            const float *p = (const float *)(inst[j] + INST_POS);
            float dx = p[0] - x, dy = p[1] - y, dz = p[2] - z, d = dx * dx + dy * dy + dz * dz;
            if (*(int *)(inst[j] + INST_MODEL) != model || d >= min) continue;
            min = d;
            best = inst[j];
        }
    }
    if (!best || best[INST_MADE]) return;
    if (!visible && !best[INST_GONE]) best[INST_GONE] = INST_HIDDEN;
    if (visible && best[INST_GONE] == INST_HIDDEN) best[INST_GONE] = 0;
}

/* A path as a Delphi AnsiString constant (reference count -1): the editor keeps it as it is */
typedef struct { LONG refs; LONG len; char s[MAX_PATH + 1]; } delphi_str;

static void load_ipl(delphi_str *path)
{
    DWORD fn = FN_LOADIPL, map = *(DWORD *)MAP_PTR;
    const char *chars = path->s;
    path->refs = -1;
    path->len = (LONG)strlen(path->s);
    __asm {
        push 0                  /* Binary := False: a text IPL from the disk */
        mov ecx, chars
        mov edx, STR_IPL
        mov eax, map
        call fn                 /* register convention, the callee takes its stack argument */
    }
}

/* After the editor's own IPLs, before it links the LODs: SA-MP's IPL, the script's objects, what it hides */
static void after_ipls(void)
{
    static delphi_str samp, scm;
    const char *game = *(const char **)GAME_DIR;
    char *slash;
    HANDLE f;
    DWORD written;
    size_t i;

    if (game) {
        lstrcpynA(samp.s, game, MAX_PATH - 16);
        lstrcatA(samp.s, "\\SAMP\\SAMP.ipl");
        if (GetFileAttributesA(samp.s) != INVALID_FILE_ATTRIBUTES) load_ipl(&samp);
    }

    /* Next to this DLL (the editor's folder). The editor skips IPLs whose path has "path" in it */
    GetModuleFileNameA(g_self, scm.s, MAX_PATH - 20);
    slash = strrchr(scm.s, '\\');
    if (slash) {
        lstrcpyA(slash + 1, "samp_scm.ipl");
        f = CreateFileA(scm.s, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            BOOL ok = WriteFile(f, scm_objects_ipl, sizeof scm_objects_ipl - 1, &written, NULL);
            CloseHandle(f);
            if (ok && written == sizeof scm_objects_ipl - 1) load_ipl(&scm);
        }
    }

    for (i = 0; i < sizeof g_script_visibility / sizeof g_script_visibility[0]; i++)
        set_visibility_of_closest(g_script_visibility[i].model, g_script_visibility[i].x, g_script_visibility[i].y,
                                  g_script_visibility[i].z, g_script_visibility[i].radius, g_script_visibility[i].visible);
}

/* The IPLs SA-MP's main.scm (R3) asks for as it starts: REQUEST_IPL 'CRACK' at 0xC3D5 of the script */
static int __cdecl requested_ipl(const char *name)
{
    return name && lstrcmpiA(name, "crack.ipl") == 0;
}

static int g_requested;

/* In the loop over the archives' IPLs not loaded yet, at "jne <next>" (ZF from inc eax: eax = IndexOf + 1):
   one already loaded goes on to the next as before, one that isn't is loaded only if the script asked */
static BYTE *build_binipl_stub(void)
{
    BYTE *mem = (BYTE *)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    emitter e;
    if (!mem) return NULL;
    e.p = e.base = mem;
    *e.p++ = 0x0F; e_rel(&e, 0x85, BINIPL_NEXT);          /* jne next (loaded already)    */
    *e.p++ = 0x60;                                        /* pushad                       */
    e_bytes(&e, "\xFF\xB5\x3C\xFF\xFF\xFF", 6);       /* push dword [ebp-0C4h] (name) */
    e_rel(&e, 0xE8, (DWORD)requested_ipl);
    e_bytes(&e, "\x83\xC4\x04", 3);                      /* add esp,4                    */
    *e.p++ = 0xA3; e_u32(&e, (DWORD)&g_requested);        /* mov [g_requested],eax        */
    *e.p++ = 0x61;                                        /* popad                        */
    e_bytes(&e, "\x83\x3D", 2); e_u32(&e, (DWORD)&g_requested); *e.p++ = 0;   /* cmp [g_requested],0 */
    *e.p++ = 0x0F; e_rel(&e, 0x84, BINIPL_NEXT);          /* je next (not asked for)      */
    e_rel(&e, 0xE9, BINIPL_LOAD);                         /* load it                      */
    FlushInstructionCache(GetCurrentProcess(), mem, e.p - mem);
    return mem;
}

/* At the end of the scene drawing: the particles, then the instruction it replaced */
static BYTE *build_scene_end_stub(void)
{
    BYTE *mem = (BYTE *)VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    emitter e;
    if (!mem) return NULL;
    e.p = e.base = mem;
    *e.p++ = 0x60;                                        /* pushad                       */
    e_rel(&e, 0xE8, (DWORD)fx_after_scene);               /* call fx_after_scene          */
    *e.p++ = 0x61;                                        /* popad                        */
    e_bytes(&e, SCENE_END_ORIG, sizeof SCENE_END_ORIG);   /* cmp byte [picking],1         */
    e_rel(&e, 0xE9, SCENE_END_BACK);
    FlushInstructionCache(GetCurrentProcess(), mem, e.p - mem);
    return mem;
}

/* At "mov edx,'Processing LOD hierarchy'": our IPLs, then the instruction it replaced */
static BYTE *build_after_ipls_stub(void)
{
    BYTE *mem = (BYTE *)VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    emitter e;
    if (!mem) return NULL;
    e.p = e.base = mem;
    *e.p++ = 0x60;                                        /* pushad                       */
    e_rel(&e, 0xE8, (DWORD)after_ipls);                   /* call after_ipls              */
    *e.p++ = 0x61;                                        /* popad                        */
    *e.p++ = 0xBA; e_u32(&e, STR_LOD_HIERARCHY);          /* mov edx,'Processing LOD...'  */
    e_rel(&e, 0xE9, AFTER_IPLS_BACK);
    FlushInstructionCache(GetCurrentProcess(), mem, e.p - mem);
    return mem;
}

/* GetFloat(eax = index) for btn_camerahereClick: the editor's GetFloat when the list has that number,
   otherwise the current look-at coordinate with that index. Returns in st(0) like the original. */
static BYTE *build_getfloat_stub(void)
{
    BYTE *mem = (BYTE *)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    emitter e;
    BYTE *je_at, *jle_at;
    if (!mem) return NULL;
    e.p = e.base = mem;

    e_bytes(&e, "\x50", 1);                               /* push eax (index)             */
    e_bytes(&e, "\x8B\x0D", 2); e_u32(&e, COORD_LIST);    /* mov ecx,[list]               */
    e_bytes(&e, "\x85\xC9", 2);                           /* test ecx,ecx                 */
    je_at = e.p; e_bytes(&e, "\x74\x00", 2);              /* je no_list                   */
    e_bytes(&e, "\x8B\xC1", 2);                           /* mov eax,ecx                  */
    e_bytes(&e, "\x8B\x10", 2);                           /* mov edx,[eax]                */
    e_bytes(&e, "\xFF\x52\x14", 3);                       /* call [edx+14h]  (GetCount)   */
    e_bytes(&e, "\x5A", 1);                               /* pop edx                      */
    e_bytes(&e, "\x3B\xC2", 2);                           /* cmp eax,edx                  */
    jle_at = e.p; e_bytes(&e, "\x7E\x00", 2);             /* jle missing                  */
    e_bytes(&e, "\x8B\xC2", 2);                           /* mov eax,edx                  */
    e_rel(&e, 0xE9, FN_GETFLOAT);                         /* the editor's GetFloat        */

    je_at[1] = (BYTE)(e.p - (je_at + 2));                 /* no_list:                     */
    e_bytes(&e, "\x5A", 1);                               /* pop edx                      */
    jle_at[1] = (BYTE)(e.p - (jle_at + 2));               /* missing:                     */
    e_bytes(&e, "\xD9\x04\x95", 3); e_u32(&e, CAM_LOOKAT);/* fld dword [CamLookAt+edx*4]  */
    e_bytes(&e, "\xC3", 1);                               /* ret                          */

    FlushInstructionCache(GetCurrentProcess(), mem, e.p - mem);
    return mem;
}

static BOOL __stdcall insert_id_ok(int id)
{
    char msg[160];
    if (id >= 0 && id <= IDE_MAX_ID && ((void **)IDE_BY_ID)[id]) return TRUE;
    wsprintfA(msg, "There is no object with ID %d in the loaded IDE files.", id);
    MessageBoxA(GetActiveWindow(), msg, "Add object", MB_OK | MB_ICONWARNING);
    return FALSE;
}

/* In place of "call TForm1.insertobject" in the <INSERT> handler: inserts only an ID some IDE defines */
static BYTE *build_addobj_stub(void)
{
    BYTE *mem = (BYTE *)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    emitter e;
    if (!mem) return NULL;
    e.p = e.base = mem;

    e_bytes(&e, "\x52\x50\x52", 3);                       /* push edx; push eax; push edx */
    e_rel(&e, 0xE8, (DWORD)insert_id_ok);                 /* call insert_id_ok(ID)        */
    e_bytes(&e, "\x85\xC0", 2);                           /* test eax,eax                 */
    e_bytes(&e, "\x58\x5A", 2);                           /* pop eax; pop edx             */
    e_bytes(&e, "\x74\x05", 2);                           /* jz refuse                    */
    e_rel(&e, 0xE9, FN_INSERTOBJECT);                     /* insertobject(Self, ID, x,y,z)*/
    e_bytes(&e, "\xC2\x0C\x00", 3);                       /* refuse: ret 0Ch (drop x,y,z) */

    FlushInstructionCache(GetCurrentProcess(), mem, e.p - mem);
    return mem;
}

static BYTE *build_undo_model_stub(void)
{
    static const BYTE code[18] = {
        0x39,0x42,0x04,                                   /* cmp [edx+4],eax              */
        0x74,0x0A,                                        /* je same                      */
        0x89,0x42,0x04,                                   /* mov [edx+4],eax              */
        0xC7,0x42,0x08,0xFF,0xFF,0xFF,0xFF,               /* mov dword [edx+8],-1         */
        0x8D,0x55,0xDC};                                  /* same: lea edx,[ebp-24h]      */
    BYTE *mem = (BYTE *)VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    emitter e;
    if (!mem) return NULL;
    e.p = e.base = mem;
    e_bytes(&e, code, sizeof code);
    e_rel(&e, 0xE9, UNDO_SET_BACK);
    FlushInstructionCache(GetCurrentProcess(), mem, e.p - mem);
    return mem;
}

/* ---------- backup of the placed objects ----------
 * Every BACKUP_PERIOD ms (a thread timer of the editor's main thread, so the map is never read while the
 * editor changes it) the objects the editor would export - added objects and removed buildings, the same
 * test and lines as btn_exportmapClick (0x4E9B50) - are written to backups\objects_<session start>.pwn
 * next to the editor, when they changed. One file per session: a new start never overwrites what a crashed
 * one left. The file is written to .tmp and moved over, so a crash while writing keeps the previous one.
 * The editor's import reads the CreateObject / RemoveBuildingForPlayer lines back. */

#define BACKUP_PERIOD     2000
#define INST_ADDED        0x3A       /* byte: 1 = added in the editor                                      */
#define INST_REMOVED      0x3B       /* byte: 1 = removed (exported as RemoveBuildingForPlayer)            */

typedef struct { char *p; size_t len, cap; } textbuf;

static void tb_printf(textbuf *t, const char *fmt, ...)
{
    va_list ap;
    int n;
    if (t->cap - t->len < 512) {
        size_t cap = t->cap ? t->cap * 2 : 65536;
        char *p = (char *)realloc(t->p, cap);
        if (!p) return;
        t->p = p; t->cap = cap;
    }
    va_start(ap, fmt);
    n = _vsnprintf_s(t->p + t->len, t->cap - t->len, _TRUNCATE, fmt, ap);
    va_end(ap);
    if (n > 0) t->len += n;
}

static int dynlen(const void *arr) { return arr ? ((const int *)arr)[-1] : 0; }

/* the lines of btn_exportmapClick (absolute coordinates), or FALSE when the map is not readable */
static BOOL collect_objects(textbuf *t, int *count)
{
    __try {
        BYTE *map = *(BYTE **)MAP_PTR;
        BYTE **ipls;
        int i, j;
        *count = 0;
        if (!map) return TRUE;
        ipls = *(BYTE ***)(map + 0x3C);
        for (i = 0; i < dynlen(ipls); i++) {
            BYTE **insts = *(BYTE ***)(ipls[i] + 8);
            for (j = 0; j < dynlen(insts); j++) {
                BYTE *o = insts[j];
                int id = *(int *)(o + 4);
                float *pos = (float *)(o + 0x18), *rot = (float *)(o + 0x40);
                if (o[INST_REMOVED] == 0 && o[INST_ADDED] == 1) {
                    if (is_vehicle(id))
                        tb_printf(t, "CreateVehicle(%d, %0.4f, %0.4f, %0.4f, %0.4f, -1, -1, 100);\r\n",
                                  id, pos[0], pos[1], pos[2], rot[2]);
                    else
                        tb_printf(t, "CreateObject(%d, %0.5f, %0.5f, %0.5f,   %0.5f, %0.5f, %0.5f);\r\n",
                                  id, pos[0], pos[1], pos[2], rot[0], rot[1], rot[2]);
                    ++*count;
                } else if (o[INST_REMOVED] == 1 && o[INST_ADDED] == 0) {
                    tb_printf(t, "RemoveBuildingForPlayer(playerid, %d, %0.4f, %0.4f, %0.4f, 0.25);\r\n",
                              id, pos[0], pos[1], pos[2]);
                    ++*count;
                }
            }
        }
        return TRUE;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return FALSE;
    }
}

static char g_backup_path[MAX_PATH];
static char g_session_time[32];
static unsigned __int64 g_backup_hash;
static BOOL g_backup_written;

static void CALLBACK backup_tick(HWND hwnd, UINT msg, UINT_PTR id, DWORD time)
{
    textbuf body = {0}, file = {0};
    unsigned __int64 h = 14695981039346656037ULL;
    int count;
    size_t i;
    (void)hwnd; (void)msg; (void)id; (void)time;

    if (!collect_objects(&body, &count)) goto done;
    for (i = 0; i < body.len; i++) { h ^= (BYTE)body.p[i]; h *= 1099511628211ULL; }
#ifndef BACKUP_TEST
    if (body.len == 0 && !g_backup_written) goto done;     /* nothing placed yet: no file */
#endif
    if (g_backup_written && h == g_backup_hash) goto done;

    {
        SYSTEMTIME st;
        char tmp[MAX_PATH + 4];
        HANDLE f;
        DWORD wr;
        BOOL ok;
        GetLocalTime(&st);
        tb_printf(&file, "// SA-MP Map Construction: backup of the placed objects (version.dll)\r\n"
                         "// session started %s, saved %04d-%02d-%02d %02d:%02d:%02d, %d lines\r\n\r\n",
                  g_session_time, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, count);
        if (!file.p) goto done;
        wsprintfA(tmp, "%s.tmp", g_backup_path);
        f = CreateFileA(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f == INVALID_HANDLE_VALUE) goto done;
        ok = WriteFile(f, file.p, (DWORD)file.len, &wr, NULL) && wr == file.len;
        if (ok && body.len) ok = WriteFile(f, body.p, (DWORD)body.len, &wr, NULL) && wr == body.len;
        ok = FlushFileBuffers(f) && ok;
        CloseHandle(f);
        if (ok && MoveFileExA(tmp, g_backup_path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            g_backup_hash = h;
            g_backup_written = TRUE;
        } else {
            DeleteFileA(tmp);
        }
    }
done:
    free(body.p);
    free(file.p);
}

static void start_backup(void)
{
    char dir[MAX_PATH];
    char *slash;
    SYSTEMTIME st;
    DWORD n = GetModuleFileNameA(g_self, dir, MAX_PATH);
    if (!n || n >= MAX_PATH || !(slash = strrchr(dir, '\\'))) return;
    lstrcpyA(slash, "\\backups");
    CreateDirectoryA(dir, NULL);
    GetLocalTime(&st);
    wsprintfA(g_session_time, "%04d-%02d-%02d %02d:%02d:%02d",
              st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    if (lstrlenA(dir) + 48 >= MAX_PATH) return;
    wsprintfA(g_backup_path, "%s\\objects_%04d-%02d-%02d_%02d-%02d-%02d_%lu.pwn", dir,
              st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, GetCurrentProcessId());
    SetTimer(NULL, 0, BACKUP_PERIOD, backup_tick);
}

/* replaces the kill at the end of FormClose: the last state goes to the backup, then this editor ends */
static void editor_exit(void)
{
    if (g_backup_path[0]) backup_tick(NULL, 0, 0, 0);
    TerminateProcess(GetCurrentProcess(), 0);
}

/* ---------- About window: this project, its author and links ----------
 * Twnd_about is built from the DFM resource TWND_ABOUT. Below its text (alTop labels up to y=78) there is
 * room until the bottom panel (y=145) for four more 13 px lines, so the window keeps its size. A copy of
 * the DFM with four more TLabels goes into a buffer of this DLL. Windows refuses a resource whose data
 * lies outside the image ("Resource Twnd_about not found"), so the resource stays as it is and the
 * editor's imports of LoadResource / LockResource / SizeofResource hand out the copy for it. The two links
 * are clickable: their OnClick names two methods added to the form's published method table (a copy with
 * btn_clearClick plus them, the VMT points to it), which open the browser. */

#define ABOUT_DATA_ENTRY  0x5A1CA0   /* IMAGE_RESOURCE_DATA_ENTRY of RCDATA TWND_ABOUT                     */
#define ABOUT_DFM_RVA     0x1C9D94
#define ABOUT_DFM_SIZE    22585
#define ABOUT_INSERT_AT   0x4CB6     /* in the DFM: start of the Label6 object, after Image1               */
#define ABOUT_VMT_METHODS 0x4D9594   /* Twnd_about VMT: vmtMethodTable                                     */
#define ABOUT_METHODS     0x4D9747   /* its table: 1 entry, btn_clearClick                                  */
#define ABOUT_METHODS_LEN 23

#define URL_FORUM         "https://pawn.wiki/index.php?showtopic=595"
#define URL_REPO          "https://github.com/Romz24/mapconstruction-fix"

static const BYTE ABOUT_METHODS_ORIG[ABOUT_METHODS_LEN] = {
    0x01,0x00, 0x15,0x00, 0xA0,0x97,0x4D,0x00, 0x0E,'b','t','n','_','c','l','e','a','r','C','l','i','c','k'};

/* Delphi methods called as Self.Method(Sender) in eax/edx: no stack arguments, so plain cdecl fits */
static void open_url(const char *url)
{
    ShellExecuteA(GetActiveWindow(), "open", url, NULL, NULL, SW_SHOWNORMAL);
}
static void about_forum_click(void) { open_url(URL_FORUM); }
static void about_repo_click(void)  { open_url(URL_REPO); }

typedef struct { BYTE *p; } dfmw;
static void dw_bytes(dfmw *w, const void *b, size_t n) { memcpy(w->p, b, n); w->p += n; }
static void dw_ss(dfmw *w, const char *s) { size_t n = strlen(s); *w->p++ = (BYTE)n; dw_bytes(w, s, n); }
static void dw_int(dfmw *w, const char *prop, int v)
{
    short s = (short)v;
    dw_ss(w, prop); *w->p++ = 3; dw_bytes(w, &s, 2);          /* vaInt16 */
}
static void dw_ident(dfmw *w, const char *prop, const char *v) { dw_ss(w, prop); *w->p++ = 7; dw_ss(w, v); }
static void dw_str(dfmw *w, const char *prop, const char *v)   { dw_ss(w, prop); *w->p++ = 6; dw_ss(w, v); }

/* a centred alTop TLabel like the form's own; link: blue, underlined, hand cursor, OnClick */
static void dw_label(dfmw *w, const char *name, int top, const char *caption, const char *onclick)
{
    dw_ss(w, "TLabel"); dw_ss(w, name);
    dw_int(w, "Left", 0); dw_int(w, "Top", top); dw_int(w, "Width", 639); dw_int(w, "Height", 13);
    if (onclick) dw_ident(w, "Cursor", "crHandPoint");
    dw_ident(w, "Align", "alTop");
    dw_ident(w, "Alignment", "taCenter");
    dw_str(w, "Caption", caption);
    if (onclick) {
        dw_ident(w, "Font.Charset", "DEFAULT_CHARSET");
        dw_ident(w, "Font.Color", "clBlue");
        dw_int(w, "Font.Height", -11);
        dw_str(w, "Font.Name", "MS Sans Serif");
        dw_ss(w, "Font.Style"); *w->p++ = 11; dw_ss(w, "fsUnderline"); *w->p++ = 0;   /* vaSet */
        dw_ss(w, "ParentFont"); *w->p++ = 8;                                          /* vaFalse */
    }
    dw_ident(w, "Layout", "tlCenter");
    if (onclick) dw_ident(w, "OnClick", onclick);
    *w->p++ = 0;                                              /* end of properties */
    *w->p++ = 0;                                              /* no children */
}

static BYTE g_about_dfm[ABOUT_DFM_SIZE + 2048];
static DWORD g_about_dfm_len;
static BYTE g_about_methods[128];

static HGLOBAL (WINAPI *real_LoadResource)(HMODULE, HRSRC);
static LPVOID  (WINAPI *real_LockResource)(HGLOBAL);
static DWORD   (WINAPI *real_SizeofResource)(HMODULE, HRSRC);

static HGLOBAL WINAPI my_LoadResource(HMODULE mod, HRSRC res)
{
    if (res == (HRSRC)ABOUT_DATA_ENTRY) return (HGLOBAL)g_about_dfm;
    return real_LoadResource(mod, res);
}
static LPVOID WINAPI my_LockResource(HGLOBAL h)
{
    if (h == (HGLOBAL)g_about_dfm) return g_about_dfm;
    return real_LockResource(h);
}
static DWORD WINAPI my_SizeofResource(HMODULE mod, HRSRC res)
{
    if (res == (HRSRC)ABOUT_DATA_ENTRY) return g_about_dfm_len;
    return real_SizeofResource(mod, res);
}

/* every import slot of editor.exe that holds `real` gets `hook` */
static void hook_imports(void *real, void *hook)
{
    BYTE *base = (BYTE *)0x400000;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dir = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir->VirtualAddress);
    for (; d->Name; d++) {
        DWORD *slot = (DWORD *)(base + d->FirstThunk);
        for (; *slot; slot++)
            if (*slot == (DWORD)real) write_mem(slot, &hook, 4);
    }
}

static BOOL about_matches(void)
{
    IMAGE_RESOURCE_DATA_ENTRY *de = (IMAGE_RESOURCE_DATA_ENTRY *)ABOUT_DATA_ENTRY;
    const BYTE *dfm = VA(0x400000 + ABOUT_DFM_RVA);
    return de->OffsetToData == ABOUT_DFM_RVA && de->Size == ABOUT_DFM_SIZE &&
           !memcmp(dfm, "TPF0\x0ATwnd_about", 15) &&
           !memcmp(dfm + ABOUT_INSERT_AT, "\x06TLabel\x06Label6", 14) &&
           *(DWORD *)ABOUT_VMT_METHODS == ABOUT_METHODS &&
           !memcmp(VA(ABOUT_METHODS), ABOUT_METHODS_ORIG, ABOUT_METHODS_LEN);
}

static void patch_about(void)
{
    const BYTE *dfm = VA(0x400000 + ABOUT_DFM_RVA);
    dfmw w;
    BYTE *m;
    DWORD tbl;

    w.p = g_about_dfm;
    dw_bytes(&w, dfm, ABOUT_INSERT_AT);
    dw_label(&w, "LabelFix0", 78, "", NULL);
    dw_label(&w, "LabelFix1", 91, "Fixes and improvements (mapconstruction-fix): Romzes", NULL);
    dw_label(&w, "LabelFix2", 104, URL_FORUM, "aboutForumClick");
    dw_label(&w, "LabelFix3", 117, URL_REPO, "aboutRepoClick");
    dw_bytes(&w, dfm + ABOUT_INSERT_AT, ABOUT_DFM_SIZE - ABOUT_INSERT_AT);

    /* method table: count, then {size, code, name} - btn_clearClick as it was, then ours */
    m = g_about_methods;
    *(WORD *)m = 3; m += 2;
    memcpy(m, ABOUT_METHODS_ORIG + 2, ABOUT_METHODS_LEN - 2); m += ABOUT_METHODS_LEN - 2;
    {
        static const char *names[2] = {"aboutForumClick", "aboutRepoClick"};
        void *codes[2];
        int k;
        codes[0] = (void *)about_forum_click;
        codes[1] = (void *)about_repo_click;
        for (k = 0; k < 2; k++) {
            BYTE n = (BYTE)strlen(names[k]);
            *(WORD *)m = (WORD)(2 + 4 + 1 + n);
            memcpy(m + 2, &codes[k], 4);
            m[6] = n;
            memcpy(m + 7, names[k], n);
            m += 7 + n;
        }
    }

    g_about_dfm_len = (DWORD)(w.p - g_about_dfm);
    {
        HMODULE k32 = GetModuleHandleA("kernel32.dll");
        real_LoadResource = (HGLOBAL (WINAPI *)(HMODULE, HRSRC))GetProcAddress(k32, "LoadResource");
        real_LockResource = (LPVOID (WINAPI *)(HGLOBAL))GetProcAddress(k32, "LockResource");
        real_SizeofResource = (DWORD (WINAPI *)(HMODULE, HRSRC))GetProcAddress(k32, "SizeofResource");
        if (!real_LoadResource || !real_LockResource || !real_SizeofResource) return;
    }
    tbl = (DWORD)g_about_methods;
    write_mem(VA(ABOUT_VMT_METHODS), &tbl, 4);
    hook_imports((void *)real_LoadResource, (void *)my_LoadResource);
    hook_imports((void *)real_LockResource, (void *)my_LockResource);
    hook_imports((void *)real_SizeofResource, (void *)my_SizeofResource);
}

/* ---------- TXD texture count warning ----------
 * The TXD loader (0x4F5480) reads the texture count of a dictionary as one byte (the file has a word) and
 * shows "%s contains unusual number of textures: %d - please investigate." when it is over 200, then loads
 * every texture anyway. LOD dictionaries of custom maps (lod_alledovo.txd: 219) brought that box up on every
 * start. The limit becomes 255: the box never shows for a count the loader can hold. */
#define TXD_COUNT_CMP 0x4F54F8   /* cmp byte [ebp-0Dh],0C8h; jbe +49h                                     */

static void patch_txd_count(void)
{
    static const BYTE orig[6] = {0x80, 0x7D, 0xF3, 0xC8, 0x76, 0x49};
    BYTE limit = 0xFF;
    if (!memcmp(VA(TXD_COUNT_CMP), orig, sizeof orig)) write_mem(VA(TXD_COUNT_CMP + 3), &limit, 1);
}

/* ---------- DXT5 textures ----------
 * The TXD loader knows DXT1 and DXT3 only: for any other DXTn it shows a box with the format and leaves the
 * texture without an image, so the model is drawn white. DXT5 has its own OpenGL format; DXT2 and DXT4 are
 * DXT3 and DXT5 with premultiplied colours, their blocks are the same. */
#define TXD_DXT_CASE    0x4F572F   /* al = digit - '1', not 0: sub al,2; je <DXT3>                       */
#define TXD_DXT3_FORMAT 0x4F57E4   /* push 83F2h (GL_COMPRESSED_RGBA_S3TC_DXT3_EXT)                      */
#define TXD_DXT3_BACK   0x4F57E9

static void patch_txd_dxt5(void)
{
    static const BYTE case_orig[8] = {0x2C,0x02, 0x0F,0x84,0x90,0x00,0x00,0x00};
    static const BYTE case_new[8]  = {0x2C,0x05, 0x0F,0x82,0x90,0x00,0x00,0x00};   /* sub al,5; jb: '2'..'5' */
    static const BYTE push_orig[5] = {0x68, 0xF2,0x83,0x00,0x00};
    BYTE jmp[5] = {0xE9};
    BYTE *mem;
    emitter e;
    if (memcmp(VA(TXD_DXT_CASE), case_orig, sizeof case_orig) ||
        memcmp(VA(TXD_DXT3_FORMAT), push_orig, sizeof push_orig)) return;
    mem = (BYTE *)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!mem) return;
    e.p = e.base = mem;
    e_bytes(&e, "\x80\x7D\xBB\x34", 4);                   /* cmp byte [ebp-45h],'4'       */
    e_bytes(&e, "\xB8\xF2\x83\x00\x00", 5);               /* mov eax,83F2h   (DXT3)       */
    e_bytes(&e, "\x72\x01", 2);                           /* jb +1                        */
    e_bytes(&e, "\x40", 1);                               /* inc eax         (DXT5: 83F3h) */
    e_bytes(&e, "\x50", 1);                               /* push eax                     */
    e_rel(&e, 0xE9, TXD_DXT3_BACK);
    FlushInstructionCache(GetCurrentProcess(), mem, e.p - mem);

    *(DWORD *)(jmp + 1) = (DWORD)mem - (TXD_DXT3_FORMAT + 5);
    write_mem(VA(TXD_DXT3_FORMAT), jmp, sizeof jmp);
    write_mem(VA(TXD_DXT_CASE), case_new, sizeof case_new);
}

/* ---------- alpha of textures without a mask name ----------
 * TDffLoader.glDrawRecurse sets up blending and the alpha test only for a material that names a mask texture.
 * Many textures have alpha without one. Blending is on for the whole scene, but its function is whatever a
 * model with a mask left, so leaves were drawn as solid quads until one was drawn. Now every textured
 * material sets both. */
#define MASK_NAME_JE 0x4F876D   /* je <past the alpha setup> when the mask name is empty                 */

static void patch_mask_alpha(void)
{
    static const BYTE orig[7] = {0x74,0x3F, 0x68,0xE2,0x0B,0x00,0x00};   /* je; push GL_BLEND */
    static const BYTE nops[2] = {0x90, 0x90};
    if (!memcmp(VA(MASK_NAME_JE), orig, sizeof orig)) write_mem(VA(MASK_NAME_JE), nops, sizeof nops);
}

/* ---------- speed of the drawing ----------
 * Most of a frame went into searches the editor repeats for every object it draws:
 *  - is it selected: IndexOf in a list box of the form, a window message per object;
 *  - rendermodel (0x4DE01C) and findIDE (0x4DE1B0): all the components, all the IDE definitions.
 * Unloaded models and textures stayed in the component list, so the searches got longer the longer the editor
 * ran, and one texture of every unloaded TXD stayed in video memory. Now the selection is read once a frame,
 * the other two look in tables, and StreamView (0x4E5A88) reuses the unloaded components.
 *
 * StreamView ran from a 100 ms timer only, at most "streaming limit" models at a time. Now it also runs after
 * every frame, for 10 ms at most; what it did not get to is asked for again by the next frame. It no longer
 * processes messages to show the file name: the timer could run right there and free the texture loader just
 * created, which nothing refers to yet (access violation on "Add" in the Objects tab). */
#define FN_RENDERMODEL     0x4DE01C   /* rendermodel(ID): index of the component or -1                   */
#define FN_FINDIDE         0x4DE1B0   /* findIDE(ID, wantindex): ^definition or nil                      */
#define FN_FINDIDE_BACK    0x4DE1B6
#define FN_STREAMVIEW      0x4E5A88   /* TForm1.StreamView                                               */
#define FN_COMPONENTCREATE 0x424940   /* TComponent.Create(AOwner)                                       */
#define FN_SWAPBUFFERS     0x406BA4   /* import thunk                                                    */
#define FN_PROCESSMESSAGES 0x482524   /* TApplication.ProcessMessages (eax = Application)                */
#define FN_LSTRCLR         0x404208   /* System.@LStrClr(var s)                                          */
#define FN_DYNHIGH         0x40533C   /* System.@DynArrayHigh, @DynArrayLength                           */
#define FN_DYNLENGTH       0x405334
#define EDITOR_FORM        0x501B80   /* the main form                                                   */
#define COMPONENTS         0x501B84   /* GtaObject: +10h TList of the components (+4 items, +8 count)    */
#define CLASS_DFF          0x4DC868   /* class references of the model and the texture components        */
#define CLASS_TXD          0x4DC7AC
#define FRAME_NUMBER       0x4FF22C
#define CALL_CREATE_DFF    0x4E5B79   /* in StreamView                                                   */
#define CALL_CREATE_TXD    0x4E5DAD
#define CALL_SWAP          0x4DF997   /* in Idle                                                         */
#define CALL_TXD_HIGH      0x4F5A60   /* in TTxdLoader.unload: count for glDeleteTextures                */
#define STREAM_NEXT        0x4E5EDE   /* dec [ebp-8]; cmp [ebp-8],-1; jne <next model>                   */
#define SELECTED_CHECK     0x4E159B   /* Format('%d %d') and IndexOf                                     */
#define LOOP_CHECK         0x4E3796   /* mov eax,[ebp-48h]; cmp [eax+8],-1; je                           */
#define DRAW_CHECK         0x4E12A9   /* mov eax,[ebp-18h]; cmp [eax+8],-1; je                           */
#define TIMER_AFFINITY     0x4EA477   /* SetThreadAffinityMask(GetCurrentThread, 1) every 100 ms         */

#define INST_LOADED  0x08   /* int: index of the model component, -1 = none                         */
#define DFF_IDE      0x30
#define DFF_MODEL    0x34
#define DFF_CLEAR    0x38   /* byte: unloaded                                                       */
#define DFF_COLLLIST 0x5C
#define TXD_LOADER   0x34
#define TXD_REFS     0x38

#define FIELD(p, ofs) (*(int *)((BYTE *)(p) + (ofs)))
#define MAX_ID 65536
#define REUSED_MAX 256

static const DWORD g_stream_pm_calls[2] = {0x4E5C14, 0x4E5DF4};
static int   g_model_slot[MAX_ID];            /* ID -> component index + 1                            */
static int   g_scanned;                       /* components already in g_model_slot                   */
static int   g_reused[REUSED_MAX], g_reused_count;   /* components given a new ID since then  */
static struct { int file, item; } g_ide_slot[MAX_ID];
static BYTE *g_findide_orig;
static struct { int ipl, item; } g_selected[1024];
static int   g_selected_count;
static DWORD g_selected_frame = 0xFFFFFFFF;
static BOOL  g_stream_limited;
static DWORD g_stream_start;

static BYTE **components(int *count)
{
    BYTE *owner = *(BYTE **)COMPONENTS, *list = owner ? *(BYTE **)(owner + 0x10) : NULL;
    *count = list ? FIELD(list, 8) : 0;
    return list ? *(BYTE ***)(list + 4) : NULL;
}

static BOOL is_model(BYTE *c, int id)
{
    return c && *(DWORD *)c == *(DWORD *)CLASS_DFF && FIELD(c, DFF_IDE) == id && FIELD(c, DFF_MODEL) &&
           !c[DFF_CLEAR];
}

static int __cdecl find_model(int id)
{
    int count, i;
    BYTE **list = components(&count);
    if (g_scanned > count) g_scanned = 0;
    for (; g_scanned < count; g_scanned++) {
        BYTE *c = list[g_scanned];
        if (c && *(DWORD *)c == *(DWORD *)CLASS_DFF && (DWORD)FIELD(c, DFF_IDE) < MAX_ID)
            g_model_slot[FIELD(c, DFF_IDE)] = g_scanned + 1;
    }
    while (g_reused_count) {
        i = g_reused[--g_reused_count];
        if (i < count && (DWORD)FIELD(list[i], DFF_IDE) < MAX_ID) g_model_slot[FIELD(list[i], DFF_IDE)] = i + 1;
    }
    if ((DWORD)id >= MAX_ID) return -1;
    i = g_model_slot[id] - 1;
    return i >= 0 && i < count && is_model(list[i], id) ? i : -1;
}

/* A component can hold another model by now: such an index would never be looked up again */
static void __cdecl check_instance(BYTE *inst)
{
    int count, i = FIELD(inst, INST_LOADED);
    BYTE **list;
    if (i == -1) return;
    list = components(&count);
    if (i < 0 || i >= count || !is_model(list[i], *(int *)(inst + INST_MODEL))) FIELD(inst, INST_LOADED) = -1;
}

static BYTE *__cdecl find_ide(int id)
{
    BYTE **files = *(BYTE ***)(*(BYTE **)MAP_PTR + 0x38);
    int f, i, count = dyn_len(files);
    BOOL small_id = (DWORD)id < MAX_ID;
    if (small_id) {
        f = g_ide_slot[id].file;
        i = g_ide_slot[id].item;
        if (f < count) {
            BYTE **items = *(BYTE ***)(files[f] + 4);
            if (i < dyn_len(items) && FIELD(items[i], 4) == id) return (BYTE *)&items[i];
        }
    }
    for (f = 0; f < count; f++) {
        BYTE **items = *(BYTE ***)(files[f] + 4);
        int n = dyn_len(items);
        for (i = 0; i < n; i++)
            if (FIELD(items[i], 4) == id) {
                if (small_id) { g_ide_slot[id].file = f; g_ide_slot[id].item = i; }
                return (BYTE *)&items[i];
            }
    }
    return NULL;
}

/* An unloaded component, made look like a new one, or NULL */
static BYTE *__cdecl reuse_component(DWORD cls)
{
    int count, i;
    BYTE **list = components(&count);
    BOOL dff = cls == *(DWORD *)CLASS_DFF;
    for (i = 0; i < count; i++) {
        BYTE *c = list[i];
        if (!c || *(DWORD *)c != cls) continue;
        if (dff) {
            if (FIELD(c, DFF_MODEL) || !c[DFF_CLEAR]) continue;
            memset(c + DFF_IDE, 0, DFF_COLLLIST + 4 - DFF_IDE);
            if (g_reused_count < REUSED_MAX) g_reused[g_reused_count++] = i;   /* its new ID is read later */
            else g_scanned = 0;
        }
        else {
            if (FIELD(c, TXD_LOADER) || FIELD(c, TXD_REFS) > 0) continue;
            FIELD(c, TXD_REFS) = 0;
        }
        return c;
    }
    return NULL;
}

/* TStrings of the selection list box: vmt+14h GetCount, vmt+0Ch Get(Index; var s) */
static void read_selection(void)
{
    BYTE *box = *(BYTE **)(*(BYTE **)EDITOR_FORM + 0x6EC), *items = *(BYTE **)(box + 0x218);
    int i, n;
    __asm {
        mov eax, items
        mov edx, [eax]
        call dword ptr [edx + 14h]
        mov n, eax
    }
    if (n > (int)(sizeof g_selected / sizeof g_selected[0])) n = sizeof g_selected / sizeof g_selected[0];
    for (i = 0; i < n; i++) {
        char *s = NULL, *end;
        __asm {
            push ebx
            mov eax, items
            mov edx, i
            lea ecx, s
            mov ebx, [eax]
            call dword ptr [ebx + 0Ch]
            pop ebx
        }
        g_selected[i].ipl = s ? strtol(s, &end, 10) : -1;
        g_selected[i].item = s ? strtol(end, NULL, 10) : -1;
        __asm {
            lea eax, s
            mov edx, FN_LSTRCLR
            call edx
        }
    }
    g_selected_count = n;
}

static BOOL __cdecl is_selected(int ipl, int item)
{
    int i;
    if (g_selected_frame != *(DWORD *)FRAME_NUMBER) {
        g_selected_frame = *(DWORD *)FRAME_NUMBER;
        read_selection();
    }
    for (i = 0; i < g_selected_count; i++)
        if (g_selected[i].item == item && g_selected[i].ipl == ipl) return TRUE;
    return FALSE;
}

static BOOL __cdecl stream_time_is_up(void)
{
    return g_stream_limited && GetTickCount() - g_stream_start >= 10;
}

static BOOL WINAPI frame_end(HDC dc)
{
    BOOL r = ((BOOL (WINAPI *)(HDC))FN_SWAPBUFFERS)(dc);
    void *form = *(void **)EDITOR_FORM;
    g_stream_limited = TRUE;
    g_stream_start = GetTickCount();
    __asm {
        mov eax, form
        mov edx, FN_STREAMVIEW
        call edx
    }
    g_stream_limited = FALSE;
    return r;
}

/* Delphi passes the first arguments in eax, edx, ecx */
static __declspec(naked) void hook_rendermodel(void)
{
    __asm {
        push eax
        call find_model
        pop ecx
        ret
    }
}

static __declspec(naked) void hook_findide(void)
{
    __asm {
        test dl, dl
        jne original                 /* wantindex: it also looks the files up in the archives */
        push eax
        call find_ide
        pop ecx
        ret
    original:
        jmp dword ptr [g_findide_orig]
    }
}

static __declspec(naked) void hook_create(void)
{
    __asm {
        push ecx
        push edx
        push eax
        call reuse_component
        test eax, eax
        jne reused
        pop eax
        pop edx
        pop ecx
        push FN_COMPONENTCREATE
        ret
    reused:
        add esp, 12
        ret
    }
}

static __declspec(naked) void hook_selected(void)
{
    __asm {
        push dword ptr [ebp - 8]
        push dword ptr [ebp - 4]
        call is_selected
        add esp, 8
        test eax, eax
        mov eax, 4E162Bh             /* selected                                              */
        jne done
        mov eax, 4E15F7h             /* goes on to compare with the last clicked object       */
    done:
        jmp eax
    }
}

static __declspec(naked) void hook_loop_check(void)
{
    __asm {
        push dword ptr [ebp - 48h]
        call check_instance
        pop eax
        cmp dword ptr [eax + INST_LOADED], -1
        mov eax, 4E3807h
        je done
        mov eax, 4E379Fh
    done:
        jmp eax
    }
}

static __declspec(naked) void hook_draw_check(void)
{
    __asm {
        push dword ptr [ebp - 18h]
        call check_instance
        pop eax
        cmp dword ptr [eax + INST_LOADED], -1
        mov eax, 4E1AA7h
        je done
        mov eax, 4E12B6h
    done:
        jmp eax
    }
}

static __declspec(naked) void hook_stream_next(void)
{
    __asm {
        call stream_time_is_up
        test eax, eax
        jne stop
        dec dword ptr [ebp - 8]
        cmp dword ptr [ebp - 8], -1
        je stop
        mov eax, 4E5AEDh
        jmp eax
    stop:
        mov eax, 4E5EEBh
        jmp eax
    }
}

static BOOL calls(DWORD at, DWORD fn) { return *VA(at) == 0xE8 && at + 5 + *(DWORD *)VA(at + 1) == fn; }

static void redirect(DWORD at, BYTE op, const void *fn)   /* call or jmp rel32 */
{
    BYTE b[5];
    b[0] = op;
    *(DWORD *)(b + 1) = (DWORD)fn - (at + 5);
    write_mem(VA(at), b, sizeof b);
}

static void patch_speed(void)
{
    static const BYTE rendermodel_orig[8] = {0x55, 0x8B,0xEC, 0x83,0xC4,0xEC, 0x89,0x45};
    static const BYTE findide_orig[8]     = {0x55, 0x8B,0xEC, 0x83,0xC4,0xC8, 0x33,0xC9};
    static const BYTE loop_orig[9]        = {0x8B,0x45,0xB8, 0x83,0x78,0x08,0xFF, 0x74,0x68};
    static const BYTE draw_orig[13]       = {0x8B,0x45,0xE8, 0x83,0x78,0x08,0xFF, 0x0F,0x84,0xF1,0x07,0x00,0x00};
    static const BYTE selected_orig[10]   = {0x8D,0x85,0x5C,0xFF,0xFF,0xFF, 0x50, 0x8B,0x45,0xFC};
    static const BYTE next_orig[13]       = {0xFF,0x4D,0xF8, 0x83,0x7D,0xF8,0xFF, 0x0F,0x85,0x02,0xFC,0xFF,0xFF};
    static const BYTE affinity_orig[13]   = {0x6A,0x01, 0xE8,0x5E,0xC2,0xF1,0xFF, 0x50, 0xE8,0x00,0xC4,0xF1,0xFF};
    static const BYTE affinity_new[2]     = {0xEB, 0x0B};                          /* jmp past it */
    static const BYTE nops[5]             = {0x90, 0x90, 0x90, 0x90, 0x90};
    emitter e;
    int i;
    if (memcmp(VA(FN_RENDERMODEL), rendermodel_orig, sizeof rendermodel_orig) ||
        memcmp(VA(FN_FINDIDE), findide_orig, sizeof findide_orig) ||
        memcmp(VA(LOOP_CHECK), loop_orig, sizeof loop_orig) ||
        memcmp(VA(DRAW_CHECK), draw_orig, sizeof draw_orig) ||
        memcmp(VA(SELECTED_CHECK), selected_orig, sizeof selected_orig) ||
        memcmp(VA(STREAM_NEXT), next_orig, sizeof next_orig) ||
        memcmp(VA(TIMER_AFFINITY), affinity_orig, sizeof affinity_orig) ||
        !calls(CALL_CREATE_DFF, FN_COMPONENTCREATE) || !calls(CALL_CREATE_TXD, FN_COMPONENTCREATE) ||
        !calls(CALL_SWAP, FN_SWAPBUFFERS) || !calls(CALL_TXD_HIGH, FN_DYNHIGH) ||
        !calls(g_stream_pm_calls[0], FN_PROCESSMESSAGES) || !calls(g_stream_pm_calls[1], FN_PROCESSMESSAGES)) return;

    g_findide_orig = (BYTE *)VirtualAlloc(NULL, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_findide_orig) return;
    e.p = e.base = g_findide_orig;
    e_bytes(&e, findide_orig, 6);
    e_rel(&e, 0xE9, FN_FINDIDE_BACK);
    FlushInstructionCache(GetCurrentProcess(), g_findide_orig, 16);

    redirect(FN_RENDERMODEL, 0xE9, (void *)hook_rendermodel);
    redirect(FN_FINDIDE, 0xE9, (void *)hook_findide);
    redirect(LOOP_CHECK, 0xE9, (void *)hook_loop_check);
    redirect(DRAW_CHECK, 0xE9, (void *)hook_draw_check);
    redirect(SELECTED_CHECK, 0xE9, (void *)hook_selected);
    redirect(STREAM_NEXT, 0xE9, (void *)hook_stream_next);
    redirect(CALL_CREATE_DFF, 0xE8, (void *)hook_create);
    redirect(CALL_CREATE_TXD, 0xE8, (void *)hook_create);
    redirect(CALL_SWAP, 0xE8, (void *)frame_end);
    redirect(CALL_TXD_HIGH, 0xE8, (void *)FN_DYNLENGTH);
    for (i = 0; i < 2; i++) write_mem(VA(g_stream_pm_calls[i]), nops, sizeof nops);
    write_mem(VA(TIMER_AFFINITY), affinity_new, sizeof affinity_new);
}

/* ---------- order of the transparent objects ----------
 * With "Corect Alpha mode" on, glDraw draws the objects with alpha (IDE flags DRAW_LAST, ADDITIVE and no
 * backface culling) in a second pass, but it had one per IPL and followed the map order in it. A tree of the
 * first IPL was drawn before the ground and the buildings of the next ones and hid them: water and sky showed
 * between its leaves. The pass also ignored the LOD choice, so a LOD with DRAW_LAST was drawn all the time,
 * over the model it stands for. Now the first pass notes the objects it leaves for later (drawthisobject,
 * 0x4E11E8), and they are drawn once after all the IPLs, the farthest first, as in the game. Models that only
 * have backface culling disabled go before the rest: the ground and buildings can be among them. Models with
 * NO_ZBUFFER_WRITE (neon signs) are drawn without writing the depth, or they hide what comes after them.
 * The old loop only asks for the models which are not loaded yet. */
#define FN_DRAWOBJECT    0x4E11E8   /* drawthisobject(ipl, item, var distance, night, order), nested in glDraw */
#define ALPHA_SKIP       0x4E13CC   /* cmp [ebp+8],0; je 4E1B97: alpha object in the first pass          */
#define ALPHA_LOOP       0x4E3C74   /* mov eax,[ebp-4Ch]; cmp byte [eax+54h],1; jne 4E3CE5               */
#define ALPHA_END        0x4E3CFD   /* after the loop over the IPLs: mov eax,[ebp-4]; call 4EDFB8        */
#define NIGHT_COLORS     0x4FF2A8
#define CAMERA_POS       0x578EF8
#define DFF_FLAGS        0x44       /* IDE flags in the model component                                      */
#define IDE_LAST         0x0C       /* DRAW_LAST, ADDITIVE                                                   */
#define IDE_NO_ZWRITE    0x40

typedef struct { float dist; int flags, order, ipl, item; } alpha_object;
static alpha_object *g_alpha;
static int   g_alpha_count, g_alpha_size;
static DWORD g_alpha_frame;

static void __cdecl add_alpha(int ipl, int item)
{
    const float *cam = (const float *)CAMERA_POS, *p;
    BYTE *inst, **list;
    int count;
    alpha_object *a;
    if (g_alpha_frame != *(DWORD *)FRAME_NUMBER) {
        g_alpha_frame = *(DWORD *)FRAME_NUMBER;
        g_alpha_count = 0;
    }
    if (g_alpha_count == g_alpha_size) {
        a = (alpha_object *)realloc(g_alpha, (g_alpha_size + 1024) * sizeof *a);
        if (!a) return;
        g_alpha = a;
        g_alpha_size += 1024;
    }
    inst = (*(BYTE ***)((*(BYTE ***)(*(BYTE **)MAP_PTR + 0x3C))[ipl] + 8))[item];
    p = (const float *)(inst + INST_POS);
    list = components(&count);                    /* drawthisobject has just checked INST_LOADED */
    a = &g_alpha[g_alpha_count];
    a->dist = (cam[0] - p[0]) * (cam[0] - p[0]) + (cam[1] - p[1]) * (cam[1] - p[1]) +
              (cam[2] - p[2]) * (cam[2] - p[2]);
    a->flags = FIELD(list[FIELD(inst, INST_LOADED)], DFF_FLAGS);
    a->order = g_alpha_count++;
    a->ipl = ipl;
    a->item = item;
}

/* the farthest first; equal distances keep the map order, or overlapping objects would flicker */
static int __cdecl alpha_cmp(const void *pa, const void *pb)
{
    const alpha_object *a = (const alpha_object *)pa, *b = (const alpha_object *)pb;
    if (!(a->flags & IDE_LAST) != !(b->flags & IDE_LAST)) return a->flags & IDE_LAST ? 1 : -1;
    if (a->dist != b->dist) return a->dist > b->dist ? -1 : 1;
    return a->order - b->order;
}

static void __cdecl draw_alpha(DWORD frame)   /* ebp of glDraw */
{
    static void (WINAPI *depth_mask)(BYTE);
    int i;
    if (g_alpha_frame != *(DWORD *)FRAME_NUMBER) return;
    if (!depth_mask) *(FARPROC *)&depth_mask = GetProcAddress(GetModuleHandleA("opengl32.dll"), "glDepthMask");
    qsort(g_alpha, g_alpha_count, sizeof *g_alpha, alpha_cmp);
    for (i = 0; i < g_alpha_count; i++) {
        int ipl = g_alpha[i].ipl, item = g_alpha[i].item;
        DWORD night = *(BYTE *)NIGHT_COLORS, fn = FN_DRAWOBJECT;
        float dist = g_alpha[i].dist;
        BOOL no_zwrite = depth_mask && (g_alpha[i].flags & IDE_NO_ZWRITE);
        if (no_zwrite) depth_mask(FALSE);
        __asm {
            push frame
            push night
            push 1
            lea ecx, dist
            mov edx, item
            mov eax, ipl
            call fn                  /* takes night and order off the stack */
            pop ecx
        }
        if (no_zwrite) depth_mask(TRUE);
    }
    g_alpha_count = 0;
}

static __declspec(naked) void hook_alpha_skip(void)
{
    __asm {
        cmp dword ptr [ebp + 8], 0
        jne draw
        push dword ptr [ebp - 8]
        push dword ptr [ebp - 4]
        call add_alpha
        add esp, 8
        mov eax, 4E1B97h
        jmp eax
    draw:
        mov eax, 4E13E6h
        jmp eax
    }
}

static __declspec(naked) void hook_alpha_loop(void)
{
    __asm {
        mov eax, [ebp - 4Ch]
        cmp byte ptr [eax + 54h], 1
        jne next
        cmp dword ptr [eax + INST_LOADED], -1
        jne next
        mov eax, 4E3C7Dh
        jmp eax
    next:
        mov eax, 4E3CE5h
        jmp eax
    }
}

static __declspec(naked) void hook_alpha_end(void)
{
    __asm {
        push ebp
        call draw_alpha
        pop ecx
        mov eax, [ebp - 4]
        push 4E3D05h
        push 4EDFB8h
        ret
    }
}

static void patch_alpha_order(void)
{
    static const BYTE skip_orig[10] = {0x83,0x7D,0x08,0x00, 0x0F,0x84,0xC1,0x07,0x00,0x00};
    static const BYTE loop_orig[9]  = {0x8B,0x45,0xB4, 0x80,0x78,0x54,0x01, 0x75,0x68};
    static const BYTE end_orig[8]   = {0x8B,0x45,0xFC, 0xE8,0xB3,0xA2,0x00,0x00};
    if (memcmp(VA(ALPHA_SKIP), skip_orig, sizeof skip_orig) ||
        memcmp(VA(ALPHA_LOOP), loop_orig, sizeof loop_orig) ||
        memcmp(VA(ALPHA_END), end_orig, sizeof end_orig)) return;
    redirect(ALPHA_SKIP, 0xE9, (void *)hook_alpha_skip);
    redirect(ALPHA_LOOP, 0xE9, (void *)hook_alpha_loop);
    redirect(ALPHA_END, 0xE9, (void *)hook_alpha_end);
}

/* ---------- flags of the timed objects ----------
 * The IDE loader reads the draw distance and the flags of a "tobj" line nowhere, both stayed 0. Neon signs and
 * lit windows (DRAW_LAST, NO_ZBUFFER_WRITE) were drawn with the solid objects and hid the trees and buildings
 * behind them. The fields are where an "objs" line has them, so "tobj" goes through that branch too. */
#define IDE_OBJS_CHECK 0x4FC2E6   /* jne 4FC318 after the comparison with 'objs'; mov eax,3              */

static __declspec(naked) void hook_ide_objs(void)
{
    __asm {
        je read
        mov eax, [ebp - 18h]          /* section                                               */
        mov edx, 4FC53Ch              /* 'tobj'                                                */
        mov ecx, 404614h              /* System.@LStrCmp                                       */
        call ecx
        je read
        mov eax, 4FC318h
        jmp eax
    read:
        mov eax, 3
        push 4FC2EDh
        ret
    }
}

static void patch_tobj_flags(void)
{
    static const BYTE orig[7] = {0x75,0x30, 0xB8,0x03,0x00,0x00,0x00};
    if (memcmp(VA(IDE_OBJS_CHECK), orig, sizeof orig) || memcmp(VA(0x4FC53C), "tobj", 5)) return;
    redirect(IDE_OBJS_CHECK, 0xE9, (void *)hook_ide_objs);
}

/* ---------- vehicles ----------
 * The editor gives the names in a DFF to its frames in a row, so after a frame without a name (an empty
 * extension) every name went to a wrong one. The names tell the wheels and the damaged parts, and such a vehicle
 * fell apart: a part of the body was drawn as wheels, another part not at all. Now each extension of the frame
 * list counts as one frame, with a name in it or not (ParseHeaders, 0x4F72FC).
 *
 * The rest of TDffLoader.glDrawRecurse for vehicles is done here, with what it did not have:
 *  - a wheel dummy that has a wheel of its own (the double ones of a truck) draws it, not the front right one;
 *  - the fourth body colour (material 255,0,255) is not drawn as pink. carcols.dat gives most vehicles two
 *    colours, the other two are then 0 in the game;
 *  - glass (material alpha below 255) is drawn after the rest and with its alpha;
 *  - a display list per body colours. Vehicles above ID 611 kept the colours they were first drawn with, and the
 *    stock ones had no list at all.
 * A vehicle is an ID of a "cars" IDE section, or 400-611 as before. The code export asks the same. */
#define FN_GLDRAW         0x4F801C   /* TDffLoader.glDraw(txd, vehicle txd; report, highlight, night, no list) */
#define FN_DROPLIST       0x4F9220   /* TDffLoader.DropDL                                                    */
#define FN_FINDGLID       0x4F5320   /* TTxdLoader.findglid(Name): texture or 0                              */
#define FN_PARSEHEADERS   0x4F72FC
#define DRAW_CALL_TXD     0x4E19C3   /* in drawthisobject: the model has a TXD / has none                    */
#define DRAW_CALL_NOTXD   0x4E19F8
#define DRAW_CALL_PREFAB  0x4E8786   /* pictures of the Prefabs tab                                          */
#define FRAME_EXTENSION   0x4F7CD7   /* case rwEXTENSION in ParseHeaders: cmp [ebp-3Ch],0; jbe 4F7E18        */
#define FRAME_NAME_NEXT   0x4F72A3   /* add dword [eax+8],1 in ParseString: the next frame                   */
#define EXPORT_IS_CAR     0x4E9D30   /* cmp [eax+4],611; jg 4E9E1F; ... cmp [eax+4],400; jl                  */

#define LOADER_CLUMPS     0x04       /* array of 40 bytes: +4 frame count, +8 frames, +10h geometries,
                                        +18h atomics {frame, geometry, 8 bytes}, +1Ch word: their count      */
#define LOADER_COLORS     0x20       /* primary, secondary                                                   */
#define FRAME_SIZE        128        /* +0 name, +4 matrix, +74h parent                                      */
#define GEOMETRY_SIZE     112        /* +1Ch colours, +20h night, +24h UV maps, +44h vertices, +54h materials,
                                        +5Ch strips, +60h split count, +68h splits {count, material, indices} */
#define MATERIAL_SIZE     684        /* +4 colour RGBA, +24h texture name                                    */
#define HL_NORMAL         0
#define HL_SELECTED       1
#define HL_NOVERTEXL      2

static BYTE g_car_ids[MAX_ID / 8];

static BOOL __cdecl is_vehicle(int id)
{
    if (id >= 400 && id <= 611) return TRUE;
    return (DWORD)id < MAX_ID && (g_car_ids[id >> 3] >> (id & 7) & 1);
}

static void note_vehicle(int id)
{
    if ((DWORD)id < MAX_ID) g_car_ids[id >> 3] |= (BYTE)(1 << (id & 7));
}

static struct {
    DWORD (WINAPI *GenLists)(int);
    void (WINAPI *NewList)(DWORD, DWORD);
    void (WINAPI *EndList)(void);
    void (WINAPI *CallList)(DWORD);
    void (WINAPI *DeleteLists)(DWORD, int);
    void (WINAPI *PushMatrix)(void);
    void (WINAPI *PopMatrix)(void);
    void (WINAPI *MultMatrixf)(const float *);
    void (WINAPI *Rotatef)(float, float, float, float);
    void (WINAPI *Enable)(DWORD);
    void (WINAPI *Disable)(DWORD);
    void (WINAPI *BlendFunc)(DWORD, DWORD);
    void (WINAPI *AlphaFunc)(DWORD, float);
    void (WINAPI *BindTexture)(DWORD, DWORD);
    void (WINAPI *Color4ub)(BYTE, BYTE, BYTE, BYTE);
    void (WINAPI *EnableClientState)(DWORD);
    void (WINAPI *DisableClientState)(DWORD);
    void (WINAPI *VertexPointer)(int, DWORD, int, const void *);
    void (WINAPI *TexCoordPointer)(int, DWORD, int, const void *);
    void (WINAPI *ColorPointer)(int, DWORD, int, const void *);
    void (WINAPI *DrawElements)(DWORD, int, DWORD, const void *);
} g_glcar;

static BOOL car_gl(void)
{
    static const char *const names[] = {
        "glGenLists", "glNewList", "glEndList", "glCallList", "glDeleteLists", "glPushMatrix", "glPopMatrix",
        "glMultMatrixf", "glRotatef", "glEnable", "glDisable", "glBlendFunc", "glAlphaFunc", "glBindTexture",
        "glColor4ub", "glEnableClientState", "glDisableClientState", "glVertexPointer", "glTexCoordPointer",
        "glColorPointer", "glDrawElements"};
    static int state;
    HMODULE gl;
    int i;
    if (state) return state > 0;
    state = -1;
    gl = GetModuleHandleA("opengl32.dll");
    if (!gl) return FALSE;
    for (i = 0; i < (int)(sizeof names / sizeof names[0]); i++)
        if ((((FARPROC *)&g_glcar)[i] = GetProcAddress(gl, names[i])) == NULL) return FALSE;
    state = 1;
    return TRUE;
}

typedef struct {
    BYTE *loader, *clump;
    BYTE *txd[2];
    int highlight, night;
    BOOL glass;                      /* the pass: solid materials, then glass */
    BYTE prim[4], sec[4], quat[4];
} car_draw;

static DWORD find_texture(BYTE *txd, char *name)
{
    DWORD fn = FN_FINDGLID, res;
    if (!txd) return 0;
    __asm {
        mov eax, txd
        mov edx, name
        call fn
        mov res, eax
    }
    return res;
}

static void car_geometry(const car_draw *c, BYTE *g)
{
    BYTE *materials = *(BYTE **)(g + 0x54), *splits = *(BYTE **)(g + 0x68);
    void **uv = *(void ***)(g + 0x24), *day = *(void **)(g + 0x1C), *night = *(void **)(g + 0x20);
    int i, count = FIELD(g, 0x60);
    for (i = 0; i < count; i++) {
        BYTE *split = splits + i * 12, *mat = materials + FIELD(split, 4) * MATERIAL_SIZE, *col = mat + 4;
        char *name = *(char **)(mat + 0x24);
        void *indices = *(void **)(split + 8);
        DWORD tex = 0;
        const BYTE *body = NULL;
        if ((col[3] < 255) != c->glass) continue;
        g_glcar.Disable(0x0DE1);                              /* GL_TEXTURE_2D */
        g_glcar.Disable(0x0BC0);                              /* GL_ALPHA_TEST */
        g_glcar.Enable(0x0BE2);                               /* GL_BLEND */
        g_glcar.BlendFunc(0x0302, 0x0303);                    /* SRC_ALPHA, ONE_MINUS_SRC_ALPHA */
        if (name) {
            tex = find_texture(c->txd[0], name);
            if (!tex) tex = find_texture(c->txd[1], name);
            g_glcar.Enable(0x0DE1);
            g_glcar.Enable(0x0BC0);
            g_glcar.AlphaFunc(0x0204, 0);                     /* GL_GREATER */
        }
        g_glcar.BindTexture(0x0DE1, tex);

        if (col[0] == 60 && col[1] == 255 && col[2] == 0 && col[3] == 255) body = c->prim;
        else if (col[0] == 255 && col[1] == 0 && col[2] == 175 && col[3] == 255) body = c->sec;
        else if (col[0] == 255 && col[1] == 0 && col[2] == 255) body = c->quat;
        if (c->highlight == HL_SELECTED) g_glcar.Color4ub(255, 0, 0, 255);
        else if (c->highlight == HL_NOVERTEXL) g_glcar.Color4ub(255, 255, 255, 255);
        else if (body) g_glcar.Color4ub(body[0], body[1], body[2], 255);
        else if ((col[0] == 0 && col[1] == 255 && (col[2] == 255 || col[2] == 200)) ||   /* third colour, lights */
                 (col[0] == 255 && col[1] == 175 && col[2] == 0) || (col[0] == 185 && col[1] == 255 && col[2] == 200) ||
                 (col[0] == 255 && col[1] == 0 && col[2] == 175))
            g_glcar.Color4ub(255, 255, 255, 255);
        else g_glcar.Color4ub(col[0], col[1], col[2], col[3]);

        g_glcar.EnableClientState(0x8074);                    /* GL_VERTEX_ARRAY */
        g_glcar.VertexPointer(3, 0x1406, 0, *(void **)(g + 0x44));
        if (dyn_len(uv) > 0) {
            g_glcar.EnableClientState(0x8078);                /* GL_TEXTURE_COORD_ARRAY */
            g_glcar.TexCoordPointer(2, 0x1406, 0, uv[0]);
        }
        else g_glcar.DisableClientState(0x8078);
        if (c->highlight == HL_NORMAL && dyn_len(day) > 0) {
            g_glcar.EnableClientState(0x8076);                /* GL_COLOR_ARRAY */
            g_glcar.ColorPointer(4, 0x1401, 0, c->night && dyn_len(night) == dyn_len(day) ? night : day);
        }
        else g_glcar.DisableClientState(0x8076);
        if (dyn_len(indices) > 0)
            g_glcar.DrawElements(FIELD(g, 0x5C) ? 5 : 4, dyn_len(indices), 0x1405, indices);
    }
}

static const char *frame_name(const BYTE *frame)
{
    const char *name = *(const char **)frame;
    return name ? name : "";
}

/* the geometry of a frame, or NULL */
static BYTE *frame_geometry(const BYTE *clump, int frame)
{
    BYTE *atomics = *(BYTE **)(clump + 0x18), *geometries = *(BYTE **)(clump + 0x10);
    int i, g = -1;
    for (i = 0; i < *(WORD *)(clump + 0x1C); i++)
        if (FIELD(atomics, i * 16) == frame) g = FIELD(atomics, i * 16 + 4);
    return g >= 0 && g < dyn_len(geometries) ? geometries + g * GEOMETRY_SIZE : NULL;
}

static void car_wheel(const car_draw *c, int dummy)
{
    BYTE *frames = *(BYTE **)(c->clump + 8), *g;
    const char *name = frame_name(frames + dummy * FRAME_SIZE);
    int i, k, count = FIELD(c->clump, 4);
    if (!has(name, "dummy") || has(name, "steer")) return;
    if (has(name, "wheel_l")) g_glcar.Rotatef(180, 0, 0, 1);
    for (i = 0; i < count; i++)
        if (FIELD(frames, i * FRAME_SIZE + 0x74) == dummy && (g = frame_geometry(c->clump, i)) != NULL) {
            g_glcar.MultMatrixf((const float *)(frames + i * FRAME_SIZE + 4));
            car_geometry(c, g);
            return;
        }
    for (k = 0; k < count; k++) {                             /* the front right one for all the others */
        if (lstrcmpiA(frame_name(frames + k * FRAME_SIZE), "wheel_rf_dummy")) continue;
        for (i = 0; i < count; i++)
            if (FIELD(frames, i * FRAME_SIZE + 0x74) == k && (g = frame_geometry(c->clump, i)) != NULL) {
                car_geometry(c, g);
                return;
            }
    }
}

static void car_frame(const car_draw *c, int frame, int depth)
{
    BYTE *frames = *(BYTE **)(c->clump + 8), *f = frames + frame * FRAME_SIZE, *g;
    const char *name = frame_name(f);
    char lower[64];
    int i, n, count = FIELD(c->clump, 4);
    if (depth > 24) return;                                   /* the matrix stack holds 32 */
    lstrcpynA(lower, name, sizeof lower);
    CharLowerA(lower);
    if (has(lower, "_dam") || has(lower, "_vlo")) return;
    if (count > 5 && (!strcmp(name, "wheel") || !strcmp(name, "wheel2"))) return;
    g_glcar.PushMatrix();
    g_glcar.MultMatrixf((const float *)(f + 4));
    if (count > 5 && has(name, "wheel_") && strcmp(name, "wheel_front") && strcmp(name, "wheel_rear"))
        car_wheel(c, frame);
    else {
        g = frame_geometry(c->clump, frame);
        if (g) car_geometry(c, g);
        for (i = 0; i < count; i++) {
            const char *child = frame_name(frames + i * FRAME_SIZE);
            if (FIELD(frames, i * FRAME_SIZE + 0x74) != frame) continue;
            n = lstrlenA(child);
            if (n >= 3 && child[n - 3] == '_' && (child[n - 2] == 'L' || child[n - 2] == 'l')) {
                if (child[n - 1] >= '1' && child[n - 1] <= '9') continue;   /* LODs: only _L0 */
            }
            else if (!strncmp(child, "Col", 3)) continue;
            car_frame(c, i, depth + 1);
        }
    }
    g_glcar.PopMatrix();
}

static void car_scene(car_draw *c)
{
    BYTE *frames = *(BYTE **)(c->clump + 8);
    int i;
    for (i = 0; i < FIELD(c->clump, 4); i++)
        if (FIELD(frames, i * FRAME_SIZE + 0x74) == -1) {
            c->glass = FALSE;
            car_frame(c, i, 0);
            c->glass = TRUE;
            car_frame(c, i, 0);
        }
}

#define CAR_LISTS 256
static struct { BYTE *loader; DWORD prim, sec, list, used; int mode; } g_car_lists[CAR_LISTS];
static DWORD g_car_list_clock;

static void __cdecl draw_vehicle(BYTE *loader, BYTE *txd, BYTE *vehicle_txd, int highlight, int night)
{
    BYTE *palette = *(BYTE **)(*(BYTE **)MAP_PTR + 0x4C);
    car_draw c;
    DWORD prim = FIELD(loader, LOADER_COLORS), sec = FIELD(loader, LOADER_COLORS + 4);
    int i, slot = 0, mode = highlight * 2 + (night != 0);
    memset(&c, 0, sizeof c);
    c.clump = *(BYTE **)(loader + LOADER_CLUMPS);
    if (!c.clump || !car_gl()) return;
    c.loader = loader;
    c.txd[0] = txd;
    c.txd[1] = vehicle_txd;
    c.highlight = highlight;
    c.night = night;
    memcpy(c.prim, &prim, 4);
    memcpy(c.sec, &sec, 4);
    if (palette) memcpy(c.quat, palette + 4, 4);              /* colour 0 */
    if (highlight == HL_SELECTED) {
        car_scene(&c);
        return;
    }
    for (i = 0; i < CAR_LISTS; i++) {
        if (g_car_lists[i].loader == loader && g_car_lists[i].prim == prim && g_car_lists[i].sec == sec &&
            g_car_lists[i].mode == mode) {
            g_car_lists[i].used = ++g_car_list_clock;
            g_glcar.CallList(g_car_lists[i].list);
            return;
        }
        if (g_car_lists[i].used < g_car_lists[slot].used) slot = i;
    }
    if (g_car_lists[slot].loader) g_glcar.DeleteLists(g_car_lists[slot].list, 1);
    g_car_lists[slot].loader = loader;
    g_car_lists[slot].prim = prim;
    g_car_lists[slot].sec = sec;
    g_car_lists[slot].mode = mode;
    g_car_lists[slot].used = ++g_car_list_clock;
    g_car_lists[slot].list = g_glcar.GenLists(1);
    g_glcar.NewList(g_car_lists[slot].list, 0x1300);          /* GL_COMPILE */
    car_scene(&c);
    g_glcar.EndList();
    g_glcar.CallList(g_car_lists[slot].list);
}

/* DropDL: when the model is unloaded */
static void __cdecl drop_lists(BYTE *loader)
{
    int i;
    if (!car_gl()) return;
    for (i = 0; i < CAR_LISTS; i++)
        if (g_car_lists[i].loader == loader) {
            g_glcar.DeleteLists(g_car_lists[i].list, 1);
            memset(&g_car_lists[i], 0, sizeof g_car_lists[i]);
        }
    if (FIELD(loader, 0x18)) g_glcar.DeleteLists(FIELD(loader, 0x18), 1);
}

static __declspec(naked) void hook_drop_list(void)
{
    __asm {
        push eax
        call drop_lists
        pop ecx
        ret
    }
}

/* eax = loader, edx and ecx = TXDs; on the stack: no list, night, highlight, report */
static __declspec(naked) void hook_draw_vehicle(void)
{
    __asm {
        movzx eax, byte ptr [esp + 0Ch + 8]                   /* night, above the saved registers */
        push eax
        push dword ptr [esp + 0Ch + 0Ch + 4]                  /* highlight */
        push dword ptr [esp + 8]                              /* ecx */
        push dword ptr [esp + 0Ch + 4]                        /* edx */
        push dword ptr [esp + 10h + 8]                        /* eax */
        call draw_vehicle
        add esp, 14h + 0Ch
        ret 10h
    }
}

static __declspec(naked) void hook_draw_object(void)
{
    __asm {
        push eax
        push edx
        push ecx
        mov eax, [ebp - 18h]                                  /* the instance */
        push dword ptr [eax + INST_MODEL]
        call is_vehicle
        add esp, 4
        test eax, eax
        jz object
        jmp hook_draw_vehicle
    object:
        pop ecx
        pop edx
        pop eax
        push FN_GLDRAW
        ret
    }
}

static __declspec(naked) void hook_draw_prefab(void)
{
    __asm {
        push eax
        push edx
        push ecx
        mov eax, [ebp - 1Ch]                                  /* ^definition */
        mov eax, [eax]
        push dword ptr [eax + 4]
        call is_vehicle
        add esp, 4
        test eax, eax
        jz object
        jmp hook_draw_vehicle
    object:
        pop ecx
        pop edx
        pop eax
        push FN_GLDRAW
        ret
    }
}

static __declspec(naked) void hook_frame_extension(void)
{
    __asm {
        cmp dword ptr [ebp - 3Ch], 0                          /* size of the extension */
        jbe skip
        mov eax, [ebp + 0Ch]
        inc eax
        push eax
        push dword ptr [ebp + 8]
        lea ecx, [ebp - 48h]
        mov edx, [ebp - 8]
        mov eax, [ebp - 4]
        push offset skip
        push FN_PARSEHEADERS
        ret
    skip:
        cmp dword ptr [ebp + 8], 0Eh                          /* of the frame list */
        jne done
        mov eax, [ebp - 4]
        inc dword ptr [eax + 8]
    done:
        push 4F7E18h
        ret
    }
}

static __declspec(naked) void hook_export_is_car(void)
{
    __asm {
        push dword ptr [eax + INST_MODEL]
        call is_vehicle
        add esp, 4
        test eax, eax
        jz object
        push 4E9D4Dh
        ret
    object:
        push 4E9E1Fh
        ret
    }
}

static void patch_vehicles(void)
{
    static const BYTE ext_orig[10]    = {0x83,0x7D,0xC4,0x00, 0x0F,0x86,0x37,0x01,0x00,0x00};
    static const BYTE next_orig[4]    = {0x83,0x40,0x08,0x01};
    static const BYTE next_new[4]     = {0x83,0x40,0x08,0x00};
    static const BYTE export_orig[13] = {0x81,0x78,0x04,0x63,0x02,0x00,0x00, 0x0F,0x8F,0xE2,0x00,0x00,0x00};
    static const BYTE drop_orig[14]   = {0x55, 0x8B,0xEC, 0x51, 0x89,0x45,0xFC, 0x8B,0x45,0xFC, 0x83,0x78,0x18,0x00};
    static const BYTE find_orig[3]    = {0x55, 0x8B,0xEC};
    if (memcmp(VA(FRAME_EXTENSION), ext_orig, sizeof ext_orig) ||
        memcmp(VA(FRAME_NAME_NEXT), next_orig, sizeof next_orig) ||
        memcmp(VA(EXPORT_IS_CAR), export_orig, sizeof export_orig) ||
        memcmp(VA(FN_DROPLIST), drop_orig, sizeof drop_orig) ||
        memcmp(VA(FN_FINDGLID), find_orig, sizeof find_orig) ||
        !calls(DRAW_CALL_TXD, FN_GLDRAW) || !calls(DRAW_CALL_NOTXD, FN_GLDRAW) ||
        !calls(DRAW_CALL_PREFAB, FN_GLDRAW)) return;
    write_mem(VA(FRAME_NAME_NEXT), next_new, sizeof next_new);
    redirect(FRAME_EXTENSION, 0xE9, (void *)hook_frame_extension);
    redirect(EXPORT_IS_CAR, 0xE9, (void *)hook_export_is_car);
    redirect(FN_DROPLIST, 0xE9, (void *)hook_drop_list);
    redirect(DRAW_CALL_TXD, 0xE8, (void *)hook_draw_object);
    redirect(DRAW_CALL_NOTXD, 0xE8, (void *)hook_draw_object);
    redirect(DRAW_CALL_PREFAB, 0xE8, (void *)hook_draw_prefab);
}

/* ---------- memory ----------
 * The memory manager of Delphi 7 reserves addresses in blocks of 1 MB and returns a block only when nothing
 * in it is in use. An import grows the array of instances by one element per object, and the manager moved
 * the array to a new place each time: a few imports of a map of 10 thousand objects used up the 2 GB of the
 * process. Every import took longer than the one before, then objects were lost without a word, then nothing
 * could be imported and models failed to load. The heap of Windows takes its place before the editor runs its
 * first instruction, so nothing is ever allocated with the old one.
 * (GTAINTERFACE.dll and newton.dll have managers of their own.) */
#define MEMORY_MANAGER   0x4FD03C   /* System.MemoryManager: GetMem, FreeMem, ReallocMem */

static HANDLE g_heap;

static void *__cdecl heap_get(DWORD size) { return HeapAlloc(g_heap, 0, size); }
static int __cdecl heap_free(void *p) { return HeapFree(g_heap, 0, p) ? 0 : 1; }

/* A block that grows gets some room to spare: the import adds one element at a time, and the heap would copy
   the whole array for each of them */
static void *__cdecl heap_realloc(void *p, DWORD size)
{
    DWORD have = (DWORD)HeapSize(g_heap, 0, p);
    void *q;
    if (have != (DWORD)-1 && size <= have && size >= have / 2) return p;
    if (have != (DWORD)-1 && size > have && size >= 4096 && size < 0x10000000) {
        q = HeapReAlloc(g_heap, 0, p, size + size / 4);
        if (q) return q;
    }
    return HeapReAlloc(g_heap, 0, p, size);
}

static __declspec(naked) void delphi_get(void)       /* eax = size */
{
    __asm {
        push eax
        call heap_get
        pop ecx
        ret
    }
}

static __declspec(naked) void delphi_free(void)      /* eax = block; 0 = freed */
{
    __asm {
        push eax
        call heap_free
        pop ecx
        ret
    }
}

static __declspec(naked) void delphi_realloc(void)   /* eax = block, edx = size */
{
    __asm {
        push edx
        push eax
        call heap_realloc
        add esp, 8
        ret
    }
}

static void patch_memory(void)
{
    static const DWORD orig[3] = {0x402130, 0x4022C0, 0x402640};
    void *mine[3];
    if (memcmp(VA(MEMORY_MANAGER), orig, sizeof orig)) return;
    g_heap = HeapCreate(0, 0, 0);
    if (!g_heap) return;
    mine[0] = (void *)delphi_get;
    mine[1] = (void *)delphi_free;
    mine[2] = (void *)delphi_realloc;
    write_mem(VA(MEMORY_MANAGER), mine, sizeof mine);
}

/* ---------- import and clearing of the map ----------
 * btn_clearClick (0x4E7C90) only hid the added objects, so every import stayed in memory and in all the loops
 * over the map. Now they are freed. The instances of the map keep their order (LODs are indices), and nothing
 * else refers to the added ones: the undo list and the selection are emptied.
 * The import (0x4EFC04) swallowed every error, and left a hidden instance without a model for each line it
 * could not read. Now it says how many lines there were and shows the first one. */
#define FN_IMPORT        0x4EFC04   /* reads the lines of the hidden memo; eax = form                     */
#define IMPORT_FILE      0x4E7C68   /* its calls: btn_inpClick, brn_importpasteClick                      */
#define IMPORT_PASTE     0x4F0551
#define IMPORT_REMOVE    0x4EFE61   /* mov eax,[MAP_PTR] when a RemoveBuildingForPlayer has been read     */
#define IMPORT_BAD_OBJ   0x4F03AD   /* call @DoneExcept: except of the object's fields                    */
#define IMPORT_BAD_LINE  0x4F03C1   /* the same for the whole line                                        */
#define CLEAR_LOOP       0x4E7CCB   /* mov eax,[MAP_PTR]: after the question and undostack.Clear          */
#define FN_DONEEXCEPT    0x403C1C
#define FN_TLS           0x4062D8   /* eax = the thread's variables; the first is the list of exceptions  */
#define FN_OBJECT_FREE   0x4033D4   /* TObject.Free                                                       */
#define FN_DYNSETLENGTH  0x4054F0   /* eax = @array, edx = type, ecx = 1, length on the stack (caller pops) */
#define TYPE_INSTANCES   0x4F995C   /* pointer to the type of the array of instances                      */
#define SELECTED_IPL     0x4FF290
#define SELECTED_ITEM    0x4FF294

static int  g_import_first, g_import_removed, g_import_bad, g_import_bad_line;
static char g_import_error[512];

static BYTE **last_ipl(void)      /* ^array of the instances of the last IPL, where added objects go */
{
    BYTE **ipls = *(BYTE ***)(*(BYTE **)MAP_PTR + 0x3C);
    int n = dyn_len(ipls);
    return n ? (BYTE **)(ipls[n - 1] + 8) : NULL;
}

static void set_instances(void *array, int count)
{
    DWORD fn = FN_DYNSETLENGTH, info = *(DWORD *)TYPE_INSTANCES;
    __asm {
        push count
        mov eax, array
        mov edx, info
        mov ecx, 1
        call fn
        add esp, 4
    }
}

static void free_object(void *object)
{
    DWORD fn = FN_OBJECT_FREE;
    __asm {
        mov eax, object
        call fn
    }
}

/* inside an except block: the exception being handled */
static BYTE *current_exception(void)
{
    DWORD fn = FN_TLS;
    BYTE **vars;
    __asm {
        call fn
        mov vars, eax
    }
    return *vars ? *(BYTE **)(*vars + 8) : NULL;
}

static const char *exception_text(void)
{
    BYTE *e = current_exception();
    const char *s = e ? *(const char **)(e + 4) : NULL;
    return s ? s : "unknown error";
}

/* ebp of the import: -0Ch the number of the line, -68h its text, -3Ch the instance being filled */
static void __cdecl import_failed(BYTE *frame, int filling)
{
    BYTE **array = last_ipl();
    int n = array ? dyn_len(*array) : 0;
    if (!g_import_bad++) {
        const char *line = *(const char **)(frame - 0x68);
        g_import_bad_line = *(int *)(frame - 0x0C) + 1;
        _snprintf_s(g_import_error, sizeof g_import_error, _TRUNCATE, "line %d: %.150s\r\n%.200s",
                    g_import_bad_line, exception_text(), line ? line : "");
    }
    if (n > g_import_first) {
        BYTE *inst = ((BYTE **)*array)[n - 1];
        if (!inst || (filling && inst == *(BYTE **)(frame - 0x3C))) {
            if (inst) free_object(inst);
            set_instances(array, n - 1);
        }
    }
}

static void __cdecl import_start(void)
{
    BYTE **array = last_ipl();
    g_import_first = array ? dyn_len(*array) : 0;
    g_import_removed = g_import_bad = 0;
}

static void __cdecl import_done(void)
{
    BYTE **array = last_ipl();
    int added = (array ? dyn_len(*array) : 0) - g_import_first;
    char msg[800];
    if (g_import_bad)
        _snprintf_s(msg, sizeof msg, _TRUNCATE,
                    "Imported objects: %d. Lines that could not be read: %d, the first one is\r\n\r\n%s",
                    added, g_import_bad, g_import_error);
    else if (!added && !g_import_removed)
        lstrcpyA(msg, "Nothing to import: there is no CreateObject, CreateDynamicObject, CreateVehicle, "
                      "AddStaticVehicle or RemoveBuildingForPlayer in the text.");
    else return;
    MessageBoxA(GetActiveWindow(), msg, "Import", MB_OK | MB_ICONWARNING);
}

static __declspec(naked) void hook_import(void)      /* eax = form */
{
    __asm {
        push eax
        call import_start
        pop eax
        mov edx, FN_IMPORT
        call edx
        jmp import_done
    }
}

static __declspec(naked) void hook_import_remove(void)
{
    __asm {
        inc g_import_removed
        mov eax, dword ptr ds:[578EF4h]
        ret
    }
}

static __declspec(naked) void hook_import_bad_obj(void)
{
    __asm {
        pushad
        push 1
        push ebp
        call import_failed
        add esp, 8
        popad
        push FN_DONEEXCEPT           /* it takes the return address of the call off the stack */
        ret
    }
}

static __declspec(naked) void hook_import_bad_line(void)
{
    __asm {
        pushad
        push 0
        push ebp
        call import_failed
        add esp, 8
        popad
        push FN_DONEEXCEPT
        ret
    }
}

static void __cdecl clear_map(void)
{
    BYTE **ipls = *(BYTE ***)(*(BYTE **)MAP_PTR + 0x3C);
    BYTE *form = *(BYTE **)EDITOR_FORM, *items = *(BYTE **)(*(BYTE **)(form + 0x6EC) + 0x218);
    int i, j, used, n;

    *(int *)SELECTED_IPL = *(int *)SELECTED_ITEM = 0;
    __asm {                                           /* the list of the selected: TStrings.Clear */
        mov eax, items
        mov edx, [eax]
        call dword ptr [edx + 44h]
    }
    g_selected_count = 0;

    for (i = 0; i < dyn_len(ipls); i++) {
        BYTE **array = (BYTE **)(ipls[i] + 8), **inst = *(BYTE ***)array;
        n = dyn_len(inst);
        for (j = used = 0; j < n; j++) {
            if (inst[j][INST_MADE]) { free_object(inst[j]); continue; }
            if (inst[j][INST_GONE] == 1) inst[j][INST_GONE] = 0;
            inst[used++] = inst[j];
        }
        if (used != n) set_instances(array, used);
    }
}

static __declspec(naked) void hook_clear(void)
{
    __asm {
        call clear_map
        push 4E7D93h                 /* mov esp,ebp; pop ebp; ret */
        ret
    }
}

static void patch_import(void)
{
    static const BYTE map_orig[5] = {0xA1, 0xF4,0x8E,0x57,0x00};
    if (memcmp(VA(CLEAR_LOOP), map_orig, sizeof map_orig) || memcmp(VA(IMPORT_REMOVE), map_orig, sizeof map_orig) ||
        !calls(IMPORT_FILE, FN_IMPORT) || !calls(IMPORT_PASTE, FN_IMPORT) ||
        !calls(IMPORT_BAD_OBJ, FN_DONEEXCEPT) || !calls(IMPORT_BAD_LINE, FN_DONEEXCEPT)) return;
    redirect(CLEAR_LOOP, 0xE9, (void *)hook_clear);
    redirect(IMPORT_FILE, 0xE8, (void *)hook_import);
    redirect(IMPORT_PASTE, 0xE8, (void *)hook_import);
    redirect(IMPORT_REMOVE, 0xE8, (void *)hook_import_remove);
    redirect(IMPORT_BAD_OBJ, 0xE8, (void *)hook_import_bad_obj);
    redirect(IMPORT_BAD_LINE, 0xE8, (void *)hook_import_bad_line);
}

/* ---------- errors of loading a model ----------
 * Any of them was reported as "You probably tried to use the editor while game locked the files", again and
 * again. Now it is the model and the error itself, once per session. */
#define MODEL_ERROR      0x4E5D49   /* mov eax,<that text>; call ShowMessage                              */
#define MODEL_ERROR_TEXT 0x4E5F44

static void __cdecl model_error(BYTE *frame)     /* ebp of StreamView: -0Ch ^definition, +8 its model name */
{
    static BOOL shown;
    BYTE **def = *(BYTE ***)(frame - 0x0C);
    const char *name = def && *def ? *(const char **)(*def + 8) : NULL;
    char msg[500];
    if (shown) return;
    shown = TRUE;
    _snprintf_s(msg, sizeof msg, _TRUNCATE,
                "Could not load %.60s.dff: %.300s\r\n\r\nThis is shown once, even if more models fail to load.",
                name ? name : "a model", exception_text());
    MessageBoxA(GetActiveWindow(), msg, "Map Construction", MB_OK | MB_ICONWARNING);
}

static __declspec(naked) void hook_model_error(void)
{
    __asm {
        push ebp
        call model_error
        pop ecx
        push 4E5D53h                 /* call @DoneExcept */
        ret
    }
}

static void patch_model_error(void)
{
    if (*VA(MODEL_ERROR) != 0xB8 || *(DWORD *)VA(MODEL_ERROR + 1) != MODEL_ERROR_TEXT ||
        !calls(0x4E5D53, FN_DONEEXCEPT)) return;
    redirect(MODEL_ERROR, 0xE9, (void *)hook_model_error);
}

/* ---------- which archive a DFF/TXD name comes from ----------
 * The map (0x4FB058) keeps one name list per archive: 0 gta3.img, 1 gta_int.img, 2 SAMP.img, 3 SAMPCOL.img,
 * 4 custom.img, 5 cutscene.img. When a model is first needed, 0x4DE1B0 looks its DFF and TXD up in slots
 * 4, 3, 2, 1, 0 and keeps the first archive that has the name. The game keeps the first one too
 * (CStreaming::LoadCdDirectory), but in the order the archives are listed: SA-MP's default.dat (samp.saa) has
 * custom.img, SAMP.img, gta3.img, gta_int.img, and its gta.dat then SAMPCOL.img. gta_int.img has its own
 * lawest1.txd with only garagedoor4_law, gta3.img the whole one, so the buildings of lawest1 (6037
 * filler02_laW at 1003, -1737) had no textures in the editor. The loop now goes 4, 2, 0, 1, 3. */
#define ARCH_LOOP_NEXT  0x4DE57D   /* dec [ebp-18h]; cmp [ebp-18h],-1; jne 4DE3D9 - 13 bytes               */
#define ARCH_LOOP_BODY  0x4DE3D9   /* mov eax,[ebp-18h]: the slot to look in                               */
#define ARCH_LOOP_DONE  0x4DE58A
#define ARCH_LOOP_INIT  0x4DE3D2   /* mov dword [ebp-18h],4: the first slot                                */

static const DWORD g_arch_next[6] = {1, 3, 0, (DWORD)-1, 2, (DWORD)-1};   /* slot -> the slot after it */

static void patch_archive_order(void)
{
    static const BYTE next_orig[13] = {0xFF,0x4D,0xE8, 0x83,0x7D,0xE8,0xFF, 0x0F,0x85,0x4F,0xFE,0xFF,0xFF};
    static const BYTE init_orig[7]  = {0xC7,0x45,0xE8, 0x04,0x00,0x00,0x00};
    BYTE *mem;
    emitter e;
    BYTE jmp[13];
    if (memcmp(VA(ARCH_LOOP_NEXT), next_orig, sizeof next_orig) ||
        memcmp(VA(ARCH_LOOP_INIT), init_orig, sizeof init_orig)) return;
    mem = (BYTE *)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!mem) return;
    e.p = e.base = mem;
    e_bytes(&e, "\x8B\x45\xE8", 3);                       /* mov eax,[ebp-18h]            */
    e_bytes(&e, "\x8B\x04\x85", 3); e_u32(&e, (DWORD)g_arch_next);   /* mov eax,[next+eax*4] */
    e_bytes(&e, "\x89\x45\xE8", 3);                       /* mov [ebp-18h],eax            */
    e_bytes(&e, "\x83\xF8\xFF", 3);                       /* cmp eax,-1                   */
    *e.p++ = 0x0F; e_rel(&e, 0x85, ARCH_LOOP_BODY);       /* jne body                     */
    e_rel(&e, 0xE9, ARCH_LOOP_DONE);                      /* jmp done                     */
    FlushInstructionCache(GetCurrentProcess(), mem, e.p - mem);

    jmp[0] = 0xE9;
    *(DWORD *)(jmp + 1) = (DWORD)mem - (ARCH_LOOP_NEXT + 5);
    memset(jmp + 5, 0x90, sizeof jmp - 5);
    write_mem(VA(ARCH_LOOP_NEXT), jmp, sizeof jmp);
}

/* ---------- Cyrillic (and any non-Western) text in the editor's controls ----------
 * The main form's DFM sets Font.Charset = ANSI_CHARSET (Western) and nearly every control inherits it,
 * so names typed in Russian (stored in the system code page, 1251) show as "Ïðèâåò". Graphics.Charsets, the
 * table that turns charset names from DFMs into numbers, gets ANSI_CHARSET = 1 (DEFAULT_CHARSET): fonts
 * then use the system code page, which is still Western on a Western system. */
#define CHARSET_ANSI_ENTRY 0x4FD6AC  /* Charsets[0]: Value 0, Name 'ANSI_CHARSET' (0x428248)              */
#define STR_ANSI_CHARSET   0x428248

static void patch_charset(void)
{
    DWORD *e = (DWORD *)CHARSET_ANSI_ENTRY;
    DWORD one = DEFAULT_CHARSET;
    if (e[0] == ANSI_CHARSET && e[1] == STR_ANSI_CHARSET && !memcmp((void *)STR_ANSI_CHARSET, "ANSI_CHARSET", 13))
        write_mem(e, &one, 4);
}

/* The editor's text fields are ANSI: a paste of Unicode text goes through the code page, and a minus sign
   that is not "-" (U+2212 from web pages and documents, en/em dashes...) turned into "?" or a dash that
   StrToFloat refuses - "2508, −1530" became "2508, ?1530" and "is not a valid floating point value".
   Every edit field gets a WM_PASTE handler that turns those into "-" (and odd spaces into " ") before
   the text is converted; a paste without them goes to the field unchanged. */
static const char PASTE_PROP[] = "MapConstructionFixPaste";

static WCHAR paste_char(WCHAR c)
{
    switch (c) {
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2015:
    case 0x2212: case 0xFE58: case 0xFE63: case 0xFF0D:
        return L'-';
    case 0x00A0: case 0x2007: case 0x2009: case 0x200A: case 0x202F:
        return L' ';
    }
    return c;
}

/* TRUE when the paste was done here */
static BOOL paste_fixed(HWND hwnd)
{
    LONG style = GetWindowLongA(hwnd, GWL_STYLE);
    BOOL done = FALSE, changed = FALSE;
    HANDLE h;
    const WCHAR *src;
    WCHAR *w;
    char *a;
    int n, i, len;

    if (style & ES_READONLY) return FALSE;
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(hwnd)) return FALSE;
    h = GetClipboardData(CF_UNICODETEXT);
    src = h ? (const WCHAR *)GlobalLock(h) : NULL;
    if (src) {
        n = lstrlenW(src);
        if (!(style & ES_MULTILINE))                      /* a one-line field takes the first line, like Edit */
            for (i = 0; i < n; i++) if (src[i] == L'\r' || src[i] == L'\n') { n = i; break; }
        w = (WCHAR *)malloc((n + 1) * sizeof(WCHAR));
        if (w) {
            for (i = 0; i < n; i++) { w[i] = paste_char(src[i]); if (w[i] != src[i]) changed = TRUE; }
            w[n] = 0;
            if (changed) {
                len = WideCharToMultiByte(CP_ACP, 0, w, n + 1, NULL, 0, NULL, NULL);
                a = len > 0 ? (char *)malloc(len) : NULL;
                if (a && WideCharToMultiByte(CP_ACP, 0, w, n + 1, a, len, NULL, NULL) > 0) {
                    GlobalUnlock(h); src = NULL;
                    CloseClipboard();
                    SendMessageA(hwnd, EM_REPLACESEL, TRUE, (LPARAM)a);
                    done = TRUE;
                }
                free(a);
            }
            free(w);
        }
        if (src) GlobalUnlock(h);
    }
    if (!done) CloseClipboard();
    return done;
}

static LRESULT CALLBACK paste_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    WNDPROC old = (WNDPROC)GetPropA(hwnd, PASTE_PROP);
    if (!old) return DefWindowProcA(hwnd, msg, wp, lp);
    if (msg == WM_PASTE && paste_fixed(hwnd)) return 0;
    if (msg == WM_NCDESTROY) {
        if ((WNDPROC)GetWindowLongA(hwnd, GWL_WNDPROC) == paste_wndproc)
            SetWindowLongA(hwnd, GWL_WNDPROC, (LONG)old);
        RemovePropA(hwnd, PASTE_PROP);
    }
    return CallWindowProcA(old, hwnd, msg, wp, lp);
}

/* After WM_CREATE of an edit field (TEdit, TMemo, the edit of a combo box...) - by then VCL has put its own
   window procedure in, so ours goes in front of it */
static LRESULT CALLBACK paste_hook(int code, WPARAM wp, LPARAM lp)
{
    const CWPRETSTRUCT *m = (const CWPRETSTRUCT *)lp;
    char cls[16];
    if (code == HC_ACTION && m->message == WM_CREATE && m->lResult != -1 && !GetPropA(m->hwnd, PASTE_PROP) &&
        RealGetWindowClassA(m->hwnd, cls, sizeof cls) && !lstrcmpiA(cls, "Edit")) {
        LONG old = GetWindowLongA(m->hwnd, GWL_WNDPROC);
        if (old && SetPropA(m->hwnd, PASTE_PROP, (HANDLE)old))
            SetWindowLongA(m->hwnd, GWL_WNDPROC, (LONG)paste_wndproc);
    }
    return CallNextHookEx(NULL, code, wp, lp);
}

static void patch_paste(void)
{
    SetWindowsHookExA(WH_CALLWNDPROCRET, paste_hook, NULL, GetCurrentThreadId());
}

/* ---------- IMG archives over 2 GB ----------
 * GTAINTERFACE.dll (md5 f7f680778b0df43c53303a33d0c6af5a) turns the sector of a file into a byte offset with
 * a helper (shl eax,0Bh) and passes it to TStream.Seek as Int64 after cdq: an offset of 2 GB or more becomes
 * negative, the seek fails and the file is read from wherever the stream is (the head of the archive). An IPL
 * past 2 GB in gta3.img then gives garbage LOD indices and the editor dies in "Processing LOD hierarchy"
 * (access violation at 0x4DF36E in the rebuilt editor). The editor reads its own models with a zero high
 * dword; the DLL does too now: cdq; push edx -> push 0, offsets up to 4 GB. The DLL is a static import of
 * editor.exe, so it is mapped by the time this DllMain runs, whatever editor build it is. */
#define GI_SECTOR_TO_BYTES 0x12B88   /* RVA: shl eax,0Bh; ret                                          */

static const DWORD g_gi_offset_sites[4] = {   /* RVA of cdq; push edx right after call GI_SECTOR_TO_BYTES */
    0x12D90,   /* IMGExportFile   */
    0x12EAF,   /* IMGExportBuffer */
    0x13146,   /* IMGReplaceFile  */
    0x13198,   /* IMGReplaceFile  */
};

static void patch_img_offsets(void)
{
    static const BYTE helper[4] = {0xC1, 0xE0, 0x0B, 0xC3};
    static const BYTE push0[2] = {0x6A, 0x00};
    BYTE *gi = (BYTE *)GetModuleHandleA("GTAINTERFACE.dll");
    size_t i;
    if (!gi || memcmp(gi + GI_SECTOR_TO_BYTES, helper, sizeof helper)) return;
    for (i = 0; i < 4; i++) {
        BYTE *p = gi + g_gi_offset_sites[i];
        if (p[-5] != 0xE8 || p + *(LONG *)(p - 4) != gi + GI_SECTOR_TO_BYTES) return;
        if (p[0] != 0x99 || p[1] != 0x52) return;
    }
    for (i = 0; i < 4; i++) write_mem(gi + g_gi_offset_sites[i], push0, sizeof push0);
}

static void apply_patches(void)
{
    static const BYTE probe_new[2] = {0x75, 0x1A};        /* jne past the error + exit    */
    static const DWORD share_all[2] = {FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE};
    BYTE hook[13];
    BYTE *stub, *after, *binipl, *getfloat, *addobj;
    DWORD ed = (DWORD)&g_editor_dir;
    size_t i;

    patch_img_offsets();                                  /* GTAINTERFACE.dll, any editor build */
    if (!editor_matches()) return;
    stub = build_stub();
    after = build_after_ipls_stub();
    binipl = build_binipl_stub();
    getfloat = build_getfloat_stub();
    addobj = build_addobj_stub();
    if (!stub || !after || !binipl || !getfloat || !addobj) return;

    write_mem(VA(PROBE_JNE), probe_new, sizeof probe_new);
    write_mem(VA(SHARE_TABLE), share_all, sizeof share_all);
    for (i = 0; i < sizeof g_editor_refs / sizeof g_editor_refs[0]; i++)
        write_mem(VA(g_editor_refs[i]), &ed, 4);

    hook[0] = 0xE9;
    *(DWORD *)(hook + 1) = (DWORD)stub - (HOOK_SITE + 5);
    memset(hook + 5, 0x90, 8);
    write_mem(VA(HOOK_SITE), hook, sizeof hook);

    if (!memcmp(VA(IDE_SECTION_HOOK), IDE_SECTION_ORIG, sizeof IDE_SECTION_ORIG) &&
        *(DWORD *)VA(IDE_SECTION_HOOK + 4) == STR_OBJS) {
        BYTE *ide = build_ide_section_stub();
        if (ide) {
            BYTE jmp[8] = {0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90};
            *(DWORD *)(jmp + 1) = (DWORD)ide - (IDE_SECTION_HOOK + 5);
            write_mem(VA(IDE_SECTION_HOOK), jmp, sizeof jmp);
            g_frames_patched = TRUE;
        }
    }

    {
        void *fn = (void *)hook_IMGExportBuffer;
        write_mem(VA(IAT_IMGEXPORTBUFFER), &fn, 4);
    }

    if (!memcmp(VA(LOOKAT_LOAD), LOOKAT_ORIG, sizeof LOOKAT_ORIG) &&
        !memcmp(VA(SCENE_END), SCENE_END_ORIG, sizeof SCENE_END_ORIG)) {
        BYTE *scene_end = build_scene_end_stub();
        if (scene_end) {
            BYTE load[5] = {0xB8};                        /* mov eax,&fx_look_at_slot     */
            BYTE jmp[7] = {0xE9, 0, 0, 0, 0, 0x90, 0x90};
            *(DWORD *)(load + 1) = (DWORD)&fx_look_at_slot;
            *(DWORD *)(jmp + 1) = (DWORD)scene_end - (SCENE_END + 5);
            write_mem(VA(LOOKAT_LOAD), load, sizeof load);
            write_mem(VA(SCENE_END), jmp, sizeof jmp);
        }
    }

    {
        BYTE skip[6] = {0xE9, 0, 0, 0, 0, 0x90};          /* jmp to the check of what the script asked */
        BYTE jump[5] = {0xE9};
        *(DWORD *)(skip + 1) = (DWORD)binipl - (BINIPL_JNE + 5);
        write_mem(VA(BINIPL_JNE), skip, sizeof skip);
        *(DWORD *)(jump + 1) = (DWORD)after - (AFTER_IPLS + 5);
        write_mem(VA(AFTER_IPLS), jump, sizeof jump);
    }

    {
        BYTE kill[5] = {0xE8};                            /* call editor_exit (never returns) */
        *(DWORD *)(kill + 1) = (DWORD)editor_exit - (CLOSE_KILL + 5);
        write_mem(VA(CLOSE_KILL), kill, sizeof kill);
    }

    for (i = 0; i < sizeof g_camerahere_calls / sizeof g_camerahere_calls[0]; i++) {
        DWORD rel = (DWORD)getfloat - (g_camerahere_calls[i] + 5);
        write_mem(VA(g_camerahere_calls[i] + 1), &rel, 4);
    }

    {
        DWORD rel = (DWORD)addobj - (ADDOBJ_CALL + 5);
        write_mem(VA(ADDOBJ_CALL + 1), &rel, 4);
    }

    if (!memcmp(VA(UNDO_SET_MODEL), UNDO_SET_ORIG, sizeof UNDO_SET_ORIG)) {
        BYTE *undo = build_undo_model_stub();
        if (undo) {
            BYTE jmp[6] = {0xE9, 0, 0, 0, 0, 0x90};
            *(DWORD *)(jmp + 1) = (DWORD)undo - (UNDO_SET_MODEL + 5);
            write_mem(VA(UNDO_SET_MODEL), jmp, sizeof jmp);
        }
    }

    if (about_matches()) patch_about();
    patch_charset();
    patch_paste();
    patch_txd_count();
    patch_txd_dxt5();
    patch_mask_alpha();
    patch_speed();
    patch_alpha_order();
    patch_tobj_flags();
    patch_vehicles();
    patch_archive_order();
    patch_memory();
    patch_import();
    patch_model_error();
    start_backup();
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        g_self = inst;
        apply_patches();
    }
    return TRUE;
}
