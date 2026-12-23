#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>
#include "portable_data.h"

enum { PATH_CAPACITY = 1024 };
static bool active;
static wchar_t portable_root[PATH_CAPACITY];

static bool join_path(wchar_t out[PATH_CAPACITY], const wchar_t *directory, const wchar_t *name)
{
    return _snwprintf_s(out, PATH_CAPACITY, _TRUNCATE, L"%ls\\%ls", directory, name) >= 0;
}

static bool ensure_directory(const wchar_t *path)
{
    if (CreateDirectoryW(path, NULL)) return true;
    const DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

static bool missing_path(DWORD error)
{
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

static bool migrate_file(const wchar_t *from, const wchar_t *to, const wchar_t *name)
{
    wchar_t source[PATH_CAPACITY], target[PATH_CAPACITY];
    if (!join_path(source, from, name) || !join_path(target, to, name)) return false;

    const DWORD source_attributes = GetFileAttributesW(source);
    if (source_attributes == INVALID_FILE_ATTRIBUTES) return missing_path(GetLastError());
    if (source_attributes & FILE_ATTRIBUTE_DIRECTORY) return true;
    const DWORD target_attributes = GetFileAttributesW(target);
    if (target_attributes != INVALID_FILE_ATTRIBUTES)
        return !(target_attributes & FILE_ATTRIBUTE_DIRECTORY);

    // Publish a complete copy without replacing a newer file or deleting the legacy copy.
    wchar_t temporary[MAX_PATH];
    if (!GetTempFileNameW(to, L"akd", 0, temporary)) return false;
    const bool copied = CopyFileW(source, temporary, FALSE);
    if (copied && MoveFileExW(temporary, target, MOVEFILE_WRITE_THROUGH)) return true;

    const DWORD existing = GetFileAttributesW(target);
    // CopyFileW carries read-only attributes over from the source.
    SetFileAttributesW(temporary, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(temporary);
    return existing != INVALID_FILE_ATTRIBUTES && !(existing & FILE_ATTRIBUTE_DIRECTORY);
}

static bool migrate_matching(const wchar_t *from, const wchar_t *to, const wchar_t *pattern)
{
    wchar_t search[PATH_CAPACITY];
    if (!join_path(search, from, pattern)) return false;
    WIN32_FIND_DATAW entry;
    HANDLE files = FindFirstFileW(search, &entry);
    if (files == INVALID_HANDLE_VALUE) return missing_path(GetLastError());

    bool success;
    do {
        success = (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
                  migrate_file(from, to, entry.cFileName);
    } while (success && FindNextFileW(files, &entry));
    success = success && GetLastError() == ERROR_NO_MORE_FILES;
    FindClose(files);
    return success;
}

static bool migrate_source(const wchar_t *source, const wchar_t *data,
                           const wchar_t *music, const wchar_t *saves)
{
    wchar_t old_music[PATH_CAPACITY], old_saves[PATH_CAPACITY];

    const wchar_t *files[] = {
        L"config.ini", L"launcher-window.ini", L"rom.cfg", L"kong-record.dat", L"keybinds.ini"
    };
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); ++i)
        if (!migrate_file(source, data, files[i])) return false;

    if (!join_path(old_music, source, L"Music") || !migrate_file(old_music, music, L"stage1.m4a") ||
        !join_path(old_saves, source, L"saves") || !migrate_matching(old_saves, saves, L"*.cycstate") ||
        !migrate_matching(source, data, L"cyc_shot_*.png")) return false;
    return true;
}

static bool migrate(const wchar_t *root, const wchar_t *data)
{
    wchar_t marker[PATH_CAPACITY], old_data[PATH_CAPACITY], music[PATH_CAPACITY], saves[PATH_CAPACITY];
    if (!join_path(marker, data, L".migracion-v0.3") ||
        !join_path(music, data, L"Music") || !ensure_directory(music) ||
        !join_path(saves, data, L"saves") || !ensure_directory(saves) ||
        !join_path(old_data, root, L"Datos")) return false;

    // A completed migration must not restore files the player later removes.
    const DWORD attributes = GetFileAttributesW(marker);
    if (attributes != INVALID_FILE_ATTRIBUTES) return !(attributes & FILE_ATTRIBUTE_DIRECTORY);

    // Prefer the previous Datos directory, then recover any older files stored at the root.
    if (!migrate_source(old_data, data, music, saves) ||
        !migrate_source(root, data, music, saves)) return false;

    HANDLE done = CreateFileW(marker, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_HIDDEN, NULL);
    if (done == INVALID_HANDLE_VALUE) return false;
    CloseHandle(done);
    return true;
}

bool kong_portable_data_enter(void)
{
    wchar_t root[PATH_CAPACITY], data[PATH_CAPACITY], rom[PATH_CAPACITY];
    const DWORD length = GetModuleFileNameW(NULL, root, PATH_CAPACITY);
    if (!length || length >= PATH_CAPACITY) return false;
    wchar_t *name = wcsrchr(root, L'\\');
    if (!name) return false;
    *name = L'\0';
    // Packaged engines live in assets; older packages kept them in Bin.
    name = wcsrchr(root, L'\\');
    if (name && (_wcsicmp(name + 1, L"assets") == 0 || _wcsicmp(name + 1, L"Bin") == 0))
        *name = L'\0';
    if (wcsncpy_s(portable_root, PATH_CAPACITY, root, _TRUNCATE) != 0) return false;
    active = join_path(data, root, L"data") && ensure_directory(data) &&
             join_path(rom, root, L"rom") && ensure_directory(rom) &&
             migrate(root, data) && SetCurrentDirectoryW(data);
    return active;
}

bool kong_portable_data_active(void)
{
    return active;
}

bool kong_portable_rom_file(wchar_t *out, size_t capacity)
{
    wchar_t directory[PATH_CAPACITY];
    if (!out || capacity < PATH_CAPACITY || !portable_root[0] ||
        !join_path(directory, portable_root, L"rom")) return false;
    return join_path(out, directory, L"Donkey Kong.nes");
}
