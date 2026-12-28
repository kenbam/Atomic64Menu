// Changes a pak with the header that the menu has read before.
#pragma once
#include "host.h"
#include "libdragon.h"
#include "menu/pak_backup.h"
#include "menu/pak_image.h"
#include "sim_pak.h"

static inline pak_err_t change_from_menu (int port, const pak_change_t *change, time_t now, char *path, pak_progress_t progress) {
    // As many pages as the pak claims, and not a byte more. aligned_alloc() isn't counted by the tests that let malloc() fail.
    cpak_supports_bankswitching(port);      // It is detected first
    const uint8_t *data = sim[port].data + (sim[port].bank * BANK);
    int banks = pak_image_banks(data);
    int pages = PAK_HEADER_PAGES(banks > 0 ? banks : 1);
    uint8_t *header = aligned_alloc(PAK_PAGE_SIZE, pages * PAK_PAGE_SIZE);
    memcpy(header, data, pages * PAK_PAGE_SIZE);
    pak_change_t from_menu = *change;
    from_menu.header = header;
    pak_err_t err = pak_change_apply(port, &from_menu, now, path, progress);
    free(header);
    return err;
}
