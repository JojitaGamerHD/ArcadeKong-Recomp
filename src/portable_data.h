#ifndef KONG_PORTABLE_DATA_H
#define KONG_PORTABLE_DATA_H

#include <stdbool.h>

// The normal Windows launcher uses Datos as its working directory.
bool kong_portable_data_enter(void);
bool kong_portable_data_active(void);

#endif
