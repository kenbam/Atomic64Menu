#include "host.h"
#include "menu/name_blocks.h"

static int allowed = 1000;

void *__real_malloc (size_t size);
void *__wrap_malloc (size_t size) {
    return allowed-- > 0 ? __real_malloc(size) : NULL;
}

int main (void) {
    name_block_t *blocks = NULL;
    CHECK(name_blocks_size(blocks) == 0);
    name_blocks_free(&blocks);

    // Names of every length, also longer than a block, stay where they are and stay whole
    static char *names[6000];
    static char text[6001];
    memset(text, 'x', 6000);
    for (int i = 0; i < 6000; i++) {
        names[i] = name_blocks_add(&blocks, text + 6000 - (i % 300 ? i % 300 : i));
        CHECK(names[i]);
    }
    for (int i = 0; i < 6000; i++) {
        CHECK((int)strlen(names[i]) == (i % 300 ? i % 300 : i));
    }
    CHECK(name_blocks_size(blocks) < 6000 * 175);
    CHECK(1000 - allowed < 300);
    name_blocks_free(&blocks);
    CHECK(!blocks);

    // No memory for the second block. The first names are still there.
    allowed = 1;
    char *first = name_blocks_add(&blocks, "first");
    int count = 0;
    while (name_blocks_add(&blocks, "another name")) {
        count++;
    }
    CHECK(count > 200 && strcmp(first, "first") == 0);
    allowed = 1;
    CHECK(name_blocks_add(&blocks, "again"));
    name_blocks_free(&blocks);
    return 0;
}
