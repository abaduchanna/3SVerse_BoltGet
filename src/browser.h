/* BoltGet Downloader — browser.h — install the extension into local browsers.
 * MIT License — (c) 2026 Abad Umair Channa / 3S Verse
 */
#ifndef BG_BROWSER_H
#define BG_BROWSER_H
#include <windows.h>

/* Count of supported browsers installed; names gets "Chrome, Edge, ...". */
int  BrowserDetect(wchar_t *names, int cap);
/* Write HKCU force-install policies for every detected browser. Returns count. */
int  BrowserInstallPolicies(wchar_t *report, int cap);
/* Remove BoltGet's policy values (leaves other policies alone). */
void BrowserRemovePolicies(void);
/* Copy the unpacked extension path to the clipboard and open each browser's
   extensions page. Returns browsers opened, -1 when the folder is missing. */
int  BrowserManualInstall(HWND owner, wchar_t *report, int cap);
/* Folder holding the unpacked extension (empty when not shipped). */
void BrowserExtensionPath(wchar_t *out);

#endif
