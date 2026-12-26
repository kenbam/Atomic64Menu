// The label of a disk with damaged copies is the same as that of all copies, but takes fewer reads.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static int long_reads, polls;

static size_t count_fread(void *out, size_t size, size_t n, FILE *f) {
    long_reads += size > 512;
    return fread(out, size, n, f);
}

void sound_poll_if_low(void) { polls++; }

#include "menu/path.c"
#include "utils/fs.c"

bool sector_cache_make_directory(const char *path) {
    FRESULT result = f_mkdir(path);
    return result == FR_OK || result == FR_EXIST;
}
#define fread count_fread
#include "menu/disk_info.c"
#undef fread

#define COPIES  (SYSTEM_AREA_LBA_COUNT)

static uint8_t area[COPIES][SYSTEM_AREA_LBA_LENGTH];

static void fill(int lba, int length) {
    for (int sector = 1; sector < SECTORS_PER_BLOCK; sector++) {
        memcpy(&area[lba][sector * length], area[lba], length);
    }
}

static void make_disk(uint32_t region, const int *good, int count) {
    int length = region == REGION_ID_DEVELOPMENT ? DEV_SYSTEM_DATA_SECTOR_LENGTH : RETAIL_SYSTEM_DATA_SECTOR_LENGTH;
    memset(area, 0, sizeof(area));
    for (int i = 0; i < count; i++) {
        uint8_t *data = area[good[i]];
        data[0] = region >> 24;
        data[1] = region >> 16;
        data[2] = region >> 8;
        data[3] = region;
        data[4] = 0x10;
        data[5] = 0x10 | (rand() % 7);
        memset(&data[24], 0xFF, 4);
        for (int zone = 1; zone < DISK_ZONES; zone++) {
            data[7 + zone] = zone * 12;
        }
        data[7 + DISK_ZONES] = DISK_ZONES * 12;
        fill(good[i], length);
    }
    for (int i = 0; i < DISK_ID_LBA_COUNT; i++) {
        memcpy(area[disk_id_lbas[i]], "EFZJ", 4);
        area[disk_id_lbas[i]][4] = i;
        fill(disk_id_lbas[i], SYSTEM_AREA_SECTOR_LENGTH);
    }
}

static void write_disk(const char *path) {
    FILE *f = fopen(path, "r+b");
    f = f ? f : fopen(path, "w+b");
    assert(f && fwrite(area, sizeof(area), 1, f) == 1 && fflush(f) == 0);
    assert(ftruncate(fileno(f), DISK_IMAGE_SIZE) == 0 && fclose(f) == 0);
}

int main(void) {
    static const int retail[] = { 0, 1, 8, 9 }, development[] = { 2, 3, 10, 11 };
    char name[] = "/tmp/disk_info_XXXXXX";
    close(mkstemp(name));
    path_t *path = path_create(name);
    disk_info_t label, all;

    make_disk(REGION_ID_JAPANESE, retail, 4);
    write_disk(name);
    long_reads = 0;
    assert(disk_info_load_label(path, &label) == DISK_OK && long_reads == 0);
    assert(memcmp(label.id, "EFZJ", 4) == 0 && label.region == DISK_REGION_JAPANESE);

    // The first copy is damaged.
    area[0][RETAIL_SYSTEM_DATA_SECTOR_LENGTH + 40] ^= 1;
    write_disk(name);
    polls = 0;
    assert(disk_info_load_label(path, &label) == DISK_OK && long_reads == 3 && polls == 3);

    int found = 0;
    for (int round = 0; round < 400; round++) {
        bool dev = rand() % 3 == 0;
        make_disk(dev ? REGION_ID_DEVELOPMENT : rand() % 2 ? REGION_ID_USA : REGION_ID_JAPANESE, dev ? development : retail, 4);
        for (int damage = rand() % 12; damage > 0; damage--) {
            static const int used[] = { 0, 1, 2, 3, 8, 9, 10, 11, 14, 15 };
            int offset = rand() % 2 ? rand() % 232 : rand() % SYSTEM_AREA_LBA_LENGTH;
            area[used[rand() % 10]][offset] ^= 1 << (rand() % 8);
        }
        // As the first copy may be good, that has to be read as well.
        area[dev ? 2 : 0][300] ^= 1;
        write_disk(name);
        disk_err_t expected = disk_info_load(path, &all);
        assert(disk_info_load_label(path, &label) == expected);
        if (expected == DISK_OK) {
            found++;
            assert(label.region == all.region && label.disk_type == all.disk_type);
            assert(memcmp(label.id, all.id, 4) == 0 && label.version == all.version);
        }
    }
    assert(found > 100 && found < 400);

    path_free(path);
    remove(name);
    return 0;
}
