#include "kong_records.h"
#include "cyc_core.h"
#include "cyc_mod.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

// Three big-endian packed BCD bytes per score on the verified cartridge.
enum { TOP_SCORE = 0x21, PLAYER_ONE_SCORE = 0x25, PLAYER_TWO_SCORE = 0x29,
       RECORD_CAPACITY = 1100 };
static char file_path[RECORD_CAPACITY], lock_path[RECORD_CAPACITY], temp_path[RECORD_CAPACITY];
static unsigned best, saved, retry;

void kong_records_set_config(const char *filename)
{
    const char *separator = strrchr(filename, '/');
    const char *backslash = strrchr(filename, '\\');
    if (backslash && (!separator || backslash > separator)) separator = backslash;
    const size_t prefix = separator ? (size_t)(separator + 1 - filename) : 0;
    file_path[0] = '\0';
    if (prefix + sizeof("kong-record.dat.lock") > sizeof(file_path)) return;
    snprintf(file_path, sizeof(file_path), "%.*skong-record.dat", (int)prefix, filename);
    snprintf(lock_path, sizeof(lock_path), "%.*skong-record.dat.lock", (int)prefix, filename);
    snprintf(temp_path, sizeof(temp_path), "%.*skong-record.dat.tmp", (int)prefix, filename);
}

static unsigned read_record(void)
{
    unsigned value = 0;
    FILE *file = file_path[0] ? fopen(file_path, "rb") : NULL;
    if (!file) return 0;
    char header[32];
    bool valid = fgets(header, sizeof(header), file) &&
        !strcmp(header, "ARCADE_KONG_TOP_V1\n") &&
        fscanf(file, "%6u", &value) == 1 && value <= 999999;
    if (valid) {
        int tail;
        do { tail = fgetc(file); } while (tail == '\r' || tail == '\n' || tail == ' ');
        valid = tail == EOF && !ferror(file);
    }
    fclose(file);
    return valid ? value : 0;
}

static bool write_record(void)
{
    FILE *out = fopen(temp_path, "wb");
    if (!out) return false;
    const bool written = fprintf(out, "ARCADE_KONG_TOP_V1\n%u\n", best) > 0;
    const int closed = fclose(out);
    if (written && !closed) {
#ifdef _WIN32
        if (MoveFileExA(temp_path, file_path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
#else
        if (!rename(temp_path, file_path))
#endif
            return true;
    }
    remove(temp_path);
    return false;
}

static void save_best(void)
{
    if (!file_path[0]) return;
#ifdef _WIN32
    HANDLE lock = CreateFileA(lock_path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    if (lock == INVALID_HANDLE_VALUE) return;
#else
    int lock = open(lock_path, O_CREAT | O_RDWR, 0600);
    if (lock < 0) return;
    if (flock(lock, LOCK_EX | LOCK_NB)) {
        close(lock);
        return;
    }
#endif
    const unsigned stored = read_record();
    if (stored > best) best = stored;
    if (stored >= best || write_record()) saved = best;
#ifdef _WIN32
    CloseHandle(lock);
#else
    close(lock);
#endif
}

static unsigned read_bcd(const uint8_t *score)
{
    unsigned sum = 0;
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned tens = score[i] >> 4, ones = score[i] & 15;
        if (tens > 9 || ones > 9) return 0;
        sum = 100 * sum + 10 * tens + ones;
    }
    return sum;
}

void kong_records_begin(void)
{
    best = saved = read_record();
    retry = 0;
}

void kong_records_frame(void)
{
    const uint8_t *ram = cyc_cpu_ram();
    // $53 is the current course. $58 marks the automatic demo.
    if (!ram[0x53] || ram[0x53] > 3 || ram[0x58]) return;
    const unsigned top = read_bcd(ram + TOP_SCORE);
    const unsigned one = read_bcd(ram + PLAYER_ONE_SCORE);
    const unsigned two = read_bcd(ram + PLAYER_TWO_SCORE);
    const unsigned score = one > two ? one : two;
    if (top > best) best = top;
    if (score > best) best = score;
    if (retry) --retry;
    if (best > saved && !retry) {
        save_best();
        retry = best == saved ? 0 : 60;
    }
    if (top >= best) return;
    unsigned value = best;
    for (int i = 2; i >= 0; --i) {
        const unsigned pair = value % 100;
        cyc_mod_poke((uint16_t)(TOP_SCORE + i), (uint8_t)((pair / 10 << 4) | (pair % 10)));
        value /= 100;
    }
}
