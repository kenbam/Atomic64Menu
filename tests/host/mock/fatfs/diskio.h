// Disk types of FatFS.
#pragma once
#include <stdint.h>

#define FF_MAX_SS 512
#define CTRL_SYNC 0

typedef uint8_t BYTE;
typedef unsigned int UINT;
typedef uint32_t LBA_t;
typedef BYTE DSTATUS;
typedef enum { RES_OK = 0, RES_ERROR } DRESULT;
DRESULT disk_read(BYTE drive, BYTE *buffer, LBA_t sector, UINT count) __attribute__((weak));
