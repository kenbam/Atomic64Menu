// The little of libdragon that the tested files use.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <surface.h>

#define debugf(...) ((void)0)

typedef int joypad_port_t;
#define JOYPAD_PORT_COUNT 4
typedef enum {
    JOYPAD_ACCESSORY_TYPE_NONE,
    JOYPAD_ACCESSORY_TYPE_CONTROLLER_PAK,
    JOYPAD_ACCESSORY_TYPE_RUMBLE_PAK,
} joypad_accessory_type_t;
void joypad_poll (void);
joypad_accessory_type_t joypad_get_accessory_type (joypad_port_t port);
bool cpak_supports_bankswitching (joypad_port_t port);

#define JOYBUS_ACCESSORY_IO_STATUS_OK       0
#define JOYBUS_ACCESSORY_IO_STATUS_NO_PAK   (-2)
#define JOYBUS_ACCESSORY_IO_STATUS_BAD_CRC  (-3)
int joybus_accessory_read (int port, uint16_t address, uint8_t *data);
int joybus_accessory_write (int port, uint16_t address, const uint8_t *data);
uint32_t exception_reset_time (void);
static inline void data_cache_hit_writeback (const volatile void *data, unsigned long size) {}
static inline void data_cache_hit_writeback_invalidate (volatile void *data, unsigned long size) {}
#define TICKS_READ() ((uint32_t)1)
uint64_t get_ticks_us (void);
typedef enum { RESET_COLD, RESET_WARM } reset_type_t;
reset_type_t sys_reset_type (void);
bool is_memory_expanded (void);

typedef struct { bool card_dies_in_open; } wav64_t;
void wav64_open (wav64_t *wav64, const char *path);

#include <dirent.h>
typedef struct {
    char d_name[256];
    int d_type;
    int64_t d_size;
    void *d_cookie;
} dir_t;
// Like the real ones, these leak unless the directory is read to the end.
int dir_findfirst (const char *path, dir_t *dir);
int dir_findnext (const char *path, dir_t *dir);
