#include <assert.h>
#include <string.h>

#include "game_name.c"

static void check (const char *file_name, const char *title, const char *version) {
    char out[GAME_NAME_LENGTH];
    game_name_from_file(file_name, out, sizeof(out));
    if (strcmp(out, title) != 0) {
        printf("%s: \"%s\"\n", file_name, out);
        assert(false);
    }
    game_name_get_version(file_name, out, GAME_VERSION_LENGTH);
    if (strcmp(out, version) != 0) {
        printf("%s: \"%s\"\n", file_name, out);
        assert(false);
    }
}

int main (void) {
    check("Tetrisphere (USA).z64", "Tetrisphere", "");
    check("Legend of Zelda, The - Ocarina of Time (USA) (Rev 2).z64", "The Legend of Zelda - Ocarina of Time", "Rev 2");
    check("New Tetris, The (USA).z64", "The New Tetris", "");
    check("Bug's Life, A (Europe).z64", "A Bug's Life", "Europe");
    check("Ready, Then Go.z64", "Ready, Then Go", "");
    check("Rat Attack! (USA) (En,Fr,De,Es,It,Nl).n64", "Rat Attack!", "");
    check("1080 Snowboarding (Japan, USA) (En,Ja).z64", "1080 Snowboarding", "");
    check("Tetris 64 (J) [!].v64", "Tetris 64", "Japan");
    check("Mario Party_2_(E).n64", "Mario Party 2", "Europe");
    check("Cubivore (Japan) (Proto) [T-En by Zoinkity v1.0] [n].z64", "Cubivore", "Proto, English v1.0");
    check("SimCity 64 (Japan) (64DD) [Hack by Zoinkity v1.1] [T-En by Ozidual].z64", "SimCity 64", "64DD, English");
    check("Randnet Disk (Japan) (Rev 1) [b].ndd", "Randnet Disk", "Japan, Rev 1, bad dump");
    check("AI Shougi 3 (Japan) [T-En by Zoinkity v1.0].z64", "AI Shougi 3", "English v1.0");
    check("Smash_Remix_2.0.0.z64", "Smash Remix 2.0.0", "");
    check("portal-v0.15.z64", "portal-v0.15", "");
    check("(Untitled).z64", "(Untitled)", "Untitled");
    check("Not closed (USA.z64", "Not closed", "");
    check(".z64", ".z64", "");
    check("", "", "");

    // Long names are cut.
    char small[8];
    game_name_from_file("A long name (Japan) (Rev 1).z64", small, sizeof(small));
    assert(strcmp(small, "A long") == 0 || strcmp(small, "A long ") == 0);
    game_name_get_version("A long name (Japan) (Rev 1).z64", small, sizeof(small));
    assert(strcmp(small, "Japan, ") == 0);
    char name[300];
    memset(name, 'x', sizeof(name));
    memcpy(&name[150], ", The", 5);
    name[155] = '\0';
    char out[GAME_NAME_LENGTH];
    game_name_from_file(name, out, sizeof(out));
    assert(strlen(out) == sizeof(out) - 1);
    memcpy(&name[80], ", The - more", 12);
    name[92] = '\0';
    game_name_from_file(name, out, sizeof(out));
    assert(strncmp(out, "The xxx", 7) == 0 && strlen(out) < sizeof(out));
    return 0;
}
