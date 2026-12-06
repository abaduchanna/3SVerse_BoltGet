/* BoltGet Downloader — browser.c — put the BoltGet extension into the
 * browsers installed on this PC, from inside the app.
 * MIT License — (c) 2026 Abad Umair Channa / 3S Verse
 *
 * Two routes, same extension ID (pinned by the manifest "key"):
 *  1. Policy install (HKCU ExtensionInstallForcelist) — silent, but Chrome and
 *     Edge only honour off-store force-installs on managed (domain/MDM) PCs.
 *  2. Manual "Load unpacked" — the extension folder shipped next to the exe,
 *     the browser's extensions page opened, the folder path on the clipboard.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include "util.h"
#include "browser.h"

#define EXT_ID         L"kdgcblhighhdbplaechmiglmlbaflkil"
#define EXT_UPDATE_URL L"https://abaduchanna.github.io/3SVerse_BoltGet/update.xml"
#define EXT_SOURCES    L"https://abaduchanna.github.io/3SVerse_BoltGet/*"

typedef struct {
    const wchar_t *name;       /* shown to the user                      */
    const wchar_t *policy;     /* HKCU\Software\Policies\<policy>        */
    const wchar_t *exe;        /* App Paths key name                     */
    const wchar_t *localPath;  /* fallback under %LOCALAPPDATA% / %PROGRAMFILES% */
    const wchar_t *extPage;    /* its extensions page                    */
} BROWSER;

static const BROWSER g_browsers[] = {
    { L"Google Chrome",  L"Google\\Chrome",            L"chrome.exe",  L"Google\\Chrome\\Application\\chrome.exe",              L"chrome://extensions/" },
    { L"Microsoft Edge", L"Microsoft\\Edge",           L"msedge.exe",  L"Microsoft\\Edge\\Application\\msedge.exe",             L"edge://extensions/" },
    { L"Brave",          L"BraveSoftware\\Brave",      L"brave.exe",   L"BraveSoftware\\Brave-Browser\\Application\\brave.exe", L"brave://extensions/" },
    { L"Vivaldi",        L"Vivaldi",                   L"vivaldi.exe", L"Vivaldi\\Application\\vivaldi.exe",                    L"vivaldi://extensions/" },
    { L"Opera",          L"Opera Software\\Opera",     L"opera.exe",   L"Programs\\Opera\\opera.exe",                           L"opera://extensions/" },
    { L"Yandex",         L"Yandex\\YandexBrowser",     L"browser.exe", L"Yandex\\YandexBrowser\\Application\\browser.exe",      L"browser://extensions/" },
    { L"Chromium",       L"Chromium",                  L"chromium.exe",L"Chromium\\Application\\chrome.exe",                    L"chrome://extensions/" },
};
#define NBROWSERS ((int)(sizeof(g_browsers) / sizeof(g_browsers[0])))

static BOOL AppPath(HKEY root, const wchar_t *exe, wchar_t *out)
{
    wchar_t key[160];
    DWORD cb = MAX_PATH * sizeof(wchar_t), type = 0;
    HKEY k;
    BOOL ok = FALSE;
    _snwprintf(key, 160, L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\%s", exe);
    if (RegOpenKeyExW(root, key, 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS) return FALSE;
    if (RegQueryValueExW(k, NULL, NULL, &type, (BYTE *)out, &cb) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ)) {
        size_t n = wcslen(out);
        if (n && out[0] == L'"') { memmove(out, out + 1, n * sizeof(wchar_t)); n--; }
        if (n && out[n - 1] == L'"') out[n - 1] = 0;
        ok = GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES;
    }
    RegCloseKey(k);
    return ok;
}

/* Full path of the browser's exe, or FALSE when it is not installed. */
static BOOL BrowserExe(const BROWSER *b, wchar_t *out)
{
    static const wchar_t *bases[] = { L"LOCALAPPDATA", L"ProgramFiles", L"ProgramFiles(x86)" };
    int i;
    if (AppPath(HKEY_CURRENT_USER, b->exe, out) || AppPath(HKEY_LOCAL_MACHINE, b->exe, out))
        return TRUE;
    for (i = 0; i < 3; i++) {
        wchar_t base[MAX_PATH];
        if (!GetEnvironmentVariableW(bases[i], base, MAX_PATH)) continue;
        _snwprintf(out, MAX_PATH, L"%s\\%s", base, b->localPath);
        if (GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES) return TRUE;
    }
    return FALSE;
}

int BrowserDetect(wchar_t *names, int cap)
{
    int i, n = 0;
    wchar_t exe[MAX_PATH];
    if (names && cap) names[0] = 0;
    for (i = 0; i < NBROWSERS; i++) {
        if (!BrowserExe(&g_browsers[i], exe)) continue;
        if (names) {
            if (n) wcsncat(names, L", ", cap - wcslen(names) - 1);
            wcsncat(names, g_browsers[i].name, cap - wcslen(names) - 1);
        }
        n++;
    }
    return n;
}

static BOOL SetPolicy(const wchar_t *policy, const wchar_t *sub, const wchar_t *val)
{
    wchar_t key[200];
    HKEY k;
    BOOL ok;
    _snwprintf(key, 200, L"Software\\Policies\\%s\\%s", policy, sub);
    if (RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL)
        != ERROR_SUCCESS) return FALSE;
    ok = RegSetValueExW(k, L"1", 0, REG_SZ, (const BYTE *)val,
                        (DWORD)((wcslen(val) + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    RegCloseKey(k);
    return ok;
}

int BrowserInstallPolicies(wchar_t *report, int cap)
{
    int i, n = 0;
    wchar_t exe[MAX_PATH], force[300];
    _snwprintf(force, 300, L"%s;%s", EXT_ID, EXT_UPDATE_URL);
    report[0] = 0;
    for (i = 0; i < NBROWSERS; i++) {
        const BROWSER *b = &g_browsers[i];
        if (!BrowserExe(b, exe)) continue;
        if (SetPolicy(b->policy, L"ExtensionInstallForcelist", force) &&
            SetPolicy(b->policy, L"ExtensionInstallSources", EXT_SOURCES)) {
            if (n) wcsncat(report, L", ", cap - wcslen(report) - 1);
            wcsncat(report, b->name, cap - wcslen(report) - 1);
            n++;
        }
    }
    return n;
}

static void DelPolicy(const wchar_t *policy, const wchar_t *sub)
{
    wchar_t key[200], v[400];
    DWORD cb = sizeof(v), type = 0;
    HKEY k;
    _snwprintf(key, 200, L"Software\\Policies\\%s\\%s", policy, sub);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &k) != ERROR_SUCCESS)
        return;
    /* only remove the value when it is ours */
    if (RegQueryValueExW(k, L"1", NULL, &type, (BYTE *)v, &cb) == ERROR_SUCCESS && type == REG_SZ &&
        (wcsstr(v, EXT_ID) || wcsstr(v, L"3SVerse_BoltGet") || wcsstr(v, L"3SVerse_GrabStorm")))
        RegDeleteValueW(k, L"1");
    RegCloseKey(k);
    RegDeleteKeyW(HKEY_CURRENT_USER, key);        /* fails harmlessly if not empty */
}

void BrowserRemovePolicies(void)
{
    int i;
    for (i = 0; i < NBROWSERS; i++) {
        DelPolicy(g_browsers[i].policy, L"ExtensionInstallForcelist");
        DelPolicy(g_browsers[i].policy, L"ExtensionInstallSources");
    }
}

BOOL BrowserExtensionDir(wchar_t *out)
{
    wchar_t *p;
    GetModuleFileNameW(NULL, out, MAX_PATH);
    p = wcsrchr(out, L'\\');
    if (!p) return FALSE;
    lstrcpyW(p + 1, L"extension");
    {
        wchar_t m[MAX_PATH + 32];
        _snwprintf(m, MAX_PATH + 32, L"%s\\manifest.json", out);
        if (GetFileAttributesW(m) != INVALID_FILE_ATTRIBUTES) return TRUE;
    }
    /* development layout: build\BoltGet.exe next to ..\extension */
    *p = 0;
    p = wcsrchr(out, L'\\');
    if (!p) return FALSE;
    lstrcpyW(p + 1, L"extension");
    {
        wchar_t m[MAX_PATH + 32];
        _snwprintf(m, MAX_PATH + 32, L"%s\\manifest.json", out);
        return GetFileAttributesW(m) != INVALID_FILE_ATTRIBUTES;
    }
}

static void ClipText(HWND owner, const wchar_t *t)
{
    size_t cb = (wcslen(t) + 1) * sizeof(wchar_t);
    HGLOBAL h;
    if (!OpenClipboard(owner)) return;
    h = GlobalAlloc(GMEM_MOVEABLE, cb);
    if (h) {
        void *p = GlobalLock(h);
        if (p) { memcpy(p, t, cb); GlobalUnlock(h); EmptyClipboard(); SetClipboardData(CF_UNICODETEXT, h); }
        else GlobalFree(h);
    }
    CloseClipboard();
}

int BrowserManualInstall(HWND owner, wchar_t *report, int cap)
{
    wchar_t dir[MAX_PATH], exe[MAX_PATH];
    int i, opened = 0;
    report[0] = 0;
    if (!BrowserExtensionDir(dir)) return -1;
    ClipText(owner, dir);
    for (i = 0; i < NBROWSERS; i++) {
        const BROWSER *b = &g_browsers[i];
        if (!BrowserExe(b, exe)) continue;
        /* a browser refuses to open its internal pages from the command line
           only when it is not the target exe, so launch that exe directly */
        if ((INT_PTR)ShellExecuteW(owner, L"open", exe, b->extPage, NULL, SW_SHOWNORMAL) > 32) {
            if (opened) wcsncat(report, L", ", cap - wcslen(report) - 1);
            wcsncat(report, b->name, cap - wcslen(report) - 1);
            opened++;
        }
    }
    return opened;
}

void BrowserExtensionPath(wchar_t *out)
{
    if (!BrowserExtensionDir(out)) out[0] = 0;
}
