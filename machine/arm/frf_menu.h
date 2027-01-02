/* The settings menu: what it holds, how it is walked, how it is drawn.
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Included by aga_hvs.c, and by tests/menu_preview.c with everything it calls
 * stubbed: so every page can be looked at without a Pi. No hardware access in
 * this file. Follows our Pi 4 menu, R164/R165, which was the first over RTG.
 */
#ifndef FRF_MENU_H
#define FRF_MENU_H
#include "frf_canvas.h"

/* For a Kickstart without Topaz: font8x8_basic by Daniel Hepper, public domain
   (after IBM's public-domain VGA font). ASCII 0x20-0x7E, leftmost pixel on top. */
static const uint8_t fallback_font[95][8] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},   /* ' ' */
    {0x18,0x3C,0x3C,0x18,0x18,0x00,0x18,0x00},   /* '!' */
    {0x6C,0x6C,0x00,0x00,0x00,0x00,0x00,0x00},   /* '"' */
    {0x6C,0x6C,0xFE,0x6C,0xFE,0x6C,0x6C,0x00},   /* '#' */
    {0x30,0x7C,0xC0,0x78,0x0C,0xF8,0x30,0x00},   /* '$' */
    {0x00,0xC6,0xCC,0x18,0x30,0x66,0xC6,0x00},   /* '%' */
    {0x38,0x6C,0x38,0x76,0xDC,0xCC,0x76,0x00},   /* '&' */
    {0x60,0x60,0xC0,0x00,0x00,0x00,0x00,0x00},   /* "'" */
    {0x18,0x30,0x60,0x60,0x60,0x30,0x18,0x00},   /* '(' */
    {0x60,0x30,0x18,0x18,0x18,0x30,0x60,0x00},   /* ')' */
    {0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00},   /* '*' */
    {0x00,0x30,0x30,0xFC,0x30,0x30,0x00,0x00},   /* '+' */
    {0x00,0x00,0x00,0x00,0x00,0x30,0x30,0x60},   /* ',' */
    {0x00,0x00,0x00,0xFC,0x00,0x00,0x00,0x00},   /* '-' */
    {0x00,0x00,0x00,0x00,0x00,0x30,0x30,0x00},   /* '.' */
    {0x06,0x0C,0x18,0x30,0x60,0xC0,0x80,0x00},   /* '/' */
    {0x7C,0xC6,0xCE,0xDE,0xF6,0xE6,0x7C,0x00},   /* '0' */
    {0x30,0x70,0x30,0x30,0x30,0x30,0xFC,0x00},   /* '1' */
    {0x78,0xCC,0x0C,0x38,0x60,0xCC,0xFC,0x00},   /* '2' */
    {0x78,0xCC,0x0C,0x38,0x0C,0xCC,0x78,0x00},   /* '3' */
    {0x1C,0x3C,0x6C,0xCC,0xFE,0x0C,0x1E,0x00},   /* '4' */
    {0xFC,0xC0,0xF8,0x0C,0x0C,0xCC,0x78,0x00},   /* '5' */
    {0x38,0x60,0xC0,0xF8,0xCC,0xCC,0x78,0x00},   /* '6' */
    {0xFC,0xCC,0x0C,0x18,0x30,0x30,0x30,0x00},   /* '7' */
    {0x78,0xCC,0xCC,0x78,0xCC,0xCC,0x78,0x00},   /* '8' */
    {0x78,0xCC,0xCC,0x7C,0x0C,0x18,0x70,0x00},   /* '9' */
    {0x00,0x30,0x30,0x00,0x00,0x30,0x30,0x00},   /* ':' */
    {0x00,0x30,0x30,0x00,0x00,0x30,0x30,0x60},   /* ';' */
    {0x18,0x30,0x60,0xC0,0x60,0x30,0x18,0x00},   /* '<' */
    {0x00,0x00,0xFC,0x00,0x00,0xFC,0x00,0x00},   /* '=' */
    {0x60,0x30,0x18,0x0C,0x18,0x30,0x60,0x00},   /* '>' */
    {0x78,0xCC,0x0C,0x18,0x30,0x00,0x30,0x00},   /* '?' */
    {0x7C,0xC6,0xDE,0xDE,0xDE,0xC0,0x78,0x00},   /* '@' */
    {0x30,0x78,0xCC,0xCC,0xFC,0xCC,0xCC,0x00},   /* 'A' */
    {0xFC,0x66,0x66,0x7C,0x66,0x66,0xFC,0x00},   /* 'B' */
    {0x3C,0x66,0xC0,0xC0,0xC0,0x66,0x3C,0x00},   /* 'C' */
    {0xF8,0x6C,0x66,0x66,0x66,0x6C,0xF8,0x00},   /* 'D' */
    {0xFE,0x62,0x68,0x78,0x68,0x62,0xFE,0x00},   /* 'E' */
    {0xFE,0x62,0x68,0x78,0x68,0x60,0xF0,0x00},   /* 'F' */
    {0x3C,0x66,0xC0,0xC0,0xCE,0x66,0x3E,0x00},   /* 'G' */
    {0xCC,0xCC,0xCC,0xFC,0xCC,0xCC,0xCC,0x00},   /* 'H' */
    {0x78,0x30,0x30,0x30,0x30,0x30,0x78,0x00},   /* 'I' */
    {0x1E,0x0C,0x0C,0x0C,0xCC,0xCC,0x78,0x00},   /* 'J' */
    {0xE6,0x66,0x6C,0x78,0x6C,0x66,0xE6,0x00},   /* 'K' */
    {0xF0,0x60,0x60,0x60,0x62,0x66,0xFE,0x00},   /* 'L' */
    {0xC6,0xEE,0xFE,0xFE,0xD6,0xC6,0xC6,0x00},   /* 'M' */
    {0xC6,0xE6,0xF6,0xDE,0xCE,0xC6,0xC6,0x00},   /* 'N' */
    {0x38,0x6C,0xC6,0xC6,0xC6,0x6C,0x38,0x00},   /* 'O' */
    {0xFC,0x66,0x66,0x7C,0x60,0x60,0xF0,0x00},   /* 'P' */
    {0x78,0xCC,0xCC,0xCC,0xDC,0x78,0x1C,0x00},   /* 'Q' */
    {0xFC,0x66,0x66,0x7C,0x6C,0x66,0xE6,0x00},   /* 'R' */
    {0x78,0xCC,0xE0,0x70,0x1C,0xCC,0x78,0x00},   /* 'S' */
    {0xFC,0xB4,0x30,0x30,0x30,0x30,0x78,0x00},   /* 'T' */
    {0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xFC,0x00},   /* 'U' */
    {0xCC,0xCC,0xCC,0xCC,0xCC,0x78,0x30,0x00},   /* 'V' */
    {0xC6,0xC6,0xC6,0xD6,0xFE,0xEE,0xC6,0x00},   /* 'W' */
    {0xC6,0xC6,0x6C,0x38,0x38,0x6C,0xC6,0x00},   /* 'X' */
    {0xCC,0xCC,0xCC,0x78,0x30,0x30,0x78,0x00},   /* 'Y' */
    {0xFE,0xC6,0x8C,0x18,0x32,0x66,0xFE,0x00},   /* 'Z' */
    {0x78,0x60,0x60,0x60,0x60,0x60,0x78,0x00},   /* '[' */
    {0xC0,0x60,0x30,0x18,0x0C,0x06,0x02,0x00},   /* '\\' */
    {0x78,0x18,0x18,0x18,0x18,0x18,0x78,0x00},   /* ']' */
    {0x10,0x38,0x6C,0xC6,0x00,0x00,0x00,0x00},   /* '^' */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF},   /* '_' */
    {0x30,0x30,0x18,0x00,0x00,0x00,0x00,0x00},   /* '`' */
    {0x00,0x00,0x78,0x0C,0x7C,0xCC,0x76,0x00},   /* 'a' */
    {0xE0,0x60,0x60,0x7C,0x66,0x66,0xDC,0x00},   /* 'b' */
    {0x00,0x00,0x78,0xCC,0xC0,0xCC,0x78,0x00},   /* 'c' */
    {0x1C,0x0C,0x0C,0x7C,0xCC,0xCC,0x76,0x00},   /* 'd' */
    {0x00,0x00,0x78,0xCC,0xFC,0xC0,0x78,0x00},   /* 'e' */
    {0x38,0x6C,0x60,0xF0,0x60,0x60,0xF0,0x00},   /* 'f' */
    {0x00,0x00,0x76,0xCC,0xCC,0x7C,0x0C,0xF8},   /* 'g' */
    {0xE0,0x60,0x6C,0x76,0x66,0x66,0xE6,0x00},   /* 'h' */
    {0x30,0x00,0x70,0x30,0x30,0x30,0x78,0x00},   /* 'i' */
    {0x0C,0x00,0x0C,0x0C,0x0C,0xCC,0xCC,0x78},   /* 'j' */
    {0xE0,0x60,0x66,0x6C,0x78,0x6C,0xE6,0x00},   /* 'k' */
    {0x70,0x30,0x30,0x30,0x30,0x30,0x78,0x00},   /* 'l' */
    {0x00,0x00,0xCC,0xFE,0xFE,0xD6,0xC6,0x00},   /* 'm' */
    {0x00,0x00,0xF8,0xCC,0xCC,0xCC,0xCC,0x00},   /* 'n' */
    {0x00,0x00,0x78,0xCC,0xCC,0xCC,0x78,0x00},   /* 'o' */
    {0x00,0x00,0xDC,0x66,0x66,0x7C,0x60,0xF0},   /* 'p' */
    {0x00,0x00,0x76,0xCC,0xCC,0x7C,0x0C,0x1E},   /* 'q' */
    {0x00,0x00,0xDC,0x76,0x66,0x60,0xF0,0x00},   /* 'r' */
    {0x00,0x00,0x7C,0xC0,0x78,0x0C,0xF8,0x00},   /* 's' */
    {0x10,0x30,0x7C,0x30,0x30,0x34,0x18,0x00},   /* 't' */
    {0x00,0x00,0xCC,0xCC,0xCC,0xCC,0x76,0x00},   /* 'u' */
    {0x00,0x00,0xCC,0xCC,0xCC,0x78,0x30,0x00},   /* 'v' */
    {0x00,0x00,0xC6,0xD6,0xFE,0xFE,0x6C,0x00},   /* 'w' */
    {0x00,0x00,0xC6,0x6C,0x38,0x6C,0xC6,0x00},   /* 'x' */
    {0x00,0x00,0xCC,0xCC,0xCC,0x7C,0x0C,0xF8},   /* 'y' */
    {0x00,0x00,0xFC,0x98,0x30,0x64,0xFC,0x00},   /* 'z' */
    {0x1C,0x30,0x30,0xE0,0x30,0x30,0x1C,0x00},   /* '{' */
    {0x18,0x18,0x18,0x00,0x18,0x18,0x18,0x00},   /* '|' */
    {0xE0,0x30,0x30,0x1C,0x30,0x30,0xE0,0x00},   /* '}' */
    {0x76,0xDC,0x00,0x00,0x00,0x00,0x00,0x00},   /* '~' */
};

static int osd_len(const char *s) { int n = 0; while (s[n]) n++; return n; }
static char *osd_cat(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char *osd_num(char *p, int v)
{
    char t[12];
    int n = 0;
    if (v < 0) { *p++ = '-'; v = -v; }
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v && n < 11);
    while (n) *p++ = t[--n];
    *p = 0;
    return p;
}

#include "../Emu68/src/frf_usb/tinyusb/frf_files.h"
#include "../Emu68/src/frf_usb/frf_usb_serial_midi.h"
extern uint32_t frf_msc_unit_sectors(unsigned i);
extern unsigned frf_msc_mounted(void);
static void fl_short(char *o, const char *s, int max), fl_want(int hdf);   /* frf_menu_files.h */

/* ---- what is in it ------------------------------------------------------- */
enum { OI_SCAN, OI_SHAPE, OI_MASK, OI_LOOK, OI_SIZE, OI_SCALE, OI_BRIGHT, OI_GAMMA, OI_FLICKER,
       OI_SOFT_H, OI_SOFT_V, OI_HUD, OI_SAVE, OI_RGBLOCK, OI_USBDISK,
       OI_DRIVE, OI_BROWSE, OI_DISK1, OI_DISK2, OI_DISK3, OI_DISK4, OI_EJECT, OI_HDFS, OI_HDF1, OI_HDF2, OI_HDF3, OI_HDF4,
       OI_HDW1, OI_HDW2, OI_HDW3, OI_HDW4, OI_HDE1, OI_HDE2, OI_HDE3, OI_HDE4,
       OI_SS_SLOT, OI_SS_WRITE, OI_SS_READ,
       OI_HDMI_VOLUME, OI_OPENWITH, OI_BT, OI_BT_PAD, OI_BT_PAIR, OI_BT_FORGET, OI_MIDI,
       OI_KICK, OI_FIRST, OI_CHIPSET, OI_VIDEO, OI_CHIPRAM, OI_USBDRV, OI_PPC, OI_START, OI_EARLY,
       OI_INTERP, OI_SPEED, OI_GW_INFO, OI_GW_UNIT, OI_GW_SLOT, OI_GW_READ, OI_GW_WRITE, OI_MOUSE, OI_LINK, OI_GPIOJOY,
       OI_I_MACHINE, OI_I_CPU, OI_I_CHIP, OI_I_SCREEN, OI_I_HDMI, OI_I_CLOCK, OI_I_TEMP, OI_I_PPC, OI_I_CORE1, OI_I_POWER, OI_SETSAVE, OI_SETSTD, OI_ALERTS, OI_UPDATE,
       OI_CAT_SYSTEM, OI_CAT_START, OI_CAT_DISPLAY, OI_CAT_DRIVES, OI_CAT_HDF, OI_CAT_FLOPPY, OI_CAT_STATES, OI_CAT_SOUND, OI_CAT_MENU,
       OI_ACT_PAUSE, OI_ACT_RESET, OI_ACT_REBOOT, OI_ACT_OFF, OI_HELP, OI_ABOUT, OI_FILE, OI_N };
static const char *const osd_label[OI_N] = {
    "Scanlines", "Shape", "CRT mask", "Look", "Size", "Scale", "Brightness", "Gamma", "Flicker fixer",
    "Soft H", "Soft V", "Monitor", "Save for this game", "RGB lock", "USB drives",
    "Drive", "ADF files on USB...", "Disk 1", "Disk 2", "Disk 3", "Disk 4", "Eject", "HDF files on USB...", "Hard disk 1", "Hard disk 2", "Hard disk 3", "Hard disk 4",
    "1: writable", "2: writable", "3: writable", "4: writable", "Eject hard disk 1", "Eject hard disk 2", "Eject hard disk 3", "Eject hard disk 4",
    "Slot", "Save state", "Load state",
    "HDMI volume", "Open with", "Bluetooth", "Gamepad", "Pair a gamepad", "Forget them", "USB MIDI",
    "Kickstart", "Start from", "Chipset", "Video", "Chip RAM", "Neptune USB", "PowerPC", "Reset with these", "Early Startup menu",
    "Interpreter", "CPU speed", "Greaseweazle", "Drive", "Copy to or from", "Read the floppy", "Write the floppy", "Mouse", "USB input", "GPIO joysticks",
    "Machine", "CPU", "Chipset", "On screen", "HDMI output", "Pi clock", "Pi temperature", "PowerPC", "USB core", "Pi power", "Save settings", "Forget saved", "Alerts", "Check for updates",
    "System", "Start-up", "Display", "Drives", "Hard disks", "Real floppy", "Save states", "Sound", "Controllers",
    "Pause", "Reset Amiga", "Restart Pi", "Switch off", "Help", "About", "",
};
static const uint8_t menu_left[]     = { OI_CAT_SYSTEM, OI_CAT_START, OI_CAT_DISPLAY, OI_CAT_DRIVES, OI_CAT_HDF, OI_CAT_FLOPPY, OI_CAT_STATES,
                                            OI_CAT_SOUND, OI_CAT_MENU, OI_SETSAVE, OI_ACT_PAUSE, OI_ACT_RESET, OI_ACT_REBOOT, OI_ACT_OFF, OI_HELP, OI_ABOUT };
#define OSD_NCAT 9
#define OSD_CAT_START 1
extern int frf_ppc_on(void), frf_ppc_pending(void);      /* PPC_ExecutionLoop.cpp */
extern volatile int frf_ppc_next;
static const uint8_t rows_system[]  = { OI_I_CPU, OI_I_PPC, OI_I_CORE1, OI_INTERP, OI_SPEED, OI_I_SCREEN, OI_I_HDMI,
                                            OI_I_CLOCK, OI_I_TEMP, OI_I_POWER, OI_MOUSE, OI_ALERTS, OI_UPDATE, OI_HUD };
static const uint8_t rows_start[]   = { OI_KICK, OI_FIRST, OI_CHIPSET, OI_VIDEO, OI_CHIPRAM, OI_USBDRV, OI_PPC, OI_START, OI_EARLY, OI_SETSTD };
static const uint8_t rows_display[] = { OI_RGBLOCK, OI_SCAN, OI_SHAPE, OI_MASK, OI_LOOK, OI_SIZE, OI_SCALE, OI_BRIGHT, OI_GAMMA,
                                            OI_FLICKER, OI_SOFT_H, OI_SOFT_V, OI_SAVE };
static const uint8_t rows_drives[]  = { OI_USBDISK, OI_DRIVE, OI_BROWSE, OI_DISK1, OI_DISK2, OI_DISK3, OI_DISK4, OI_EJECT };
static const uint8_t rows_hdf[]     = { OI_HDFS, OI_HDF1, OI_HDW1, OI_HDE1, OI_HDF2, OI_HDW2, OI_HDE2, OI_HDF3, OI_HDW3, OI_HDE3, OI_HDF4, OI_HDW4, OI_HDE4 };
static const uint8_t rows_floppy[]  = { OI_GW_INFO, OI_GW_UNIT, OI_GW_SLOT, OI_GW_READ, OI_GW_WRITE };
static const uint8_t rows_states[]  = { OI_SS_SLOT, OI_SS_WRITE, OI_SS_READ };
static const uint8_t rows_sound[]   = { OI_HDMI_VOLUME };
static const uint8_t rows_menu[]    = { OI_OPENWITH, OI_BT, OI_BT_PAD, OI_BT_PAIR, OI_BT_FORGET, OI_GPIOJOY, OI_MIDI, OI_LINK };
extern int frf_gpio_joy_stuck(void); extern int frf_gpio_joy_on(void); extern void frf_gpio_joy_set(int on);      /* frf_gpio_joy.h */
static const struct { const uint8_t *rows; int n; } osd_cats[OSD_NCAT] = {
    { rows_system, sizeof rows_system }, { rows_start, sizeof rows_start }, { rows_display, sizeof rows_display },
    { rows_drives, sizeof rows_drives }, { rows_hdf, sizeof rows_hdf }, { rows_floppy, sizeof rows_floppy },
    { rows_states, sizeof rows_states },
    { rows_sound, sizeof rows_sound },   { rows_menu, sizeof rows_menu },
};
static int osd_readonly(int it) { return (it >= OI_I_MACHINE && it <= OI_I_POWER) || it == OI_GW_INFO || it == OI_MOUSE || it == OI_LINK || it == OI_ALERTS || it == OI_BT || it == OI_BT_PAD || it == OI_MIDI || it == OI_USBDISK; }
static int osd_is_action(int it) { return it == OI_SAVE || it == OI_SETSTD || it == OI_BROWSE || (it >= OI_HDFS && it <= OI_HDF4) || (it >= OI_HDE1 && it <= OI_HDE4) || (it >= OI_DISK1 && it <= OI_EJECT) || it == OI_SS_WRITE || it == OI_SS_READ || it == OI_START || it == OI_EARLY || it == OI_GW_READ || it == OI_GW_WRITE || it == OI_BT_PAIR || it == OI_BT_FORGET || it == OI_UPDATE; }

static const char *update_row(void);
static volatile int osd_open, osd_row, osd_level, osd_cat_row, osd_help;
static volatile int osd_confirm;               /* the action waiting for a second Enter */
static volatile int osd_saved, hud_on;
static volatile int osd_ss_slot = 1;
static volatile unsigned osd_ss_asked;
static volatile int osd_ss_load;
static volatile int osd_drive;                 /* the drive the disk rows go to */
static volatile int osd_disk_msg;              /* 1 not inserted, 2 unsaved writes in the drive */
/* how it opens (Chipset menu, $5288-$528B): 0 off, 1 the key, 2 also a USB
   pad's Select, 3 also with a stick (fire + second button held for two
   seconds, or Up Down Up Down with fire) */
static volatile int osd_mode = 2;

static const uint8_t *osd_rows(int *n)
{
    if (!osd_level) { *n = (int)sizeof menu_left; return menu_left; }
    int c = osd_cat_row < OSD_NCAT ? osd_cat_row : 0;
    *n = osd_cats[c].n;
    return osd_cats[c].rows;
}
static int menu_item(void) { int n; const uint8_t *r = osd_rows(&n); return r[osd_row < n ? osd_row : 0]; }

/* ---- the values as text --------------------------------------------------- */
static const char *const size_names[5]  = { "Full", "720x272", "640x256", "Custom", "Auto" };
static const char *const look_names[3]  = { "Sharp", "Smooth", "TV" };
static const char *const shape_names[6] = { "Even", "Crisp", "Whole", "Whole fill", "Beam", "Beam fill" };
static const char *const scale_names[8] = { "4:3", "Integer", "Fill", "5:4", "16:9", "16:10", "21:9", "32:9" };
static const char *const gamma_names[3] = { "Exact", "CRT", "Lighter" };
static const char *const interp_names[3] = { "Off", "When cache is off", "Always" };
/* million instructions a second; what such a machine manages, not its clock */
#define OSD_NSPEED 8
static const struct { const char *name; uint32_t ips; } cpu_speeds[OSD_NSPEED] = {
    { "Full", 0 }, { "68060, 50 MHz", 40000000 }, { "68040, 25 MHz", 19000000 }, { "68030, 50 MHz", 10000000 },
    { "68030, 25 MHz", 5000000 }, { "A1200, Fast RAM", 2800000 }, { "A1200", 1400000 }, { "A500", 700000 },
};
static const char *const gw_units[5] = { "A (PC cable)", "B (PC cable)", "DS0", "DS1", "DS2" };
static const int bright_pct[5] = { 100, 110, 120, 135, 150 };

static const char *game_text(void), *game_note(void);            /* frf_settings.h */
static void game_save(void);
static void alerts_text(int row, char *buf, int max);           /* frf_settings.h; -1: the one line for the menu */
static void osd_value_text(int item, char *buf)
{
    int v = osd_value(item);
    const char *s = "";
    char *p = buf;
    *buf = 0;
    switch (item) {
    case OI_SCAN: case OI_MASK: case OI_SOFT_H: case OI_SOFT_V:
        if (v <= 0) { s = "Off"; break; }
        p = osd_num(p, item == OI_MASK ? 25 * v : v); osd_cat(p, "%"); return;
    case OI_SHAPE:   s = shape_names[v >= 0 && v < 6 ? v : 0]; break;
    case OI_LOOK:    s = look_names[v >= 0 && v < 3 ? v : 1]; break;
    case OI_SIZE:    s = size_names[v >= 0 && v < 5 ? v : 0]; break;
    case OI_SCALE:   s = scale_names[v & 7]; break;
    case OI_BRIGHT:  p = osd_num(p, bright_pct[v >= 0 && v < 5 ? v : 0]); osd_cat(p, "%"); return;
    case OI_GAMMA:   s = gamma_names[v >= 0 && v < 3 ? v : 0]; break;
    case OI_FLICKER: case OI_HUD: case OI_RGBLOCK: case OI_GPIOJOY: s = v ? "On" : "Off"; break;
    case OI_USBDISK: {                     /* which drives, and how many of their partitions AmigaOS was given */
        unsigned n = 0;
        if (frf_usb_now) { s = "Neptune has them"; break; }
        for (unsigned i = 0; i < 8u; i++) {
            const uint32_t t = frf_msc_unit_sectors(i) / 209716u;          /* tenths of a GB, as 2^30 */
            if (!t || n == 3u) continue;
            if (n++) p = osd_cat(p, " + ");
            p = osd_num(p, (int)(t / 10u)); p = osd_cat(p, "."); p = osd_num(p, (int)(t % 10u));
        }
        if (!n) { s = "None"; break; }
        p = osd_cat(p, " GB: "); p = osd_num(p, (int)frf_msc_mounted()); osd_cat(p, " partitions");
        return;
    }
    case OI_ALERTS:  alerts_text(-1, buf, 33); return;
    case OI_UPDATE:  s = update_row(); break;
    case OI_SAVE:    s = game_text(); break;
    case OI_DRIVE:
        p = osd_cat(p, v ? "DF1: " : "DF0: ");
        if (osd_disk_msg == 2) s = "unsaved, not changed";
        else if (osd_disk_msg == 1) s = "could not insert";
        else if (!aga_disk_drive_present(v)) s = "empty";
        else {
            int k = aga_disk_drive_slot(v);
            if (!k) s = "disk inserted";
            else { p = osd_cat(p, "disk "); osd_num(p, k); return; }
        }
        osd_cat(p, s);
        return;
    case OI_DISK1: case OI_DISK2: case OI_DISK3: case OI_DISK4: {
        int k = item - OI_DISK1;
        if (!aga_disk_slot_available(k)) { s = "-"; break; }
        for (int d = 0; d < 2; d++)
            if (aga_disk_drive_present(d) && aga_disk_drive_slot(d) == k + 1) p = osd_cat(p, d ? "[DF1] " : "[DF0] ");
        char name[32];
        osd_cat(p, aga_disk_slot_name(k, name, sizeof name) ? name : "disk image");
        return;
    }
    case OI_EJECT:   s = ""; break;
    case OI_SS_SLOT: p = osd_num(p, v); osd_cat(p, osd_state_used(v - 1) ? "  (used)" : "  (empty)"); return;
    case OI_SS_WRITE: case OI_SS_READ: s = osd_state_text(item == OI_SS_READ); break;
    case OI_HDMI_VOLUME: {
        static const int pc[5] = { 100, 150, 200, 300, 400 };
        if (v < 0) { s = "Mute"; break; }
        p = osd_num(p, pc[v < 5 ? v : 2]); osd_cat(p, "%"); return;
    }
    case OI_KICK:    s = frf_kicks && v >= 0 && v < frf_kicks ? frf_kick[v].name : "The only one on the card"; break;
    case OI_FIRST:   s = v <= 0 ? "As the drives say" : v == 1 ? "DF0 (floppy)" : frf_boot_drive_name(v - 2); break;
    case OI_CHIPSET: s = frf_chipset_name[v % 3u]; break;
    case OI_VIDEO:   s = frf_video_name[v % 3u]; break;
    case OI_CHIPRAM: s = frf_chip_name[v % 3u]; break;
    case OI_PPC:     s = frf_ppc_on() ? v ? "On (experimental)" : "Off after a reset" : v ? "On after a reset" : "Off"; break;
    case OI_USBDRV:  s = frf_usb_now ? v ? "On (experimental)" : "Off after power-off" : v ? "On after a reset" : "Off"; break;
    case OI_HDF1: case OI_HDF2: case OI_HDF3: case OI_HDF4: {
        const struct frf_hdf *h = &frf_files.hdf[item - OI_HDF1];
        if (!h->on) { s = "-"; break; }
        char name[40];
        fl_short(name, h->name, h->boot ? 26 : 34);
        p = osd_cat(p, name); if (h->boot) osd_cat(p, " (start)");
        return;
    }
    case OI_MIDI:
        s = frf_usb_now ? "Neptune has it" : !frf_midi_link.present ? "None plugged in" : frf_midi_link.listening ? "On the serial port, in use" : "On the serial port"; break;
    case OI_INTERP:  s = interp_names[v >= 0 && v < 3 ? v : 0]; break;
    case OI_SPEED:   s = cpu_speeds[v >= 0 && v < OSD_NSPEED ? v : 0].name; break;
    case OI_GW_UNIT: s = gw_units[v >= 0 && v < 5 ? v : 0]; break;
    case OI_GW_SLOT: {
        char name[32];
        p = osd_cat(p, "Disk "); p = osd_num(p, v + 1);
        if (!aga_disk_slot_available(v)) { osd_cat(p, " (free)"); return; }
        if (aga_disk_slot_name(v, name, sizeof name)) { name[15] = 0; p = osd_cat(p, ": "); osd_cat(p, name); }
        return;
    }
    case OI_GW_INFO: osd_gw_text(buf); return;
    case OI_MOUSE:   osd_mouse_text(buf); return;
    case OI_LINK:    osd_link_text(buf); return;
    case OI_BT:      s = frf_bt_text(0); break;
    case OI_BT_PAD:  s = frf_bt_text(1); break;
    case OI_OPENWITH: s = v >= 3 ? "Keys, pad and joystick" : v == 2 ? "Keys and pad" : "Keys only"; break;
    case OI_I_MACHINE: case OI_I_CPU: case OI_I_CHIP: case OI_I_SCREEN: case OI_I_HDMI: case OI_I_CLOCK:
    case OI_I_TEMP: case OI_I_PPC: case OI_I_CORE1: case OI_I_POWER: osd_info_text(item, buf); return;
    default: break;
    }
    osd_cat(p, s);
}

static const char *osd_no_rtg_note(void);

/* ---- walking it ------------------------------------------------------------
   Core 0: keys straight (outside the chipset's lock), port 1 inside it - so
   what a pad changes is queued and done at the next 68k I/O access. */
static int osd_by_pad;
static void osd_apply(int item, int dir) { if (osd_by_pad) osd_queue(item, dir); else osd_change(item, dir); }
static volatile int set_shown;                  /* frf_settings.h: the menu tells how saving went */
static const char *set_note(void);
static void osd_calm(void) { osd_confirm = 0; osd_disk_msg = 0; set_shown = 0; }

/* a newer version, from GitHub through AmigaOS (frf_settings.h) */
static void update_open(void);
static int update_go(void);                     /* its button; 1: restart the Pi */
static const char *update_button(void);         /* 0: nothing to do now */
static void update_text(int row, char *buf, int max);
static const char *update_row(void);
#define UPDATE_LINES 13
#define UB_X (LX + 10)
#define UB_Y (MH - 30)
#define UB_W 200
static volatile int fl_open;                    /* the list of files (frf_menu_files.h) */
static void fl_show(void);
static void fl_step(int d);
static void fl_choose(void);

/* osd_help: 1 the keys, from 2 on the pages of "About" */
#define HELP_ALERTS 100
#define HELP_UPDATE 101
#include "../Emu68/include/frf_versions.h"
#define ABOUT_PAGES 5
static int about_turn(int d)                   /* 0: it is not open */
{
    int p = osd_help + d;
    if (osd_help < 2 || osd_help >= HELP_ALERTS) return 0;
    osd_help = p < 2 ? 2 : p > ABOUT_PAGES + 1 ? ABOUT_PAGES + 1 : p;
    return 1;
}
static void about_on(void) { if (osd_help < 2 || osd_help > ABOUT_PAGES) osd_help = 0; else osd_help++; }

static void osd_show(int cat)                  /* -1: the areas, else straight into one */
{
    osd_help = 0; fl_open = 0;
    osd_level = cat >= 0;
    if (cat >= 0) { osd_cat_row = cat; osd_row = 0; }
    else osd_row = osd_cat_row;
    osd_set_open(1);
}
static void menu_step(int d)
{
    int n;
    if (frf_off) return;
    osd_rows(&n);
    osd_calm();
    if (about_turn(d)) return;
    if (osd_help) { osd_help = 0; return; }
    if (fl_open) { fl_step(d); return; }
    osd_row = (osd_row + d + n) % n;
}
static void menu_leave(void)
{
    if (frf_off) { frf_switch_off(0); return; }
    osd_calm();
    if (osd_help) { osd_help = 0; return; }
    if (fl_open) { fl_open = 0; return; }
    if (!osd_level) { osd_set_open(0); return; }
    osd_level = 0;
    osd_row = osd_cat_row;
}
static void menu_choose(void)
{
    int it = menu_item();
    if (frf_off) { if (frf_off == 2) frf_switch_off(1); return; }
    if (osd_help == HELP_UPDATE) { if (update_go()) osd_apply(OI_ACT_REBOOT, +1); return; }
    if (osd_help) { about_on(); return; }
    if (fl_open) { fl_choose(); return; }
    if (!osd_level && osd_row < OSD_NCAT) { osd_calm(); osd_cat_row = osd_row; osd_level = 1; osd_row = 0; return; }
    if (it == OI_HELP) { osd_help = 1; return; }
    if (it == OI_ABOUT) { osd_help = 2; return; }
    if (it == OI_BROWSE || it == OI_HDFS) { osd_calm(); fl_want(it == OI_HDFS); fl_show(); return; }
    if (it == OI_SAVE) { game_save(); return; }
    if (it == OI_ALERTS) { osd_help = HELP_ALERTS; return; }
    if (it == OI_UPDATE) { osd_calm(); osd_help = HELP_UPDATE; update_open(); return; }
    if (osd_readonly(it)) return;
    if ((it == OI_ACT_RESET || it == OI_ACT_REBOOT || it == OI_ACT_OFF || it == OI_SETSTD || (it == OI_GW_WRITE && !osd_gw_busy()) || (it >= OI_HDE1 && it <= OI_HDE4 && frf_files.hdf[it - OI_HDE1].on && frf_files.hdf[it - OI_HDE1].todo != 2)) && osd_confirm != it) { osd_confirm = it; return; }
    if (it == OI_GW_WRITE || it == OI_SETSTD || (it >= OI_HDE1 && it <= OI_HDE4)) osd_confirm = 0;
    osd_apply(it, +1);
}
static void menu_adjust(int d)
{
    int it = menu_item();
    if (frf_off) return;
    if (osd_help) { about_turn(d); return; }
    if (fl_open) { fl_step(d * 12); return; }                      /* a page */
    if (!osd_level) { if (d > 0 && osd_row < OSD_NCAT) menu_choose(); return; }
    /* Left leaves a row that has nothing to change */
    if (osd_readonly(it) || osd_is_action(it)) { if (d < 0) menu_leave(); return; }
    osd_apply(it, d);
}

/* ---- Topaz, out of the Kickstart that is running ----------------------------
   graphics.library's ROM font: a TextFont with YSize 8, XSize 8, LoChar 32 and
   its pointers into the ROM. Read, checked, copied - nothing of it is in this
   file. A ROM without one keeps the font above. */
static uint8_t osd_topaz[95][8];
static const uint8_t (*osd_glyphs)[8] = fallback_font;
static uint32_t rom16(const uint8_t *p) { return ((uint32_t)p[0] << 8) | p[1]; }
static uint32_t rom32(const uint8_t *p) { return (rom16(p) << 16) | rom16(p + 2); }
static int osd_font_from_rom(const uint8_t *rom, uint32_t base, uint32_t size)
{
    for (uint32_t o = 0; o + 24 <= size; o += 2) {
        const uint8_t *t = rom + o;                    /* tf_YSize, Style, Flags, XSize, Baseline, BoldSmear, Accessors, Lo, Hi */
        if (rom16(t) != 8 || t[2] || rom16(t + 4) != 8 || rom16(t + 6) != 6 || rom16(t + 8) != 1 || t[12] != 32 || t[13] < 126) continue;
        uint32_t data = rom32(t + 14) - base, mod = rom16(t + 18), loc = rom32(t + 20) - base;
        if (!mod || mod > 512 || data >= size || loc >= size || data + 8 * mod > size || loc + 95 * 4 > size) continue;
        int ok = 1;
        for (int c = 0; c < 95 && ok; c++) {
            uint32_t bit = rom16(rom + loc + 4 * (uint32_t)c), w = rom16(rom + loc + 4 * (uint32_t)c + 2);
            if (w > 8 || bit + w > 8 * mod) { ok = 0; break; }
            for (uint32_t y = 0; y < 8; y++) {
                uint8_t v = 0;
                for (uint32_t x = 0; x < w; x++) {
                    uint32_t b = bit + x;
                    if (rom[data + y * mod + b / 8] & (0x80 >> (b & 7))) v |= (uint8_t)(0x80 >> x);
                }
                osd_topaz[c][y] = v;
            }
        }
        uint32_t a = 0, sp = 0;
        for (int y = 0; y < 8; y++) { a |= osd_topaz['A' - 32][y]; sp |= osd_topaz[0][y]; }
        if (ok && a && !sp) { osd_glyphs = osd_topaz; return 1; }
    }
    return 0;
}

/* ---- drawing: a Workbench window --------------------------------------------
   Everything has a fixed place, so the mouse finds a gadget by the same
   numbers that draw it. The window is MW x MH hires pixels. */
#define MW 640
#define MH 260
#define TITLE_H  11
#define LX 14                                   /* the areas: a list */
#define LY 19
#define LW 128
#define LROW 11
#define BY (LY + OSD_NCAT * LROW + 4 + 6)       /* the buttons under it */
#define BSTEP 14
#define RX 156                                  /* the rows of an area */
#define RSTEP 14
#define GH 12
#define GX 300                                  /* their gadgets */
#define GW (MW - 14 - GX)
#define SW 240                                  /* a slider's trough */
#define CLOSE_W 20
#define DEPTH_W 24
enum { G_NONE, G_CLOSE, G_DEPTH, G_TITLE, G_LEFT = 16, G_ROW = 48 };
static volatile int osd_press, osd_glass;            /* the gadget held down; the window see-through */

/* two hires pixels are about as wide as one line is high */
static void wb_bevel(const struct canvas *c, int x, int y, int w, int h, int up)
{
    int a = up ? PEN_WHITE : PEN_BLACK, b = up ? PEN_BLACK : PEN_WHITE;
    cv_rect(c, x, y, w - 1, 1, a);
    cv_rect(c, x, y + 1, 2, h - 2, a);  cv_rect(c, x, y + h - 1, 1, 1, a);
    cv_rect(c, x + 1, y + h - 1, w - 1, 1, b);
    cv_rect(c, x + w - 2, y + 1, 2, h - 2, b); cv_rect(c, x + w - 1, y, 1, 1, b);
}
static void wb_box(const struct canvas *c, int x, int y, int w, int h, int up, int fill)
{
    cv_rect(c, x, y, w, h, fill);
    wb_bevel(c, x, y, w, h, up);
}
static void wb_textn(const struct canvas *c, int x, int y, const char *s, int max, int pen) { cv_text(c, osd_glyphs, x, y, s, max, pen); }
static void osd_text(const struct canvas *c, int x, int y, const char *s, int pen) { cv_text(c, osd_glyphs, x, y, s, 80, pen); }
/* FRF with its first F the other way round, in the menu's own letters */
static void osd_brand(const struct canvas *c, int x, int y)
{
    uint16_t f[8];
    for (int r = 0; r < 8; r++) {
        f[r] = 0;
        for (int k = 0; k < 8; k++) if (osd_glyphs['F' - 0x20][r] >> k & 1) f[r] |= (uint16_t)(0x100u << (7 - k));
    }
    cv_bits(c, x - 2, y, f, 8, 8, PEN_WHITE);
    osd_text(c, x + 8, y, "RF", PEN_WHITE);
}
static void wb_button(const struct canvas *c, int x, int y, int w, const char *s, int down, int focus)
{
    wb_box(c, x, y, w, GH, !down, down || focus ? PEN_BLUE : PEN_GREY);
    int n = osd_len(s), max = (w - 8) / 8;
    if (n > max) n = max;
    wb_textn(c, x + (w - n * 8) / 2, y + 2, s, max, down || focus ? PEN_WHITE : PEN_BLACK);
}

/* which gadget a row has */
enum { K_TEXT, K_CYCLE, K_SLIDER, K_CHECK, K_BUTTON, K_DISK };
static int osd_kind(int it)
{
    switch (it) {
    case OI_SCAN: case OI_MASK: case OI_BRIGHT: case OI_SOFT_H: case OI_SOFT_V: case OI_HDMI_VOLUME: return K_SLIDER;
    case OI_FLICKER: case OI_HUD: case OI_RGBLOCK: case OI_GPIOJOY: case OI_HDW1: case OI_HDW2: case OI_HDW3: case OI_HDW4: return K_CHECK;
    case OI_HDE1: case OI_HDE2: case OI_HDE3: case OI_HDE4: return K_BUTTON;
    case OI_SAVE: case OI_SETSTD: case OI_BROWSE: case OI_HDFS: case OI_EJECT: case OI_START: case OI_EARLY: case OI_SS_WRITE: case OI_SS_READ: case OI_GW_READ: case OI_GW_WRITE: case OI_BT_PAIR: case OI_BT_FORGET: case OI_UPDATE: return K_BUTTON;
    case OI_DISK1: case OI_DISK2: case OI_DISK3: case OI_DISK4: return K_DISK;
    }
    return osd_readonly(it) ? K_TEXT : K_CYCLE;
}
/* a slider's steps: one per change Left or Right makes */
static int osd_steps(int it) { return it == OI_SOFT_H || it == OI_SOFT_V ? 11 : it == OI_HDMI_VOLUME ? 6 : 5; }
static int osd_step(int it)
{
    int v = osd_value(it), n = osd_steps(it);
    v = it == OI_SCAN ? (v + 24) / 25 : it == OI_SOFT_H || it == OI_SOFT_V ? v / 10 : it == OI_HDMI_VOLUME ? v + 1 : v;
    return v < 0 ? 0 : v >= n ? n - 1 : v;
}
static void osd_step_to(int it, int want)
{
    for (int i = 0; i < 12; i++) {
        int s = osd_step(it);
        if (s == want) return;
        osd_change(it, want > s ? 1 : -1);
        if (osd_step(it) == s) return;
    }
}

#include "frf_menu_files.h"

static const char *const osd_help_text[] = {
    "F12, Ctrl F9     this menu",
    "F12 at power-on  Kickstart and start-up drive",
    "Ctrl Shift F12   just after a reset: Early Startup",
    "Shift F12, Pause stops the Amiga, and goes on",
    "Ctrl LShift F1-4 disk 1-4 into DF0",
    "Ctrl Amiga Amiga reset the Amiga (also Ctrl LAlt F11)",
    "Ctrl LShift F11  restart the Pi",
    "Cursor keys, Enter, Esc - or the mouse. Right button: back.",
    "The gadget at the top right makes the window see-through.",
    "Drag the title bar to move it.",
};
#define ABOUT_LINES 14
#define ABOUT_BANNER (FRF_LOGO_H + 4)          /* on the first page, over 14 - 5 lines */
static const char *const about_title[ABOUT_PAGES] = { "About EMU68AGA", "How it works", "How the PowerPC fits in", "History", "Copyright and licences" };
static const char *const about_text[ABOUT_PAGES][ABOUT_LINES] = { {
    "Processor  Emu68 " FRF_EMU68_VERSION " (" FRF_EMU68_COMMIT "), Michal Schulz",
    "Chipset    AGA-Storm " FRF_AGASTORM_VERSION ", selected parts, Astair86",
    "PowerPC    from Emu68 " FRF_EMU68_VERSION ", powerpc.library " FRF_PPCLIB_VERSION,
    "",
    "A complete AGA Amiga in software, on a Raspberry Pi alone:",
    "no Amiga, no PiStorm adapter, no other operating system.",
    "",
    "github.com/futureretrofusion/EMU68AGA-Bare-Metal",
    "futureretrofusion1984@gmail.com",
}, {
    "The Pi starts this program and nothing else; there is no",
    "Linux under it. Its four processor cores share the work:",
    "",
    "Core 0  The 68040. Emu68 translates Amiga code into ARM",
    "        code and keeps the result, so it runs very fast.",
    "Core 1  USB and Bluetooth: keyboard, mouse, pads, drives.",
    "Core 2  The HDMI sound's upkeep - or the PowerPC.",
    "Core 3  The chipset: picture, blitter, copper and sound.",
    "",
    "When a program uses a chipset register, the ARM catches it",
    "and our software chipset answers instead of a real one.",
    "HDMI shows its picture, or the RTG Workbench. This menu is",
    "a layer of its own over both, so it also opens in games.",
    "",
}, {
    "A Pi 3 has four cores, and all four had a job already.",
    "This is how the PowerPC still got one of its own:",
    "",
    "- Core 2 only had the HDMI sound's upkeep, a small job.",
    "  Core 1 now does it between its USB work.",
    "- That leaves core 2 free. Emu68 " FRF_EMU68_VERSION " translates PowerPC",
    "  code into ARM code there, next to the running 68040.",
    "- 32 MB of memory are set aside for the translated code.",
    "- The two call each other through an Amiga interrupt.",
    "  powerpc.library is built in, for WarpOS programs.",
    "",
    "Switched off in Start-up, everything goes back as it was.",
    "Only WarpOS programs use it. Games do not get faster.",
    "",
}, {
    "Before     Emu68 and AGA-PiStorm run on a Pi inside a real",
    "           Amiga. We set out to do it without the Amiga.",
    "18 Oct 26  Version 0.1 Alpha, for the Pi 3: the first test",
    "           build. A keyboard works; mouse and pads do not.",
    "23 Oct 26  0.10.40a: USB gamepads work on real hardware.",
    " 3 Nov 26  0.10.44: the stable Pi 3 version.",
    "11 Nov 26  The first preview for the Pi 4.",
    "10 Dec 26  1.124: a clean RTG Workbench on the Pi 3.",
    "16 Dec 26  1.125: keyboard and mouse through USB hubs.",
    "25 Dec 26  The Pi 5 version, with USB working.",
    "26 Dec 26  1.128 for the Pi 3: save states, this menu,",
    "           Greaseweazle, disks from USB.",
    "28 Dec 26  Emu68 26.0 is the new processor.",
    "29 Dec 26  WarpOS programs run: a PowerPC, on a Pi 3.",
}, {
    "Copyright (C) 2026 Future Retro Fusion, for our own work.",
    "Free software under the GNU GPL version 2. No warranty.",
    "",
    "It stands on the work of others, who keep their copyright:",
    "Emu68       Michal Schulz and contributors (MPL 2.0)",
    "AGA-Storm   Astair86 and contributors (GPL 2)",
    "UAE, WinUAE Bernd Schmidt, Alessandro Bissacco, Toni Wilen",
    "PiStorm     Claude Schwarz and contributors",
    "TinyUSB     Ha Thach and contributors (MIT)",
    "",
    "Source, licences and all credits are on our GitHub page.",
    "Please support the original projects too.",
    "Kickstart and AmigaOS are not included; they belong to their",
    "owners.",
} };
static const char *osd_note(int area)
{
    int it = osd_level ? menu_item() : -1;
    if (frf_paused) return "Paused. Shift F12 goes on, too.";
    const char *rtg = osd_no_rtg_note();
    if (rtg) return rtg;
    if (it == OI_SAVE) return game_note();
    if (area == OI_CAT_START) {
        if (frf_boot_holding()) return "The Amiga waits for you. Choose, then start it.";
        if (it == OI_KICK && !frf_kicks) return "Put several on the card to choose from them.";
        if (it == OI_FIRST && !frf_kick_hooked) return "This Kickstart does not tell its drives.";
        if (it == OI_USBDRV && frf_usb_now) {
            extern const char *frf_lend_text(void);
            const char *l = frf_lend_text();
            if (l) return l;
        }
        if (it == OI_PPC) return frf_ppc_pending() ? "Changed: the next reset takes it over." : "For WarpOS programs. No save states while it is on.";
        if (it == OI_USBDRV) return frf_usb_next ? "Experimental: AmigaOS drives USB." : "Neptune: AmigaOS drives USB. No USB MIDI, no .hdf.";
        if (osd_rate_note()) return osd_rate_note();
        if (frf_usb_pending() || frf_ppc_pending() || frf_machine_pending() || (frf_kicks && frf_kick_next != frf_kick_now)) return "Changed: the next reset takes it over.";
        return "\"Save settings\" keeps them over power-off.";
    }
    if (it == OI_RGBLOCK) return "HDMI stays on the Amiga (AGA) picture, never RTG.";
    if (it == OI_GPIOJOY && frf_gpio_joy_stuck()) {
        static char t[56]; char *p = osd_cat(t, "GPIO "); p = osd_num(p, frf_gpio_joy_stuck());
        osd_cat(p, " reads as pressed all the time: ignored."); return t;
    }
    if (it == OI_GPIOJOY) return "Joysticks wired to the Pi's pins. 3.3 V only.";
    if (it == OI_USBDISK) return "Partitions: mounted at the last reset.";
    if (area == OI_CAT_DISPLAY) {
        if (osd_rtg_screen()) return "For Amiga (AGA) screens, not the RTG Workbench";
        if (it == OI_SCAN || it == OI_SHAPE) return osd_scan_note();
        return 0;
    }
    if (area == OI_CAT_HDF) {
        if (it >= OI_HDF1 && it <= OI_HDF4) return "Enter: start from it or not. Then reset the Amiga.";
        if (it >= OI_HDW1 && it <= OI_HDW4) return frf_files.hdf[it - OI_HDW1].todo ? "As soon as nothing is read or written for 3 seconds." : "May AmigaOS write to it? \"Save settings\" keeps it.";
        if (it >= OI_HDE1 && it <= OI_HDE4) return frf_files.hdf[it - OI_HDE1].todo == 2 ? "Once nothing is read or written for 3 seconds." : "Close its windows and programs first.";
        return "On a FAT32 or exFAT stick. In a folder \"HDF\": used by themselves.";
    }
    if (area == OI_CAT_DRIVES)  return "All disks go in write-protected.";
    if (area == OI_CAT_FLOPPY)  return osd_gw_busy() ? "Do not take the disk out." : "AmigaDOS disks, 880 KB, by Greaseweazle on USB.";
    { if (it == OI_I_PPC) return "Switch it on or off in Start-up.";
      if (it == OI_I_CORE1) return "Longest USB round and HDMI sound step, last 2 seconds.";
      if (area == OI_CAT_STATES && frf_ppc_on()) return "Not while the PowerPC is on (Start-up)."; }
    if (it == OI_INTERP) return "Slow, for software the JIT cannot run.";
    if (it == OI_BT_PAIR) return "Xbox pad: hold its pair button until it blinks fast.";
    if (it == OI_BT || it == OI_BT_PAD || it == OI_BT_FORGET) return "Pairings are kept until power-off.";
    if (it == OI_SPEED)  return "Slows the CPU down for old games and demos.";
    if (area == OI_CAT_STATES) {
        const char *a = osd_state_text(0), *b = osd_state_text(1);
        return a[0] ? a : b[0] ? b : "WHDLoad games. Kept until the Pi is switched off.";
    }
    return 0;
}
static void osd_draw_row(const struct canvas *c, int x, int y, int r, int it)
{
    static const uint16_t cyc[8] = { 0x7F00, 0xC180, 0xC180, 0xC7E0, 0xC3C0, 0xC180, 0xC180, 0x7F00 };
    static const uint16_t tick[7] = { 0x00C0, 0x0180, 0x0300, 0xC600, 0x6C00, 0x3800, 0x1000 };
    int focus = osd_level && r == osd_row, down = osd_press == G_ROW + r, kind = osd_kind(it);
    int gy = y + LY + r * RSTEP, gx = x + GX;
    char v[80];
    osd_value_text(it, v);
    if (kind == K_BUTTON) {
        const char *l = osd_label[it];
        if (it == OI_GW_READ || it == OI_GW_WRITE) l = osd_gw_busy() ? "Stop" : osd_confirm == it ? "Really?" : l;
        if (it == OI_BT_PAIR && frf_bt_pairing()) l = "Stop";
        if (it == OI_START && frf_boot_holding()) l = "Start the Amiga";
        if (it >= OI_HDE1 && it <= OI_HDE4) { const struct frf_hdf *h = &frf_files.hdf[it - OI_HDE1]; if (osd_confirm == it) l = "Really?"; else if (h->on && h->todo == 2) l = "Waiting..."; }
        wb_button(c, gx, gy, 160, l, down, focus);
        return;
    }
    int lw = osd_len(osd_label[it]) * 8, tx = gx - 10 - lw;
    if (focus) cv_rect(c, tx - 4, gy + 1, lw + 8, 10, PEN_BLUE);
    osd_text(c, tx, gy + 2, osd_label[it], focus ? PEN_WHITE : PEN_BLACK);
    switch (kind) {
    case K_TEXT:
        wb_box(c, gx, gy, GW, GH, 0, PEN_GREY);
        wb_textn(c, gx + 8, gy + 2, v, (GW - 16) / 8, PEN_BLACK);
        break;
    case K_CYCLE: {
        int ink = down ? PEN_WHITE : PEN_BLACK;
        wb_box(c, gx, gy, GW, GH, !down, down ? PEN_BLUE : PEN_GREY);
        cv_bits(c, gx + 7, gy + 2, cyc, 16, 8, ink);
        cv_rect(c, gx + 22, gy + 2, 1, GH - 4, PEN_BLACK);
        cv_rect(c, gx + 23, gy + 2, 1, GH - 4, PEN_WHITE);
        int n = osd_len(v), max = (GW - 32) / 8;
        if (n > max) n = max;
        wb_textn(c, gx + 24 + (GW - 26 - n * 8) / 2, gy + 2, v, max, ink);
        break; }
    case K_SLIDER: {
        int n = osd_steps(it), kw = (SW - 8) / n < 16 ? 16 : (SW - 8) / n, room = SW - 8 - kw;
        wb_box(c, gx, gy, SW, GH, 1, PEN_GREY);
        wb_box(c, gx + 4 + room * osd_step(it) / (n - 1), gy + 2, kw, GH - 4, 1, down || focus ? PEN_BLUE : PEN_GREY);
        osd_text(c, gx + SW + 10, gy + 2, v, PEN_BLACK);
        break; }
    case K_CHECK:
        wb_box(c, gx, gy, 26, GH, !down, PEN_GREY);
        if (osd_value(it)) cv_bits(c, gx + 8, gy + 2, tick, 16, 7, PEN_BLACK);
        break;
    case K_DISK: {
        int have = v[0] != '-';
        wb_box(c, gx, gy, GW, GH, !down, down ? PEN_BLUE : PEN_GREY);
        wb_textn(c, gx + 8, gy + 2, have ? v : "(no image)", (GW - 16) / 8, down || !have ? PEN_WHITE : PEN_BLACK);
        break; }
    }
}
static void osd_draw(const struct canvas *c)
{
    const int x = 0, y = 0;                    /* the canvas is the window */
    /* window: border and title bar in the active window's blue */
    cv_rect(c, x, y, MW, MH, PEN_BLUE);
    wb_bevel(c, x, y, MW, MH, 1);
    cv_rect(c, x + 4, y + TITLE_H, MW - 8, MH - TITLE_H - 2, PEN_GREY);
    cv_rect(c, x + 4, y + TITLE_H - 1, MW - 8, 1, PEN_BLACK);
    cv_rect(c, x + 3, y + TITLE_H, 1, MH - TITLE_H - 2, PEN_BLACK);
    cv_rect(c, x + MW - 4, y + TITLE_H, 1, MH - TITLE_H - 2, PEN_WHITE);
    cv_rect(c, x + 4, y + MH - 2, MW - 8, 1, PEN_WHITE);
    wb_bevel(c, x, y, CLOSE_W, TITLE_H, osd_press != G_CLOSE);
    cv_rect(c, x + 7, y + 3, 6, 5, PEN_BLACK);
    cv_rect(c, x + 9, y + 4, 2, 3, PEN_WHITE);
    int dx = x + MW - DEPTH_W;
    wb_bevel(c, dx, y, DEPTH_W, TITLE_H, osd_press != G_DEPTH);
    cv_rect(c, dx + 5, y + 2, 10, 5, PEN_BLACK);  cv_rect(c, dx + 6, y + 3, 8, 3, osd_glass ? PEN_WHITE : PEN_GREY);
    cv_rect(c, dx + 9, y + 4, 10, 5, PEN_BLACK);  cv_rect(c, dx + 10, y + 5, 8, 3, osd_glass ? PEN_GREY : PEN_WHITE);
    osd_brand(c, x + CLOSE_W + 6, y + 2);
    osd_text(c, x + CLOSE_W + 6 + 32, y + 2, osd_help == HELP_ALERTS ? "Alerts of AmigaOS" : osd_help == HELP_UPDATE ? "EMU68AGA - updates" : osd_help >= 2 ? about_title[osd_help - 2] : osd_help ? "EMU68AGA - keys" : fl_open ? osd_drive ? "Choose a disk for DF1" : "Choose a disk for DF0" : "EMU68AGA settings", PEN_BLACK);
    osd_text(c, dx - 10 - osd_len(FRF_MENU_MODEL) * 8, y + 2, FRF_MENU_MODEL, PEN_BLACK);

    if (frf_off) {
        static const char *const t[3][3] = {
            { "Switching off...", "The Amiga finishes writing to its drives.", "Esc: do not switch off" },
            { "The drives are still busy.", "Wait until the program has finished.", "Enter: switch off anyway   Esc: do not" },
            { "You can switch the Pi off now.", "", "" } };
        wb_box(c, x + 60, y + 70, MW - 120, 80, 1, PEN_GREY);
        for (int i = 0; i < 3; i++) { const char *s = t[(frf_off - 1) % 3u][i]; osd_text(c, x + (MW - 8 * osd_len(s)) / 2, y + 86 + 20 * i, s, i ? PEN_BLACK : PEN_WHITE); }
        return;
    }
    if (osd_help) {
        wb_box(c, x + LX, y + LY, MW - 2 * LX, MH - LY - 10, 0, PEN_GREY);
        if (osd_help == HELP_ALERTS) {
            char t[72];
            for (int i = 0; i < 15; i++) { alerts_text(i, t, 64); osd_text(c, x + LX + 8, y + LY + 5 + i * 11 + i / 5 * 3, t, i % 5 ? PEN_BLACK : PEN_WHITE); }
            return;
        }
        if (osd_help == HELP_UPDATE) {
            char t[72]; const char *b = update_button();
            for (int i = 0; i < UPDATE_LINES; i++) { update_text(i, t, 72); osd_text(c, x + LX + 10, y + LY + 7 + i * 12 + (i > 1 ? 4 : 0), t, i ? PEN_BLACK : PEN_WHITE); }
            if (b) wb_button(c, x + UB_X, y + UB_Y, UB_W, b, 0, 1);
            osd_text(c, x + UB_X + (b ? UB_W + 16 : 0), y + UB_Y + 2, b ? "Enter or click    Esc: back" : "Esc: back", PEN_WHITE);
            return;
        }
        if (osd_help >= 2) {
            char t[64], *p = t;
            int ty = y + LY + 7;
            if (osd_help == 2) {                /* the logo, and what this is */
                static const char *const t4[] = { "EMU68AGA Bare Metal", "Version " FRF_MENU_VERSION, FRF_RELEASE_DATE, "Future Retro Fusion" };
                cv_rect(c, x + LX + 2, y + LY + 1, MW - 2 * LX - 4, ABOUT_BANNER, PEN_BLACK);
                cv_image(c, x + LX + 16, y + LY + 3, frf_logo_big, FRF_LOGO_W, FRF_LOGO_H);
                for (int i = 0; i < 4; i++) osd_text(c, x + LX + FRF_LOGO_W + 44, y + LY + 10 + i * 12, t4[i], i == 1 ? PEN_YELLOW : i == 2 ? PEN_GREY : PEN_WHITE);
                ty += ABOUT_BANNER + 1;
            }
            for (int i = 0; i < ABOUT_LINES; i++) if (about_text[osd_help - 2][i]) osd_text(c, x + LX + 10, ty + i * 11, about_text[osd_help - 2][i], PEN_BLACK);
            *p = 0; p = osd_cat(p, "Page "); p = osd_num(p, osd_help - 1); p = osd_cat(p, " of "); p = osd_num(p, ABOUT_PAGES);
            osd_cat(p, osd_help <= ABOUT_PAGES ? "   Enter or click: next   Esc: back" : "   Enter, click or Esc: back");
            osd_text(c, x + LX + 10, y + LY + 7 + ABOUT_LINES * 11 + 14, t, PEN_WHITE);
            return;
        }
        for (int i = 0; i < (int)(sizeof osd_help_text / sizeof *osd_help_text); i++)
            osd_text(c, x + LX + 10, y + LY + 8 + i * 14, osd_help_text[i], PEN_BLACK);
        return;
    }
    if (fl_open) { fl_draw(c); return; }
    /* the areas */
    const int ntop = (int)sizeof menu_left;
    int sel = osd_level ? osd_cat_row : osd_row, area = sel < OSD_NCAT ? sel : osd_cat_row;
    wb_box(c, x + LX, y + LY, LW, OSD_NCAT * LROW + 4, 0, PEN_GREY);
    for (int k = 0; k < OSD_NCAT; k++) {
        int ly = y + LY + 2 + k * LROW;
        if (k == area) cv_rect(c, x + LX + 4, ly, LW - 8, LROW, PEN_BLUE);
        osd_text(c, x + LX + 10, ly + 2, osd_label[menu_left[k]], k == area && !osd_level && sel == k ? PEN_WHITE : PEN_BLACK);
    }
    for (int k = OSD_NCAT; k < ntop; k++) {
        int it = menu_left[k];
        wb_button(c, x + LX, y + BY + (k - OSD_NCAT) * BSTEP, LW, osd_confirm == it ? "Really?" : it == OI_ACT_PAUSE && frf_paused ? "Continue" : osd_label[it],
                  osd_press == G_LEFT + k, !osd_level && sel == k);
    }
    /* the area's rows */
    for (int r = 0; r < osd_cats[area].n; r++) osd_draw_row(c, x, y, r, osd_cats[area].rows[r]);
    const char *note = !osd_confirm && set_note() ? set_note() : osd_confirm == OI_ACT_RESET  ? "Restarts the Amiga. Again to do it."
                     : osd_confirm == OI_ACT_REBOOT ? "Restarts the Pi; save states are lost. Again to do it."
                     : osd_confirm == OI_ACT_OFF ? "Lets the drives finish first. Again to do it."
                     : osd_confirm == OI_SETSTD ? "Forgets what was saved. Again to do it."
                     : osd_confirm >= OI_HDE1 && osd_confirm <= OI_HDE4 ? "AmigaOS must not be using it. Again to do it."
                     : osd_confirm == OI_GW_WRITE ? "Overwrites the real floppy. Again to do it."
                     : osd_note(menu_left[area]);
    if (note) wb_textn(c, x + RX, y + MH - 16, note, (MW - 14 - RX) / 8, PEN_BLACK);
}

/* ---- the mouse, in window pixels (core 0, as the keys) ---------------------- */
static int osd_hit(int x, int y)
{
    if (frf_off) return G_NONE;
    if (x < 0 || y < 0 || x >= MW || y >= MH) return G_NONE;
    if (y < TITLE_H) return x < CLOSE_W ? G_CLOSE : x >= MW - DEPTH_W ? G_DEPTH : G_TITLE;
    if (osd_help) return G_NONE;
    if (fl_open) return fl_hit(x, y);
    if (x >= LX && x < LX + LW) {
        if (y >= LY + 2 && y < LY + 2 + OSD_NCAT * LROW) return G_LEFT + (y - LY - 2) / LROW;
        int k = y - BY;
        if (k >= 0 && k / BSTEP < (int)sizeof menu_left - OSD_NCAT && k % BSTEP < GH) return G_LEFT + OSD_NCAT + k / BSTEP;
        return G_NONE;
    }
    int r = y - LY, area = osd_level ? osd_cat_row : osd_row < OSD_NCAT ? osd_row : osd_cat_row;
    if (x < GX || r < 0 || r % RSTEP >= GH || (r /= RSTEP) >= osd_cats[area].n) return G_NONE;
    int kind = osd_kind(osd_cats[area].rows[r]);
    int w = kind == K_BUTTON ? 160 : kind == K_SLIDER ? SW : kind == K_CHECK ? 26 : kind == K_TEXT ? 0 : GW;
    return x < GX + w ? G_ROW + r : G_NONE;
}
static int osd_held_slider(void)
{
    int r = osd_press - G_ROW;
    return osd_press >= G_ROW && r < osd_cats[osd_cat_row].n && osd_kind(osd_cats[osd_cat_row].rows[r]) == K_SLIDER
           ? osd_cats[osd_cat_row].rows[r] : -1;
}
static void osd_slide(int it, int x)
{
    int n = osd_steps(it), k = (x - GX - 4) * n / (SW - 8);
    osd_step_to(it, k < 0 ? 0 : k >= n ? n - 1 : k);
}
static void osd_mouse_down(int x, int y)
{
    int g = osd_hit(x, y);
    osd_press = g;
    if (osd_help == HELP_UPDATE && g == G_NONE) { if (x >= UB_X && x < UB_X + UB_W && y >= UB_Y && y < UB_Y + GH) menu_choose(); return; }
    if (osd_help && g == G_NONE) { about_on(); return; }
    if (g >= G_FILE) { osd_calm(); fl_mouse_down(g, y); return; }
    if (g >= G_ROW) {
        int area = osd_level ? osd_cat_row : osd_row < OSD_NCAT ? osd_row : osd_cat_row;
        int keep = osd_confirm;
        osd_calm();
        osd_cat_row = area; osd_level = 1; osd_row = g - G_ROW;
        if (keep == menu_item()) osd_confirm = keep;
        int it = osd_held_slider();
        if (it >= 0) osd_slide(it, x);
    } else if (g >= G_LEFT) {
        int k = g - G_LEFT, keep = osd_confirm;
        osd_calm();
        if (k < OSD_NCAT) { osd_cat_row = k; osd_level = 0; osd_row = k; }
        else if (keep == menu_left[k]) osd_confirm = keep;
    }
}
static void osd_mouse_drag(int x, int y) { if (osd_press == G_FBAR) { fl_slide(y); return; } int it = osd_held_slider(); if (it >= 0) osd_slide(it, x); }
static void osd_mouse_up(int x, int y)
{
    int g = osd_press, slider = osd_held_slider() >= 0;
    osd_press = G_NONE;
    if (g == G_NONE || osd_hit(x, y) != g) return;       /* let go elsewhere: not meant */
    if (g == G_CLOSE) osd_set_open(0);
    else if (g == G_DEPTH) osd_glass = !osd_glass;
    else if (g >= G_FILE) fl_mouse_up(g);
    else if (g >= G_ROW) { if (!slider) menu_choose(); }
    else if (g >= G_LEFT + OSD_NCAT) {
        int k = g - G_LEFT;
        osd_level = 0; osd_row = k;
        menu_choose();
    }
}

/* the monitor line: temperature and frames a second, black round it */
#define HUD_W 128
#define HUD_H 12
static void hud_draw(const struct canvas *c)
{
    char t[40], *p = t;
    *p = 0;
    if (hud_temp >= 0) { p = osd_num(p, hud_temp); p = osd_cat(p, "C  "); }
    if (hud_fps >= 0) { p = osd_num(p, hud_fps); osd_cat(p, " fps"); }
    int n = osd_len(t);
    cv_rect(c, 0, 0, c->w, c->h, PEN_BLACK);
    if (frf_paused) { osd_text(c, (c->w - 48) / 2, 2, "Paused", PEN_YELLOW); return; }
    osd_text(c, c->w - 8 - 8 * n, 2, t, hud_thr & 7 ? PEN_RED : hud_thr & 8 ? PEN_YELLOW : PEN_GREEN);
}

/* The pointer: an arrow in Workbench's pointer colours, lores pixels. '1' edge,
   '2' body, '3' light. */
#define PTR_N 13
static const char *const osd_ptr[PTR_N] = {
    "11..........", "1211........", "1.2211......", ".12222111...", ".1223222211.", "..12222221..", "..1222221...",
    "...122221...", "...1221221..", "....121.121.", "....11...121", "..........1.", "............",
};
#define PTR_W 12
static uint32_t osd_ptr_pixel(int x, int y)
{
    char c = osd_ptr[y][x];
    return c == '1' ? 0xFF000000u : c == '2' ? 0xFFE04040u : c == '3' ? 0xFFFFCCAAu : 0;
}
#endif
