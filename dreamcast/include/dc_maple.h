/*
DC_MAPLE.H

dreamcast/src/dc_maple.c: the Dreamcast's controllers, keyboard and mouse,
read from the Maple bus into a form that needs neither KOS's headers nor the
XDK's, and the scripted input of a test disc (input.txt).
*/

#ifndef __HALO_DC_MAPLE_H
#define __HALO_DC_MAPLE_H

#define HALO_DC_PORT_COUNT 4

enum
{
	HALO_DC_PAD_A = 1 << 0,
	HALO_DC_PAD_B = 1 << 1,
	HALO_DC_PAD_X = 1 << 2,
	HALO_DC_PAD_Y = 1 << 3,
	HALO_DC_PAD_START = 1 << 4,
	HALO_DC_PAD_UP = 1 << 5,
	HALO_DC_PAD_DOWN = 1 << 6,
	HALO_DC_PAD_LEFT = 1 << 7,
	HALO_DC_PAD_RIGHT = 1 << 8,
	HALO_DC_PAD_C = 1 << 9,
	HALO_DC_PAD_Z = 1 << 10,
	HALO_DC_PAD_D = 1 << 11,
	/* the twin stick's right lever (a second D-pad) */
	HALO_DC_PAD2_UP = 1 << 12,
	HALO_DC_PAD2_DOWN = 1 << 13,
	HALO_DC_PAD2_LEFT = 1 << 14,
	HALO_DC_PAD2_RIGHT = 1 << 15,
};

/* what a controller has, beside the standard pad's buttons */
enum
{
	HALO_DC_HAS_STICK = 1 << 0,
	HALO_DC_HAS_TRIGGERS = 1 << 1,
	HALO_DC_HAS_SECOND_STICK = 1 << 2,
	HALO_DC_HAS_SECOND_DPAD = 1 << 3,
};

struct halo_dc_pad
{
	unsigned long buttons;           /* HALO_DC_PAD_* */
	unsigned long capabilities;      /* HALO_DC_HAS_* */
	int left_trigger, right_trigger; /* 0..255 */
	int stick_x, stick_y;            /* -128..127, +y down */
	int stick2_x, stick2_y;
};

/* the keys of a Dreamcast keyboard (KOS's kbd_key_t, USB HID usage codes)
that dc_xbox_input.c reads */
enum
{
	HALO_DC_KEY_A = 0x04, HALO_DC_KEY_C = 0x06, HALO_DC_KEY_D = 0x07, HALO_DC_KEY_E = 0x08,
	HALO_DC_KEY_F = 0x09, HALO_DC_KEY_G = 0x0a, HALO_DC_KEY_Q = 0x14, HALO_DC_KEY_R = 0x15,
	HALO_DC_KEY_S = 0x16, HALO_DC_KEY_W = 0x1a, HALO_DC_KEY_X = 0x1b, HALO_DC_KEY_Z = 0x1d,
	HALO_DC_KEY_1 = 0x1e, HALO_DC_KEY_2 = 0x1f, HALO_DC_KEY_3 = 0x20, HALO_DC_KEY_4 = 0x21,
	HALO_DC_KEY_ENTER = 0x28, HALO_DC_KEY_ESCAPE = 0x29, HALO_DC_KEY_BACKSPACE = 0x2a,
	HALO_DC_KEY_TAB = 0x2b, HALO_DC_KEY_SPACE = 0x2c,
	HALO_DC_KEY_RIGHT = 0x4f, HALO_DC_KEY_LEFT = 0x50, HALO_DC_KEY_DOWN = 0x51, HALO_DC_KEY_UP = 0x52,
	HALO_DC_KEY_COUNT = 256
};

/* the keyboard's modifiers (KOS's kbd_mods_t) */
enum
{
	HALO_DC_KEY_MOD_CTRL = (1 << 0) | (1 << 4),
	HALO_DC_KEY_MOD_SHIFT = (1 << 1) | (1 << 5),
};

struct halo_dc_keyboard
{
	unsigned char down[HALO_DC_KEY_COUNT]; /* nonzero: held */
	unsigned long modifiers;               /* HALO_DC_KEY_MOD_* */
};

enum
{
	HALO_DC_MOUSE_LEFT = 1 << 0,
	HALO_DC_MOUSE_RIGHT = 1 << 1,
	HALO_DC_MOUSE_MIDDLE = 1 << 2,
	HALO_DC_MOUSE_SIDE = 1 << 3,
};

struct halo_dc_mouse
{
	unsigned long buttons; /* HALO_DC_MOUSE_* */
	/* the motion of the Maple bus's last poll (it polls 60 times a second,
	and each poll's replaces the one before), and the wheel's */
	int dx, dy, dz;
};

/* the ports with a controller, as bits */
unsigned long halo_dc_pads_connected(void);
/* nonzero when the port has a controller, whose state it fills */
int halo_dc_pad_read(int port, struct halo_dc_pad *pad);
/* nonzero when a keyboard is on any port (the first one's state) */
int halo_dc_keyboard_read(struct halo_dc_keyboard *keyboard);
/* nonzero when a mouse is on any port (the first one's state) */
int halo_dc_mouse_read(struct halo_dc_mouse *mouse);
/* milliseconds since the machine started */
unsigned long halo_dc_milliseconds(void);
/* a line of the serial log */
void halo_dc_input_log(const char *format, ...);

/* ---------- the scripted input (a test disc's input.txt)

A disc with input.txt at its root plays that file's controller presses on a
port in place of the controller there, for tests that cannot press buttons
(dreamcast/tools/input_test.py). Each line is a time and a state:

	# comment
	log                  the decoded state is logged (dc_xbox_input.c)
	port 0               the port it plays on (default 0)
	anchor game          the clock starts when the game is first played
	                     ("menu": first in a menu, "boot": at once)
	1000 A               from 1000 ms: A held
	1500 Y stick=0,-100  Y held and the stick up
	2000 -               nothing held
	3000 p1 A            port: "pN" (p0..p3) puts the step's state on that port; a step
	                     with none is the "port" line's. The script plays on every port
	                     a step names (a second controller joining), on one clock
	2500 mark name       a line "input-script: mark name" in the log
	9000 end             the script ends; the port is the controller's again
	1000 key=F key=W     (phase KBM) the first player's keyboard: keys held (a letter, a digit, Space, Enter,
	                     Escape, Tab, Backspace, ArrowUp, ArrowDown, ArrowLeft, ArrowRight); "ctrl" holds Ctrl
	1000 mouse=right     the mouse's buttons held (left, right, middle, side); "wheel" turns the wheel

The buttons are A B X Y C Z D Start Up Down Left Right, and L=<0..255>,
R=<0..255>, stick=<x>,<y>, stick2=<x>,<y> (-128..127, +y down). A line
holds until the next one's time. */

/* whether the decoded state is logged: input.txt's "log", or a build made
with --log-input */
int halo_dc_input_logging(void);
/* what the game is doing, for the script's anchor */
enum
{
	HALO_DC_CONTEXT_OTHER, /* starting, or loading a map */
	HALO_DC_CONTEXT_MENU,  /* a menu is up */
	HALO_DC_CONTEXT_GAME,  /* the game is played */
};

/* fills the port's pad from the script, when it plays on the port and has
begun; nonzero then */
int halo_dc_script_pad(int port, int context, struct halo_dc_pad *pad);

/* adds the script's keys, Ctrl and mouse buttons to the keyboard's and the mouse's; nonzero while a script plays */
int halo_dc_script_keyboard_mouse(struct halo_dc_keyboard *keyboard, struct halo_dc_mouse *mouse);

#endif
