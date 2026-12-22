/* 3SVerse BoltGet Downloader v1.4.0 — multi-segment download accelerator for Windows
 * MIT License — Copyright (c) 2026 Abad Umair Channa / 3S Verse
 *
 * Clean-room statement: BoltGet is an independent, original implementation
 * written from scratch. No code, assets or resources from any other product.
 *
 * Brand system = the 3SVerse xfer design tokens (canvas #07060b, warm text,
 * wordmark header, hero spiral top-right + glossy orb bottom-left, chip pill,
 * cards radius 14, cyan->magenta CTAs, standard 3SVerse footer), dark + light.
 *
 * Engine: WinHTTP, dynamic file segmentation (up to 32 connections), resume
 * via .bgmeta, retry with backoff, queue, clipboard monitor, boltget://
 * protocol. Browser integration: loopback HTTP bridge (silent capture,
 * token-authed /add, presence probe) + policy-installed extension.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <objidl.h>
#include <objbase.h>
#include <shlobj.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "util.h"
#include "engine.h"
#include "bridge.h"
#include "browser.h"
#include "tips.h"
#include <uxtheme.h>

/* GDI+ opaque types (flat API) */
typedef struct GpGraphics GpGraphics;
typedef struct GpImage GpImage;
typedef struct GpImageAttributes GpImageAttributes;

#define APP_TITLEW  L"BoltGet Downloader v1.4.0"
#define APP_NAMEW   L"BoltGet Downloader"
#define APP_CLASSW  L"3SVerseBoltGet"
#define BTN_CLASSW  L"3SVBtn"
#define ADD_CLASSW  L"BGAddDlg"
#define OPT_CLASSW  L"BGOptDlg"
#define APP_VER_A   L"v1.4.0"
#define PROTO_W     L"boltget://"
#define PROTO_OLD_W L"grabstorm://"

/* embedded brand art (RCDATA in src/res.rc) */
#define RES_LOGO    101
#define RES_SPIRAL  102
#define RES_ORB     103

/* main window control ids */
#define IDC_THEME    110
#define IDC_ADD      111
#define IDC_START    112
#define IDC_STARTALL 113
#define IDC_STOP     114
#define IDC_STOPALL  115
#define IDC_DEL      116
#define IDC_OPT      117
#define IDC_LIMIT    118
#define IDC_LIST     120

/* add-url dialog ids */
#define IDC_AURL     201
#define IDC_ANAME    202
#define IDC_ADIR     203
#define IDC_ABROWSE  204
#define IDC_ADOWN    205
#define IDC_AQUEUE   206
#define IDC_ACANCEL  207

/* options dialog ids */
#define IDC_OSEG     221
#define IDC_OMAP     222
#define IDC_ODIR     223
#define IDC_OBROWSE  224
#define IDC_OCLIP    225
#define IDC_OSAVE    226
#define IDC_OCANCEL  227
#define IDC_OPORT    228
#define IDC_OTOKEN   229
#define IDC_OTGEN    230
#define IDC_OBRIDGE  231
#define IDC_OLIMIT   232
#define IDC_OAFTER   233
#define IDC_OSCHED   234
#define IDC_OSTIME   235
#define IDC_OCATS    236
#define IDC_OEXT     237
#define IDC_OEXTRM   238
#define IDC_OHELP    239
#define IDC_OEXTMAN  240

/* list / tray menu ids */
#define MNU_OPENFILE  9001
#define MNU_OPENFOLD  9002
#define MNU_PAUSE     9003
#define MNU_RESUME    9004
#define MNU_STOP      9005
#define MNU_RETRY     9006
#define MNU_DELETE    9007
#define MNU_COPYURL   9008
#define MNU_SHOW      9010
#define MNU_STARTALL  9011
#define MNU_STOPALL   9012
#define MNU_EXIT      9013
#define MNU_CANCELACT 9014

#define WM_APP_HELPER (WM_APP + 20)   /* wp = 0 ok / 1 failed, lp = HeapAlloc'd message */

#define BSTYLE_PRIMARY 0
#define BSTYLE_GHOST   1
#define BSTYLE_TOGGLE  2

/* layout (client pixels; the window is resizable, these are minimums / bands) */
#define START_W   1120
#define START_H   700
#define MIN_W     920
#define MIN_H     580
#define HEADER_H  64
#define TOOL_Y    76
#define TOOL_H    40
#define BODY_Y    128
#define SIDE_W    196
#define DETAIL_H  128
#define STATUS_H  26
#define FOOTER_H  28
#define CAT_ROW_H 30

/* sidebar categories (IDM-style) */
enum { CAT_ALL, CAT_UNFIN, CAT_FIN, CAT_QUEUED, CAT_SEP,
       CAT_COMP, CAT_DOC, CAT_MUSIC, CAT_PROG, CAT_VIDEO, CAT_OTHER, CAT_N };

#define CLIENT_W g_cw
#define CLIENT_H g_ch
static int g_cw = START_W, g_ch = START_H;

/* ------------------------------------------------------------------ */
/* palette — DARK values are the exact xfer / 3sverse.com brand tokens */
/* ------------------------------------------------------------------ */
typedef struct {
    COLORREF bg, card, border, fieldBg;
    COLORREF txt, txtDim, txtMute;
    COLORREF cyan, mag, lime;
    COLORREF footTxt, footVer;
    COLORREF primTxt;
    double   artAlpha;
} PALETTE;

static PALETTE g_pal;
static BOOL    g_dark = TRUE;

static void SetDarkPalette(PALETTE *p)
{
    p->bg      = RGB(0x07, 0x06, 0x0b);
    p->card    = RGB(0x0d, 0x0c, 0x14);
    p->border  = RGB(0x23, 0x21, 0x30);
    p->fieldBg = RGB(0x12, 0x10, 0x1a);
    p->txt     = RGB(0xf5, 0xf1, 0xe6);
    p->txtDim  = RGB(0xb9, 0xb5, 0xcc);
    p->txtMute = RGB(0x9b, 0x97, 0xb3);
    p->cyan    = RGB(0x6e, 0xe7, 0xef);
    p->mag     = RGB(0xe4, 0x4b, 0xd7);
    p->lime    = RGB(0xc7, 0xef, 0x70);
    p->footTxt = RGB(0xc7, 0xcb, 0xe0);
    p->footVer = RGB(0x8b, 0x87, 0xa0);
    p->primTxt = RGB(0x07, 0x06, 0x0b);
    p->artAlpha = 0.90;
}

static void SetLightPalette(PALETTE *p)
{
    p->bg      = RGB(0xf4, 0xf2, 0xec);
    p->card    = RGB(0xff, 0xff, 0xff);
    p->border  = RGB(0xe4, 0xdf, 0xd3);
    p->fieldBg = RGB(0xfa, 0xf8, 0xf3);
    p->txt     = RGB(0x2a, 0x27, 0x32);
    p->txtDim  = RGB(0x5c, 0x58, 0x68);
    p->txtMute = RGB(0x8b, 0x87, 0x98);
    p->cyan    = RGB(0x0e, 0x9f, 0xb6);
    p->mag     = RGB(0xc0, 0x2b, 0xa6);
    p->lime    = RGB(0x6f, 0x9c, 0x12);
    p->footTxt = RGB(0x4c, 0x48, 0x60);
    p->footVer = RGB(0x92, 0x8e, 0x9e);
    p->primTxt = RGB(0x07, 0x06, 0x0b);
    p->artAlpha = 0.25;
}

static void ApplyPalette(void)
{
    if (g_dark) SetDarkPalette(&g_pal); else SetLightPalette(&g_pal);
}

/* ------------------------------------------------------------------ */
/* globals                                                             */
/* ------------------------------------------------------------------ */
static HWND g_hMain, g_hList;
static HWND g_hTheme, g_hAdd, g_hStart, g_hStartAll, g_hStop, g_hStopAll, g_hDel, g_hOpt;
static HFONT g_hFont, g_hFontBtn, g_hMono, g_hH1, g_hSub, g_hLbl, g_hChip, g_hFoot;
static HBRUSH g_brBg, g_brField;
static RECT g_rcCardList, g_rcChip, g_rcFooter, g_rcStatus;
static wchar_t g_clipExts[512];
static wchar_t g_defDir[MAX_PATH];

/* add dialog prefill/state */
static wchar_t g_addUrl[2048];
static wchar_t g_addName[160];
static wchar_t g_addDirOut[MAX_PATH];
static int     g_addResult = 0;
static HWND    g_hAddDlg;
static HWND    g_aUrl, g_aName, g_aDir, g_aBrowse, g_aDown, g_aQueue, g_aCancel;

/* options dialog state */
static HWND g_hOptDlg;
static HWND g_oSeg, g_oMap, g_oDir, g_oBrowse, g_oClip, g_oSave, g_oCancel;
static HWND g_oPort, g_oToken, g_oTgen, g_oBridge;
static HWND g_oLimit, g_oAfter, g_oSched, g_oHelp, g_oExt, g_oExtMan, g_oExtRm;
static int  g_afterSel = 0;
static wchar_t g_optMsg[400];
static BOOL g_clipOn = TRUE;
static BOOL g_bridgeOn = TRUE;

/* GDI+ state */
static ULONG_PTR         g_gdipToken = 0;
static GpImage          *g_imgLogo = NULL, *g_imgSpiral = NULL, *g_imgOrb = NULL;
static GpImageAttributes *g_attrDark = NULL, *g_attrLite = NULL;
static IStream          *g_streams[3] = { NULL, NULL, NULL };

static NOTIFYICONDATAW g_nid;
static HICON  g_hIcon = NULL;
static HINSTANCE g_hInst;

/* ------------------------------------------------------------------ */
/* GDI+ flat API (C-safe; MinGW gdiplus headers are C++-oriented)      */
/* ------------------------------------------------------------------ */
typedef float REAL;
typedef int   GpStatus;      /* 0 = Ok */

typedef struct {
    UINT32 GdiplusVersion;
    void  *DebugEventCallback;
    BOOL   SuppressBackgroundThread;
    BOOL   SuppressExternalCodecs;
} GpStartupInput;

#define WINGDIPAPI __stdcall

#define GPUNIT_PIXEL        2
#define MXORDER_APPEND      1
#define ITPL_HQ_BICUBIC     7
#define COLORTYPE_DEFAULT   0
#define CMFLAGS_DEFAULT     0

typedef struct { REAL m[5][5]; } GpColorMatrix;

static GpStatus (WINGDIPAPI *p_GdiplusStartup)(ULONG_PTR *, const GpStartupInput *, void *);
static VOID      (WINGDIPAPI *p_GdiplusShutdown)(ULONG_PTR);
static GpStatus  (WINGDIPAPI *p_GdipLoadImageFromStream)(IStream *, GpImage **);
static GpStatus  (WINGDIPAPI *p_GdipDisposeImage)(GpImage *);
static GpStatus  (WINGDIPAPI *p_GdipGetImageWidth)(GpImage *, UINT *);
static GpStatus  (WINGDIPAPI *p_GdipGetImageHeight)(GpImage *, UINT *);
static GpStatus  (WINGDIPAPI *p_GdipCreateFromHDC)(HDC, GpGraphics **);
static GpStatus  (WINGDIPAPI *p_GdipDeleteGraphics)(GpGraphics *);
static GpStatus  (WINGDIPAPI *p_GdipSetInterpolationMode)(GpGraphics *, int);
static GpStatus  (WINGDIPAPI *p_GdipRotateWorldTransform)(GpGraphics *, REAL, int);
static GpStatus  (WINGDIPAPI *p_GdipTranslateWorldTransform)(GpGraphics *, REAL, REAL, int);
static GpStatus  (WINGDIPAPI *p_GdipResetWorldTransform)(GpGraphics *);
static GpStatus  (WINGDIPAPI *p_GdipDrawImageRectRectI)(GpGraphics *, GpImage *,
                     INT, INT, INT, INT, INT, INT, INT, INT, INT,
                     const GpImageAttributes *, void *, void *);
static GpStatus  (WINGDIPAPI *p_GdipCreateImageAttributes)(GpImageAttributes **);
static GpStatus  (WINGDIPAPI *p_GdipDisposeImageAttributes)(GpImageAttributes *);
static GpStatus  (WINGDIPAPI *p_GdipSetImageAttributesColorMatrix)(GpImageAttributes *,
                     INT, BOOL, const GpColorMatrix *, const GpColorMatrix *, INT);

static BOOL LoadGdiPlus(void)
{
    HMODULE m = LoadLibraryW(L"gdiplus.dll");
    if (!m) return FALSE;
#define GPGET(f) p_##f = (void *)GetProcAddress(m, #f); if (!p_##f) return FALSE
    GPGET(GdiplusStartup);
    GPGET(GdiplusShutdown);
    GPGET(GdipLoadImageFromStream);
    GPGET(GdipDisposeImage);
    GPGET(GdipGetImageWidth);
    GPGET(GdipGetImageHeight);
    GPGET(GdipCreateFromHDC);
    GPGET(GdipDeleteGraphics);
    GPGET(GdipSetInterpolationMode);
    GPGET(GdipRotateWorldTransform);
    GPGET(GdipTranslateWorldTransform);
    GPGET(GdipResetWorldTransform);
    GPGET(GdipDrawImageRectRectI);
    GPGET(GdipCreateImageAttributes);
    GPGET(GdipDisposeImageAttributes);
    GPGET(GdipSetImageAttributesColorMatrix);
#undef GPGET
    return TRUE;
}

static GpImage *ImageFromResource(int resId, IStream **keep)
{
    HRSRC hr = FindResourceW(NULL, MAKEINTRESOURCEW(resId), (LPCWSTR)RT_RCDATA);
    HGLOBAL res;
    const void *p;
    DWORD sz = 0;
    IStream *stm = NULL;
    GpImage *img = NULL;
    *keep = NULL;
    if (!hr) return NULL;
    res = LoadResource(NULL, hr);
    if (!res) return NULL;
    p = LockResource(res);
    sz = SizeofResource(NULL, hr);
    if (!p || !sz) return NULL;
    if (CreateStreamOnHGlobal(NULL, TRUE, &stm) != S_OK || !stm) return NULL;
    {
        ULONG written = 0;
        LARGE_INTEGER zero;
        zero.QuadPart = 0;
        if (stm->lpVtbl->Write(stm, p, sz, &written) != S_OK || written != sz) {
            stm->lpVtbl->Release(stm);
            return NULL;
        }
        stm->lpVtbl->Seek(stm, zero, STREAM_SEEK_SET, NULL);
        if (p_GdipLoadImageFromStream(stm, &img) != 0) {
            stm->lpVtbl->Release(stm);
            return NULL;
        }
    }
    *keep = stm;
    return img;
}

static GpImageAttributes *MakeAlphaAttr(double alpha)
{
    GpImageAttributes *attr = NULL;
    GpColorMatrix cm;
    int i, j;
    for (i = 0; i < 5; i++)
        for (j = 0; j < 5; j++)
            cm.m[i][j] = (i == j) ? 1.0f : 0.0f;
    cm.m[3][3] = (REAL)alpha;
    if (p_GdipCreateImageAttributes(&attr) != 0 || !attr) return NULL;
    p_GdipSetImageAttributesColorMatrix(attr, COLORTYPE_DEFAULT, TRUE,
                                        &cm, NULL, CMFLAGS_DEFAULT);
    return attr;
}

static void DrawBrandImage(HDC hdc, GpImage *img, int cx, int cy,
                           int w, int h, double angleDeg,
                           GpImageAttributes *attr)
{
    GpGraphics *g = NULL;
    UINT iw = 0, ih = 0;
    if (!img || p_GdipCreateFromHDC(hdc, &g) != 0 || !g) { if (g) p_GdipDeleteGraphics(g); return; }
    p_GdipGetImageWidth(img, &iw);
    p_GdipGetImageHeight(img, &ih);
    if (iw && ih) {
        p_GdipSetInterpolationMode(g, ITPL_HQ_BICUBIC);
        p_GdipTranslateWorldTransform(g, (REAL)cx, (REAL)cy, MXORDER_APPEND);
        p_GdipRotateWorldTransform(g, (REAL)angleDeg, MXORDER_APPEND);
        p_GdipTranslateWorldTransform(g, (REAL)(-w / 2), (REAL)(-h / 2), MXORDER_APPEND);
        p_GdipDrawImageRectRectI(g, img, 0, 0, w, h, 0, 0, (INT)iw, (INT)ih,
                                 GPUNIT_PIXEL, attr, NULL, NULL);
        p_GdipResetWorldTransform(g);
    }
    p_GdipDeleteGraphics(g);
}

/* ------------------------------------------------------------------ */
/* small drawing helpers                                               */
/* ------------------------------------------------------------------ */
static COLORREF Lerp(COLORREF a, COLORREF b, double t)
{
    int r, g, bl;
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    r  = GetRValue(a) + (int)((GetRValue(b) - GetRValue(a)) * t);
    g  = GetGValue(a) + (int)((GetGValue(b) - GetGValue(a)) * t);
    bl = GetBValue(a) + (int)((GetBValue(b) - GetBValue(a)) * t);
    if (r < 0) r = 0;  if (r > 255) r = 255;
    if (g < 0) g = 0;  if (g > 255) g = 255;
    if (bl < 0) bl = 0; if (bl > 255) bl = 255;
    return RGB(r, g, bl);
}

static COLORREF Shade(COLORREF c, double f)
{
    int r = GetRValue(c), g = GetGValue(c), b = GetBValue(c);
    if (f <= 1.0) {
        r = (int)(r * f); g = (int)(g * f); b = (int)(b * f);
    } else {
        double t = f - 1.0;
        r = (int)(r + (255 - r) * t);
        g = (int)(g + (255 - g) * t);
        b = (int)(b + (255 - b) * t);
    }
    if (r < 0) r = 0;  if (r > 255) r = 255;
    if (g < 0) g = 0;  if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    return RGB(r, g, b);
}

static void FillSolid(HDC dc, RECT r, COLORREF c)
{
    HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, &r, b);
    DeleteObject(b);
}

static void FillRound(HDC dc, RECT r, int rad, COLORREF fill, COLORREF outline)
{
    HBRUSH b = CreateSolidBrush(fill);
    HPEN p = CreatePen(PS_SOLID, 1, outline);
    HGDIOBJ ob = SelectObject(dc, b);
    HGDIOBJ op = SelectObject(dc, p);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, rad * 2, rad * 2);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
    DeleteObject(p);
}

static void FillHGrad(HDC dc, RECT r, COLORREF c1, COLORREF c2, int bands)
{
    int i;
    int w = r.right - r.left;
    if (w <= 0 || bands < 1) return;
    for (i = 0; i < bands; i++) {
        RECT s = r;
        s.left  = r.left + (int)((long long)w * i / bands);
        s.right = r.left + (int)((long long)w * (i + 1) / bands);
        if (s.right <= s.left) s.right = s.left + 1;
        FillSolid(dc, s, Lerp(c1, c2, (double)(i + 0.5) / bands));
    }
}

static void PaintTextMono(HDC dc, const WCHAR *s, RECT r, HFONT f,
                          COLORREF c, int extra, UINT align)
{
    HGDIOBJ of = SelectObject(dc, f);
    SetTextColor(dc, c);
    SetTextCharacterExtra(dc, extra);
    DrawTextW(dc, s, -1, &r, align | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    SetTextCharacterExtra(dc, 0);
    SelectObject(dc, of);
}

/* ------------------------------------------------------------------ */
/* theme persistence (HKCU\Software\3SVerse\GrabStorm)                 */
/* ------------------------------------------------------------------ */
static void LoadTheme(void)
{
    HKEY k;
    g_dark = TRUE;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, SETTINGS_KEY,
                      0, KEY_QUERY_VALUE, &k) == ERROR_SUCCESS) {
        WCHAR v[16] = L"";
        DWORD cb = sizeof(v), type = 0;
        if (RegQueryValueExW(k, L"Theme", NULL, &type, (BYTE *)v, &cb) == ERROR_SUCCESS
            && type == REG_SZ)
            g_dark = lstrcmpiW(v, L"light") != 0;
        RegCloseKey(k);
    }
}

static void SaveTheme(void)
{
    SettingsSetStr(L"Theme", g_dark ? L"dark" : L"light");
}

typedef HRESULT (WINAPI *FN_DwmSetAttr)(HWND, DWORD, const void *, DWORD);

static void ApplyDwm(HWND w)
{
    HMODULE m = GetModuleHandleW(L"dwmapi.dll");
    FN_DwmSetAttr f;
    BOOL dark = g_dark;
    DWORD pref = 2;
    COLORREF cap;
    if (!m || !w) return;
    f = (FN_DwmSetAttr)(void *)GetProcAddress(m, "DwmSetWindowAttribute");
    if (!f) return;
    f(w, 20, &dark, sizeof(dark));
    f(w, 19, &dark, sizeof(dark));
    f(w, 33, &pref, sizeof(pref));
    cap = g_pal.bg;
    f(w, 35, &cap, sizeof(cap));
}

static void RebuildBrushes(void)
{
    if (g_brBg)     DeleteObject(g_brBg);
    if (g_brField)  DeleteObject(g_brField);
    g_brBg    = CreateSolidBrush(g_pal.bg);
    g_brField = CreateSolidBrush(g_pal.fieldBg);
}

static void StyleList(void);
static void ToggleTheme(HWND hwnd)
{
    g_dark = !g_dark;
    SaveTheme();
    ApplyPalette();
    RebuildBrushes();
    ApplyDwm(hwnd);
    if (g_hTheme) SetWindowTextW(g_hTheme, g_dark ? L"Light mode" : L"Dark mode");
    StyleList();
    InvalidateRect(hwnd, NULL, TRUE);
}

/* ------------------------------------------------------------------ */
/* 3SVBtn — custom self-painting button class (no BS_OWNERDRAW —      */
/* blank-out impossible, T190 standing pattern)                        */
/* ------------------------------------------------------------------ */
typedef struct {
    int  style;
    BOOL hover;
    BOOL down;
    HFONT font;
} BTNSTATE;

/* STANDARD 3SVerse theme glyph (same geometry as the Tk / web apps):
   sun (ring + 8 rays) while the dark theme is active, crescent moon while
   the light theme is active. Drawn with GDI so it stays crisp and uses the
   button text colour. */
static void DrawThemeGlyph(HDC dc, int cx, int cy, int sun, COLORREF c)
{
    const double s = 0.8;            /* 30px-tall button: scale the 28px design */
    const double PI = 3.14159265358979323846;
    int i;
    if (sun) {
        double r = 6.0 * s;
        HPEN p = CreatePen(PS_SOLID, 2, c);
        HGDIOBJ op = SelectObject(dc, p);
        HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
        Ellipse(dc, (int)(cx - r + 0.5), (int)(cy - r + 0.5),
                    (int)(cx + r + 0.5), (int)(cy + r + 0.5));
        for (i = 0; i < 8; i++) {
            double a = i * PI / 4.0;
            MoveToEx(dc, (int)(cx + cos(a) * (r + 2.5 * s) + 0.5),
                         (int)(cy + sin(a) * (r + 2.5 * s) + 0.5), NULL);
            LineTo(dc,   (int)(cx + cos(a) * (r + 6.5 * s) + 0.5),
                         (int)(cy + sin(a) * (r + 6.5 * s) + 0.5));
        }
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(p);
    } else {
        enum { STEPS = 36 };
        POINT pts[3 * (STEPS + 1)];
        double R = 8.0 * s, d = 5.5 * s;
        double half = acos(d / (2.0 * R));
        double sweep = 2.0 * PI - 2.0 * half;
        double aEnd = atan2(R * sin(half), R * cos(half) - d);
        double aStart = atan2(R * sin(-half), R * cos(-half) - d);
        int n = 0;
        HPEN p;
        HBRUSH b;
        HGDIOBJ op, ob;
        for (i = 0; i <= STEPS; i++) {            /* outer arc */
            double a = -half - sweep * i / STEPS;
            pts[n].x = (LONG)(cx + R * cos(a) + 0.5);
            pts[n].y = (LONG)(cy + R * sin(a) + 0.5);
            n++;
        }
        for (i = 0; i <= STEPS; i++) {            /* inner cut, lower half */
            double a = aEnd + (PI - aEnd) * i / STEPS;
            pts[n].x = (LONG)(cx + d + R * cos(a) + 0.5);
            pts[n].y = (LONG)(cy + R * sin(a) + 0.5);
            n++;
        }
        for (i = 0; i <= STEPS; i++) {            /* inner cut, upper half */
            double a = -PI + (aStart + PI) * i / STEPS;
            pts[n].x = (LONG)(cx + d + R * cos(a) + 0.5);
            pts[n].y = (LONG)(cy + R * sin(a) + 0.5);
            n++;
        }
        p = CreatePen(PS_SOLID, 1, c);
        b = CreateSolidBrush(c);
        op = SelectObject(dc, p);
        ob = SelectObject(dc, b);
        Polygon(dc, pts, n);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(b);
        DeleteObject(p);
    }
}

/* IDM-style toolbar glyphs: a small vector icon to the left of each
   toolbar button's label, drawn with GDI (no icon resources needed). */
enum { TGLYPH_PLUS, TGLYPH_PLAY, TGLYPH_SQUARE, TGLYPH_TRASH, TGLYPH_GEAR };

static void DrawToolGlyph(HDC dc, int cx, int cy, int kind, COLORREF c)
{
    HPEN p = CreatePen(PS_SOLID, 2, c);
    HBRUSH b = CreateSolidBrush(c);
    HGDIOBJ op = SelectObject(dc, p);
    HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
    const double s = 0.8;

    switch (kind) {
    case TGLYPH_PLUS: {
        int r = (int)(7 * s);
        MoveToEx(dc, cx - r, cy, NULL); LineTo(dc, cx + r, cy);
        MoveToEx(dc, cx, cy - r, NULL); LineTo(dc, cx, cy + r);
        break;
    }
    case TGLYPH_PLAY: {
        int r = (int)(7 * s);
        POINT tri[3] = {
            { cx - r / 2, cy - r }, { cx - r / 2, cy + r }, { cx + r, cy }
        };
        SelectObject(dc, ob);
        SelectObject(dc, b);
        Polygon(dc, tri, 3);
        break;
    }
    case TGLYPH_SQUARE: {
        int r = (int)(6 * s);
        RECT sq = { cx - r, cy - r, cx + r, cy + r };
        SelectObject(dc, ob);
        FillRect(dc, &sq, b);
        break;
    }
    case TGLYPH_TRASH: {
        int hw = (int)(6 * s), top = cy - (int)(6 * s), bot = cy + (int)(6 * s);
        MoveToEx(dc, cx - hw - 2, top, NULL); LineTo(dc, cx + hw + 2, top);     /* lid */
        MoveToEx(dc, cx - 3, top - 4, NULL); LineTo(dc, cx + 3, top - 4);      /* handle */
        MoveToEx(dc, cx - hw, top, NULL);                                      /* body L */
        LineTo(dc, cx - hw + 1, bot); LineTo(dc, cx + hw - 1, bot);
        LineTo(dc, cx + hw, top);
        break;
    }
    case TGLYPH_GEAR: {
        int i, r = (int)(5 * s);
        const double PI = 3.14159265358979323846;
        SelectObject(dc, ob);
        Ellipse(dc, cx - r, cy - r, cx + r, cy + r);
        for (i = 0; i < 6; i++) {
            double a = i * PI / 3.0;
            MoveToEx(dc, (int)(cx + cos(a) * (r + 1)), (int)(cy + sin(a) * (r + 1)), NULL);
            LineTo(dc,   (int)(cx + cos(a) * (r + 4)), (int)(cy + sin(a) * (r + 4)));
        }
        break;
    }
    }
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
    DeleteObject(p);
}

static void BtnPaint(HWND h, BTNSTATE *st)
{
    PAINTSTRUCT ps;
    RECT r, rt;
    HDC dc;
    WCHAR t[64];
    COLORREF txtc, fill, out;
    int bands = 24;

    dc = BeginPaint(h, &ps);
    GetClientRect(h, &r);
    rt = r;
    {   /* paint the corners in whatever the button sits on */
        RECT wr;
        POINT pt;
        GetWindowRect(h, &wr);
        pt.x = wr.left; pt.y = wr.top;
        ScreenToClient(GetParent(h), &pt);
        FillSolid(dc, r, GetParent(h) != g_hMain ? g_pal.card
                          : (pt.y < HEADER_H ? g_pal.card : g_pal.bg));
    }
    GetWindowTextW(h, t, 64);
    txtc = g_pal.txtDim;
    fill = g_pal.card;
    out  = g_pal.border;

    if (!IsWindowEnabled(h)) {
        FillRound(dc, r, 11, (st->style == BSTYLE_TOGGLE) ? g_pal.bg : g_pal.card, g_pal.border);
        txtc = g_pal.txtMute;
        bands = 1;
    } else if (st->style == BSTYLE_PRIMARY) {
        COLORREF a = st->down ? Shade(g_pal.cyan, 0.86) :
                     (st->hover ? Shade(g_pal.cyan, 1.12) : g_pal.cyan);
        COLORREF b = st->down ? Shade(g_pal.mag, 0.86) :
                     (st->hover ? Shade(g_pal.mag, 1.12) : g_pal.mag);
        {
            HRGN rg = CreateRoundRectRgn(r.left, r.top, r.right, r.bottom, 22, 22);
            SelectClipRgn(dc, rg);
            FillHGrad(dc, r, a, b, bands);
            SelectClipRgn(dc, NULL);
            DeleteObject(rg);
        }
        {
            HPEN p = CreatePen(PS_SOLID, 1, Shade(b, 0.72));
            HGDIOBJ op = SelectObject(dc, p);
            HBRUSH nb = (HBRUSH)GetStockObject(NULL_BRUSH);
            HGDIOBJ ob = SelectObject(dc, nb);
            RoundRect(dc, r.left, r.top, r.right, r.bottom, 22, 22);
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(p);
        }
        txtc = g_pal.primTxt;
    } else {
        COLORREF fillc = (st->style == BSTYLE_TOGGLE) ? g_pal.bg : g_pal.card;
        if (st->down)      { fill = g_pal.fieldBg; }
        else if (st->hover){ fill = fillc; out = g_pal.cyan; txtc = g_pal.cyan; }
        else               { fill = fillc; }
        FillRound(dc, r, 11, fill, out);
    }

    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, st->font ? st->font : g_hFont);
    SetTextColor(dc, txtc);
    if (GetDlgCtrlID(h) == IDC_THEME) {
        /* theme toggle: standard sun/crescent icon at the left, label after it */
        DrawThemeGlyph(dc, r.left + 20, (r.top + r.bottom) / 2, g_dark, txtc);
        rt.left += 32;
    } else {
        /* IDM-style toolbar: a small icon to the left of each button's label */
        int glyph = -1;
        switch (GetDlgCtrlID(h)) {
        case IDC_ADD:      glyph = TGLYPH_PLUS;   break;
        case IDC_START:    glyph = TGLYPH_PLAY;   break;
        case IDC_STARTALL: glyph = TGLYPH_PLAY;   break;
        case IDC_STOP:     glyph = TGLYPH_SQUARE; break;
        case IDC_STOPALL:  glyph = TGLYPH_SQUARE; break;
        case IDC_DEL:      glyph = TGLYPH_TRASH;  break;
        case IDC_OPT:      glyph = TGLYPH_GEAR;   break;
        }
        if (glyph >= 0) {
            DrawToolGlyph(dc, r.left + 18, (r.top + r.bottom) / 2, glyph, txtc);
            rt.left += 24;
        }
    }
    DrawTextW(dc, t, -1, &rt, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    EndPaint(h, &ps);
}

static LRESULT CALLBACK BtnProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    BTNSTATE *st = (BTNSTATE *)GetWindowLongPtrW(h, GWLP_USERDATA);
    switch (m) {
    case WM_CREATE: {
        CREATESTRUCTW *cs = (CREATESTRUCTW *)l;
        st = (BTNSTATE *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(BTNSTATE));
        if (!st) return -1;
        st->style = (int)(INT_PTR)cs->lpCreateParams;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)st);
        return 0;
    }
    case WM_SETFONT:
        if (st) st->font = (HFONT)w;
        InvalidateRect(h, NULL, TRUE);
        return 0;
    case WM_MOUSEMOVE:
        if (st && !st->hover) {
            TRACKMOUSEEVENT t;
            st->hover = 1;
            ZeroMemory(&t, sizeof(t));
            t.cbSize = sizeof(t);
            t.dwFlags = TME_LEAVE;
            t.hwndTrack = h;
            TrackMouseEvent(&t);
            InvalidateRect(h, NULL, TRUE);
        }
        return 0;
    case WM_MOUSELEAVE:
        if (st) { st->hover = 0; InvalidateRect(h, NULL, TRUE); }
        return 0;
    case WM_LBUTTONDOWN:
        if (st) { st->down = 1; SetCapture(h); InvalidateRect(h, NULL, TRUE); }
        return 0;
    case WM_LBUTTONUP:
        if (st && st->down) {
            POINT pt;
            RECT r;
            st->down = 0;
            if (GetCapture() == h) ReleaseCapture();
            GetClientRect(h, &r);
            pt.x = (short)LOWORD(l); pt.y = (short)HIWORD(l);
            if (PtInRect(&r, pt))
                SendMessageW(GetParent(h), WM_COMMAND,
                             MAKEWPARAM(GetDlgCtrlID(h), BN_CLICKED), (LPARAM)h);
            InvalidateRect(h, NULL, TRUE);
        }
        return 0;
    case WM_CAPTURECHANGED:
        if (st) { st->down = 0; InvalidateRect(h, NULL, TRUE); }
        return 0;
    case WM_ENABLE:
        InvalidateRect(h, NULL, TRUE);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        if (st) BtnPaint(h, st);
        return 0;
    case WM_GETDLGCODE:
        return DLGC_BUTTON;
    case WM_NCDESTROY:
        if (st) { HeapFree(GetProcessHeap(), 0, st); SetWindowLongPtrW(h, GWLP_USERDATA, 0); }
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

/* edit subclass used by the popups: dark fill + Enter/Esc -> WM_COMMAND */
static LRESULT CALLBACK FieldDProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    WNDPROC old = (WNDPROC)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (m == WM_ERASEBKGND) {
        HDC dc = (HDC)w;
        RECT r;
        HBRUSH b;
        GetClientRect(h, &r);
        b = CreateSolidBrush(g_pal.fieldBg);
        FillRect(dc, &r, b);
        DeleteObject(b);
        return 1;
    }
    if (m == WM_KEYDOWN && w == VK_RETURN) {
        HWND p = GetParent(h);
        int id = (h == g_aUrl) ? IDC_ADOWN : (h == g_oSeg || h == g_oMap) ? IDC_OSAVE : IDC_ADOWN;
        SendMessageW(p, WM_COMMAND, MAKEWPARAM(id, 0), (LPARAM)h);
        return 0;
    }
    if (m == WM_KEYDOWN && w == VK_ESCAPE) {
        SendMessageW(GetParent(h), WM_COMMAND, MAKEWPARAM(IDC_ACANCEL, 0), (LPARAM)h);
        return 0;
    }
    return CallWindowProcW(old, h, m, w, l);
}

static void SubField(HWND h)
{
    WNDPROC old = (WNDPROC)SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)FieldDProc);
    SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)old);
}

/* ------------------------------------------------------------------ */
/* tray                                                                */
/* ------------------------------------------------------------------ */
static void TrayAdd(void)
{
    ZeroMemory(&g_nid, sizeof(g_nid));
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_hMain;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_nid.uCallbackMessage = WM_APP_TRAY;
    g_nid.hIcon = g_hIcon;
    lstrcpyW(g_nid.szTip, APP_NAMEW);
    Shell_NotifyIconW(NIM_ADD, &g_nid);
}

static void TrayBalloon(const WCHAR *title, const WCHAR *msg, DWORD flags)
{
    g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_INFO;
    lstrcpynW(g_nid.szInfoTitle, title, 64);
    lstrcpynW(g_nid.szInfo, msg, 256);
    g_nid.dwInfoFlags = flags;
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

static void ShowMain(void)
{
    ShowWindow(g_hMain, SW_RESTORE);
    SetForegroundWindow(g_hMain);
}

/* ------------------------------------------------------------------ */
/* shared dialog helpers                                               */
/* ------------------------------------------------------------------ */
static void BrowseFolder(HWND owner, HWND target)
{
    BROWSEINFOW bi;
    WCHAR path[MAX_PATH];
    LPITEMIDLIST pidl;
    ZeroMemory(&bi, sizeof(bi));
    bi.hwndOwner = owner;
    bi.lpszTitle = L"Choose the folder to save downloads into:";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    pidl = SHBrowseForFolderW(&bi);
    if (pidl) {
        if (SHGetPathFromIDListW(pidl, path)) SetWindowTextW(target, path);
        CoTaskMemFree(pidl);
    }
}

static void RunModal(HWND dlg)
{
    MSG m;
    BOOL run = TRUE;
    EnableWindow(g_hMain, FALSE);
    ShowWindow(dlg, SW_SHOW);
    SetForegroundWindow(dlg);
    while (run && GetMessageW(&m, NULL, 0, 0) > 0) {
        if (m.hwnd == dlg && m.message == WM_APP_MODAL) { run = FALSE; continue; }
        if (!IsDialogMessageW(dlg, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    EnableWindow(g_hMain, TRUE);
    SetForegroundWindow(g_hMain);
}

static void ModalQuit(HWND dlg)
{
    DestroyWindow(dlg);
    PostMessageW(dlg, WM_APP_MODAL, 0, 0);
}

/* ------------------------------------------------------------------ */
/* Add URL dialog                                                      */
/* ------------------------------------------------------------------ */
static LRESULT CALLBACK AddDlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        HINSTANCE h = ((LPCREATESTRUCTW)lp)->hInstance;
        RECT wa;
        GetWindowRect(g_hMain, &wa);
        g_aUrl   = CreateWindowW(L"EDIT", g_addUrl, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                 28, 64, 404, 30, hwnd, (HMENU)IDC_AURL, h, NULL);
        g_aName  = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                 28, 122, 270, 30, hwnd, (HMENU)IDC_ANAME, h, NULL);
        g_aDir   = CreateWindowW(L"EDIT", g_defDir, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                 28, 176, 270, 30, hwnd, (HMENU)IDC_ADIR, h, NULL);
        g_aBrowse = CreateWindowW(BTN_CLASSW, L"Browse...",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                  304, 176, 120, 30, hwnd, (HMENU)IDC_ABROWSE, h,
                                  (LPVOID)(INT_PTR)BSTYLE_GHOST);
        g_aDown  = CreateWindowW(BTN_CLASSW, L"Download now",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                 16, 232, 208, 40, hwnd, (HMENU)IDC_ADOWN, h,
                                 (LPVOID)(INT_PTR)BSTYLE_PRIMARY);
        g_aQueue = CreateWindowW(BTN_CLASSW, L"Add to list",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                 232, 232, 140, 40, hwnd, (HMENU)IDC_AQUEUE, h,
                                 (LPVOID)(INT_PTR)BSTYLE_GHOST);
        g_aCancel = CreateWindowW(BTN_CLASSW, L"Cancel",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                  380, 232, 64, 40, hwnd, (HMENU)IDC_ACANCEL, h,
                                  (LPVOID)(INT_PTR)BSTYLE_GHOST);
        SendMessageW(g_aUrl,  WM_SETFONT, (WPARAM)g_hFont, TRUE);
        SendMessageW(g_aName, WM_SETFONT, (WPARAM)g_hFont, TRUE);
        SendMessageW(g_aDir,  WM_SETFONT, (WPARAM)g_hFont, TRUE);
        SendMessageW(g_aBrowse, WM_SETFONT, (WPARAM)g_hFontBtn, TRUE);
        SendMessageW(g_aDown,   WM_SETFONT, (WPARAM)g_hFontBtn, TRUE);
        SendMessageW(g_aQueue,  WM_SETFONT, (WPARAM)g_hFontBtn, TRUE);
        SendMessageW(g_aCancel, WM_SETFONT, (WPARAM)g_hFontBtn, TRUE);
        Tips_Add(hwnd, IDC_AURL,    L"Paste the link of the file or video you want to download.");
        Tips_Add(hwnd, IDC_ANAME,   L"The name the file will be saved as. Leave empty to use the name from the link.");
        Tips_Add(hwnd, IDC_ADIR,    L"The folder where this download is saved.");
        Tips_Add(hwnd, IDC_ABROWSE, L"Pick a different folder from your computer.");
        Tips_Add(hwnd, IDC_ADOWN,   L"Start downloading this right now.");
        Tips_Add(hwnd, IDC_AQUEUE,  L"Add it to the list without starting. You can start it later.");
        Tips_Add(hwnd, IDC_ACANCEL, L"Close this window without adding anything.");
        SubField(g_aUrl);
        SubField(g_aName);
        SubField(g_aDir);
        SendMessageW(g_aUrl, EM_SETLIMITTEXT, 2000, 0);
        if (g_addUrl[0]) SetFocus(g_aName); else SetFocus(g_aUrl);
        /* center over main window */
        {
            int w = 460 + 2 * GetSystemMetrics(SM_CXFIXEDFRAME);
            int hgt = 284 + 2 * GetSystemMetrics(SM_CYFIXEDFRAME) + GetSystemMetrics(SM_CYCAPTION);
            SetWindowPos(hwnd, NULL,
                         wa.left + ((wa.right - wa.left) - w) / 2,
                         wa.top + ((wa.bottom - wa.top) - hgt) / 2, w, hgt,
                         SWP_NOZORDER);
        }
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT r, card;
        GetClientRect(hwnd, &r);
        {
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, r.right, r.bottom);
            HGDIOBJ ob = SelectObject(mem, bmp);
            FillSolid(mem, r, g_pal.bg);
            card.left = 16; card.top = 36; card.right = 444; card.bottom = 216;
            FillRound(mem, card, 14, g_pal.card, g_pal.border);
            SetBkMode(mem, TRANSPARENT);
            PaintTextMono(mem, L"DOWNLOAD URL", (RECT){ 28, 46, 300, 62 }, g_hLbl, g_pal.txtMute, 1, DT_LEFT);
            PaintTextMono(mem, L"SAVE AS (OPTIONAL)", (RECT){ 28, 104, 300, 120 }, g_hLbl, g_pal.txtMute, 1, DT_LEFT);
            PaintTextMono(mem, L"FOLDER", (RECT){ 28, 158, 300, 174 }, g_hLbl, g_pal.txtMute, 1, DT_LEFT);
            BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
            DeleteDC(mem);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wp, g_pal.txt);
        SetBkColor((HDC)wp, g_pal.fieldBg);
        return (LRESULT)g_brField;
    case WM_CTLCOLORSTATIC:
        SetTextColor((HDC)wp, g_pal.txt);
        SetBkColor((HDC)wp, g_pal.bg);
        return (LRESULT)g_brBg;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_ADOWN:  g_addResult = 1; goto finish;
        case IDC_AQUEUE: g_addResult = 2; goto finish;
        case IDC_ACANCEL: g_addResult = 0; goto finish;
        case IDC_ABROWSE:
            BrowseFolder(hwnd, g_aDir);
            return 0;
        finish: {
            GetWindowTextW(g_aUrl, g_addUrl, 2048);
            GetWindowTextW(g_aName, g_addName, 160);
            GetWindowTextW(g_aDir, g_addDirOut, MAX_PATH);
            ModalQuit(hwnd);
            return 0;
        }
        }
        return 0;
    case WM_CLOSE:
        g_addResult = 0;
        ModalQuit(hwnd);
        return 0;
    case WM_DESTROY:
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
/* ------------------------------------------------------------------ */
/* Options dialog                                                      */
/* ------------------------------------------------------------------ */
static void ClipToggleText(void)
{
    if (g_oClip) SetWindowTextW(g_oClip, g_clipOn ? L"Clipboard monitor: On"
                                                  : L"Clipboard monitor: Off");
}

static void BridgeToggleText(void)
{
    if (g_oBridge) SetWindowTextW(g_oBridge, g_bridgeOn ? L"Browser bridge: On"
                                                        : L"Browser bridge: Off");
}

static const wchar_t *g_afterTxt[4] = {
    L"When done: do nothing", L"When done: exit BoltGet", L"When done: sleep PC", L"When done: shut down PC" };

static DWORD WINAPI HelperInstallThread(LPVOID unused)
{
    wchar_t err[200] = L"";
    wchar_t *m = (wchar_t *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 400 * sizeof(wchar_t));
    int rc = ToolInstallHelper(err, 200);
    (void)unused;
    if (m) _snwprintf(m, 400, rc == 0 ? L"Video helper installed (checksum verified). Page links and blocked-download sites now work."
                                      : L"Video helper install failed: %s", err);
    PostMessageW(g_hMain, WM_APP_HELPER, rc != 0, (LPARAM)m);
    return 0;
}

static LRESULT CALLBACK OptDlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        HINSTANCE h = ((LPCREATESTRUCTW)lp)->hInstance;
        RECT wa;
        wchar_t buf[32];
        GetWindowRect(g_hMain, &wa);
        g_oSeg = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER,
                               28, 64, 120, 30, hwnd, (HMENU)IDC_OSEG, h, NULL);
        g_oMap = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER,
                               28, 122, 120, 30, hwnd, (HMENU)IDC_OMAP, h, NULL);
        g_oDir = CreateWindowW(L"EDIT", g_defDir, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                               28, 180, 270, 30, hwnd, (HMENU)IDC_ODIR, h, NULL);
        g_oBrowse = CreateWindowW(BTN_CLASSW, L"Browse...",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                  304, 180, 120, 30, hwnd, (HMENU)IDC_OBROWSE, h,
                                  (LPVOID)(INT_PTR)BSTYLE_GHOST);
        g_oClip = CreateWindowW(BTN_CLASSW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                28, 226, 240, 36, hwnd, (HMENU)IDC_OCLIP, h,
                                (LPVOID)(INT_PTR)BSTYLE_TOGGLE);
        g_oBridge = CreateWindowW(BTN_CLASSW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                28, 332, 240, 36, hwnd, (HMENU)IDC_OBRIDGE, h,
                                (LPVOID)(INT_PTR)BSTYLE_TOGGLE);
        g_oPort = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER,
                                28, 396, 90, 30, hwnd, (HMENU)IDC_OPORT, h, NULL);
        g_oToken = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                126, 396, 196, 30, hwnd, (HMENU)IDC_OTOKEN, h, NULL);
        g_oTgen = CreateWindowW(BTN_CLASSW, L"New token",
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                330, 396, 94, 30, hwnd, (HMENU)IDC_OTGEN, h,
                                (LPVOID)(INT_PTR)BSTYLE_GHOST);
        g_oSave = CreateWindowW(BTN_CLASSW, L"Save",
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                16, 458, 208, 40, hwnd, (HMENU)IDC_OSAVE, h,
                                (LPVOID)(INT_PTR)BSTYLE_PRIMARY);
        g_oCancel = CreateWindowW(BTN_CLASSW, L"Cancel",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                  232, 458, 120, 40, hwnd, (HMENU)IDC_OCANCEL, h,
                                  (LPVOID)(INT_PTR)BSTYLE_GHOST);
        {   /* right column */
            HWND *cs[2];
            wchar_t nm[300] = L"";
            int nb;
            g_oLimit = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER,
                                     488, 64, 140, 30, hwnd, (HMENU)IDC_OLIMIT, h, NULL);
            g_oSched = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                     648, 64, 120, 30, hwnd, (HMENU)IDC_OSTIME, h, NULL);
            cs[0] = &g_oLimit; cs[1] = &g_oSched;
            g_afterSel = SettingsGetInt(L"AfterDone", 0) & 3;
            g_oAfter = CreateWindowW(BTN_CLASSW, g_afterTxt[g_afterSel], WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                     488, 122, 280, 34, hwnd, (HMENU)IDC_OAFTER, h, (LPVOID)(INT_PTR)BSTYLE_TOGGLE);
            g_oHelp = CreateWindowW(BTN_CLASSW, ToolHelperAvailable() ? L"Video helper: installed - update" : L"Install video helper",
                                    WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                    488, 196, 300, 36, hwnd, (HMENU)IDC_OHELP, h, (LPVOID)(INT_PTR)BSTYLE_GHOST);
            nb = BrowserDetect(nm, 300);
            g_oExt = CreateWindowW(BTN_CLASSW, L"Install in all browsers", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                   488, 286, 210, 36, hwnd, (HMENU)IDC_OEXT, h, (LPVOID)(INT_PTR)BSTYLE_PRIMARY);
            g_oExtMan = CreateWindowW(BTN_CLASSW, L"Load unpacked...", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                      706, 286, 150, 36, hwnd, (HMENU)IDC_OEXTMAN, h, (LPVOID)(INT_PTR)BSTYLE_GHOST);
            g_oExtRm = CreateWindowW(BTN_CLASSW, L"Remove", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                     488, 330, 120, 30, hwnd, (HMENU)IDC_OEXTRM, h, (LPVOID)(INT_PTR)BSTYLE_GHOST);
            _snwprintf(g_optMsg, 400, nb ? L"Found: %s" : L"No supported browser found.", nm);
            _snwprintf(buf, 32, L"%d", (int)(EngineGetSpeedLimit() / 1024));
            SetWindowTextW(g_oLimit, buf);
            SettingsGetStr(L"SchedStart", nm, 16, L"");
            SetWindowTextW(g_oSched, nm);
            for (nb = 0; nb < 2; nb++) { SendMessageW(*cs[nb], WM_SETFONT, (WPARAM)g_hFont, TRUE); SubField(*cs[nb]); }
            SendMessageW(g_oAfter, WM_SETFONT, (WPARAM)g_hFontBtn, TRUE);
            SendMessageW(g_oHelp, WM_SETFONT, (WPARAM)g_hFontBtn, TRUE);
            SendMessageW(g_oExt, WM_SETFONT, (WPARAM)g_hFontBtn, TRUE);
            SendMessageW(g_oExtMan, WM_SETFONT, (WPARAM)g_hFontBtn, TRUE);
            SendMessageW(g_oExtRm, WM_SETFONT, (WPARAM)g_hFontBtn, TRUE);
        }
        _snwprintf(buf, 32, L"%d", EngineGetSegments());
        SetWindowTextW(g_oSeg, buf);
        _snwprintf(buf, 32, L"%d", EngineGetMaxActive());
        SetWindowTextW(g_oMap, buf);
        g_clipOn = SettingsGetInt(L"ClipMonitor", 1) != 0;
        ClipToggleText();
        g_bridgeOn = SettingsGetInt(L"BridgeOn", 1) != 0;
        BridgeToggleText();
        {
            wchar_t pb[16], tb[128];
            _snwprintf(pb, 16, L"%d", BridgePort());
            SetWindowTextW(g_oPort, pb);
            SettingsGetStr(L"BridgeToken", tb, 128, L"");
            SetWindowTextW(g_oToken, tb);
        }
        SendMessageW(g_oSeg, WM_SETFONT, (WPARAM)g_hFont, TRUE);
        SendMessageW(g_oMap, WM_SETFONT, (WPARAM)g_hFont, TRUE);
        SendMessageW(g_oDir, WM_SETFONT, (WPARAM)g_hFont, TRUE);
        SendMessageW(g_oBrowse, WM_SETFONT, (WPARAM)g_hFontBtn, TRUE);
        SendMessageW(g_oClip,   WM_SETFONT, (WPARAM)g_hFontBtn, TRUE);
        SendMessageW(g_oBridge, WM_SETFONT, (WPARAM)g_hFontBtn, TRUE);
        SendMessageW(g_oPort,   WM_SETFONT, (WPARAM)g_hFont, TRUE);
        SendMessageW(g_oToken,  WM_SETFONT, (WPARAM)g_hFont, TRUE);
        SendMessageW(g_oTgen,   WM_SETFONT, (WPARAM)g_hFontBtn, TRUE);
        SendMessageW(g_oSave,   WM_SETFONT, (WPARAM)g_hFontBtn, TRUE);
        SendMessageW(g_oCancel, WM_SETFONT, (WPARAM)g_hFontBtn, TRUE);
        SubField(g_oSeg);
        SubField(g_oMap);
        SubField(g_oDir);
        SubField(g_oPort);
        SubField(g_oToken);
        Tips_Add(hwnd, IDC_OSEG,    L"How many pieces each file is split into and downloaded together. More pieces is usually faster.");
        Tips_Add(hwnd, IDC_OMAP,    L"How many different files download at the same time.");
        Tips_Add(hwnd, IDC_ODIR,    L"The folder new downloads are saved to by default.");
        Tips_Add(hwnd, IDC_OBROWSE, L"Pick a different default folder.");
        Tips_Add(hwnd, IDC_OCLIP,   L"When on, BoltGet notices download links you copy and offers to download them.");
        Tips_Add(hwnd, IDC_OBRIDGE, L"When on, the BoltGet browser extension can send downloads to this app.");
        Tips_Add(hwnd, IDC_OPORT,   L"The local port the browser extension talks to. Change it only if another program uses it.");
        Tips_Add(hwnd, IDC_OTOKEN,  L"The secret code the browser extension needs. Keep it private.");
        Tips_Add(hwnd, IDC_OTGEN,   L"Make a new secret code. You must paste it into the browser extension again.");
        Tips_Add(hwnd, IDC_OSAVE,   L"Save these settings and close.");
        Tips_Add(hwnd, IDC_OCANCEL, L"Close without saving.");
        SetFocus(g_oSeg);
        {
            int w = 900 + 2 * GetSystemMetrics(SM_CXFIXEDFRAME);
            int hgt = 514 + 2 * GetSystemMetrics(SM_CYFIXEDFRAME) + GetSystemMetrics(SM_CYCAPTION);
            SetWindowPos(hwnd, NULL,
                         wa.left + ((wa.right - wa.left) - w) / 2,
                         wa.top + ((wa.bottom - wa.top) - hgt) / 2, w, hgt,
                         SWP_NOZORDER);
        }
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT r, card;
        GetClientRect(hwnd, &r);
        {
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, r.right, r.bottom);
            HGDIOBJ ob = SelectObject(mem, bmp);
            FillSolid(mem, r, g_pal.bg);
            card.left = 16; card.top = 36; card.right = 444; card.bottom = 446;
            FillRound(mem, card, 14, g_pal.card, g_pal.border);
            SetBkMode(mem, TRANSPARENT);
            card.left = 456; card.right = r.right - 16;
            FillRound(mem, card, 14, g_pal.card, g_pal.border);
            PaintTextMono(mem, L"SPEED LIMIT (KB/S)", (RECT){ 488, 46, 640, 62 }, g_hLbl, g_pal.txtMute, 1, DT_LEFT);
            PaintTextMono(mem, L"START QUEUE AT (HH:MM)", (RECT){ 648, 46, 860, 62 }, g_hLbl, g_pal.txtMute, 1, DT_LEFT);
            PaintTextMono(mem, L"VIDEO HELPER \x2014 PAGE LINKS + SITES THAT BLOCK DOWNLOADS",
                          (RECT){ 488, 178, 880, 194 }, g_hLbl, g_pal.txtMute, 1, DT_LEFT);
            PaintTextMono(mem, L"BROWSER EXTENSION \x2014 HOVER BUTTON + VIDEO DETECTION",
                          (RECT){ 488, 268, 880, 284 }, g_hLbl, g_pal.txtMute, 1, DT_LEFT);
            {
                RECT mr = { 488, 370, r.right - 30, 440 };
                HGDIOBJ of = SelectObject(mem, g_hFont);
                SetTextColor(mem, g_pal.txtDim);
                DrawTextW(mem, g_optMsg, -1, &mr, DT_LEFT | DT_WORDBREAK);
                SelectObject(mem, of);
            }
            SetBkMode(mem, TRANSPARENT);
            PaintTextMono(mem, L"SEGMENTS PER DOWNLOAD (1-32)",
                          (RECT){ 28, 46, 400, 62 }, g_hLbl, g_pal.txtMute, 1, DT_LEFT);
            PaintTextMono(mem, L"MAX ACTIVE DOWNLOADS (1-10)",
                          (RECT){ 28, 104, 400, 120 }, g_hLbl, g_pal.txtMute, 1, DT_LEFT);
            PaintTextMono(mem, L"DOWNLOAD FOLDER",
                          (RECT){ 28, 162, 400, 178 }, g_hLbl, g_pal.txtMute, 1, DT_LEFT);
            PaintTextMono(mem, L"BROWSER BRIDGE — SILENT EXTENSION CAPTURE",
                          (RECT){ 28, 314, 420, 330 }, g_hLbl, g_pal.txtMute, 1, DT_LEFT);
            PaintTextMono(mem, L"PORT",
                          (RECT){ 28, 380, 90, 394 }, g_hLbl, g_pal.txtMute, 1, DT_LEFT);
            PaintTextMono(mem, L"TOKEN (EXTENSION MUST MATCH)",
                          (RECT){ 126, 380, 420, 394 }, g_hLbl, g_pal.txtMute, 1, DT_LEFT);
            BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
            DeleteDC(mem);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wp, g_pal.txt);
        SetBkColor((HDC)wp, g_pal.fieldBg);
        return (LRESULT)g_brField;
    case WM_CTLCOLORSTATIC:
        SetTextColor((HDC)wp, g_pal.txt);
        SetBkColor((HDC)wp, g_pal.bg);
        return (LRESULT)g_brBg;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_OSAVE: {
            wchar_t b[32], tb[128];
            int segs, act, port;
            GetWindowTextW(g_oSeg, b, 32);
            segs = (int)wcstoul(b, NULL, 10);
            if (segs < 1) segs = 1;
            if (segs > 32) segs = 32;
            GetWindowTextW(g_oMap, b, 32);
            act = (int)wcstoul(b, NULL, 10);
            if (act < 1) act = 1;
            if (act > 10) act = 10;
            GetWindowTextW(g_oDir, g_defDir, MAX_PATH);
            GetWindowTextW(g_oPort, b, 32);
            port = (int)wcstoul(b, NULL, 10);
            if (port < 1024 || port > 65535) port = BridgePort();
            GetWindowTextW(g_oToken, tb, 128);
            EngineSetSegments(segs);
            EngineSetMaxActive(act);
            SettingsSetStr(L"Dir", g_defDir);
            SettingsSetInt(L"ClipMonitor", g_clipOn ? 1 : 0);
            SettingsSetInt(L"BridgeOn", g_bridgeOn ? 1 : 0);
            SettingsSetInt(L"BridgePort", port);
            if (tb[0]) SettingsSetStr(L"BridgeToken", tb);
            GetWindowTextW(g_oLimit, b, 32);
            EngineSetSpeedLimit((unsigned __int64)wcstoul(b, NULL, 10) * 1024);
            GetWindowTextW(g_oSched, b, 32);
            SettingsSetStr(L"SchedStart", b);
            SettingsSetInt(L"AfterDone", g_afterSel);
            BridgeRestart(g_hMain);
            ModalQuit(hwnd);
            return 0;
        }
        case IDC_OCANCEL:
            ModalQuit(hwnd);
            return 0;
        case IDC_OBROWSE:
            BrowseFolder(hwnd, g_oDir);
            return 0;
        case IDC_OCLIP:
            g_clipOn = !g_clipOn;
            ClipToggleText();
            return 0;
        case IDC_OBRIDGE:
            g_bridgeOn = !g_bridgeOn;
            BridgeToggleText();
            return 0;
        case IDC_OAFTER:
            g_afterSel = (g_afterSel + 1) & 3;
            SetWindowTextW(g_oAfter, g_afterTxt[g_afterSel]);
            return 0;
        case IDC_OHELP:
            EnableWindow(g_oHelp, FALSE);
            SetWindowTextW(g_oHelp, L"Downloading helper...");
            lstrcpynW(g_optMsg, L"Downloading yt-dlp from its official GitHub release and verifying SHA-256...", 400);
            InvalidateRect(hwnd, NULL, FALSE);
            CloseHandle(CreateThread(NULL, 0, HelperInstallThread, NULL, 0, NULL));
            return 0;
        case IDC_OEXT: {
            wchar_t rp[300];
            int n = BrowserInstallPolicies(rp, 300);
            _snwprintf(g_optMsg, 400, n ? L"Policy written for: %s. Restart those browsers. If the extension does not appear "
                                         L"(Chrome/Edge ignore it on home PCs), use Load unpacked."
                                       : L"No supported browser found.", rp);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case IDC_OEXTMAN: {
            wchar_t rp[300], dir[MAX_PATH];
            int n = BrowserManualInstall(hwnd, rp, 300);
            BrowserExtensionPath(dir);
            if (n < 0) lstrcpynW(g_optMsg, L"Extension folder not found next to BoltGet.exe - reinstall BoltGet.", 400);
            else _snwprintf(g_optMsg, 400, L"Opened extensions page in: %s. Turn on Developer mode, click Load unpacked, "
                                          L"paste the folder (already copied): %s", n ? rp : L"(none)", dir);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case IDC_OEXTRM:
            BrowserRemovePolicies();
            lstrcpynW(g_optMsg, L"BoltGet extension policies removed. Restart browsers.", 400);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        case IDC_OTGEN: {
            wchar_t tb[128];
            BridgeRenewToken(hwnd);
            SettingsGetStr(L"BridgeToken", tb, 128, L"");
            SetWindowTextW(g_oToken, tb);
            return 0;
        }
        }
        return 0;
    case WM_CLOSE:
        ModalQuit(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ------------------------------------------------------------------ */
/* dialog launchers                                                    */
/* ------------------------------------------------------------------ */
static int AddBatch(const wchar_t *url, const wchar_t *dir, int startNow);
static void OpenAddDlg(const wchar_t *url)
{
    if (g_hAddDlg) { SetForegroundWindow(g_hAddDlg); return; }
    g_addUrl[0] = 0;
    g_addName[0] = 0;
    if (url) lstrcpynW(g_addUrl, url, 2048);
    EngineDefaultDir(g_defDir, MAX_PATH);
    g_addResult = 0;
    g_hAddDlg = CreateWindowW(ADD_CLASSW, L"Add download",
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        CW_USEDEFAULT, CW_USEDEFAULT, 460, 284,
        g_hMain, NULL, g_hInst, NULL);
    ApplyDwm(g_hAddDlg);
    RunModal(g_hAddDlg);
    g_hAddDlg = NULL;
    if (g_addResult && g_addUrl[0]) {
        wchar_t dir[MAX_PATH], nm[160];
        lstrcpynW(dir, g_addDirOut[0] ? g_addDirOut : g_defDir, MAX_PATH);
        lstrcpynW(nm, g_addName, 160);
        if (!AddBatch(g_addUrl, dir, g_addResult == 1))
            EngineAdd(g_addUrl, dir, nm, g_addResult == 1);
        EngineTick();
    }
}

static void OpenOptsDlg(void)
{
    if (g_hOptDlg) { SetForegroundWindow(g_hOptDlg); return; }
    g_hOptDlg = CreateWindowW(OPT_CLASSW, L"BoltGet options",
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        CW_USEDEFAULT, CW_USEDEFAULT, 900, 514,
        g_hMain, NULL, g_hInst, NULL);
    ApplyDwm(g_hOptDlg);
    RunModal(g_hOptDlg);
    g_hOptDlg = NULL;
}

/* ------------------------------------------------------------------ */
/* categories + filtered view (IDM-style sidebar)                      */
/* ------------------------------------------------------------------ */
static const wchar_t *g_catName[CAT_N] = {
    L"All downloads", L"Unfinished", L"Finished", L"Queued", L"",
    L"Compressed", L"Documents", L"Music", L"Programs", L"Video", L"Other"
};
static int   g_cat = CAT_ALL;
static Job  *g_view[4096];
static int   g_viewN = 0;
static RECT  g_rcSide, g_rcDetail, g_rcHeader;

static int JobType(Job *j)
{
    const wchar_t *n = j->file[0] ? j->file : j->url;
    if (j->kind != JOB_FILE) return CAT_VIDEO;
    if (ExtInListW(n, L"zip rar 7z gz tgz tar bz2 xz iso img cab zst")) return CAT_COMP;
    if (ExtInListW(n, L"pdf doc docx xls xlsx ppt pptx txt rtf epub odt csv")) return CAT_DOC;
    if (ExtInListW(n, L"mp3 flac wav ogg m4a aac opus wma")) return CAT_MUSIC;
    if (ExtInListW(n, L"exe msi msix appx apk dmg pkg deb rpm appimage")) return CAT_PROG;
    if (ExtInListW(n, L"mp4 mkv avi mov webm flv wmv ts m4v 3gp mpg mpeg")) return CAT_VIDEO;
    return CAT_OTHER;
}

static BOOL InCat(Job *j, int cat)
{
    switch (cat) {
    case CAT_ALL:    return TRUE;
    case CAT_UNFIN:  return j->state != ST_DONE;
    case CAT_FIN:    return j->state == ST_DONE;
    case CAT_QUEUED: return j->state == ST_QUEUED;
    case CAT_SEP:    return FALSE;
    }
    return JobType(j) == cat;
}

static int CatCount(int cat)
{
    Job *j;
    int n = 0;
    for (j = EngineFirst(); j; j = j->next) if (InCat(j, cat)) n++;
    return n;
}

static void BuildView(void)
{
    Job *j;
    g_viewN = 0;
    for (j = EngineFirst(); j && g_viewN < 4096; j = j->next)
        if (InCat(j, g_cat)) g_view[g_viewN++] = j;
}

static Job *ViewAt(int i) { return (i >= 0 && i < g_viewN) ? g_view[i] : NULL; }

/* ------------------------------------------------------------------ */
/* list helpers                                                        */
/* ------------------------------------------------------------------ */
static const wchar_t *JobDisplayName(Job *j)
{
    const wchar_t *p;
    if (j->file[0]) {
        p = wcsrchr(j->file, L'\\');
        if (p && p[1]) return p + 1;
        return j->file;
    }
    p = wcsrchr(j->url, L'/');
    return (p && p[1]) ? p + 1 : j->url;
}

static const wchar_t *JobStatusText(Job *j)
{
    switch (j->state) {
    case ST_QUEUED:     return L"Queued";
    case ST_CONNECTING: return L"Connecting";
    case ST_DOWNLOADING:return L"Downloading";
    case ST_PAUSED:     return L"Paused";
    case ST_ERROR:      return L"Error";
    case ST_DONE:       return L"Done";
    }
    return L"";
}

static Job *SelJob(void)
{
    int idx = (int)SendMessageW(g_hList, LVM_GETNEXTITEM, (WPARAM)-1,
                                MAKELPARAM(LVNI_SELECTED, 0));
    if (idx < 0) return NULL;
    return ViewAt(idx);
}

static void RefreshList(int invalidateAll)
{
    int n;
    BuildView();
    n = g_viewN;
    SendMessageW(g_hList, WM_SETREDRAW, FALSE, 0);
    ListView_SetItemCountEx(g_hList, n, LVSICF_NOINVALIDATEALL);
    SendMessageW(g_hList, WM_SETREDRAW, TRUE, 0);
    if (invalidateAll) InvalidateRect(g_hList, NULL, FALSE);
}

static void OpenJobFile(Job *j, int folderOnly)
{
    if (!j || !j->file[0]) return;
    if (folderOnly) {
        wchar_t dir[MAX_PATH];
        wchar_t *p;
        lstrcpynW(dir, j->file, MAX_PATH);
        p = wcsrchr(dir, L'\\');
        if (p) *p = 0;
        ShellExecuteW(g_hMain, L"open", dir, NULL, NULL, SW_SHOWNORMAL);
    } else {
        ShellExecuteW(g_hMain, L"open", j->file, NULL, NULL, SW_SHOWNORMAL);
    }
}

static void CopyJobUrl(Job *j)
{
    if (!j) return;
    if (OpenClipboard(g_hMain)) {
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (wcslen(j->url) + 1) * sizeof(WCHAR));
        if (h) {
            void *p = GlobalLock(h);
            if (p) {
                memcpy(p, j->url, (wcslen(j->url) + 1) * sizeof(WCHAR));
                GlobalUnlock(h);
                EmptyClipboard();
                SetClipboardData(CF_UNICODETEXT, h);
            } else {
                GlobalFree(h);
            }
        }
        CloseClipboard();
    }
}

/* boltget://add?u=...&r=... */
static BOOL ParseProtoUrl(const wchar_t *link, wchar_t *u, int ucap)
{
    const wchar_t *q = wcschr(link, L'?');
    if (!q) return FALSE;
    q++;
    while (*q) {
        const wchar_t *eq = wcschr(q, L'=');
        const wchar_t *amp = wcschr(q, L'&');
        size_t klen = eq ? (size_t)(eq - q) : 0;
        if (eq && (!amp || eq < amp)) {
            size_t vlen = amp ? (size_t)(amp - eq - 1) : wcslen(eq + 1);
            wchar_t val[2048];
            if (vlen >= 2048) vlen = 2047;
            memcpy(val, eq + 1, vlen * sizeof(WCHAR));
            val[vlen] = 0;
            if (klen == 1 && q[0] == L'u') {
                PercentDecodeW(val, u, ucap);
                return u[0] != 0;
            }
        }
        if (!amp) break;
        q = amp + 1;
    }
    return FALSE;
}

/* clipboard grab */
static void OnClipboardUpdate(void)
{
    static ULONGLONG lastTick = 0;
    static wchar_t lastUrl[2048];
    ULONGLONG now;
    HANDLE h;
    wchar_t *txt;
    if (!SettingsGetInt(L"ClipMonitor", 1)) return;
    if (!OpenClipboard(g_hMain)) return;
    h = GetClipboardData(CF_UNICODETEXT);
    txt = h ? (wchar_t *)GlobalLock(h) : NULL;
    if (txt) {
        wchar_t url[2048];
        lstrcpynW(url, txt, 2048);
        GlobalUnlock(h);
        if ((_wcsnicmp(url, L"http://", 7) == 0 || _wcsnicmp(url, L"https://", 8) == 0)
            && ExtInListW(url, g_clipExts)) {
            now = GetTickCount64();
            if (!(lstrcmpW(url, lastUrl) == 0 && now - lastTick < 12000)) {
                lstrcpynW(lastUrl, url, 2048);
                lastTick = now;
                if (!g_hAddDlg) OpenAddDlg(url);
            }
        }
    }
    CloseClipboard();
}
/* ------------------------------------------------------------------ */
/* painting                                                            */
/* ------------------------------------------------------------------ */
static void PaintHeader(HDC dc)
{
    UINT lw = 0, lh = 0;
    int logoH = 30, logoW = 100, x = 20;
    FillSolid(dc, g_rcHeader, g_pal.card);
    FillSolid(dc, (RECT){ 0, g_rcHeader.bottom - 1, CLIENT_W, g_rcHeader.bottom }, g_pal.border);
    SetBkMode(dc, TRANSPARENT);
    if (g_imgLogo) {
        p_GdipGetImageWidth(g_imgLogo, &lw);
        p_GdipGetImageHeight(g_imgLogo, &lh);
        if (lw && lh) logoW = (int)(logoH * lw / lh);
        DrawBrandImage(dc, g_imgLogo, x + logoW / 2, HEADER_H / 2, logoW, logoH, 0.0, NULL);
        x += logoW + 14;
        FillSolid(dc, (RECT){ x, 18, x + 1, HEADER_H - 18 }, g_pal.border);
        x += 14;
    }
    {
        const WCHAR *p1 = L"BOLTGET ";
        const WCHAR *p2 = L"DOWNLOADER";
        SIZE s1;
        HGDIOBJ of = SelectObject(dc, g_hH1);
        GetTextExtentPoint32W(dc, p1, (int)wcslen(p1), &s1);
        SelectObject(dc, of);
        s1.cx += 2 * (int)wcslen(p1);
        PaintTextMono(dc, p1, (RECT){ x, 13, x + s1.cx + 4, 33 }, g_hH1, g_pal.txt, 2, DT_LEFT);
        PaintTextMono(dc, p2, (RECT){ x + s1.cx, 13, x + s1.cx + 200, 33 }, g_hH1, g_pal.cyan, 2, DT_LEFT);
        PaintTextMono(dc, L"32 CONNECTIONS \x2022 HLS + PAGE VIDEO \x2022 RESUME \x2022 100% LOCAL",
                      (RECT){ x, 36, x + 520, 52 }, g_hSub, g_pal.txtMute, 1, DT_LEFT);
    }
}

static void PaintChip(HDC dc)
{
    RECT r = g_rcChip;
    int cy = (r.top + r.bottom) / 2;
    COLORREF dotc;
    int act = EngineActiveCount(), qd = EngineQueuedCount();
    wchar_t t[160];

    FillRound(dc, r, 13, g_pal.bg, g_pal.border);
    if (act > 0) {
        wchar_t sp[48];
        FormatSpeedBits(EngineAggSpeed(), sp, 48);
        _snwprintf(t, 160, L"%d ACTIVE \x2022 %s", act, sp);
        dotc = g_pal.cyan;
    } else if (qd > 0) {
        _snwprintf(t, 160, L"READY \x2022 %d QUEUED", qd);
        dotc = g_pal.lime;
    } else {
        lstrcpynW(t, L"READY", 160);
        dotc = g_pal.lime;
    }
    PaintTextMono(dc, t, (RECT){ r.left + 28, r.top, r.right - 12, r.bottom },
                  g_hChip, g_pal.txtDim, 1, DT_LEFT);
    {
        HBRUSH b = CreateSolidBrush(dotc);
        HGDIOBJ ob = SelectObject(dc, b);
        HPEN np = (HPEN)GetStockObject(NULL_PEN);
        HGDIOBJ op = SelectObject(dc, np);
        Ellipse(dc, r.left + 12, cy - 4, r.left + 20, cy + 4);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(b);
    }
}

static int SideHit(int y)
{
    int i = (y - g_rcSide.top - 12) / CAT_ROW_H;
    if (y < g_rcSide.top + 12 || i < 0 || i >= CAT_N || i == CAT_SEP) return -1;
    return i;
}

static void PaintSidebar(HDC dc)
{
    int i;
    FillRound(dc, g_rcSide, 12, g_pal.card, g_pal.border);
    for (i = 0; i < CAT_N; i++) {
        RECT row = { g_rcSide.left + 8, g_rcSide.top + 12 + i * CAT_ROW_H,
                     g_rcSide.right - 8, g_rcSide.top + 12 + (i + 1) * CAT_ROW_H };
        wchar_t cnt[16];
        if (i == CAT_SEP) {
            FillSolid(dc, (RECT){ row.left + 6, (row.top + row.bottom) / 2,
                                  row.right - 6, (row.top + row.bottom) / 2 + 1 }, g_pal.border);
            continue;
        }
        if (row.bottom > g_rcSide.bottom - 6) break;
        if (i == g_cat) {
            FillRound(dc, (RECT){ row.left, row.top + 2, row.right, row.bottom - 2 }, 8,
                      Shade(g_pal.cyan, g_dark ? 0.22 : 0.86), Shade(g_pal.cyan, g_dark ? 0.4 : 0.7));
        }
        PaintTextMono(dc, g_catName[i], (RECT){ row.left + 12, row.top, row.right - 40, row.bottom },
                      g_hFont, i == g_cat ? g_pal.txt : g_pal.txtDim, 0, DT_LEFT);
        _snwprintf(cnt, 16, L"%d", CatCount(i));
        PaintTextMono(dc, cnt, (RECT){ row.right - 44, row.top, row.right - 10, row.bottom },
                      g_hChip, g_pal.txtMute, 0, DT_RIGHT);
    }
}

static Job *SelJob(void);

/* IDM-style connection map: one strip, each segment's downloaded span lit */
static void PaintDetail(HDC dc)
{
    RECT r = g_rcDetail;
    Job *j = SelJob();
    wchar_t a[400], b[200];
    FillRound(dc, r, 12, g_pal.card, g_pal.border);
    if (!j) {
        PaintTextMono(dc, L"Select a download to see its connections, speed and progress.",
                      (RECT){ r.left + 18, r.top, r.right - 18, r.bottom }, g_hFont, g_pal.txtMute, 0, DT_LEFT);
        return;
    }
    PaintTextMono(dc, JobDisplayName(j), (RECT){ r.left + 18, r.top + 10, r.right - 220, r.top + 30 },
                  g_hFontBtn, g_pal.txt, 0, DT_LEFT);
    PaintTextMono(dc, j->url, (RECT){ r.left + 18, r.top + 30, r.right - 220, r.top + 48 },
                  g_hChip, g_pal.txtMute, 0, DT_LEFT);
    {
        wchar_t gs[48], ts[48], sp[48];
        FormatSizeBytes((unsigned __int64)j->got, gs, 48);
        if (j->total) FormatSizeBytes(j->total, ts, 48); else lstrcpynW(ts, L"?", 48);
        if (j->speed > 1 && j->state == ST_DOWNLOADING) FormatSpeedBits(j->speed, sp, 48);
        else lstrcpynW(sp, L"--", 48);
        if (j->kind == JOB_HLS)
            _snwprintf(b, 200, L"Stream \x2022 %ld/%ld parts", j->hlsDone, j->hlsSegs);
        else if (j->kind == JOB_TOOL)
            lstrcpynW(b, L"Page video (helper)", 200);
        else
            _snwprintf(b, 200, L"%ld of %d connections%s", j->activeSegs, j->nseg ? j->nseg : EngineGetSegments(),
                       j->ranges < 0 ? L" \x2022 no resume" : L"");
        _snwprintf(a, 400, L"%s / %s   \x2022   %s   \x2022   %s", gs, ts, sp, b);
    }
    PaintTextMono(dc, a, (RECT){ r.left + 18, r.top + 50, r.right - 18, r.top + 70 },
                  g_hChip, g_pal.txtDim, 0, DT_LEFT);
    {
        RECT bar = { r.left + 18, r.top + 78, r.right - 18, r.bottom - 14 };
        int W = bar.right - bar.left;
        FillRound(dc, bar, 6, g_pal.fieldBg, g_pal.border);
        if (j->kind == JOB_FILE && j->total && j->nseg > 0 && j->state == ST_DOWNLOADING) {
            int i;
            for (i = 0; i < j->nseg; i++) {
                Segment *s = &j->segs[i];
                unsigned __int64 e = s->end > j->total ? j->total : s->end;
                int x0 = bar.left + 2 + (int)((double)s->start / j->total * (W - 4));
                int x1 = bar.left + 2 + (int)((double)(s->pos < e ? s->pos : e) / j->total * (W - 4));
                int xe = bar.left + 2 + (int)((double)e / j->total * (W - 4));
                if (x1 > x0) FillHGrad(dc, (RECT){ x0, bar.top + 3, x1, bar.bottom - 3 }, g_pal.cyan, g_pal.mag, 8);
                if (xe > x0 + 2) FillSolid(dc, (RECT){ xe - 1, bar.top + 2, xe, bar.bottom - 2 }, g_pal.bg);
            }
        } else {
            int pm = EngineJobPermille(j);
            if (pm > 0) {
                int w = (W - 4) * pm / 1000;
                FillHGrad(dc, (RECT){ bar.left + 2, bar.top + 3, bar.left + 2 + w, bar.bottom - 3 },
                          g_pal.cyan, g_pal.mag, 24);
            }
        }
    }
}

static void PaintFooter(HDC dc)
{
    FillSolid(dc, g_rcFooter, g_pal.card);
    FillSolid(dc, (RECT){ 0, g_rcFooter.top, CLIENT_W, g_rcFooter.top + 1 }, g_pal.border);
    PaintTextMono(dc, L"DEVELOPED BY WWW.3SVERSE.COM",
                  (RECT){ 0, g_rcFooter.top, CLIENT_W, g_rcFooter.bottom },
                  g_hFoot, g_pal.footTxt, 1, DT_CENTER);
    PaintTextMono(dc, APP_VER_A,
                  (RECT){ CLIENT_W - 90, g_rcFooter.top, CLIENT_W - 14, g_rcFooter.bottom },
                  g_hFoot, g_pal.footVer, 0, DT_RIGHT);
}

static void PaintStatusBar(HDC dc)
{
    wchar_t L[200], R[96], sp[48];
    unsigned __int64 lim = EngineGetSpeedLimit();
    FormatSpeedBits(EngineAggSpeed(), sp, 48);
    _snwprintf(L, 200, L"Active %d   \x2022   Queued %d   \x2022   Done %d   \x2022   %d connections per file",
               EngineActiveCount(), EngineQueuedCount(), EngineDoneCount(), EngineGetSegments());
    if (lim) {
        wchar_t ls[48];
        FormatSizeBytes(lim, ls, 48);
        _snwprintf(R, 96, L"%s   (limit %s/s)", sp, ls);
    } else {
        _snwprintf(R, 96, L"%s", sp);
    }
    SetBkMode(dc, TRANSPARENT);
    PaintTextMono(dc, L, g_rcStatus, g_hFont, g_pal.txtDim, 0, DT_LEFT);
    PaintTextMono(dc, R, g_rcStatus, g_hFontBtn, g_pal.txt, 0, DT_RIGHT);
}

static void OnPaint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    {
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ ob = SelectObject(mem, bmp);

        FillSolid(mem, rc, g_pal.bg);
        PaintHeader(mem);
        PaintChip(mem);
        PaintSidebar(mem);
        FillRound(mem, g_rcCardList, 12, g_pal.card, g_pal.border);
        PaintDetail(mem);
        PaintStatusBar(mem);
        PaintFooter(mem);

        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob);
        DeleteObject(bmp);
        DeleteDC(mem);
    }
    EndPaint(hwnd, &ps);
}

static void Layout(HWND hwnd)
{
    RECT rc;
    int x, i, bodyBottom;
    HWND tb[7];
    static const int tw[7] = { 132, 92, 126, 84, 104, 96, 104 };
    GetClientRect(hwnd, &rc);
    if (rc.right < 200 || rc.bottom < 200) return;
    g_cw = rc.right; g_ch = rc.bottom;
    g_rcHeader = (RECT){ 0, 0, g_cw, HEADER_H };
    g_rcFooter = (RECT){ 0, g_ch - FOOTER_H, g_cw, g_ch };
    g_rcStatus = (RECT){ 20, g_rcFooter.top - STATUS_H, g_cw - 20, g_rcFooter.top };
    bodyBottom = g_rcStatus.top - DETAIL_H - 8;
    g_rcDetail = (RECT){ 16, bodyBottom + 8, g_cw - 16, g_rcStatus.top - 2 };
    g_rcSide = (RECT){ 16, BODY_Y, 16 + SIDE_W, bodyBottom };
    g_rcCardList = (RECT){ 16 + SIDE_W + 10, BODY_Y, g_cw - 16, bodyBottom };
    g_rcChip = (RECT){ g_cw - 160 - 300, 18, g_cw - 160, 46 };
    SetWindowPos(g_hTheme, NULL, g_cw - 146, 17, 126, 30, SWP_NOZORDER);
    tb[0] = g_hAdd; tb[1] = g_hStart; tb[2] = g_hStartAll; tb[3] = g_hStop;
    tb[4] = g_hStopAll; tb[5] = g_hDel; tb[6] = g_hOpt;
    for (x = 16, i = 0; i < 7; i++) {
        SetWindowPos(tb[i], NULL, x, TOOL_Y, tw[i], TOOL_H, SWP_NOZORDER);
        x += tw[i] + 8;
    }
    SetWindowPos(g_hList, NULL, g_rcCardList.left + 6, g_rcCardList.top + 6,
                 g_rcCardList.right - g_rcCardList.left - 12,
                 g_rcCardList.bottom - g_rcCardList.top - 12, SWP_NOZORDER);
    {   /* stretch the File column so the row fills the card */
        int w = g_rcCardList.right - g_rcCardList.left - 12 - GetSystemMetrics(SM_CXVSCROLL) - 4;
        int other = 86 + 150 + 104 + 84 + 150;
        ListView_SetColumnWidth(g_hList, 0, w - other > 160 ? w - other : 160);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* list header painted in the theme (the stock one stays white in dark mode) */
static LRESULT CALLBACK HeaderSub(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR ref)
{
    (void)id; (void)ref;
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc, ir;
        int i, n = Header_GetItemCount(h);
        wchar_t t[64];
        HDITEMW it;
        GetClientRect(h, &rc);
        FillSolid(dc, rc, Shade(g_pal.card, g_dark ? 1.25 : 0.95));
        FillSolid(dc, (RECT){ rc.left, rc.bottom - 1, rc.right, rc.bottom }, g_pal.border);
        SetBkMode(dc, TRANSPARENT);
        SelectObject(dc, g_hLbl);
        SetTextColor(dc, g_pal.txtDim);
        for (i = 0; i < n; i++) {
            Header_GetItemRect(h, i, &ir);
            ZeroMemory(&it, sizeof(it));
            it.mask = HDI_TEXT; it.pszText = t; it.cchTextMax = 64;
            SendMessageW(h, HDM_GETITEMW, i, (LPARAM)&it);
            ir.left += 10;
            DrawTextW(dc, t, -1, &ir, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            FillSolid(dc, (RECT){ ir.right - 1, ir.top + 6, ir.right, ir.bottom - 6 }, g_pal.border);
        }
        EndPaint(h, &ps);
        return 0;
    }
    return DefSubclassProc(h, m, w, l);
}

static void StyleList(void)
{
    static BOOL sub = FALSE;
    if (!sub) { SetWindowSubclass(ListView_GetHeader(g_hList), HeaderSub, 1, 0); sub = TRUE; }
    ListView_SetBkColor(g_hList, g_pal.card);
    ListView_SetTextBkColor(g_hList, g_pal.card);
    ListView_SetTextColor(g_hList, g_pal.txt);
    SetWindowTheme(g_hList, g_dark ? L"DarkMode_Explorer" : L"Explorer", NULL);
    SetWindowTheme(ListView_GetHeader(g_hList), g_dark ? L"DarkMode_ItemsView" : L"ItemsView", NULL);
    InvalidateRect(g_hList, NULL, TRUE);
}

/* "after the queue finishes" — one-shot, IDM style */
static void AfterQueueDone(HWND hwnd)
{
    int act = SettingsGetInt(L"AfterDone", 0);
    if (!act || EngineActiveCount() || EngineQueuedCount()) return;
    SettingsSetInt(L"AfterDone", 0);
    if (act == 1) DestroyWindow(hwnd);
    else if (act == 2) ShellExecuteW(NULL, L"open", L"rundll32.exe", L"powrprof.dll,SetSuspendState 0,1,0", NULL, SW_HIDE);
    else if (act == 3) {
        ShellExecuteW(NULL, L"open", L"shutdown.exe", L"/s /t 60 /c \"BoltGet: downloads finished\"", NULL, SW_HIDE);
        TrayBalloon(APP_NAMEW, L"Downloads finished - shutting down in 60 s (run 'shutdown /a' to cancel).", NIIF_WARNING);
    }
}

/* scheduler: start everything queued/paused at HH:MM once a day */
static void SchedulerTick(HWND hwnd)
{
    static int lastDay = -1;
    wchar_t t[16];
    SYSTEMTIME st;
    int hh, mm;
    SettingsGetStr(L"SchedStart", t, 16, L"");
    if (swscanf(t, L"%d:%d", &hh, &mm) != 2) return;
    GetLocalTime(&st);
    if (st.wHour == hh && st.wMinute == mm && st.wDay != lastDay) {
        lastDay = st.wDay;
        PostMessageW(hwnd, WM_COMMAND, MAKEWPARAM(IDC_STARTALL, 0), 0);
        TrayBalloon(APP_NAMEW, L"Scheduled start - queue running.", NIIF_INFO);
    }
}

/* Add URL batch pattern: http://x/img[01-20].jpg -> 20 downloads */
static int AddBatch(const wchar_t *url, const wchar_t *dir, int startNow)
{
    const wchar_t *lb = wcschr(url, L'['), *rb, *dash;
    wchar_t pre[2048], post[2048], one[2048];
    int a, b, width, i, n = 0;
    if (!lb || !(rb = wcschr(lb, L']')) || !(dash = wcschr(lb, L'-')) || dash > rb) return 0;
    if (swscanf(lb + 1, L"%d-%d", &a, &b) != 2 || b < a || b - a > 999) return 0;
    width = (int)(dash - lb - 1);
    lstrcpynW(pre, url, (int)(lb - url) + 1);
    lstrcpynW(post, rb + 1, 2048);
    for (i = a; i <= b; i++) {
        _snwprintf(one, 2048, L"%s%0*d%s", pre, width, i, post);
        EngineAdd(one, dir, L"", startNow);
        n++;
    }
    return n;
}

/* progress bar inside the Progress sub-item (column 2) */
static void PaintListRow(NMLVCUSTOMDRAW *ncd)
{
    HWND lv = ncd->nmcd.hdr.hwndFrom;
    int item = (int)ncd->nmcd.dwItemSpec;
    Job *j = ViewAt(item);
    RECT rc;
    HGDIOBJ oldFont = GetCurrentObject(ncd->nmcd.hdc, OBJ_FONT);
    ListView_GetSubItemRect(lv, item, 2, LVIR_BOUNDS, &rc);
    FillSolid(ncd->nmcd.hdc, rc, ListView_GetItemState(lv, item, LVIS_SELECTED) ? Shade(g_pal.cyan, g_dark ? 0.16 : 0.82) : g_pal.card);
    if (j && j->state != ST_DONE && EngineJobPermille(j) >= 0) {
        int pct = EngineJobPermille(j) / 10;
        RECT bar = { rc.left + 2, rc.top + 5, rc.right - 2, rc.bottom - 5 };
        int w = (bar.right - bar.left - 4) * pct / 100;
        FillRound(ncd->nmcd.hdc, bar, 6, g_pal.fieldBg, g_pal.border);
        if (w > 0) {
            RECT f = { bar.left + 2, bar.top + 2, bar.left + 2 + w, bar.bottom - 2 };
            HRGN rg = CreateRoundRectRgn(f.left, f.top, f.right, f.bottom, 8, 8);
            SelectClipRgn(ncd->nmcd.hdc, rg);
            FillHGrad(ncd->nmcd.hdc, f, g_pal.cyan, g_pal.mag, 24);
            SelectClipRgn(ncd->nmcd.hdc, NULL);
            DeleteObject(rg);
        }
        {
            wchar_t t[16];
            _snwprintf(t, 16, L"%d%%", pct);
            SetBkMode(ncd->nmcd.hdc, TRANSPARENT);
            SelectObject(ncd->nmcd.hdc, g_hLbl);
            SetTextColor(ncd->nmcd.hdc, pct > 0 ? g_pal.txt : g_pal.txtMute);
            DrawTextW(ncd->nmcd.hdc, t, -1, &bar, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    } else if (j && j->state == ST_DONE) {
        RECT bar = { rc.left + 2, rc.top + 5, rc.right - 2, rc.bottom - 5 };
        HRGN rg = CreateRoundRectRgn(bar.left, bar.top, bar.right, bar.bottom, 8, 8);
        SelectClipRgn(ncd->nmcd.hdc, rg);
        FillHGrad(ncd->nmcd.hdc, bar, g_pal.cyan, g_pal.mag, 24);
        SelectClipRgn(ncd->nmcd.hdc, NULL);
        DeleteObject(rg);
        SetBkMode(ncd->nmcd.hdc, TRANSPARENT);
        SelectObject(ncd->nmcd.hdc, g_hLbl);
        SetTextColor(ncd->nmcd.hdc, g_pal.primTxt);
        DrawTextW(ncd->nmcd.hdc, L"100%", -1, &bar, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    } else {
        SetBkMode(ncd->nmcd.hdc, TRANSPARENT);
        SelectObject(ncd->nmcd.hdc, g_hLbl);
        SetTextColor(ncd->nmcd.hdc, g_pal.txtMute);
        DrawTextW(ncd->nmcd.hdc, L"--", -1, &rc,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    SelectObject(ncd->nmcd.hdc, oldFont);
}

static void AddColumns(HWND lv)
{
    LVCOLUMNW defs[] = {
        { LVCF_TEXT | LVCF_WIDTH, 0, 300, (LPWSTR)L"File name", 0, 0, 0, 0 },
        { LVCF_TEXT | LVCF_WIDTH, 0, 86,  (LPWSTR)L"Size", 0, 0, 0, 0 },
        { LVCF_TEXT | LVCF_WIDTH, 0, 150, (LPWSTR)L"Progress", 0, 0, 0, 0 },
        { LVCF_TEXT | LVCF_WIDTH, 0, 104, (LPWSTR)L"Speed", 0, 0, 0, 0 },
        { LVCF_TEXT | LVCF_WIDTH, 0, 84,  (LPWSTR)L"Time left", 0, 0, 0, 0 },
        { LVCF_TEXT | LVCF_WIDTH, 0, 150, (LPWSTR)L"Status", 0, 0, 0, 0 }
    };
    int i;
    for (i = 0; i < 6; i++) {
        defs[i].mask |= LVCF_FMT;
        defs[i].iSubItem = i;
        SendMessageW(lv, LVM_INSERTCOLUMNW, (WPARAM)i, (LPARAM)&defs[i]);
    }
}

/* ------------------------------------------------------------------ */
/* main wndproc                                                        */
/* ------------------------------------------------------------------ */
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        HINSTANCE h = ((LPCREATESTRUCTW)lp)->hInstance;

        /* geometry is computed in Layout() on every WM_SIZE */

        g_hFont    = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        g_hFontBtn = CreateFontW(-15, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        g_hMono    = CreateFontW(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 FIXED_PITCH | FF_MODERN, L"Consolas");
        g_hH1      = CreateFontW(-15, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 FIXED_PITCH | FF_MODERN, L"Consolas");
        g_hSub     = CreateFontW(-10, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 FIXED_PITCH | FF_MODERN, L"Consolas");
        g_hLbl     = CreateFontW(-9, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 FIXED_PITCH | FF_MODERN, L"Consolas");
        g_hChip    = CreateFontW(-10, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 FIXED_PITCH | FF_MODERN, L"Consolas");
        g_hFoot    = CreateFontW(-9, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 FIXED_PITCH | FF_MODERN, L"Consolas");

        /* toolbar (custom class — self-painting) */
        g_hAdd      = CreateWindowW(BTN_CLASSW, L"Add URL",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                        24, 158, 150, 40, hwnd, (HMENU)IDC_ADD, h, (LPVOID)(INT_PTR)BSTYLE_PRIMARY);
        g_hStart    = CreateWindowW(BTN_CLASSW, L"Start",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                        182, 158, 92, 40, hwnd, (HMENU)IDC_START, h, (LPVOID)(INT_PTR)BSTYLE_GHOST);
        g_hStartAll = CreateWindowW(BTN_CLASSW, L"Resume all",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                        282, 158, 92, 40, hwnd, (HMENU)IDC_STARTALL, h, (LPVOID)(INT_PTR)BSTYLE_GHOST);
        g_hStop     = CreateWindowW(BTN_CLASSW, L"Stop",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                        382, 158, 82, 40, hwnd, (HMENU)IDC_STOP, h, (LPVOID)(INT_PTR)BSTYLE_GHOST);
        g_hStopAll  = CreateWindowW(BTN_CLASSW, L"Stop all",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                        472, 158, 92, 40, hwnd, (HMENU)IDC_STOPALL, h, (LPVOID)(INT_PTR)BSTYLE_GHOST);
        g_hDel      = CreateWindowW(BTN_CLASSW, L"Delete",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                        572, 158, 92, 40, hwnd, (HMENU)IDC_DEL, h, (LPVOID)(INT_PTR)BSTYLE_GHOST);
        g_hOpt      = CreateWindowW(BTN_CLASSW, L"Options",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                        672, 158, 92, 40, hwnd, (HMENU)IDC_OPT, h, (LPVOID)(INT_PTR)BSTYLE_GHOST);
        g_hTheme    = CreateWindowW(BTN_CLASSW, g_dark ? L"Light mode" : L"Dark mode",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                        638, 14, 118, 30, hwnd, (HMENU)IDC_THEME, h, (LPVOID)(INT_PTR)BSTYLE_TOGGLE);
        {
            HWND btns[8]; int i;
            btns[0] = g_hAdd; btns[1] = g_hStart; btns[2] = g_hStartAll; btns[3] = g_hStop;
            btns[4] = g_hStopAll; btns[5] = g_hDel; btns[6] = g_hOpt; btns[7] = g_hTheme;
            for (i = 0; i < 8; i++) SendMessageW(btns[i], WM_SETFONT, (WPARAM)g_hFontBtn, TRUE);
        }

        /* download list (virtual) */
        g_hList = CreateWindowW(WC_LISTVIEWW, L"",
                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_OWNERDATA |
                    LVS_SHOWSELALWAYS | WS_CLIPCHILDREN,
                    36, 224, 708, 312, hwnd, (HMENU)IDC_LIST, h, NULL);
        ListView_SetExtendedListViewStyle(g_hList,
            LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        AddColumns(g_hList);
        SendMessageW(g_hList, WM_SETFONT, (WPARAM)g_hFont, TRUE);

        EngineDefaultDir(g_defDir, MAX_PATH);
        SettingsGetStr(L"ClipExts", g_clipExts, 512,
            L"zip rar 7z exe msi msix iso img apk mp4 mkv avi mov mp3 flac wav ogg pdf epub "
            L"doc docx xls xlsx ppt pptx dmg pkg deb rpm tar gz tgz bz2 xz");

        Tips_Add(hwnd, IDC_ADD,      L"Add a new download by pasting a link.");
        Tips_Add(hwnd, IDC_START,    L"Start or resume the selected download.");
        Tips_Add(hwnd, IDC_STARTALL, L"Start or resume every download in the list.");
        Tips_Add(hwnd, IDC_STOP,     L"Pause the selected download. Partial data is kept so it can continue.");
        Tips_Add(hwnd, IDC_STOPALL,  L"Pause every running download. Partial data is kept.");
        Tips_Add(hwnd, IDC_DEL,      L"Remove the selected download from the list. Finished files stay on disk.");
        Tips_Add(hwnd, IDC_OPT,      L"Change speed, folders and browser-extension settings.");
        Tips_Add(hwnd, IDC_THEME,    L"Switch between the light and dark look.");
        Tips_Add(hwnd, IDC_LIST,     L"Your downloads. Right-click one for more actions.");
        SetTimer(hwnd, 1, 500, NULL);   /* engine tick: speeds + queue + status */
        StyleList();
        Layout(hwnd);

        TrayAdd();
        AddClipboardFormatListener(hwnd);
        return 0;
    }
    case WM_TIMER:
        if (wp == 1) {
            EngineTick();
            RefreshList(1);
            if (!IsIconic(hwnd)) {
                InvalidateRect(hwnd, &g_rcChip, FALSE);
                InvalidateRect(hwnd, &g_rcStatus, FALSE);
                InvalidateRect(hwnd, &g_rcDetail, FALSE);
                InvalidateRect(hwnd, &g_rcSide, FALSE);
            }
            SchedulerTick(hwnd);
        }
        return 0;
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) Layout(hwnd);
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mi = (MINMAXINFO *)lp;
        RECT r = { 0, 0, MIN_W, MIN_H };
        AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
        mi->ptMinTrackSize.x = r.right - r.left;
        mi->ptMinTrackSize.y = r.bottom - r.top;
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
        if (PtInRect(&g_rcSide, pt)) {
            int c = SideHit(pt.y);
            if (c >= 0 && c != g_cat) {
                g_cat = c;
                ListView_SetItemState(g_hList, -1, 0, LVIS_SELECTED);
                RefreshList(1);
                InvalidateRect(hwnd, NULL, FALSE);
            }
        }
        return 0;
    }
    case WM_APP_HELPER: {
        wchar_t *m = (wchar_t *)lp;
        TrayBalloon(APP_NAMEW, m ? m : L"", wp ? NIIF_ERROR : NIIF_INFO);
        if (g_hOptDlg) {
            lstrcpynW(g_optMsg, m ? m : L"", 400);
            if (g_oHelp) SetWindowTextW(g_oHelp, ToolHelperAvailable() ? L"Video helper: installed - update" : L"Install video helper");
            if (g_oHelp) EnableWindow(g_oHelp, TRUE);
            InvalidateRect(g_hOptDlg, NULL, FALSE);
        }
        if (m) HeapFree(GetProcessHeap(), 0, m);
        return 0;
    }
    case WM_APP_BRIDGE: {
        BridgeAdd *ba = (BridgeAdd *)lp;
        if (ba) {
            wchar_t dir[MAX_PATH], nm[160];
            EngineDefaultDir(dir, MAX_PATH);
            nm[0] = 0;
            if (ba->name[0]) {
                lstrcpynW(nm, ba->name, 160);
                SanitizeFilenameW(nm, 160);
            }
            EngineAddKind(ba->url, dir, nm, ba->referrer, ba->cookie,
                          ba->size, ba->page ? JOB_TOOL : -1, TRUE);
            EngineTick();
            RefreshList(1);
            InvalidateRect(hwnd, &g_rcChip, FALSE);
            InvalidateRect(hwnd, &g_rcStatus, FALSE);
            HeapFree(GetProcessHeap(), 0, ba);
        }
        return 0;
    }
    case WM_APP_JOB: {
        Job *j = EngineById((int)wp);
        EnginePersist();
        RefreshList(1);
        InvalidateRect(hwnd, &g_rcChip, FALSE);
        InvalidateRect(hwnd, &g_rcStatus, FALSE);
        if (j && lp == 1) {
            if (j->state == ST_DONE) {
                wchar_t msg2[300];
                _snwprintf(msg2, 300, L"Download complete: %s", JobDisplayName(j));
                TrayBalloon(APP_NAMEW, msg2, NIIF_INFO);
                AfterQueueDone(hwnd);
            } else if (j->state == ST_ERROR) {
                wchar_t msg2[300];
                _snwprintf(msg2, 300, L"%s — %s", JobDisplayName(j),
                           j->err[0] ? j->err : L"failed");
                TrayBalloon(APP_NAMEW, msg2, NIIF_ERROR);
            }
        }
        return 0;
    }
    case WM_APP_TRAY:
        if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU) {
            POINT pt;
            HMENU menu = CreatePopupMenu();
            GetCursorPos(&pt);
            AppendMenuW(menu, MF_STRING, MNU_SHOW, L"Show BoltGet");
            AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(menu, MF_STRING, MNU_STARTALL, L"Resume all");
            AppendMenuW(menu, MF_STRING, MNU_STOPALL, L"Stop all");
            AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(menu, MF_STRING, MNU_EXIT, L"Exit");
            SetForegroundWindow(hwnd);
            TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
            DestroyMenu(menu);
        } else if (lp == WM_LBUTTONDBLCLK || lp == WM_LBUTTONUP) {
            ShowMain();
        }
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_THEME:  ToggleTheme(hwnd); return 0;
        case IDC_ADD:    OpenAddDlg(NULL);  return 0;
        case IDC_START: {
            Job *j = SelJob();
            if (j) EngineResume(j->id);
            return 0;
        }
        case IDC_STARTALL: {
            Job *j;
            for (j = EngineFirst(); j; j = j->next)
                if (j->state == ST_PAUSED || j->state == ST_ERROR || j->state == ST_QUEUED)
                    EngineResume(j->id);
            return 0;
        }
        case IDC_STOP: {
            Job *j = SelJob();
            if (j) EngineStop(j->id);
            return 0;
        }
        case IDC_STOPALL: {
            Job *j;
            for (j = EngineFirst(); j; j = j->next)
                if (j->state == ST_DOWNLOADING || j->state == ST_CONNECTING)
                    EngineStop(j->id);
            return 0;
        }
        case IDC_DEL: {
            Job *j = SelJob();
            if (j) {
                int r = MessageBoxW(hwnd,
                    L"Delete the downloaded file too?\n\nYes = delete file + list entry\nNo = remove from list only\nCancel = abort",
                    APP_TITLEW, MB_YESNOCANCEL | MB_ICONQUESTION);
                if (r != IDCANCEL) {
                    int id = j->id;
                    EngineRemove(id, r == IDYES);
                    RefreshList(1);
                    InvalidateRect(hwnd, &g_rcStatus, FALSE);
                }
            }
            return 0;
        }
        case IDC_OPT:    OpenOptsDlg(); return 0;
        case MNU_SHOW:     ShowMain(); return 0;
        case MNU_STARTALL: PostMessageW(hwnd, WM_COMMAND, MAKEWPARAM(IDC_STARTALL, 0), 0); return 0;
        case MNU_STOPALL:  PostMessageW(hwnd, WM_COMMAND, MAKEWPARAM(IDC_STOPALL, 0), 0); return 0;
        case MNU_EXIT:     DestroyWindow(hwnd); return 0;
        case MNU_OPENFILE:  OpenJobFile(SelJob(), 0); return 0;
        case MNU_OPENFOLD:  OpenJobFile(SelJob(), 1); return 0;
        case MNU_PAUSE:
        case MNU_STOP: {
            Job *j = SelJob();
            if (j) EngineStop(j->id);
            return 0;
        }
        case MNU_RESUME:
        case MNU_RETRY: {
            Job *j = SelJob();
            if (j) EngineResume(j->id);
            return 0;
        }
        case MNU_DELETE: PostMessageW(hwnd, WM_COMMAND, MAKEWPARAM(IDC_DEL, 0), 0); return 0;
        case MNU_COPYURL: CopyJobUrl(SelJob()); return 0;
        }
        break;
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->idFrom != IDC_LIST) break;
        if (nm->code == LVN_GETDISPINFOW) {
            NMLVDISPINFOW *di = (NMLVDISPINFOW *)lp;
            Job *j = ViewAt((int)di->item.iItem);
            if (j && (di->item.mask & LVIF_TEXT)) {
                wchar_t tmp[128];
                tmp[0] = 0;
                switch (di->item.iSubItem) {
                case 0: lstrcpynW(tmp, JobDisplayName(j), 128); break;
                case 1:
                    if (j->total) FormatSizeBytes(j->total, tmp, 128);
                    else lstrcpynW(tmp, L"--", 128);
                    break;
                case 2: lstrcpynW(tmp, L"", 128); break;   /* custom-drawn */
                case 3:
                    if (j->state == ST_DOWNLOADING && j->speed > 1) FormatSpeedBits(j->speed, tmp, 128);
                    else lstrcpynW(tmp, L"--", 128);
                    break;
                case 4:
                    if (j->state == ST_DOWNLOADING && j->total && j->speed > 8)
                        FormatEta((double)((unsigned __int64)j->got >= j->total ? 0 :
                                 (double)(j->total - (unsigned __int64)j->got)) / j->speed, tmp, 128);
                    else lstrcpynW(tmp, L"--", 128);
                    break;
                case 5: {
                    const wchar_t *st = JobStatusText(j);
                    if (j->state == ST_ERROR && j->err[0])
                        _snwprintf(tmp, 128, L"Error — %s", j->err);
                    else lstrcpynW(tmp, st, 128);
                    break;
                }
                }
                lstrcpynW(di->item.pszText, tmp, di->item.cchTextMax);
            }
            return 0;
        }
        if (nm->code == NM_CUSTOMDRAW) {
            NMLVCUSTOMDRAW *ncd = (NMLVCUSTOMDRAW *)lp;
            if (ncd->nmcd.dwDrawStage == CDDS_PREPAINT)
                return CDRF_NOTIFYITEMDRAW;
            if (ncd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                ncd->clrText = g_pal.txt;
                ncd->clrTextBk = g_pal.card;
                if (ncd->nmcd.uItemState & CDIS_SELECTED)
                    ncd->clrTextBk = Shade(g_pal.cyan, g_dark ? 0.16 : 0.82);
                ncd->nmcd.uItemState &= ~(CDIS_SELECTED | CDIS_FOCUS);
                return CDRF_NOTIFYSUBITEMDRAW;
            }
            if ((ncd->nmcd.dwDrawStage & CDDS_ITEMPREPAINT) &&
                (ncd->nmcd.dwDrawStage & CDDS_SUBITEM)) {
                if (ncd->iSubItem == 2) {
                    PaintListRow(ncd);
                    return CDRF_SKIPDEFAULT;
                }
                ncd->clrText = g_pal.txt;
                ncd->clrTextBk = g_pal.card;
                if (ListView_GetItemState(g_hList, (int)ncd->nmcd.dwItemSpec, LVIS_SELECTED))
                    ncd->clrTextBk = Shade(g_pal.cyan, g_dark ? 0.16 : 0.82);
                ncd->nmcd.uItemState &= ~(CDIS_SELECTED | CDIS_FOCUS);
                return CDRF_DODEFAULT;
            }
            return CDRF_DODEFAULT;
        }
        if (nm->code == NM_RCLICK) {
            Job *j = SelJob();
            if (j) {
                POINT pt;
                HMENU menu = CreatePopupMenu();
                GetCursorPos(&pt);
                AppendMenuW(menu, MF_STRING, MNU_OPENFILE, L"Open file");
                AppendMenuW(menu, MF_STRING, MNU_OPENFOLD, L"Open folder");
                AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
                AppendMenuW(menu, MF_STRING, MNU_RESUME, L"Resume");
                AppendMenuW(menu, MF_STRING, MNU_PAUSE, L"Pause");
                AppendMenuW(menu, MF_STRING, MNU_RETRY, L"Restart download");
                AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
                AppendMenuW(menu, MF_STRING, MNU_COPYURL, L"Copy URL");
                AppendMenuW(menu, MF_STRING, MNU_DELETE, L"Delete...");
                TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
                DestroyMenu(menu);
            }
            return 0;
        }
        if (nm->code == LVN_ITEMCHANGED) {
            InvalidateRect(hwnd, &g_rcDetail, FALSE);
            return 0;
        }
        if (nm->code == NM_DBLCLK) {
            OpenJobFile(SelJob(), 0);
            return 0;
        }
        break;
    }
    case WM_CLIPBOARDUPDATE:
        OnClipboardUpdate();
        return 0;
    case WM_COPYDATA: {
        COPYDATASTRUCT *cds = (COPYDATASTRUCT *)lp;
        if (cds && cds->dwData == 1 && cds->lpData) {
            wchar_t u[2048], out[2048];
            lstrcpynW(u, (const wchar_t *)cds->lpData, 2048);
            if (ParseProtoUrl(u, out, 2048)) {
                ShowMain();
                OpenAddDlg(out);
            }
        }
        return TRUE;
    }
    case WM_PAINT:
        OnPaint(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_CLOSE:
        ShowWindow(hwnd, SW_HIDE);   /* keep downloading in the tray */
        return 0;
    case WM_DESTROY: {
        Job *j;
        RemoveClipboardFormatListener(hwnd);
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        KillTimer(hwnd, 1);
        BridgeStop();
        EngineShutdown();
        for (j = EngineFirst(); j; j = j->next) {
            if (j->hThread) { WaitForSingleObject(j->hThread, 100); }
        }
        if (g_hFont)    DeleteObject(g_hFont);
        if (g_hFontBtn) DeleteObject(g_hFontBtn);
        if (g_hMono)    DeleteObject(g_hMono);
        if (g_hH1)      DeleteObject(g_hH1);
        if (g_hSub)     DeleteObject(g_hSub);
        if (g_hLbl)     DeleteObject(g_hLbl);
        if (g_hChip)    DeleteObject(g_hChip);
        if (g_hFoot)    DeleteObject(g_hFoot);
        if (g_brBg)     DeleteObject(g_brBg);
        if (g_brField)  DeleteObject(g_brField);
        if (g_imgLogo)   { p_GdipDisposeImage(g_imgLogo);   g_imgLogo = NULL; }
        if (g_imgSpiral) { p_GdipDisposeImage(g_imgSpiral); g_imgSpiral = NULL; }
        if (g_imgOrb)    { p_GdipDisposeImage(g_imgOrb);    g_imgOrb = NULL; }
        if (g_attrDark) { p_GdipDisposeImageAttributes(g_attrDark); g_attrDark = NULL; }
        if (g_attrLite) { p_GdipDisposeImageAttributes(g_attrLite); g_attrLite = NULL; }
        {
            int i;
            for (i = 0; i < 3; i++) {
                if (g_streams[i]) { g_streams[i]->lpVtbl->Release(g_streams[i]); g_streams[i] = NULL; }
            }
        }
        PostQuitMessage(0);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ------------------------------------------------------------------ */
/* entry                                                               */
/* ------------------------------------------------------------------ */
static wchar_t *g_pendingProto = NULL;   /* heap — freed after use */

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR cmdLine, int nShow)
{
    WNDCLASSW wc, bc, ac, oc;
    MSG msg;
    RECT wr;
    GpStartupInput gsin;
    LPWSTR *arg;
    int na = 0;
    HANDLE mtx;

    (void)hPrev; (void)cmdLine;
    g_hInst = hInst;

    arg = CommandLineToArgvW(GetCommandLineW(), &na);
    if (arg && na > 1 && arg[1] && (_wcsnicmp(arg[1], PROTO_W, 10) == 0 || _wcsnicmp(arg[1], PROTO_OLD_W, 12) == 0)) {
        g_pendingProto = (wchar_t *)HeapAlloc(GetProcessHeap(), 0,
                        (wcslen(arg[1]) + 1) * sizeof(WCHAR));
        if (g_pendingProto) lstrcpyW(g_pendingProto, arg[1]);
    }
    if (arg) LocalFree(arg);

    /* single instance: forward a boltget:// link to the running copy */
    mtx = CreateMutexW(NULL, TRUE, L"3SVerse_BoltGet_SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (g_pendingProto) {
            HWND o = FindWindowW(APP_CLASSW, NULL);
            if (o) {
                COPYDATASTRUCT cds;
                cds.dwData = 1;
                cds.cbData = (DWORD)((lstrlenW(g_pendingProto) + 1) * sizeof(WCHAR));
                cds.lpData = (PVOID)g_pendingProto;
                SendMessageW(o, WM_COPYDATA, (WPARAM)0, (LPARAM)&cds);
                ShowWindow(o, SW_RESTORE);
                SetForegroundWindow(o);
            }
        }
        if (g_pendingProto) HeapFree(GetProcessHeap(), 0, g_pendingProto);
        CloseHandle(mtx);
        return 0;
    }

    {
        INITCOMMONCONTROLSEX icc;
        icc.dwSize = sizeof(icc);
        icc.dwICC = ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES;
        InitCommonControlsEx(&icc);
    }
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    ZeroMemory(&gsin, sizeof(gsin));
    gsin.GdiplusVersion = 1;
    if (LoadGdiPlus() && p_GdiplusStartup(&g_gdipToken, &gsin, NULL) == 0) {
        g_imgLogo   = ImageFromResource(RES_LOGO,   &g_streams[0]);
        g_imgSpiral = ImageFromResource(RES_SPIRAL, &g_streams[1]);
        g_imgOrb    = ImageFromResource(RES_ORB,    &g_streams[2]);
        g_attrDark  = MakeAlphaAttr(0.90);
        g_attrLite  = MakeAlphaAttr(0.25);
    }

    MigrateLegacyData();
    LoadTheme();
    ApplyPalette();
    RebuildBrushes();

    ZeroMemory(&bc, sizeof(bc));
    bc.lpfnWndProc = BtnProc;
    bc.hInstance = hInst;
    bc.hCursor = LoadCursor(NULL, IDC_HAND);
    bc.hbrBackground = NULL;
    bc.lpszClassName = BTN_CLASSW;
    RegisterClassW(&bc);

    ZeroMemory(&ac, sizeof(ac));
    ac.lpfnWndProc = AddDlgProc;
    ac.hInstance = hInst;
    ac.hCursor = LoadCursor(NULL, IDC_ARROW);
    ac.hbrBackground = NULL;
    ac.lpszClassName = ADD_CLASSW;
    RegisterClassW(&ac);

    ZeroMemory(&oc, sizeof(oc));
    oc.lpfnWndProc = OptDlgProc;
    oc.hInstance = hInst;
    oc.hCursor = LoadCursor(NULL, IDC_ARROW);
    oc.hbrBackground = NULL;
    oc.lpszClassName = OPT_CLASSW;
    RegisterClassW(&oc);

    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    g_hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    wc.hIcon = g_hIcon ? g_hIcon : LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    wc.hbrBackground = NULL;
    wc.lpszClassName = APP_CLASSW;
    RegisterClassW(&wc);

    wr.left = 0; wr.top = 0; wr.right = CLIENT_W; wr.bottom = CLIENT_H;
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);

    g_hMain = CreateWindowW(APP_CLASSW, APP_TITLEW,
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT,
        wr.right - wr.left, wr.bottom - wr.top, NULL, NULL, hInst, NULL);
    if (!g_hMain) return 1;

    EngineInit(g_hMain);
    BridgeStart(g_hMain);
    ApplyDwm(g_hMain);
    ShowWindow(g_hMain, nShow);
    UpdateWindow(g_hMain);

    if (g_pendingProto) {
        wchar_t out[2048];
        {
            wchar_t *keep = g_pendingProto;
            g_pendingProto = NULL;
            if (ParseProtoUrl(keep, out, 2048)) OpenAddDlg(out);
            HeapFree(GetProcessHeap(), 0, keep);
        }
    }

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (IsDialogMessageW(g_hMain, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_gdipToken && p_GdiplusShutdown) p_GdiplusShutdown(g_gdipToken);
    CoUninitialize();
    if (mtx) CloseHandle(mtx);
    return (int)msg.wParam;
}



