#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>

// Keep the working directory and command-line arguments supplied by the caller.
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR arguments, int)
{
    std::wstring path(32768, L'\0');
    DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!length || length >= path.size()) return 1;
    path.resize(length);
    path.resize(path.find_last_of(L'\\') + 1);
    path += L"assets\\" PORTABLE_HOST;
    std::wstring command = L"\"" + path + L"\"";
    if (*arguments) command += std::wstring(L" ") + arguments;

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, TRUE, 0,
                        nullptr, nullptr, &startup, &child)) {
        MessageBoxW(nullptr, L"No se pudo abrir el juego. Extrae el ZIP completo junto a la carpeta assets.",
                    PORTABLE_HOST, MB_OK | MB_ICONERROR);
        return 1;
    }
    CloseHandle(child.hThread);
    DWORD result = 1;
    if (WaitForSingleObject(child.hProcess, INFINITE) == WAIT_OBJECT_0)
        GetExitCodeProcess(child.hProcess, &result);
    CloseHandle(child.hProcess);
    return static_cast<int>(result);
}
