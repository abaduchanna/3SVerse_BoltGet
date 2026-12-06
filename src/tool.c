/* tool.c — video helper (yt-dlp) for pages whose player hides the file
 *
 * Used for: page URLs (YouTube and the other sites yt-dlp supports), DASH
 * manifests (.mpd: separate audio + video that must be merged) and any link
 * that turns out to be an HTML page. yt-dlp runs hidden inside a Windows job
 * object (so it and its ffmpeg child die with the job), its --newline progress
 * is parsed into the job's byte counters, and a pause simply kills it: yt-dlp
 * keeps its .part files and continues from them on the next start.
 *
 * The helper is not bundled. ToolInstallHelper() fetches the official
 * yt-dlp.exe release and verifies it against the release's SHA2-256SUMS.
 * DRM-protected streams stay unsupported by design.
 *
 * MIT — (c) 2026 Abad Umair Channa / 3S Verse
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine.h"
#include "util.h"

#define YTDLP_URL  L"https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe"
#define YTDLP_SUMS L"https://github.com/yt-dlp/yt-dlp/releases/latest/download/SHA2-256SUMS"

static void ToolsDir(wchar_t *out, int cap)
{
    wchar_t base[MAX_PATH];
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH)) { out[0] = 0; return; }
    _snwprintf(out, cap, L"%s\\" APP_DATA_DIR L"\\tools", base);
    out[cap - 1] = 0;
}

BOOL ToolFind(const wchar_t *exe, wchar_t *out)
{
    wchar_t p[MAX_PATH], *s;
    if (GetModuleFileNameW(NULL, p, MAX_PATH) && (s = wcsrchr(p, L'\\')) != NULL) {
        lstrcpynW(s + 1, exe, (int)(MAX_PATH - (s + 1 - p)));
        if (GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES) { lstrcpynW(out, p, MAX_PATH); return TRUE; }
    }
    ToolsDir(p, MAX_PATH);
    if (p[0]) {
        wcsncat(p, L"\\", MAX_PATH - wcslen(p) - 1);
        wcsncat(p, exe, MAX_PATH - wcslen(p) - 1);
        if (GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES) { lstrcpynW(out, p, MAX_PATH); return TRUE; }
    }
    return SearchPathW(NULL, exe, NULL, MAX_PATH, out, NULL) > 0;
}

BOOL ToolHelperAvailable(void) { wchar_t p[MAX_PATH]; return ToolFind(L"yt-dlp.exe", p); }

/* ---- install --------------------------------------------------------- */
static BOOL Sha256Hex(const BYTE *b, DWORD n, char hex[65])
{
    BCRYPT_ALG_HANDLE alg;
    BYTE d[32];
    int i;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) != 0) return FALSE;
    if (BCryptHash(alg, NULL, 0, (PUCHAR)b, n, d, 32) != 0) { BCryptCloseAlgorithmProvider(alg, 0); return FALSE; }
    BCryptCloseAlgorithmProvider(alg, 0);
    for (i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", d[i]);
    return TRUE;
}

/* Returns 0 ok, else a short reason in err. Blocking: call from a worker. */
int ToolInstallHelper(wchar_t *err, int cap)
{
    Job tmp;
    BYTE *exe = NULL, *sums = NULL;
    DWORD ne = 0, ns = 0;
    char hex[65], *line;
    wchar_t dir[MAX_PATH], path[MAX_PATH + 16], part[MAX_PATH + 24];
    int rc = 1;
    HANDLE h;
    DWORD w;

    ZeroMemory(&tmp, sizeof(tmp));
    tmp.cancelEvt = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (EngineHttpGet(&tmp, YTDLP_SUMS, &sums, &ns, 1u << 20) != 200) {
        lstrcpynW(err, L"Could not reach github.com", cap); goto out;
    }
    if (EngineHttpGet(&tmp, YTDLP_URL, &exe, &ne, 256u << 20) != 200) {
        lstrcpynW(err, L"Download of yt-dlp.exe failed", cap); goto out;
    }
    if (!Sha256Hex(exe, ne, hex)) { lstrcpynW(err, L"Hashing failed", cap); goto out; }
    {
        char *t = (char *)HeapAlloc(GetProcessHeap(), 0, ns + 1);
        BOOL match = FALSE;
        if (!t) { lstrcpynW(err, L"Out of memory", cap); goto out; }
        memcpy(t, sums, ns); t[ns] = 0;
        for (line = strtok(t, "\r\n"); line; line = strtok(NULL, "\r\n")) {
            size_t L = strlen(line);
            if (L > 66 && strcmp(line + L - 11, " yt-dlp.exe") == 0 && _strnicmp(line, hex, 64) == 0)
                match = TRUE;
        }
        HeapFree(GetProcessHeap(), 0, t);
        if (!match) { lstrcpynW(err, L"Checksum mismatch - file rejected", cap); goto out; }
    }
    ToolsDir(dir, MAX_PATH);
    {   /* create %LOCALAPPDATA%\<vendor>\<app>\tools */
        wchar_t *p;
        for (p = dir + 3; *p; p++) if (*p == L'\\') { *p = 0; CreateDirectoryW(dir, NULL); *p = L'\\'; }
        CreateDirectoryW(dir, NULL);
    }
    _snwprintf(path, MAX_PATH + 14, L"%s\\yt-dlp.exe", dir);
    _snwprintf(part, MAX_PATH + 22, L"%s.part", path);
    h = CreateFileW(part, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE || !WriteFile(h, exe, ne, &w, NULL) || w != ne) {
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        DeleteFileW(part);
        lstrcpynW(err, L"Could not write the helper", cap); goto out;
    }
    CloseHandle(h);
    if (!MoveFileExW(part, path, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(part);
        lstrcpynW(err, L"Could not install the helper", cap); goto out;
    }
    rc = 0;
out:
    if (exe) HeapFree(GetProcessHeap(), 0, exe);
    if (sums) HeapFree(GetProcessHeap(), 0, sums);
    CloseHandle(tmp.cancelEvt);
    return rc;
}

/* ---- run ------------------------------------------------------------- */
static double ParseSize(const char *s)     /* "45.67MiB" -> bytes */
{
    char *e;
    double v = strtod(s, &e);
    if (e == s) return 0;
    if (!strncmp(e, "KiB", 3)) v *= 1024.0;
    else if (!strncmp(e, "MiB", 3)) v *= 1048576.0;
    else if (!strncmp(e, "GiB", 3)) v *= 1073741824.0;
    else if (!strncmp(e, "TiB", 3)) v *= 1099511627776.0;
    return v;
}

static void OnLine(Job *j, char *line, int *pass, double *prevPct)
{
    if (!strncmp(line, "[download]", 10)) {
        char *pc = strchr(line, '%'), *of = strstr(line, " of ");
        if (pc && of) {
            char *b = pc;
            double pct, total;
            while (b > line && (b[-1] == '.' || (b[-1] >= '0' && b[-1] <= '9'))) b--;
            pct = atof(b);
            of += 4;
            while (*of == ' ' || *of == '~') of++;
            total = ParseSize(of);
            if (pct + 5 < *prevPct) (*pass)++;       /* next format (audio after video) */
            *prevPct = pct;
            if (total > 0) {
                j->total = (unsigned __int64)total;
                j->got = (LONG64)(total * pct / 100.0);
            }
            j->hlsDone = (LONG)(pct * 10);            /* per mille, current pass */
            j->hlsSegs = 1000;
            if (j->state != ST_DOWNLOADING) { j->state = ST_DOWNLOADING; EngineNotify(j); }
        }
        return;
    }
    if (!strncmp(line, "ERROR:", 6)) {
        wchar_t w[256];
        char *m = line + 6;
        while (*m == ' ') m++;
        Utf8ToWide(m, w, 256);
        lstrcpynW(j->err, w, 256);
        return;
    }
    /* --print after_move:filepath prints the bare final path */
    if (line[0] && line[1] == ':' && line[2] == '\\') {
        wchar_t w[MAX_PATH];
        Utf8ToWide(line, w, MAX_PATH);
        if (GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES) lstrcpynW(j->file, w, MAX_PATH);
    }
}

static void AppendArg(wchar_t *cmd, int cap, const wchar_t *flag, const wchar_t *val)
{
    size_t n = wcslen(cmd);
    if (val) {
        /* quote; drop embedded quotes (they never belong in URLs/paths here) */
        wchar_t q[4200];
        int i, k = 0;
        for (i = 0; val[i] && k < 4190; i++) if (val[i] != L'"') q[k++] = val[i];
        if (k && q[k - 1] == L'\\') q[k++] = L'\\';   /* keep closing quote literal */
        q[k] = 0;
        _snwprintf(cmd + n, cap - n, L" %s%s\"%s\"", flag, flag[0] ? L" " : L"", q);
    } else {
        _snwprintf(cmd + n, cap - n, L" %s", flag);
    }
    cmd[cap - 1] = 0;
}

void ToolRun(Job *j, int conns)
{
    wchar_t yt[MAX_PATH], ff[MAX_PATH], *cmd, out[MAX_PATH + 64], buf[64];
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE rd = NULL, wr = NULL, job = NULL;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim;
    char acc[8192];
    int accN = 0, pass = 0, cancelled = 0;
    double prevPct = 0;
    DWORD code = 1;
    unsigned __int64 rate = EngineGetSpeedLimit();

    j->err[0] = 0;
    if (!ToolFind(L"yt-dlp.exe", yt)) {
        lstrcpynW(j->err, L"Video helper not installed - Options > Install video helper", 256);
        j->state = ST_ERROR;
        return;
    }
    cmd = (wchar_t *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 16384 * sizeof(wchar_t));
    if (!cmd) { lstrcpynW(j->err, L"Out of memory", 256); j->state = ST_ERROR; return; }

    _snwprintf(cmd, 16384, L"\"%s\"", yt);
    AppendArg(cmd, 16384, L"--newline --progress --no-playlist --no-mtime --encoding utf-8", NULL);
    AppendArg(cmd, 16384, L"--print after_move:filepath --merge-output-format mp4", NULL);
    AppendArg(cmd, 16384, L"-f", L"bv*+ba/b");
    /* best resolution first, then the codecs every player opens (H.264 + AAC) */
    AppendArg(cmd, 16384, L"-S", L"res,vcodec:h264,acodec:aac");
    if (conns > 16) conns = 16;
    if (conns < 1) conns = 1;
    _snwprintf(buf, 64, L"%d", conns);
    AppendArg(cmd, 16384, L"-N", buf);
    if (rate) { _snwprintf(buf, 64, L"%I64u", rate); AppendArg(cmd, 16384, L"-r", buf); }
    if (ToolFind(L"ffmpeg.exe", ff)) AppendArg(cmd, 16384, L"--ffmpeg-location", ff);
    AppendArg(cmd, 16384, L"-P", j->dir);
    {
        /* a name chosen by the user/browser keeps its stem; else the video title */
        const wchar_t *nm = j->file[0] ? wcsrchr(j->file, L'\\') : NULL;
        if (nm && nm[1]) {
            wchar_t stem[200], *dot;
            lstrcpynW(stem, nm + 1, 190);
            dot = wcsrchr(stem, L'.');
            if (dot) *dot = 0;
            _snwprintf(out, MAX_PATH + 64, L"%s.%%(ext)s", stem);
        } else {
            lstrcpynW(out, L"%(title).120B [%(id)s].%(ext)s", MAX_PATH + 64);
        }
        AppendArg(cmd, 16384, L"-o", out);
    }
    if (j->referrer[0]) AppendArg(cmd, 16384, L"--referer", j->referrer);
    if (j->cookie[0]) {
        wchar_t hdr[1100];
        _snwprintf(hdr, 1100, L"Cookie:%s", j->cookie);
        AppendArg(cmd, 16384, L"--add-header", hdr);
    }
    AppendArg(cmd, 16384, L"--", NULL);
    AppendArg(cmd, 16384, L"", j->url);

    if (!CreatePipe(&rd, &wr, &sa, 0)) goto fail_start;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    job = CreateJobObjectW(NULL, NULL);
    ZeroMemory(&lim, sizeof(lim));
    lim.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (job) SetInformationJobObject(job, JobObjectExtendedLimitInformation, &lim, sizeof(lim));
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wr;
    si.hStdError = wr;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    SetEnvironmentVariableW(L"PYTHONIOENCODING", L"utf-8");
    if (!CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED,
                        NULL, j->dir, &si, &pi)) goto fail_start;
    if (job) AssignProcessToJobObject(job, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    CloseHandle(wr); wr = NULL;

    j->state = ST_DOWNLOADING;
    EngineNotify(j);
    for (;;) {
        DWORD avail = 0, got = 0;
        if (WaitForSingleObject(j->cancelEvt, 0) == WAIT_OBJECT_0) {
            cancelled = 1;
            if (job) TerminateJobObject(job, 1); else TerminateProcess(pi.hProcess, 1);
            break;
        }
        if (!PeekNamedPipe(rd, NULL, 0, NULL, &avail, NULL)) break;   /* writer gone */
        if (!avail) {
            if (WaitForSingleObject(pi.hProcess, 150) == WAIT_OBJECT_0 &&
                PeekNamedPipe(rd, NULL, 0, NULL, &avail, NULL) && !avail) break;
            continue;
        }
        if (avail > (DWORD)(sizeof(acc) - 1 - accN)) avail = (DWORD)(sizeof(acc) - 1 - accN);
        if (!ReadFile(rd, acc + accN, avail, &got, NULL) || !got) break;
        accN += (int)got;
        acc[accN] = 0;
        {
            char *s = acc, *nl;
            while ((nl = strpbrk(s, "\r\n")) != NULL) {
                *nl = 0;
                OnLine(j, s, &pass, &prevPct);
                s = nl + 1;
            }
            accN = (int)(acc + accN - s);
            memmove(acc, s, (size_t)accN);
            if (accN >= (int)sizeof(acc) - 1) accN = 0;   /* overlong line: drop */
        }
    }
    if (accN) { acc[accN] = 0; OnLine(j, acc, &pass, &prevPct); }
    WaitForSingleObject(pi.hProcess, 5000);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(rd);
    if (job) CloseHandle(job);
    HeapFree(GetProcessHeap(), 0, cmd);

    if (cancelled) { j->state = ST_PAUSED; return; }
    if (code == 0 && j->file[0] && GetFileAttributesW(j->file) != INVALID_FILE_ATTRIBUTES) {
        WIN32_FILE_ATTRIBUTE_DATA fa;
        if (GetFileAttributesExW(j->file, GetFileExInfoStandard, &fa))
            j->total = ((unsigned __int64)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
        j->got = (LONG64)j->total;
        j->hlsDone = j->hlsSegs = 1000;
        j->state = ST_DONE;
        return;
    }
    if (!j->err[0]) lstrcpynW(j->err, L"No downloadable video found on this page", 256);
    j->state = ST_ERROR;
    return;

fail_start:
    if (rd) CloseHandle(rd);
    if (wr) CloseHandle(wr);
    if (job) CloseHandle(job);
    HeapFree(GetProcessHeap(), 0, cmd);
    lstrcpynW(j->err, L"Could not start the video helper", 256);
    j->state = ST_ERROR;
}
