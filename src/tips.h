/* 3SVerse accessible tooltips for Win32 controls. Developed by www.3SVerse.com
 *
 *   Tips_Add(hwndParent, controlId, L"Plain-language explanation");
 *
 * Two comctl32 tooltip windows share the same text:
 *   - hover : ordinary subclassed tool, shows after ~400 ms
 *   - focus : track tool, shown under the control when it gets keyboard focus
 *             (never hover-only); Esc or losing focus hides it.
 * No animation. Needs comctl32 v6 and -lcomctl32 (the app already links it).
 */
#ifndef SV_TIPS_H
#define SV_TIPS_H

#include <windows.h>
#include <commctrl.h>

static HWND g_tipHover, g_tipFocus;

static HWND Tips__Make(HWND owner, DWORD extra)
{
    HWND t = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL,
                             WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP | extra,
                             CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                             owner, NULL, GetModuleHandleW(NULL), NULL);
    if (t) {
        SendMessageW(t, TTM_SETMAXTIPWIDTH, 0, 300);
        SendMessageW(t, TTM_SETDELAYTIME, TTDT_INITIAL, 400);
        SendMessageW(t, TTM_SETDELAYTIME, TTDT_AUTOPOP, 9000);
    }
    return t;
}

static LRESULT CALLBACK Tips__FocusSub(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR ref)
{
    (void)id; (void)ref;
    if (g_tipFocus) {
        TOOLINFOW ti; ZeroMemory(&ti, sizeof(ti));
        ti.cbSize = sizeof(ti); ti.hwnd = GetParent(h); ti.uId = (UINT_PTR)h;
        if (m == WM_SETFOCUS) {
            RECT r; GetWindowRect(h, &r);
            SendMessageW(g_tipFocus, TTM_TRACKPOSITION, 0, MAKELPARAM(r.left + 8, r.bottom + 4));
            SendMessageW(g_tipFocus, TTM_TRACKACTIVATE, TRUE, (LPARAM)&ti);
        } else if (m == WM_KILLFOCUS || m == WM_NCDESTROY || (m == WM_KEYDOWN && w == VK_ESCAPE)) {
            SendMessageW(g_tipFocus, TTM_TRACKACTIVATE, FALSE, (LPARAM)&ti);
        }
    }
    if (m == WM_NCDESTROY) RemoveWindowSubclass(h, Tips__FocusSub, 1);
    return DefSubclassProc(h, m, w, l);
}

static void Tips_Add(HWND parent, int id, const wchar_t *text)
{
    HWND c = GetDlgItem(parent, id);
    TOOLINFOW ti;
    if (!c || !text) return;
    if (!g_tipHover) g_tipHover = Tips__Make(parent, 0);
    if (!g_tipFocus) g_tipFocus = Tips__Make(parent, 0);
    if (!g_tipHover || !g_tipFocus) return;

    ZeroMemory(&ti, sizeof(ti));
    ti.cbSize = sizeof(ti);
    ti.hwnd = parent; ti.uId = (UINT_PTR)c; ti.lpszText = (LPWSTR)text;
    ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS | TTF_TRANSPARENT;
    SendMessageW(g_tipHover, TTM_ADDTOOLW, 0, (LPARAM)&ti);

    ti.uFlags = TTF_IDISHWND | TTF_TRACK | TTF_ABSOLUTE;
    SendMessageW(g_tipFocus, TTM_ADDTOOLW, 0, (LPARAM)&ti);
    SetWindowSubclass(c, Tips__FocusSub, 1, 0);
}

#endif
