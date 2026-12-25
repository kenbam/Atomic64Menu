#pragma once
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

void write_file (const char *path, const char *text);
char *read_file (const char *path);         // caller frees, NULL if missing
bool file_is (const char *path, const char *text);
void fill_card (const char *path);          // makes every write to <path>.tmp fail

extern bool power_cut_before_rename;        // file_rename removes the old file, then stops
