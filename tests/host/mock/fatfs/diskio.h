// Disk types of FatFS.
#pragma once
#include <stdint.h>

#define FF_MAX_SS 512

typedef uint8_t BYTE;
typedef unsigned int UINT;
typedef uint32_t LBA_t;
typedef BYTE DSTATUS;
typedef enum { RES_OK = 0, RES_ERROR } DRESULT;
