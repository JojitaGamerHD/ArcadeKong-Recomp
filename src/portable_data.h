#ifndef KONG_PORTABLE_DATA_H
#define KONG_PORTABLE_DATA_H

#include <stdbool.h>
#include <stddef.h>
#include <wchar.h>

// The normal Windows launcher uses data as its working directory.
bool kong_portable_data_enter(void);
bool kong_portable_data_active(void);
bool kong_portable_rom_file(wchar_t *out, size_t capacity);

#endif
