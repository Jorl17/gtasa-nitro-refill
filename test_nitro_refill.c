/* Load the built plugin on top of the code of gta_sa.exe, and run the nitro
 * code of the game with it. We replace the functions it calls with our own.
 *
 * test_nitro_refill.exe <gta_sa.exe> */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* With the image base 0x400000, this covers the addresses of the game. */
static uint8_t g_space[0x1200000];
static uint8_t g_car[0x1000], g_ped[0x1000], g_pad[0x200];
static int failures, g_removed, g_draws, g_after_hud, g_stops, g_gas_held = 1;
static float g_rects[8][4];
static uint8_t g_colours[8][4];

#define F(address) (*(float *)(address))
#define U(address) (*(uint32_t *)(address))
#define B(address) (*(uint8_t *)(address))
#define CHARGE (*(float *)(g_car + 0x8A4))
#define SHOTS_LEFT (*(int8_t *)(g_car + 0x48A))

static void check(const char *what, int good) { printf("%s %s\n", good ? "ok  " : "FAIL", what); failures += !good; }

static int __fastcall return_1(void *t) { (void)t; return 1; }
static int __fastcall return_0(void *t) { (void)t; return 0; }
static void *__fastcall return_pad(void *t) { (void)t; return g_pad; }
static int __fastcall fire_button(void *t) { (void)t; return g_gas_held ? 255 : 0; }
static void __fastcall nitro_effect(void *t, void *e, float strength) { (void)t; (void)e; (void)strength; }
static void __fastcall stop_effect(void *t) { (void)t; g_stops++; }
static void __fastcall remove_upgrade(void *t, void *e, int upgrade) { (void)t; (void)e; (void)upgrade; g_removed++; }
static void __cdecl after_hud(void) { g_after_hud++; }
static void __cdecl draw_rect(const float *rect, const uint8_t *rgba)
{
    if (g_draws < 8) { memcpy(g_rects[g_draws], rect, 16); memcpy(g_colours[g_draws], rgba, 4); }
    g_draws++;
}

static void jump(uint32_t at, const void *to) { B(at) = 0xE9; U(at + 1) = (uint32_t)to - (at + 5); }

static int load_game(const char *path)
{
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD size = GetFileSize(f, NULL), n = 0;
    uint8_t *d = VirtualAlloc(NULL, size, MEM_COMMIT, PAGE_READWRITE);
    if (f == INVALID_HANDLE_VALUE || !ReadFile(f, d, size, &n, NULL) || n != size) return 0;
    IMAGE_NT_HEADERS32 *pe = (void *)(d + ((IMAGE_DOS_HEADER *)d)->e_lfanew);
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(pe);
    uint32_t start = (uint32_t)g_space, end = start + sizeof g_space;
    if (start > 0x53E000 || end < 0xC97B28) return 0;
    for (int i = 0; i < pe->FileHeader.NumberOfSections; i++, s++) {
        uint32_t from = 0x400000 + s->VirtualAddress, to = from + s->SizeOfRawData, skip = from < start ? start - from : 0;
        if (to > end) to = end;
        if (from + skip < to) memcpy((void *)(from + skip), d + s->PointerToRawData + skip, to - from - skip);
    }
    CloseHandle(f);
    return 1;
}

/* The shop calls the function itself, and the game calls it in every frame through the call that we replace. */
static void frame(void);
static void buy(int model, int shots)
{
    memset(g_car + 0x43A, 0xFF, 30);
    *(int16_t *)(g_car + 0x43C) = (int16_t)model;
    ((void (__thiscall *)(void *, int))0x6A3EA0)(g_car, shots);
    g_gas_held = 0;
    frame();
}
static void frame(void) { ((void (__thiscall *)(void *, int))(0x6B2038 + 5 + U(0x6B2039)))(g_car, 0); }
static void wait(float seconds) { for (float s = 0; s < seconds; s += F(0xB7CB5C) / 50) frame(); }
/* Press the button until the nitro fires, and let go. Returns whether it fired. */
static int press(void)
{
    g_gas_held = 1;
    frame();
    int fired = CHARGE < 0;
    g_gas_held = 0;
    return fired;
}

static char g_text[16];
static float g_text_x, g_text_y;
static void __cdecl font_setting(void) {}
static float __cdecl font_width(const char *text, int whole, int in_script) { (void)whole; (void)in_script; return 10.0f * (float)strlen(text); }
static void __cdecl font_print(float x, float y, const char *text) { g_text_x = x; g_text_y = y; snprintf(g_text, sizeof g_text, "%s", text); }

static void draw_hud(void)
{
    g_draws = 0;
    ((void (__cdecl *)(void))(0x53E504 + 5 + U(0x53E505)))();
}

static int near_to(float a, float b, float tolerance) { return fabsf(a - b) <= tolerance; }

static int no_bar_when(const char *what, uint32_t address, uint8_t value)
{
    uint8_t old = B(address);
    char text[100];
    B(address) = value;
    draw_hud();
    B(address) = old;
    snprintf(text, sizeof text, "no bar %s", what);
    check(text, g_draws == 0);
    return g_draws == 0;
}

int main(int argc, char **argv)
{
    char log[600] = "";
    DWORD n = 0;
    if (argc < 2 || !load_game(argv[1])) { puts("could not load the game code"); return 2; }
    DWORD old;
    VirtualProtect(g_space, sizeof g_space, PAGE_EXECUTE_READWRITE, &old);
    jump(0x6A3EAE, (void *)0x6A3EB3); /* skips an instruction that is elsewhere in this gta_sa.exe */
    jump(0x5DF8F0, return_1); jump(0x609560, return_pad); jump(0x53FF90, fire_button);
    jump(0x53FDD0, return_0); jump(0x53FE10, return_0); jump(0x53FE70, return_0); jump(0x4AA3F0, return_0);
    jump(0x6A3BD0, nitro_effect); jump(0x6A3E60, stop_effect); jump(0x6D3630, remove_upgrade);
    jump(0x721660, after_hud); jump(0x727B60, draw_rect);
    static const uint32_t settings[] = { 0x719380, 0x719430, 0x719490, 0x7194D0, 0x719510, 0x719590, 0x7195B0, 0x7195C0, 0x719610 };
    for (size_t i = 0; i < sizeof settings / sizeof *settings; i++) jump(settings[i], font_setting);
    jump(0x71A0E0, font_width); jump(0x71A700, font_print);
    U(0xB7CD98) = (uint32_t)g_ped;
    U(g_ped + 0x46C) = 0x100;
    *(void **)(g_ped + 0x58C) = g_car;
    *(void **)(g_car + 0x460) = g_ped;

    check("the plugin loads", LoadLibraryA("AppRecipes.NitroRefill.asi") != NULL);
    HANDLE f = CreateFileA("AppRecipes.NitroRefill.log", GENERIC_READ, 3, NULL, OPEN_EXISTING, 0, NULL);
    ReadFile(f, log, sizeof log - 1, &n, NULL);
    CloseHandle(f);
    check("the log reports the plugin as active", strstr(log, ": active.") != NULL);

    static const float rates[] = { 30, 60, 144 };
    for (int i = 0; i < 3; i++) {
        F(0xB7CB5C) = 50.0f / rates[i];
        buy(1010, 10);
        int fired = 0;
        for (int k = 0; k < 10; k++) {
            fired += press();
            while (CHARGE < 0) frame();
            wait(0.1f);
        }
        check("ten shots bought: ten shots right after each other", fired == 10 && SHOTS_LEFT == 0 && !press());
        wait(105);
        check("one comes back 5 minutes after the first shot", SHOTS_LEFT == 1 && press());
        while (CHARGE < 0) frame();
        check("and then the nitro is empty again, but still there", SHOTS_LEFT == 0 && !press() && !g_removed);
        wait(3100);
        check("after a long time all ten are back, and no more", SHOTS_LEFT == 10 && CHARGE == 1);
    }
    F(0xB7CB5C) = 50.0f / 60;
    buy(1008, 5);
    press();
    g_gas_held = 1;
    wait(60);
    check("holding the button fires only one shot", SHOTS_LEFT == 4 && CHARGE >= 0 && CHARGE < 1);
    g_gas_held = 0;
    frame();
    check("the next one is ready after letting go", CHARGE == 1 && press() && SHOTS_LEFT == 3);
    int stops = g_stops;
    while (CHARGE < 0) frame();
    buy(1010, 10);
    check("buying it again fills it up at once", SHOTS_LEFT == 10 && CHARGE == 1);
    buy(1009, 2);
    press(); while (CHARGE < 0) frame(); wait(0.1f); press(); while (CHARGE < 0) frame();
    stops = g_stops;
    wait(19); int early = g_stops == stops; wait(2);
    check("the exhaust effect is gone 20 seconds after the last shot", early && g_stops > stops);
    U(g_ped + 0x46C) = 0;
    buy(1010, 10);
    press();
    while (CHARGE < 0) frame();
    wait(15); int waiting = CHARGE < 1; wait(6);
    check("another driver waits 20 seconds for the next shot", waiting && CHARGE == 1);
    buy(1010, 101);
    press(); wait(60);
    check("unlimited nitro stays as in the game", SHOTS_LEFT == 101);
    U(g_ped + 0x46C) = 0x100;

    U(0xC17048) = 1125;
    memset((void *)0xA43088, 0, 1); B(0xC8A7C1) = 0; B(0xBA677B) = 0; U(0xB6EC40) = 1; U(0xB7CB4C) = 2;
    B(0xB6F065) = 0; B(0xBA6769) = 1; B(0xA444A0) = 1;

    buy(1010, 10);
    draw_hud();
    check("full and bright with every shot, and the number 10", g_draws == 2 && near_to(g_rects[1][2], 343.75f, 0.1f) && g_colours[1][0] == 255 && !strcmp(g_text, "10"));
    check("same place as in the picture", near_to(g_rects[0][0], 60, 0.1f) && near_to(g_rects[0][3], 1125 - 26.5f * 1.25f, 0.1f) && near_to(g_rects[0][1], 1125 - 19.5f * 1.25f, 0.1f));
    check("the number is in the middle", near_to(g_text_x + 10, (60 + 343.75f) / 2, 0.1f) && near_to(g_text_y + 21 * 1.25f / 2, 1125 - 23 * 1.25f, 0.1f));
    press();
    CHARGE = -0.25f;
    draw_hud();
    check("75 percent and bright when a quarter of the shot is used, and 9 left", g_draws == 2 && near_to(g_rects[1][2], 60 + 283.75f * 0.75f, 0.1f) && g_colours[1][0] == 255 && !strcmp(g_text, "9"));
    while (CHARGE < 0) frame();
    wait(130);
    draw_hud();
    check("about half and bright while one comes back and others are left", g_rects[1][2] > 60 + 283.75f * 0.45f && g_rects[1][2] < 60 + 283.75f * 0.52f && g_colours[1][0] == 255);
    SHOTS_LEFT = 0;
    draw_hud();
    check("dim and 0 when none is left", g_colours[1][0] == 165 && !strcmp(g_text, "0"));
    no_bar_when("in a cutscene", 0xB6F065, 1);
    no_bar_when("with the HUD off in the menu", 0xBA6769, 0);
    no_bar_when("with the HUD off in a mission", 0xA444A0, 0);
    no_bar_when("on foot", (uint32_t)g_ped + 0x46D, 0);
    no_bar_when("in a car without nitro", (uint32_t)g_car + 0x38E, 0);
    no_bar_when("in a vehicle that is not a car", (uint32_t)g_car + 0x590, 9);
    check("the game's next drawing function still runs every time", g_after_hud == 10);
    printf("%s%d failures\n", log, failures);
    return failures != 0;
}
