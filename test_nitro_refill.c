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

static void nitrous_control(int shots) { ((void (__thiscall *)(void *, int))0x6A3EA0)(g_car, shots); }

static void draw_hud(void)
{
    g_draws = 0;
    ((void (__cdecl *)(void))(0x53E504 + 5 + U(0x53E505)))();
}

static int near_to(float a, float b, float tolerance) { return fabsf(a - b) <= tolerance; }

/* Seconds until the charge is complete after a shot. */
static float shot_and_refill(float frames_per_second, float gas, float *shot_seconds, float *effect_seconds)
{
    int frame = 0;
    F(0xB7CB5C) = 50.0f / frames_per_second;
    *(float *)(g_car + 0x49C) = gas;
    *effect_seconds = -1;
    nitrous_control(2);
    g_gas_held = 1;
    nitrous_control(0);
    g_gas_held = 0;
    for (; CHARGE < 0; frame++) nitrous_control(0);
    *shot_seconds = frame / frames_per_second;
    int start = frame, stops = g_stops;
    for (; CHARGE < 1 && frame < start + 900 * frames_per_second; frame++) {
        nitrous_control(0);
        if (*effect_seconds < 0 && g_stops > stops) *effect_seconds = (frame - start) / frames_per_second;
    }
    return (frame - start) / frames_per_second;
}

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
    *(void **)(g_car + 0x460) = g_ped;

    check("the plugin loads", LoadLibraryA("AppRecipes.NitroRefill.asi") != NULL);
    HANDLE f = CreateFileA("AppRecipes.NitroRefill.log", GENERIC_READ, 3, NULL, OPEN_EXISTING, 0, NULL);
    ReadFile(f, log, sizeof log - 1, &n, NULL);
    CloseHandle(f);
    check("the log reports the plugin as active", strstr(log, "1.1.0: active.") != NULL);

    static const float rates[] = { 30, 60, 144 }, pedals[] = { 0, 0.5f, 1 };
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {
            float shot, effect, refill = shot_and_refill(rates[i], pedals[j], &shot, &effect);
            char text[200];
            snprintf(text, sizeof text, "%3.0f frames per second, gas %.1f: shot %.1f s, refill %.1f s, effect gone after %.1f s", rates[i], pedals[j], shot, refill, effect);
            check(text, near_to(shot, 20, 0.5f) && near_to(refill, 300, 3) && near_to(effect, 20, 0.5f));
        }

    /* Hold the nitro button for an hour with two shots bought. */
    F(0xB7CB5C) = 50.0f / 60;
    nitrous_control(2);
    g_gas_held = 1;
    int fired = 0;
    for (int i = 0; i < 60 * 3600; i++) {
        float before = CHARGE;
        nitrous_control(0);
        fired += before == 1 && CHARGE < 0;
    }
    printf("     %d shots in an hour with 2 bought\n", fired);
    check("the nitro is never removed", fired >= 11 && !g_removed && SHOTS_LEFT == 2);

    U(0xC17048) = 1125;
    U(0xB7CD98) = (uint32_t)g_ped;
    U(g_ped + 0x46C) = 0x100;
    *(void **)(g_ped + 0x58C) = g_car;
    memset((void *)0xA43088, 0, 1); B(0xC8A7C1) = 0; B(0xBA677B) = 0; U(0xB6EC40) = 1; U(0xB7CB4C) = 2;
    B(0xB6F065) = 0; B(0xBA6769) = 1; B(0xA444A0) = 1;

    CHARGE = 1;
    draw_hud();
    printf("     background %.1f %.1f %.1f %.1f\n", g_rects[0][0], g_rects[0][3], g_rects[0][2], g_rects[0][1]);
    check("full and bright when ready", g_draws == 2 && near_to(g_rects[1][2], 343.75f, 0.1f) && g_colours[1][0] == 255);
    check("same place as in the picture", near_to(g_rects[0][0], 60, 0.1f) && near_to(g_rects[0][3], 1125 - 26.5f * 1.25f, 0.1f) && near_to(g_rects[0][1], 1125 - 19.5f * 1.25f, 0.1f));
    CHARGE = 0.4f;
    draw_hud();
    check("40 percent and dim while refilling", g_draws == 2 && near_to(g_rects[1][2], 60 + 283.75f * 0.4f, 0.1f) && g_colours[1][0] == 165);
    CHARGE = -0.25f;
    draw_hud();
    check("75 percent and bright when a quarter of the shot is used", g_draws == 2 && near_to(g_rects[1][2], 60 + 283.75f * 0.75f, 0.1f) && g_colours[1][0] == 255);
    no_bar_when("in a cutscene", 0xB6F065, 1);
    no_bar_when("with the HUD off in the menu", 0xBA6769, 0);
    no_bar_when("with the HUD off in a mission", 0xA444A0, 0);
    no_bar_when("on foot", (uint32_t)g_ped + 0x46D, 0);
    no_bar_when("in a car without nitro", (uint32_t)g_car + 0x38E, 0);
    no_bar_when("in a vehicle that is not a car", (uint32_t)g_car + 0x590, 9);
    check("the game's next drawing function still runs every time", g_after_hud == 9);
    printf("%s%d failures\n", log, failures);
    return failures != 0;
}
