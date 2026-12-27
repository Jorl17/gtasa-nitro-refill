/* App Recipes Nitro Refill, a plugin for San Andreas 1.0 US.
 *
 * Nitro bought in a garage has 2, 5 or 10 shots. The game recharges the nitro
 * after every shot, subtracts one from the number of shots left, and removes
 * the nitro after the last one. We remove the subtraction, so the nitro is
 * never removed, and we make every recharge take REFILL_SECONDS. While the
 * player is in a car with nitro, we draw a bar with the charge under the
 * health and armour bars of GTA V HUD.
 */
#include <windows.h>
#include "plugin_log.h"
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define VERSION "1.1.1"
#define REFILL_SECONDS 300.0f
#define TIME_STEPS_PER_SECOND 50.0f
/* The exhaust effect fades out over this time after a shot. It is the time
 * of the original recharge with the gas released. */
#define EFFECT_SECONDS 20.0f

/* In CAutomobile::NitrousControl */
#define SHOT_SUBTRACTION 0x6A3FB9u  /* dec al, the number of shots left */
#define REFILL_STEP 0x6A409Eu       /* fmul dword [rate]; fmulp st(1), st: time step * rate * share for the gas pedal */
#define REFILL_EFFECT_CALL 0x6A40E1u
#define DO_NITRO_EFFECT 0x6A3BD0u   /* CAutomobile::DoNitroEffect(float strength), thiscall */
#define STOP_NITRO_EFFECT 0x6A3E60u /* CAutomobile::StopNitroEffect(), thiscall */
/* The call right after CHud::Draw in Render2dStuff */
#define AFTER_HUD_CALL 0x53E504u
#define DRAW_RECT 0x727B60u         /* CSprite2d::DrawRect(const CRect &, const CRGBA &) */

#define SCREEN_HEIGHT (*(const int32_t *)0xC17048)
#define PLAYER_PED (*(uint8_t *const *)0xB7CD98)
#define PED_IN_VEHICLE 0x46C        /* bit 0x100 */
#define PED_VEHICLE 0x58C
#define VEHICLE_FLAGS 0x38C         /* bit 0x80000: has nitro */
#define VEHICLE_CLASS 0x590         /* 0: automobile */
#define NITRO_CHARGE 0x8A4          /* 1: ready. 0 to 1: recharging. 0 to -1: firing, -1 is the end of the shot */

typedef void (__thiscall *NitroEffect)(void *car, float strength);
typedef void (__thiscall *StopEffect)(void *car);
typedef void (__cdecl *Draw)(void);
typedef void (__cdecl *DrawRect)(const float *rect, const uint8_t *rgba);

static const float g_refill_per_time_step = 1.0f / (REFILL_SECONDS * TIME_STEPS_PER_SECOND);
static Draw g_after_hud;
static int g_bar_drawn;
static char g_log_path[MAX_PATH];

static void write_log(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    plugin_log_v(g_log_path, format, args);
    va_end(args);
}

static float nitro_charge(const uint8_t *car) { return *(const float *)(car + NITRO_CHARGE); }

/* The strength the game calculates falls from 0.5 to 0 over the whole
 * recharge, so we calculate it again for EFFECT_SECONDS. */
static void __fastcall refill_effect(uint8_t *car, void *unused, float strength)
{
    float faded = nitro_charge(car) * (REFILL_SECONDS / EFFECT_SECONDS);
    (void)unused;
    (void)strength;
    if (faded < 1.0f)
        ((NitroEffect)DO_NITRO_EFFECT)(car, (1.0f - faded) * 0.5f);
    else
        ((StopEffect)STOP_NITRO_EFFECT)(car);
}

/* The same conditions as in CHud::Draw, and the player's HUD setting. */
static int hud_visible(void)
{
    return *(const uint8_t *)0xA43088 != 1 && !*(const uint8_t *)0xC8A7C1 && !*(const uint8_t *)0xBA677B
        && *(const uint32_t *)0xB6EC40 != *(const uint32_t *)0xB7CB4C /* the camera did not cut in this frame */
        && !*(const uint8_t *)0xB6F065                                /* no cutscene borders */
        && *(const uint8_t *)0xBA6769 && *(const uint8_t *)0xA444A0;  /* on in the menu, and in the mission script */
}

static const uint8_t *player_car_with_nitro(void)
{
    const uint8_t *ped = PLAYER_PED;
    if (!ped || !(*(const uint32_t *)(ped + PED_IN_VEHICLE) & 0x100)) return NULL;
    const uint8_t *car = *(uint8_t *const *)(ped + PED_VEHICLE);
    if (!car || *(const int32_t *)(car + VEHICLE_CLASS) != 0) return NULL;
    return *(const uint32_t *)(car + VEHICLE_FLAGS) & 0x80000 ? car : NULL;
}

/* Positions are in the units of GTA V HUD: 900 for the screen height, with y
 * measured from the bottom. */
static void draw_box(float left, float right, float top, float bottom, const uint8_t *rgba)
{
    float height = (float)SCREEN_HEIGHT, scale = height / 900.0f;
    const float rect[4] = { left * scale, height - bottom * scale, right * scale, height - top * scale };
    ((DrawRect)DRAW_RECT)(rect, rgba);
}

static void draw_nitro_bar(float charge)
{
    static const uint8_t background[4] = { 0, 0, 0, 150 }, bright[4] = { 255, 150, 30, 255 }, dim[4] = { 165, 95, 20, 255 };
    const float left = 48.0f, right = 275.0f; /* the edges of the health and armour bars */
    int refilling = charge >= 0.0f && charge < 1.0f;
    float share = charge < 0.0f ? 1.0f + charge : charge;
    if (share < 0.0f) share = 0.0f;
    if (share > 1.0f) share = 1.0f;
    draw_box(left, right, 26.5f, 19.5f, background);
    if (share > 0.0f)
        draw_box(left, left + (right - left) * share, 25.0f, 21.0f, refilling ? dim : bright);
}

static void __cdecl after_hud(void)
{
    const uint8_t *car = hud_visible() ? player_car_with_nitro() : NULL;
    if (car) {
        draw_nitro_bar(nitro_charge(car));
        if (!g_bar_drawn) {
            g_bar_drawn = 1;
            write_log("Drew the nitro bar for the first time. Charge %.3f, screen height %d.", nitro_charge(car), (int)SCREEN_HEIGHT);
        }
    }
    g_after_hud();
}

static int write_code(uint32_t address, const void *bytes, size_t size)
{
    DWORD old;
    if (!VirtualProtect((void *)address, size, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy((void *)address, bytes, size);
    VirtualProtect((void *)address, size, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void *)address, size);
    return 1;
}

static uint32_t call_target(uint32_t site) { return site + 5 + *(const uint32_t *)(site + 1); }

static int redirect_call(uint32_t site, const void *function)
{
    uint32_t distance = (uint32_t)function - (site + 5);
    return write_code(site + 1, &distance, 4);
}

static int game_code_is_original(void)
{
    static const uint8_t subtraction[2] = { 0xFE, 0xC8 };
    static const uint8_t refill[8] = { 0xD8, 0x0D, 0x88, 0x10, 0x87, 0x00, 0xDE, 0xC9 };
    return !memcmp((void *)SHOT_SUBTRACTION, subtraction, sizeof subtraction) && !memcmp((void *)REFILL_STEP, refill, sizeof refill)
        && *(const uint8_t *)REFILL_EFFECT_CALL == 0xE8 && call_target(REFILL_EFFECT_CALL) == DO_NITRO_EFFECT
        && *(const uint8_t *)AFTER_HUD_CALL == 0xE8;
}

static int install(void)
{
    static const uint8_t no_subtraction[2] = { 0x90, 0x90 };
    /* fmul dword [our rate]; fstp st(1), which leaves out the share for the
     * gas pedal, so the recharge takes the same time however we drive. */
    uint8_t refill[8] = { 0xD8, 0x0D, 0, 0, 0, 0, 0xDD, 0xD9 };
    const float *rate = &g_refill_per_time_step;
    memcpy(refill + 2, &rate, 4);
    g_after_hud = (Draw)call_target(AFTER_HUD_CALL);
    return write_code(SHOT_SUBTRACTION, no_subtraction, sizeof no_subtraction) && write_code(REFILL_STEP, refill, sizeof refill)
        && redirect_call(REFILL_EFFECT_CALL, (const void *)refill_effect) && redirect_call(AFTER_HUD_CALL, (const void *)after_hud);
}

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(module);
    GetModuleFileNameA(module, g_log_path, MAX_PATH);
    char *dot = strrchr(g_log_path, '.');
    if (!dot) return TRUE;
    lstrcpyA(dot, ".log");
    DeleteFileA(g_log_path);
    if (!game_code_is_original())
        write_log("App Recipes Nitro Refill " VERSION ": not active. The game code is not 1.0 US, or another mod changed it.");
    else if (!install())
        write_log("App Recipes Nitro Refill " VERSION ": not active. Error %lu.", GetLastError());
    else
        write_log("App Recipes Nitro Refill " VERSION ": active. A refill takes %.0f seconds.", REFILL_SECONDS);
    return TRUE;
}
