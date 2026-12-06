/* BoltGet Downloader — hls.c — HTTP Live Streaming (.m3u8) downloader
 *
 * Master playlist -> highest-bandwidth variant -> media playlist. Segments are
 * fetched by up to N parallel workers into <file>.parts\, decrypted when the
 * playlist uses AES-128 (BCrypt, CBC), then joined in order (fMP4 init segment
 * first). A segment that is already on disk is skipped, so pause / restart
 * resumes where it stopped. When ffmpeg.exe is on PATH the joined .ts is
 * remuxed losslessly to .mp4.
 *
 * Not supported (reported as an error, never silently corrupt): SAMPLE-AES and
 * other DRM, #EXT-X-BYTERANGE playlists.
 *
 * MIT — (c) 2026 Abad Umair Channa / 3S Verse
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine.h"
#include "util.h"

#define PLAYLIST_MAX (8u * 1024 * 1024)
#define SEGMENT_MAX  (512u * 1024 * 1024)
#define MAX_KEYS     64

typedef struct {
    wchar_t *url;
    int      key;          /* index into keys[], -1 = clear */
    BYTE     iv[16];
    int      hasIv;
} HSEG;

typedef struct {
    wchar_t uri[2048];
    BYTE    key[16];
    int     loaded;
} HKEYREC;

typedef struct {
    Job            *j;
    HSEG           *segs;
    int             n;
    unsigned __int64 mediaSeq;
    HKEYREC         keys[MAX_KEYS];
    int             nkeys;
    CRITICAL_SECTION keyCs;
    volatile LONG   next;
    volatile LONG   failed;
    wchar_t         partsDir[MAX_PATH + 16];
    wchar_t         mapUri[2048];   /* fMP4 init segment (#EXT-X-MAP) */
} HCTX;

static void SetErr(Job *j, const wchar_t *m) { if (!j->err[0]) lstrcpynW(j->err, m, 256); }

static void Combine(const wchar_t *base, const wchar_t *rel, wchar_t *out, DWORD cap)
{
    DWORD cch = cap;
    if (FAILED(UrlCombineW(base, rel, out, &cch, 0))) lstrcpynW(out, rel, (int)cap);
}

/* value of ATTR=... in an #EXT tag line (quoted or bare); FALSE if absent */
static BOOL Attr(const char *line, const char *name, char *out, int cap)
{
    size_t nl = strlen(name);
    const char *p = line;
    while ((p = strstr(p, name)) != NULL) {
        if ((p == line || p[-1] == ':' || p[-1] == ',') && p[nl] == '=') {
            const char *v = p + nl + 1, *e;
            if (*v == '"') { v++; e = strchr(v, '"'); }
            else { e = v; while (*e && *e != ',') e++; }
            if (!e) e = v + strlen(v);
            if (e - v >= cap) return FALSE;
            memcpy(out, v, (size_t)(e - v));
            out[e - v] = 0;
            return TRUE;
        }
        p += nl;
    }
    return FALSE;
}

static int HexNib(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static BOOL ParseIv(const char *s, BYTE iv[16])
{
    int i, len;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    len = (int)strlen(s);
    if (len > 32 || len == 0) return FALSE;
    ZeroMemory(iv, 16);
    for (i = 0; i < len; i++) {          /* right-aligned big-endian */
        int nib = HexNib(s[len - 1 - i]);
        if (nib < 0) return FALSE;
        iv[15 - i / 2] |= (BYTE)(i % 2 ? nib << 4 : nib);
    }
    return TRUE;
}

/* split a NUL-terminated buffer into lines in place */
static char *NextLine(char **cur)
{
    char *s = *cur, *e;
    if (!s || !*s) return NULL;
    e = s;
    while (*e && *e != '\n' && *e != '\r') e++;
    if (*e) { *e++ = 0; while (*e == '\n' || *e == '\r') e++; }
    *cur = e;
    while (*s == ' ' || *s == '\t') s++;
    return s;
}

static char *FetchText(Job *j, const wchar_t *url, int *status)
{
    BYTE *b; DWORD n;
    char *t;
    *status = EngineHttpGet(j, url, &b, &n, PLAYLIST_MAX);
    if (*status != 200 && *status != 206) return NULL;
    t = (char *)HeapAlloc(GetProcessHeap(), 0, n + 1);
    if (t) { memcpy(t, b, n); t[n] = 0; }
    HeapFree(GetProcessHeap(), 0, b);
    if (t && strncmp(t + (n >= 3 && (BYTE)t[0] == 0xEF ? 3 : 0), "#EXTM3U", 7) != 0) {
        HeapFree(GetProcessHeap(), 0, t);
        *status = 415;
        return NULL;
    }
    return t;
}

static wchar_t *DupW(const wchar_t *s)
{
    size_t n = wcslen(s) + 1;
    wchar_t *d = (wchar_t *)HeapAlloc(GetProcessHeap(), 0, n * sizeof(wchar_t));
    if (d) memcpy(d, s, n * sizeof(wchar_t));
    return d;
}

static BOOL Decrypt(const BYTE key[16], const BYTE ivIn[16], BYTE *data, DWORD *len)
{
    BCRYPT_ALG_HANDLE alg = NULL;
    BCRYPT_KEY_HANDLE k = NULL;
    BYTE iv[16];
    ULONG out = 0;
    BOOL ok = FALSE;
    memcpy(iv, ivIn, 16);
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, NULL, 0) != 0) return FALSE;
    if (BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_CBC,
                          sizeof(BCRYPT_CHAIN_MODE_CBC), 0) == 0 &&
        BCryptGenerateSymmetricKey(alg, &k, NULL, 0, (PUCHAR)key, 16, 0) == 0 &&
        BCryptDecrypt(k, data, *len, NULL, iv, 16, data, *len, &out, BCRYPT_BLOCK_PADDING) == 0) {
        *len = out;
        ok = TRUE;
    }
    if (k) BCryptDestroyKey(k);
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

static BOOL WriteWhole(const wchar_t *path, const BYTE *b, DWORD n)
{
    wchar_t tmp[MAX_PATH + 32];
    HANDLE h;
    DWORD w = 0;
    _snwprintf(tmp, MAX_PATH + 30, L"%s.tmp", path);
    tmp[MAX_PATH + 31] = 0;
    h = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    if (!WriteFile(h, b, n, &w, NULL) || w != n) { CloseHandle(h); DeleteFileW(tmp); return FALSE; }
    CloseHandle(h);
    return MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING);
}

static BOOL GetKey(HCTX *c, int idx, BYTE out[16])
{
    BOOL ok = FALSE;
    EnterCriticalSection(&c->keyCs);
    if (!c->keys[idx].loaded) {
        BYTE *b; DWORD n;
        int st = EngineHttpGet(c->j, c->keys[idx].uri, &b, &n, 4096);
        if ((st == 200 || st == 206) && n == 16) {
            memcpy(c->keys[idx].key, b, 16);
            c->keys[idx].loaded = 1;
        }
        if (st == 200 || st == 206) HeapFree(GetProcessHeap(), 0, b);
    }
    if (c->keys[idx].loaded) { memcpy(out, c->keys[idx].key, 16); ok = TRUE; }
    LeaveCriticalSection(&c->keyCs);
    return ok;
}

static void PartPath(HCTX *c, int i, wchar_t *out)
{
    if (i < 0) _snwprintf(out, MAX_PATH + 32, L"%s\\init.seg", c->partsDir);
    else _snwprintf(out, MAX_PATH + 32, L"%s\\%06d.seg", c->partsDir, i);
    out[MAX_PATH + 31] = 0;
}

static BOOL Cancelled(Job *j) { return WaitForSingleObject(j->cancelEvt, 0) == WAIT_OBJECT_0; }

/* fetch one segment (index i, or -1 for the fMP4 init map in segs[n]) */
static BOOL FetchSeg(HCTX *c, int i)
{
    HSEG *s = i < 0 ? &c->segs[c->n] : &c->segs[i];
    wchar_t path[MAX_PATH + 32];
    int tries;
    PartPath(c, i, path);
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return TRUE;
    for (tries = 0; tries < 6; tries++) {
        BYTE *b; DWORD n;
        int st;
        if (Cancelled(c->j) || c->failed) return FALSE;
        st = EngineHttpGet(c->j, s->url, &b, &n, SEGMENT_MAX);
        if (st == -1) return FALSE;
        if (st == 200 || st == 206) {
            BOOL ok = TRUE;
            if (s->key >= 0) {
                BYTE key[16], iv[16];
                if (!GetKey(c, s->key, key)) {
                    HeapFree(GetProcessHeap(), 0, b);
                    SetErr(c->j, L"Could not fetch the stream decryption key");
                    return FALSE;
                }
                if (s->hasIv) memcpy(iv, s->iv, 16);
                else {
                    unsigned __int64 seq = c->mediaSeq + (unsigned __int64)(i < 0 ? 0 : i);
                    int k;
                    ZeroMemory(iv, 16);
                    for (k = 0; k < 8; k++) iv[15 - k] = (BYTE)(seq >> (8 * k));
                }
                ok = Decrypt(key, iv, b, &n);
                if (!ok) SetErr(c->j, L"Segment decryption failed");
            }
            if (ok) ok = WriteWhole(path, b, n);
            HeapFree(GetProcessHeap(), 0, b);
            if (ok) return TRUE;
            if (!c->j->err[0]) SetErr(c->j, L"Disk write failed");
            return FALSE;
        }
        if (st >= 400 && st < 500 && st != 408 && st != 429) {
            wchar_t m[64];
            _snwprintf(m, 64, L"Segment HTTP %d", st);
            SetErr(c->j, m);
            return FALSE;
        }
        Sleep(700u * (DWORD)(tries + 1));
    }
    SetErr(c->j, L"Segment download kept failing");
    return FALSE;
}

static DWORD WINAPI Worker(LPVOID p)
{
    HCTX *c = (HCTX *)p;
    for (;;) {
        LONG i = InterlockedIncrement(&c->next) - 1;
        wchar_t path[MAX_PATH + 32];
        BOOL had;
        if (i >= c->n || c->failed || Cancelled(c->j)) break;
        PartPath(c, (int)i, path);
        had = GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
        if (!FetchSeg(c, (int)i)) { if (!Cancelled(c->j)) InterlockedExchange(&c->failed, 1); break; }
        if (!had) InterlockedIncrement(&c->j->hlsDone);
    }
    return 0;
}

static BOOL AppendFile(HANDLE out, const wchar_t *path, BYTE *buf)
{
    HANDLE in = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD r, w;
    if (in == INVALID_HANDLE_VALUE) return FALSE;
    while (ReadFile(in, buf, 1 << 20, &r, NULL) && r) {
        if (!WriteFile(out, buf, r, &w, NULL) || w != r) { CloseHandle(in); return FALSE; }
    }
    CloseHandle(in);
    return TRUE;
}

static void DeleteTree(const wchar_t *dir)
{
    wchar_t from[MAX_PATH + 20];
    SHFILEOPSTRUCTW op;
    lstrcpynW(from, dir, MAX_PATH + 16);
    from[wcslen(from) + 1] = 0;
    ZeroMemory(&op, sizeof(op));
    op.wFunc = FO_DELETE; op.pFrom = from;
    op.fFlags = FOF_NO_UI;
    SHFileOperationW(&op);
}

/* lossless .ts -> .mp4 when ffmpeg is available; keeps the .ts on any failure */
static void RemuxToMp4(Job *j)
{
    wchar_t ff[MAX_PATH], mp4[MAX_PATH], cmd[3 * MAX_PATH + 160], *dot;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    DWORD code = 1;
    if (!SearchPathW(NULL, L"ffmpeg.exe", NULL, MAX_PATH, ff, NULL)) return;
    lstrcpynW(mp4, j->file, MAX_PATH);
    dot = wcsrchr(mp4, L'.');
    if (!dot || _wcsicmp(dot, L".ts") != 0) return;
    lstrcpyW(dot, L".mp4");
    UniquifyPathW(mp4, MAX_PATH);
    _snwprintf(cmd, 3 * MAX_PATH + 160,
               L"\"%s\" -nostdin -y -loglevel error -i \"%s\" -map 0 -c copy -bsf:a aac_adtstoasc \"%s\"",
               ff, j->file, mp4);
    ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si);
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) return;
    {
        HANDLE w[2] = { pi.hProcess, j->cancelEvt };
        if (WaitForMultipleObjects(2, w, FALSE, INFINITE) != WAIT_OBJECT_0)
            TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 5000);
        GetExitCodeProcess(pi.hProcess, &code);
    }
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    if (code == 0) {
        DeleteFileW(j->file);
        lstrcpynW(j->file, mp4, MAX_PATH);
    } else {
        DeleteFileW(mp4);
    }
}

static void PickFileName(Job *j, BOOL fmp4)
{
    const wchar_t *ext = fmp4 ? L".mp4" : L".ts";
    wchar_t nm[160], *dot;
    if (j->file[0]) {
        dot = wcsrchr(j->file, L'.');
        if (dot && wcschr(dot, L'\\') == NULL &&
            (_wcsicmp(dot, L".m3u8") == 0 || _wcsicmp(dot, L".m3u") == 0)) {
            lstrcpyW(dot, ext);
            UniquifyPathW(j->file, MAX_PATH);
        }
        return;
    }
    {
        const wchar_t *q = wcschr(j->url, L'?');
        const wchar_t *end = q ? q : j->url + wcslen(j->url);
        const wchar_t *b = end;
        int n;
        while (b > j->url && b[-1] != L'/') b--;
        n = (int)(end - b);
        if (n > 150) n = 150;
        memcpy(nm, b, (size_t)n * sizeof(wchar_t));
        nm[n] = 0;
        dot = wcsrchr(nm, L'.');
        if (dot) *dot = 0;
        if (!nm[0] || !_wcsicmp(nm, L"index") || !_wcsicmp(nm, L"master") ||
            !_wcsicmp(nm, L"playlist") || !_wcsicmp(nm, L"main") || !_wcsicmp(nm, L"video") ||
            !_wcsicmp(nm, L"prog_index") || !_wcsicmp(nm, L"chunklist"))
            _snwprintf(nm, 160, L"video_%d", j->id);
    }
    SanitizeFilenameW(nm, 150);
    _snwprintf(j->file, MAX_PATH, L"%s\\%s%s", j->dir, nm, ext);
    j->file[MAX_PATH - 1] = 0;
    UniquifyPathW(j->file, MAX_PATH);
}

void HlsRun(Job *j, int workers)
{
    wchar_t mediaUrl[2048];
    char *txt, *cur, *line;
    int status, i, cap = 0, curKey = -1;
    BYTE curIv[16];
    int curHasIv = 0;
    BOOL fmp4 = FALSE, unsupported = FALSE;
    HCTX *c;
    HANDLE th[GS_MAXSEG];
    int nth = 0;

    j->err[0] = 0;
    lstrcpynW(mediaUrl, j->url, 2048);
    txt = FetchText(j, mediaUrl, &status);
    if (!txt) goto fetch_fail;

    /* master playlist: follow the highest-bandwidth variant */
    if (strstr(txt, "#EXT-X-STREAM-INF")) {
        unsigned __int64 best = 0;
        char bestUri[2048] = "", bw[32];
        int pending = 0;
        unsigned __int64 cur_bw = 0;
        cur = txt;
        while ((line = NextLine(&cur)) != NULL) {
            if (strncmp(line, "#EXT-X-STREAM-INF", 17) == 0) {
                cur_bw = Attr(line, "BANDWIDTH", bw, 32) ? _strtoui64(bw, NULL, 10) : 1;
                pending = 1;
            } else if (pending && line[0] && line[0] != '#') {
                if (cur_bw >= best && strlen(line) < sizeof(bestUri)) {
                    best = cur_bw;
                    lstrcpynA(bestUri, line, sizeof(bestUri));
                }
                pending = 0;
            }
        }
        HeapFree(GetProcessHeap(), 0, txt);
        if (!bestUri[0]) { SetErr(j, L"Playlist has no playable variant"); goto fail; }
        {
            wchar_t rel[2048], base[2048];
            Utf8ToWide(bestUri, rel, 2048);
            lstrcpynW(base, mediaUrl, 2048);
            Combine(base, rel, mediaUrl, 2048);
        }
        txt = FetchText(j, mediaUrl, &status);
        if (!txt) goto fetch_fail;
    }

    c = (HCTX *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(HCTX));
    if (!c) { HeapFree(GetProcessHeap(), 0, txt); SetErr(j, L"Out of memory"); goto fail; }
    c->j = j;
    InitializeCriticalSection(&c->keyCs);

    cur = txt;
    while ((line = NextLine(&cur)) != NULL && !unsupported) {
        char v[2048];
        if (!line[0]) continue;
        if (line[0] == '#') {
            if (strncmp(line, "#EXT-X-MEDIA-SEQUENCE:", 22) == 0) {
                c->mediaSeq = _strtoui64(line + 22, NULL, 10);
            } else if (strncmp(line, "#EXT-X-BYTERANGE", 16) == 0) {
                SetErr(j, L"Byte-range HLS streams are not supported");
                unsupported = TRUE;
            } else if (strncmp(line, "#EXT-X-KEY:", 11) == 0) {
                char m[32] = "";
                Attr(line, "METHOD", m, 32);
                if (!lstrcmpiA(m, "NONE")) { curKey = -1; curHasIv = 0; }
                else if (!lstrcmpiA(m, "AES-128") && Attr(line, "URI", v, 2048)) {
                    wchar_t rel[2048];
                    if (c->nkeys >= MAX_KEYS) { SetErr(j, L"Too many stream keys"); unsupported = TRUE; break; }
                    Utf8ToWide(v, rel, 2048);
                    Combine(mediaUrl, rel, c->keys[c->nkeys].uri, 2048);
                    curKey = c->nkeys++;
                    curHasIv = Attr(line, "IV", v, 2048) && ParseIv(v, curIv);
                } else {
                    SetErr(j, L"This stream is DRM-protected (cannot be downloaded)");
                    unsupported = TRUE;
                }
            } else if (strncmp(line, "#EXT-X-MAP:", 11) == 0 && Attr(line, "URI", v, 2048)) {
                if (strstr(line, "BYTERANGE")) { SetErr(j, L"Byte-range HLS streams are not supported"); unsupported = TRUE; break; }
                fmp4 = TRUE;
                {
                    wchar_t rel[2048];
                    Utf8ToWide(v, rel, 2048);
                    Combine(mediaUrl, rel, c->mapUri, 2048);
                }
            }
            continue;
        }
        if (c->n + 2 > cap) {
            int nc = cap ? cap * 2 : 256;
            HSEG *ns = c->segs ? (HSEG *)HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, c->segs, nc * sizeof(HSEG))
                               : (HSEG *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, nc * sizeof(HSEG));
            if (!ns) { SetErr(j, L"Out of memory"); unsupported = TRUE; break; }
            c->segs = ns; cap = nc;
        }
        {
            wchar_t rel[2048], abs[2048];
            Utf8ToWide(line, rel, 2048);
            Combine(mediaUrl, rel, abs, 2048);
            c->segs[c->n].url = DupW(abs);
            c->segs[c->n].key = curKey;
            c->segs[c->n].hasIv = curHasIv;
            if (curHasIv) memcpy(c->segs[c->n].iv, curIv, 16);
            c->n++;
        }
    }
    HeapFree(GetProcessHeap(), 0, txt);
    if (!unsupported && c->n == 0) { SetErr(j, L"Playlist contains no segments"); unsupported = TRUE; }
    if (unsupported) goto cleanup;
    if (fmp4) {                                  /* init map lives one past the end */
        c->segs[c->n].url = DupW(c->mapUri);
        c->segs[c->n].key = -1;
    }

    PickFileName(j, fmp4);
    _snwprintf(c->partsDir, MAX_PATH + 14, L"%s.parts", j->file);
    CreateDirectoryW(c->partsDir, NULL);
    SetFileAttributesW(c->partsDir, FILE_ATTRIBUTE_HIDDEN);

    j->hlsSegs = c->n;
    j->hlsDone = 0;
    j->got = 0;
    j->total = 0;
    for (i = 0; i < c->n; i++) {
        wchar_t p[MAX_PATH + 32];
        WIN32_FILE_ATTRIBUTE_DATA fa;
        PartPath(c, i, p);
        if (GetFileAttributesExW(p, GetFileExInfoStandard, &fa)) {
            j->hlsDone++;
            j->got += ((LONG64)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
        }
    }
    j->gotPrev = j->got;               /* resumed bytes are not new speed */
    j->prevTick = 0;
    j->state = ST_DOWNLOADING;
    EngineNotify(j);

    if (fmp4 && !FetchSeg(c, -1)) {
        if (!Cancelled(j)) SetErr(j, L"Could not fetch the stream init segment");
        goto cleanup;
    }

    if (workers < 1) workers = 1;
    if (workers > GS_MAXSEG) workers = GS_MAXSEG;
    if (workers > c->n) workers = c->n;
    for (i = 0; i < workers; i++) {
        HANDLE t = CreateThread(NULL, 0, Worker, c, 0, NULL);
        if (t) th[nth++] = t;
    }
    if (nth) WaitForMultipleObjects((DWORD)nth, th, TRUE, INFINITE);
    for (i = 0; i < nth; i++) CloseHandle(th[i]);

    if (Cancelled(j)) { j->state = ST_PAUSED; goto free_ctx; }
    if (c->failed || j->hlsDone < j->hlsSegs) {
        SetErr(j, L"Some stream segments failed");
        goto cleanup;
    }

    /* join in playlist order */
    {
        HANDLE out = CreateFileW(j->file, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                                 CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        BYTE *buf = (BYTE *)HeapAlloc(GetProcessHeap(), 0, 1 << 20);
        BOOL ok = out != INVALID_HANDLE_VALUE && buf;
        wchar_t p[MAX_PATH + 32];
        if (ok && fmp4) { PartPath(c, -1, p); ok = AppendFile(out, p, buf); }
        for (i = 0; ok && i < c->n; i++) { PartPath(c, i, p); ok = AppendFile(out, p, buf); }
        if (buf) HeapFree(GetProcessHeap(), 0, buf);
        if (out != INVALID_HANDLE_VALUE) {
            LARGE_INTEGER sz;
            if (GetFileSizeEx(out, &sz)) j->total = (unsigned __int64)sz.QuadPart;
            CloseHandle(out);
        }
        if (!ok) { SetErr(j, L"Could not join the stream segments"); goto cleanup; }
    }
    DeleteTree(c->partsDir);
    if (!fmp4) RemuxToMp4(j);
    {
        WIN32_FILE_ATTRIBUTE_DATA fa;
        if (GetFileAttributesExW(j->file, GetFileExInfoStandard, &fa))
            j->total = ((unsigned __int64)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
    }
    j->got = (LONG64)j->total;
    j->state = ST_DONE;
    goto free_ctx;

cleanup:
    j->state = Cancelled(j) ? ST_PAUSED : ST_ERROR;
free_ctx:
    for (i = 0; i <= c->n && c->segs; i++)
        if (c->segs[i].url) HeapFree(GetProcessHeap(), 0, c->segs[i].url);
    if (c->segs) HeapFree(GetProcessHeap(), 0, c->segs);
    DeleteCriticalSection(&c->keyCs);
    HeapFree(GetProcessHeap(), 0, c);
    return;

fetch_fail:
    if (status == -1) { j->state = ST_PAUSED; return; }
    if (status == 415) SetErr(j, L"Not an HLS playlist");
    else if (status) { wchar_t m[64]; _snwprintf(m, 64, L"Playlist HTTP %d", status); SetErr(j, m); }
    else SetErr(j, L"Could not load the playlist");
fail:
    j->state = Cancelled(j) ? ST_PAUSED : ST_ERROR;
}
