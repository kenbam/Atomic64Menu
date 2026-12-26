// The little of libdragon that the tested files use.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define debugf(...) ((void)0)

typedef int joypad_port_t;
void joypad_poll (void);
int cpak_probe_banks (joypad_port_t port);
int cpak_read (joypad_port_t port, uint8_t bank, uint16_t address, void *buffer, size_t length);
int cpak_write (joypad_port_t port, uint8_t bank, uint16_t address, const void *buffer, size_t length);
int cpakfs_unmount (joypad_port_t port);
int cpakfs_format (joypad_port_t port, bool keep);
uint64_t get_ticks_us (void);
bool is_memory_expanded (void);

#include <dirent.h>
typedef struct {
    char d_name[256];
    int d_type;
    void *d_cookie;
} dir_t;
// Like the real ones, these leak unless the directory is read to the end.
int dir_findfirst (const char *path, dir_t *dir);
int dir_findnext (const char *path, dir_t *dir);
