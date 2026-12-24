#define UNICODE
#define _UNICODE
#include <windows.h>
#include <wchar.h>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR args, int show) {
    (void)instance; (void)previous; (void)show;
    wchar_t folder[32768], script[32768], command[32768];
    DWORD length = GetModuleFileNameW(NULL, folder, 32768);
    if (!length || length >= 32768) return 1;
    wchar_t *slash = wcsrchr(folder, L'\\');
    if (!slash) return 1;
    *slash = 0;
    if (swprintf(script, 32768, L"%ls\\cubean_connect.pyw", folder) < 0) return 1;
    if (GetFileAttributesW(script) == INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(NULL, L"Extract the complete Cubean Connect ZIP first, then open CubeanConnect.exe from the extracted folder.", L"Cubean Connect", MB_OK | MB_ICONINFORMATION);
        return 1;
    }
    const wchar_t *startup = (args && wcsstr(args, L"--startup")) ? L" --startup" : L"";
    if (swprintf(command, 32768, L"py.exe -3 \"%ls\"%ls", script, startup) < 0) return 1;
    STARTUPINFOW si = {0};
    PROCESS_INFORMATION pi = {0};
    si.cb = sizeof(si);
    if (!CreateProcessW(NULL, command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, folder, &si, &pi)) {
        MessageBoxW(NULL, L"Cubean Connect uses your installed Python. Install Python 3.11 or newer from python.org with the Python launcher and Tcl/Tk options enabled, then open this app again. Your existing Cubean Python installation can be reused.", L"Python launcher not found", MB_OK | MB_ICONINFORMATION);
        return 2;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
