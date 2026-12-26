#pragma once
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

void write_file (const char *path, const char *text);
char *read_file (const char *path);         // caller frees, NULL if missing
bool file_is (const char *path, const char *text);
void break_file (const char *path);         // it exists but can't be read
bool file_is_broken (const char *path);     // nobody replaced it
void fill_card (const char *path);          // makes every write to <path>.tmp fail

extern bool power_cut_before_rename;        // file_rename removes the old file, then stops
extern bool delete_fails;                   // file_delete does nothing
extern void (*rename_hook) (void);         // called before the old file goes and before the new one comes
