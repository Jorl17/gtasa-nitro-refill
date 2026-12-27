/* App Recipes Nitro Refill, a plugin for San Andreas 1.0 US.
 *
 * Nitro bought in a garage has 2, 5 or 10 shots. In the game, the nitro
 * recharges after every shot, and is removed after the last one. We keep it:
 *
 * - While shots are left, the next one is ready as soon as the player lets go
 *   of the button.
 * - One shot comes back every REFILL_SECONDS, up to the number that was
 *   bought, so the nitro never runs out. Buying it again fills it up at once.
 *
 * While the player is in a car with nitro, we draw a bar under the health and
 * armour bars of GTA V HUD, with the number of shots in the middle. The bar
 * shows the shot that is firing or the next one that comes back. It is dim
 * when no shot is left.
 */
#include <windows.h>
#include "plugin_log.h"
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define VERSION "1.2.0"
#define REFILL_SECONDS 300.0f
#define TIME_STEPS_PER_SECOND 50.0f
/* The exhaust effect fades out over this time after a shot. It is the time
 * of the original recharge with the gas released. */
#define EFFECT_SECONDS 20.0f
/* Other drivers use the next shot as late as in the original game. */
#define OTHER_DRIVERS_SECONDS 20.0f

/* CAutomobile::NitrousControl(int shots), thiscall. With 0 it runs once per frame, otherwise it adds nitro. */
#define NITROUS_CONTROL 0x6A3EA0u
#define FRAME_CALL 0x6B2038u        /* its call in CAutomobile::ProcessControl */
#define REMOVAL_JUMP 0x6A400Eu      /* jnz: keeps the nitro when a shot is left. Otherwise the game removes it */
#define REFILL_STEP 0x6A409Eu       /* fmul dword [rate]; fmulp st(1), st: time step * rate * share for the gas pedal */
#define REFILL_EFFECT_CALL 0x6A40E1u
#define DO_NITRO_EFFECT 0x6A3BD0u   /* CAutomobile::DoNitroEffect(float strength), thiscall */
#define STOP_NITRO_EFFECT 0x6A3E60u /* CAutomobile::StopNitroEffect(), thiscall */
#define FIRE_BUTTON 0x53FF90u       /* int16 CPad::GetCarGunFired(), thiscall, the button that the game uses for nitro */
#define PAD0 0xB73458u
#define TIME_STEP (*(const float *)0xB7CB5C)
/* The call right after CHud::Draw in Render2dStuff */
#define AFTER_HUD_CALL 0x53E504u
#define DRAW_RECT 0x727B60u         /* CSprite2d::DrawRect(const CRect &, const CRGBA &) */

/* CFont, all cdecl. A colour is one number with red in the lowest byte. */
#define FONT_SET_SCALE 0x719380u       /* (float x, float y) */
#define FONT_SET_COLOUR 0x719430u      /* (uint32_t) */
#define FONT_SET_STYLE 0x719490u       /* (uint8_t) */
#define FONT_SET_WRAP 0x7194D0u        /* (float), the right edge of the text */
#define FONT_SET_EDGE_COLOUR 0x719510u /* (uint32_t) */
#define FONT_SET_EDGE 0x719590u        /* (int8_t) */
#define FONT_SET_PROPORTIONAL 0x7195B0u /* (uint8_t) */
#define FONT_SET_BACKGROUND 0x7195C0u  /* (uint8_t, uint8_t) */
#define FONT_SET_ORIENTATION 0x719610u /* (uint8_t), 1: left */
#define FONT_STRING_WIDTH 0x71A0E0u    /* float (const char *, int whole, int in_script) */
#define FONT_PRINT 0x71A700u           /* (float x, float y, const char *) */
#define FONT_CELL_HEIGHT 20.0f         /* pixels of a letter at scale 1 */

#define SCREEN_HEIGHT (*(const int32_t *)0xC17048)
#define PLAYER_PED (*(uint8_t *const *)0xB7CD98)
#define PED_IN_VEHICLE 0x46C        /* bit 0x100 */
#define PED_VEHICLE 0x58C
#define VEHICLE_FLAGS 0x38C         /* bit 0x80000: has nitro */
#define VEHICLE_CLASS 0x590         /* 0: automobile */
#define VEHICLE_CREATED 0x434       /* the game time at which it was created */
#define VEHICLE_UPGRADES 0x43A      /* int16_t[15], the models of the parts */
#define UPGRADE_COUNT 15
#define SHOTS_LEFT 0x48A            /* int8_t */
#define UNLIMITED_SHOTS 101
#define NITRO_CHARGE 0x8A4          /* 1: ready. 0 to 1: recharging. 0 to -1: firing, -1 is the end of the shot */

typedef void (__thiscall *NitroEffect)(void *car, float strength);
typedef void (__thiscall *StopEffect)(void *car);
typedef void (__thiscall *Control)(void *car, int shots);
typedef int16_t (__thiscall *Button)(void *pad);
typedef void (__cdecl *Draw)(void);
typedef void (__cdecl *DrawRect)(const float *rect, const uint8_t *rgba);

/* The cars with nitro that we have seen last. A car is the same one when its creation time is the same too. */
typedef struct {
    const uint8_t *car;
    uint32_t created, last_used;
    float refilled;          /* 0 to 1, the next shot that comes back */
    float seconds_since_shot;
} Tank;
#define TANKS 32
static Tank g_tanks[TANKS];
static uint32_t g_uses;
static const float g_no_refill_by_the_game = 0.0f;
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
static int shots_left(const uint8_t *car) { return *(const int8_t *)(car + SHOTS_LEFT); }

static Tank *tank_of(const uint8_t *car)
{
    uint32_t created = *(const uint32_t *)(car + VEHICLE_CREATED);
    Tank *oldest = g_tanks;
    for (Tank *t = g_tanks; t < g_tanks + TANKS; t++) {
        if (t->car == car && t->created == created) {
            t->last_used = ++g_uses;
            return t;
        }
        if (t->last_used < oldest->last_used) oldest = t;
    }
    *oldest = (Tank){ .car = car, .created = created, .last_used = ++g_uses, .seconds_since_shot = EFFECT_SECONDS };
    return oldest;
}

/* The number of shots that was bought. A car can have more, for example from a script. */
static int shots_bought(const uint8_t *car)
{
    static const struct { int16_t model, shots; } parts[] = { { 1009, 2 }, { 1008, 5 }, { 1010, 10 } };
    const int16_t *upgrades = (const int16_t *)(car + VEHICLE_UPGRADES);
    int left = shots_left(car);
    for (int i = 0; i < UPGRADE_COUNT; i++)
        for (size_t k = 0; k < sizeof parts / sizeof *parts; k++)
            if (upgrades[i] == parts[k].model) return left > parts[k].shots ? left : parts[k].shots;
    return left > 1 ? left : 1;
}

static int is_player_car(const uint8_t *car)
{
    const uint8_t *ped = PLAYER_PED;
    return ped && *(const uint32_t *)(ped + PED_IN_VEHICLE) & 0x100 && *(uint8_t *const *)(ped + PED_VEHICLE) == car;
}

/* Once per frame, after the game has fired or drained the nitro. */
static void refill(uint8_t *car)
{
    int8_t *left = (int8_t *)(car + SHOTS_LEFT);
    float *charge = (float *)(car + NITRO_CHARGE), seconds = TIME_STEP / TIME_STEPS_PER_SECOND;
    Tank *tank = tank_of(car);
    tank->seconds_since_shot = *charge < 0.0f ? 0.0f : tank->seconds_since_shot + seconds;
    if (*left >= shots_bought(car)) tank->refilled = 0.0f;
    else if ((tank->refilled += seconds / REFILL_SECONDS) >= 1.0f) {
        tank->refilled = 0.0f;
        ++*left;
    }
    if (*charge < 0.0f || *charge >= 1.0f) return;
    int may_fire = is_player_car(car) ? !((Button)FIRE_BUTTON)((void *)PAD0) : tank->seconds_since_shot >= OTHER_DRIVERS_SECONDS;
    if (*left > 0 && may_fire) *charge = 1.0f;
    else *charge = tank->refilled < 0.999f ? tank->refilled : 0.999f;
}

static void __fastcall each_frame(uint8_t *car, void *unused, int shots)
{
    (void)unused;
    ((Control)NITROUS_CONTROL)(car, shots);
    if (!shots && *(const uint32_t *)(car + VEHICLE_FLAGS) & 0x80000 && shots_left(car) < UNLIMITED_SHOTS) refill(car);
}

/* The strength the game calculates belongs to its own recharge. We calculate it for EFFECT_SECONDS after the shot. */
static void __fastcall refill_effect(uint8_t *car, void *unused, float strength)
{
    float faded = tank_of(car)->seconds_since_shot / EFFECT_SECONDS;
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

/* The number is higher than the bar, so it is easy to read, and has a dark edge. */
static void draw_number(int number, float middle_x, float middle_y, int ready)
{
    float unit = (float)SCREEN_HEIGHT / 900.0f, scale = 21.0f * unit / FONT_CELL_HEIGHT;
    char text[8];
    snprintf(text, sizeof text, "%d", number);
    ((void (__cdecl *)(int, int))FONT_SET_BACKGROUND)(0, 0);
    ((void (__cdecl *)(int))FONT_SET_PROPORTIONAL)(1);
    ((void (__cdecl *)(int))FONT_SET_STYLE)(1);
    ((void (__cdecl *)(int))FONT_SET_ORIENTATION)(1);
    ((void (__cdecl *)(float))FONT_SET_WRAP)(100000.0f);
    ((void (__cdecl *)(float, float))FONT_SET_SCALE)(scale * 0.5f, scale);
    ((void (__cdecl *)(uint32_t))FONT_SET_COLOUR)(ready ? 0xFFFFFFFFu : 0xFFA0A0A0u);
    ((void (__cdecl *)(uint32_t))FONT_SET_EDGE_COLOUR)(0xFF000000u);
    ((void (__cdecl *)(int))FONT_SET_EDGE)(1);
    float width = ((float (__cdecl *)(const char *, int, int))FONT_STRING_WIDTH)(text, 1, 0);
    ((void (__cdecl *)(float, float, const char *))FONT_PRINT)(middle_x * unit - width / 2, (float)SCREEN_HEIGHT - (middle_y + 10.5f) * unit, text);
    ((void (__cdecl *)(int))FONT_SET_EDGE)(0);
}

static void draw_nitro_bar(const uint8_t *car)
{
    static const uint8_t background[4] = { 0, 0, 0, 150 }, bright[4] = { 255, 150, 30, 255 }, dim[4] = { 165, 95, 20, 255 };
    const float left = 48.0f, right = 275.0f; /* the edges of the health and armour bars */
    float charge = nitro_charge(car);
    int shots = shots_left(car), firing = charge < 0.0f;
    float share = firing ? 1.0f + charge : shots >= shots_bought(car) ? 1.0f : tank_of(car)->refilled;
    if (share < 0.0f) share = 0.0f;
    draw_box(left, right, 26.5f, 19.5f, background);
    if (share > 0.0f)
        draw_box(left, left + (right - left) * share, 25.0f, 21.0f, firing || shots > 0 ? bright : dim);
    if (shots < UNLIMITED_SHOTS) draw_number(shots, (left + right) / 2, 23.0f, firing || shots > 0);
}

static void __cdecl after_hud(void)
{
    const uint8_t *car = hud_visible() ? player_car_with_nitro() : NULL;
    if (car) {
        draw_nitro_bar(car);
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
    static const uint8_t refill_code[8] = { 0xD8, 0x0D, 0x88, 0x10, 0x87, 0x00, 0xDE, 0xC9 };
    return *(const uint8_t *)REMOVAL_JUMP == 0x75 && !memcmp((void *)REFILL_STEP, refill_code, sizeof refill_code)
        && *(const uint8_t *)FRAME_CALL == 0xE8 && call_target(FRAME_CALL) == NITROUS_CONTROL
        && *(const uint8_t *)REFILL_EFFECT_CALL == 0xE8 && call_target(REFILL_EFFECT_CALL) == DO_NITRO_EFFECT
        && *(const uint8_t *)AFTER_HUD_CALL == 0xE8;
}

static int install(void)
{
    static const uint8_t always_jump = 0xEB;
    /* fmul dword [0]; fstp st(1): the game adds nothing to the charge, because we do it in refill. */
    uint8_t refill_code[8] = { 0xD8, 0x0D, 0, 0, 0, 0, 0xDD, 0xD9 };
    const float *rate = &g_no_refill_by_the_game;
    memcpy(refill_code + 2, &rate, 4);
    g_after_hud = (Draw)call_target(AFTER_HUD_CALL);
    return write_code(REMOVAL_JUMP, &always_jump, 1) && write_code(REFILL_STEP, refill_code, sizeof refill_code)
        && redirect_call(FRAME_CALL, (const void *)each_frame) && redirect_call(REFILL_EFFECT_CALL, (const void *)refill_effect)
        && redirect_call(AFTER_HUD_CALL, (const void *)after_hud);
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
        write_log("App Recipes Nitro Refill " VERSION ": active. One shot comes back every %.0f seconds.", REFILL_SECONDS);
    return TRUE;
}
