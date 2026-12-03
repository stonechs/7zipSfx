#include <windows.h>

#ifndef PRESSURE_EXIT_CODE
#define PRESSURE_EXIT_CODE 23
#endif

int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR command, int show)
{
    WCHAR marker[MAX_PATH];
    WCHAR module[MAX_PATH];
    DWORD marker_len = GetEnvironmentVariableW(L"SFX_PRESSURE_MARKER", marker, MAX_PATH);
    DWORD module_len;
    DWORD written;
    HANDLE file;
    (void)instance;
    (void)previous;
    (void)command;
    (void)show;
    if (!marker_len || marker_len >= MAX_PATH)
        return 240;
    module_len = GetModuleFileNameW(NULL, module, MAX_PATH);
    if (!module_len || module_len >= MAX_PATH)
        return 241;
    file = CreateFileW(marker, GENERIC_WRITE, FILE_SHARE_READ, NULL,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return 242;
    if (!WriteFile(file, module, module_len * sizeof(WCHAR), &written, NULL) ||
        written != module_len * sizeof(WCHAR)) {
        CloseHandle(file);
        return 243;
    }
    CloseHandle(file);
    return PRESSURE_EXIT_CODE;
}
