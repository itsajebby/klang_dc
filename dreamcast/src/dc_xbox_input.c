/*
DC_XBOX_INPUT.C

XInput for the Dreamcast, in place of OpenCE's xinput_sdl.c: the Xbox's
gamepads are the Dreamcast controllers on the Maple bus's four ports
(dc_maple.c), port for port, and a keyboard and mouse on any port are the
first player's, merged into port 0's gamepad.

The game reads an Xbox gamepad: two sticks, eight analog buttons (A B X Y
Black White and the triggers) and Start, Back, the D-pad and the sticks'
clicks. Its controls (source/interface/player_ui.c, the standard button
layout): A jump, B melee, X action and reload, Y switch weapon, Black switch
grenade, White flashlight, left trigger grenade, right trigger fire, the
left stick's click crouch, the right's zoom, Start pause, Back scores; the
left stick moves, the right looks. The D-pad also moves (input_abstraction.c),
and moves about the menus.

The Dreamcast pad has one stick, a D-pad, A B X Y, two analog triggers and
Start, so this file makes each controller into the gamepad the game expects,
by what the game is doing (the log, the project log, "Controls", has the table and the
reasons):

  In the game, the standard pad
    stick             look (the right stick)
    Y A X B           move forward, back, strafe left, right (the left stick)
    R                 fire
    L held            the action layer: A jump, B melee, X action/reload,
                      Y switch weapon, R grenade; the movement held when L
                      went down goes on while it is held
    D-pad             up zoom, down crouch (a toggle), left switch grenade,
                      right flashlight
    Start             pause, when let go of alone; held, a layer of its own:
                      L scores, A zoom, B crouch, X flashlight, Y switch
                      grenade
  A controller with a second stick (a modern pad through usb4maple): the
  Xbox's layout, button for button. The first stick moves, the second
  looks; A B X Y, the triggers, Start and Back (D) are the Xbox's; LB (Z)
  is White (flashlight) and RB (C) Black (switch grenade); the sticks'
  clicks, which usb4maple sends as the second D-pad's left and right
  whatever the controller advertises, crouch (held) and zoom. The D-pad's
  actions stay, as a spare.
  The twin stick: the left lever moves, the right looks. A controller with
  no stick: the D-pad looks. C, Z and D (the arcade stick's, the twin
  stick's): zoom, crouch and scores, or R and L on a controller without
  triggers.

  In a menu (any of the game's menus, the on-screen keyboard and the scores
  after a game), every controller is the Xbox's, button for button: the
  stick and the D-pad move about it, A B X Y Start and the triggers are
  theirs, D is Back.

Buttons held as the game goes into or out of a menu count only once let go
of, so that the A that chose "resume" doesn't also move the player back.

The look is the game's own: the profile's look sensitivity (3 by default:
120 degrees a second across, 60 up and down), its curve and the acceleration
at full deflection (the globals' look function), and the Xbox's aim assist
(the bullets' autoaim and the view's magnetism). The Dreamcast's stick has a
shorter throw than the Xbox's and its centre is steady, so its dead zone is
made smaller than the game's (GAMEPAD_STICK_DEAD_RANGE, 27% of the throw):
past this file's own (8%), the stick starts where the game's dead zone ends.

The mouse aims directly, as OpenCE's does: the game's look code asks
halo_linux_mouse_look for the turn since its last call. While it is the
mouse that aims, the view's magnetism leaves the player be (the bullets'
autoaim stays).

A build made with --no-input (dreamcast/build.py, the bench's scenes) reads
the controllers, keyboard and mouse as connected with nothing pressed:
Flycast takes the focus when it starts, and keys typed then would move the
scene being measured. A test disc's input.txt (dc_maple.h) plays scripted
presses on a port instead, and --log-input (or the script's "log") logs
each port's decoded state.

Rumble is for later (the jump pack); there is no debug keyboard.
*/

#include "platform.h"
#include "dc_maple.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

/* ---------- the game's (source/interface, source/game, source/camera) */

extern unsigned char ui_widgets_active(void);
extern unsigned char virtual_keyboard_active(void);
extern unsigned char game_engine_showing_postgame(void);

struct dc_game_input_state /* input_abstraction.c's game_input_state */
{
	unsigned char buttons[12];
	float forward_movement;
	float strafe;
	float yaw;
	float pitch;
};
extern struct dc_game_input_state *input_abstraction_get_input_state(short local_player_index);

struct dc_observer_result /* observer.h's observer_result, its start */
{
	float position[3];
	long leaf_index;
	short cluster_index;
	unsigned short bonus;
	float velocity[3];
	float forward[3];
};
extern const struct dc_observer_result *observer_get_camera(short local_player_index);

/* ---------- constants */

#define STICK_FULL 32767
/* the game's dead zone (input_xbox.c's GAMEPAD_STICK_DEAD_RANGE) */
#define GAME_DEAD_RANGE 9000
/* the Dreamcast stick's own dead zone, and the deflection taken as full */
#define DC_STICK_DEAD 10
#define DC_STICK_FULL 118
/* a 45 degree push of a stick */
#define STICK_DIAGONAL 23170
/* crouched, the movement stays below the full stick's 0.98 that stands a
grounded biped up (player_control.c): 0.97 straight, 0.48 diagonally (the
game makes a stick's circle a square) */
#define CROUCH_STRAIGHT 31784
#define CROUCH_DIAGONAL 15728

/* a trigger counts as held past this, and as let go of below the other */
#define TRIGGER_DOWN 96
#define TRIGGER_UP 64

/* Start let go of alone is held for the game this many polls */
#define PULSE_POLLS 3

/* the mouse's turn, radians a count, and the Maple bus's poll */
#define MOUSE_RADIANS_PER_COUNT 0.0025f
#define MAPLE_POLL_MILLISECONDS 16.6667f
/* the right stick's deflection that counts as aiming with it */
#define STICK_AIMING_DEFLECTION 8000
/* the game is played while its look code ran this recently */
#define GAME_LOOK_RECENT_MILLISECONDS 2000

/* the controls of the game this file makes the gamepad from */
enum
{
	CONTROL_JUMP = 1 << 0,
	CONTROL_MELEE = 1 << 1,
	CONTROL_ACTION = 1 << 2,
	CONTROL_SWITCH_WEAPON = 1 << 3,
	CONTROL_SWITCH_GRENADE = 1 << 4,
	CONTROL_FLASHLIGHT = 1 << 5,
	CONTROL_GRENADE = 1 << 6,
	CONTROL_FIRE = 1 << 7,
	CONTROL_PAUSE = 1 << 8,
	CONTROL_SCORES = 1 << 9,
	CONTROL_CROUCH = 1 << 10,
	CONTROL_ZOOM = 1 << 11,
	CONTROL_CROUCH_TOGGLE = 1 << 12,
};

/* the virtual L and R: the triggers, or Z and C without them */
#define PAD_L (1UL << 20)
#define PAD_R (1UL << 21)

struct controller
{
	BOOL open;
	DWORD packet_number;
	XINPUT_GAMEPAD previous;

	/* the mapping's own state */
	int context;              /* HALO_DC_CONTEXT_* last seen */
	unsigned long held;       /* the buttons (and PAD_L/PAD_R) held last poll */
	unsigned long ignored;    /* held over a change of context: not until let go of */
	BOOL layer;               /* L held: the action layer */
	unsigned long layer_ignored; /* face buttons held as L went down or up */
	short latched_x, latched_y; /* the movement as L went down */
	BOOL crouched;            /* the crouch toggle */
	BOOL start_combined;      /* Start held, and another button pressed with it */
	int start_pulse;          /* polls of Start left to give the game */
	int switch_pulse;         /* polls of Y left (the mouse's wheel) */
	struct halo_dc_pad last_pad;
};

static struct controller controllers[HALO_DC_PORT_COUNT];
static DWORD reported_gamepads = 0;

/* the game's look code ran (halo_linux_mouse_look), per gamepad */
static unsigned long game_look_ms[HALO_DC_PORT_COUNT];
static BOOL game_looked[HALO_DC_PORT_COUNT];
/* the mouse's aim: when it, and port 0's right stick, last moved */
static unsigned long mouse_moved_ms = 0;
static unsigned long stick_aimed_ms = 0;
static unsigned long mouse_read_ms = 0;

/* ---------- what the game is doing */

static BOOL menus_up(void)
{
	return ui_widgets_active() || virtual_keyboard_active() || game_engine_showing_postgame();
}

static int game_context(int port)
{
	if (menus_up())
		return HALO_DC_CONTEXT_MENU;
	if (game_looked[port] && halo_dc_milliseconds() - game_look_ms[port] < GAME_LOOK_RECENT_MILLISECONDS)
		return HALO_DC_CONTEXT_GAME;
	return HALO_DC_CONTEXT_OTHER;
}

/* ---------- sticks */

/* a Dreamcast stick's axis (-128..127) as an Xbox stick's, its dead zone the
Dreamcast's: past it the value starts at the game's dead range */
static short stick_axis(int value)
{
	int magnitude = abs(value);
	long scaled;

	if (magnitude <= DC_STICK_DEAD)
		return 0;
	if (magnitude > DC_STICK_FULL)
		magnitude = DC_STICK_FULL;
	scaled = GAME_DEAD_RANGE + (long)(magnitude - DC_STICK_DEAD) * (STICK_FULL - GAME_DEAD_RANGE) /
		(DC_STICK_FULL - DC_STICK_DEAD);
	return (short)(value < 0 ? -scaled : scaled);
}

/* a stick from four buttons: x right, y up */
static void digital_stick(BOOL up, BOOL down, BOOL left, BOOL right, BOOL crouched, short *x, short *y)
{
	int dx = (right ? 1 : 0) - (left ? 1 : 0);
	int dy = (up ? 1 : 0) - (down ? 1 : 0);
	short full = (dx && dy) ? (crouched ? CROUCH_DIAGONAL : STICK_DIAGONAL) :
		(crouched ? CROUCH_STRAIGHT : STICK_FULL);

	*x = (short)(dx * full);
	*y = (short)(dy * full);
}

/* the larger of two deflections */
static short stronger(short a, short b)
{
	return abs(b) > abs(a) ? b : a;
}

/* ---------- the gamepad */

static void press_analog(XINPUT_GAMEPAD *gamepad, int button, int value)
{
	if (value > gamepad->bAnalogButtons[button])
		gamepad->bAnalogButtons[button] = (BYTE)(value > 255 ? 255 : value);
}

/* the controller's buttons with the virtual L and R */
static unsigned long pad_buttons(struct controller *controller, const struct halo_dc_pad *pad)
{
	unsigned long buttons = pad->buttons;
	BOOL l_held = (controller->held & PAD_L) != 0;
	BOOL r_held = (controller->held & PAD_R) != 0;

	if (pad->capabilities & HALO_DC_HAS_TRIGGERS)
	{
		l_held = l_held ? pad->left_trigger > TRIGGER_UP : pad->left_trigger > TRIGGER_DOWN;
		r_held = r_held ? pad->right_trigger > TRIGGER_UP : pad->right_trigger > TRIGGER_DOWN;
	}
	else
	{
		l_held = (pad->buttons & HALO_DC_PAD_Z) != 0;
		r_held = (pad->buttons & HALO_DC_PAD_C) != 0;
		buttons &= ~(unsigned long)(HALO_DC_PAD_Z | HALO_DC_PAD_C);
	}
	if (l_held) buttons |= PAD_L;
	if (r_held) buttons |= PAD_R;
	return buttons;
}

static int trigger_value(const struct halo_dc_pad *pad, BOOL left)
{
	if (!(pad->capabilities & HALO_DC_HAS_TRIGGERS))
		return 255;
	return left ? pad->left_trigger : pad->right_trigger;
}

/* in a menu: the Xbox's controller, button for button */
static void menu_gamepad(const struct halo_dc_pad *pad, unsigned long buttons, XINPUT_GAMEPAD *gamepad)
{
	if (buttons & HALO_DC_PAD_UP) gamepad->wButtons |= XINPUT_GAMEPAD_DPAD_UP;
	if (buttons & HALO_DC_PAD_DOWN) gamepad->wButtons |= XINPUT_GAMEPAD_DPAD_DOWN;
	if (buttons & HALO_DC_PAD_LEFT) gamepad->wButtons |= XINPUT_GAMEPAD_DPAD_LEFT;
	if (buttons & HALO_DC_PAD_RIGHT) gamepad->wButtons |= XINPUT_GAMEPAD_DPAD_RIGHT;
	if (buttons & HALO_DC_PAD_START) gamepad->wButtons |= XINPUT_GAMEPAD_START;
	if (buttons & HALO_DC_PAD_D) gamepad->wButtons |= XINPUT_GAMEPAD_BACK;
	if (buttons & HALO_DC_PAD_A) press_analog(gamepad, XINPUT_GAMEPAD_A, 255);
	if (buttons & HALO_DC_PAD_B) press_analog(gamepad, XINPUT_GAMEPAD_B, 255);
	if (buttons & HALO_DC_PAD_X) press_analog(gamepad, XINPUT_GAMEPAD_X, 255);
	if (buttons & HALO_DC_PAD_Y) press_analog(gamepad, XINPUT_GAMEPAD_Y, 255);
	if (buttons & PAD_L) press_analog(gamepad, XINPUT_GAMEPAD_LEFT_TRIGGER, trigger_value(pad, TRUE));
	if (buttons & PAD_R) press_analog(gamepad, XINPUT_GAMEPAD_RIGHT_TRIGGER, trigger_value(pad, FALSE));
	if (pad->capabilities & HALO_DC_HAS_STICK)
	{
		gamepad->sThumbLX = stick_axis(pad->stick_x);
		gamepad->sThumbLY = stick_axis(-pad->stick_y);
	}
	if (pad->capabilities & HALO_DC_HAS_SECOND_STICK)
	{
		gamepad->sThumbRX = stick_axis(pad->stick2_x);
		gamepad->sThumbRY = stick_axis(-pad->stick2_y);
	}
	/* (the twin stick's right lever; on a pad with a second stick, the
	second D-pad is its clicks) */
	else if (pad->capabilities & HALO_DC_HAS_SECOND_DPAD)
		digital_stick((buttons & HALO_DC_PAD2_UP) != 0, (buttons & HALO_DC_PAD2_DOWN) != 0,
			(buttons & HALO_DC_PAD2_LEFT) != 0, (buttons & HALO_DC_PAD2_RIGHT) != 0, FALSE,
			&gamepad->sThumbRX, &gamepad->sThumbRY);
}

/* in the game: the controls held, from the controller's layout */
static unsigned long game_controls(struct controller *controller, const struct halo_dc_pad *pad,
	unsigned long buttons, unsigned long pressed, short *move_x, short *move_y, short *look_x, short *look_y)
{
	BOOL second_stick = (pad->capabilities & HALO_DC_HAS_SECOND_STICK) != 0;
	BOOL second_dpad = !second_stick && (pad->capabilities & HALO_DC_HAS_SECOND_DPAD) != 0;
	BOOL stick = (pad->capabilities & HALO_DC_HAS_STICK) != 0;
	/* the face buttons move (the standard pad), or are the Xbox's */
	BOOL face_moves = !second_stick && !second_dpad;
	/* the D-pad's actions, unless it moves (the twin stick) or looks (no stick) */
	BOOL dpad_acts = second_stick || (!second_dpad && stick);
	BOOL start_held = (buttons & HALO_DC_PAD_START) != 0;
	BOOL layer;
	unsigned long controls = 0;

	*move_x = *move_y = *look_x = *look_y = 0;

	/* Start, held, is a layer; let go of alone, it pauses. On a pad with a
	second stick every control has a button of its own: Start is the Xbox's */
	if (second_stick)
	{
		if (start_held) controls |= CONTROL_PAUSE;
	}
	else if (start_held)
	{
		unsigned long combination = PAD_L | HALO_DC_PAD_A | HALO_DC_PAD_B | HALO_DC_PAD_X | HALO_DC_PAD_Y;

		if (buttons & combination)
			controller->start_combined = TRUE;
		if (buttons & PAD_L) controls |= CONTROL_SCORES;
		if (buttons & HALO_DC_PAD_A) controls |= CONTROL_ZOOM;
		if (pressed & HALO_DC_PAD_B) controls |= CONTROL_CROUCH_TOGGLE;
		if (buttons & HALO_DC_PAD_X) controls |= CONTROL_FLASHLIGHT;
		if (buttons & HALO_DC_PAD_Y) controls |= CONTROL_SWITCH_GRENADE;
		buttons &= ~combination;
		pressed &= ~combination;
	}
	else if (controller->held & HALO_DC_PAD_START)
	{
		if (!controller->start_combined)
			controller->start_pulse = PULSE_POLLS;
		controller->start_combined = FALSE;
	}
	if (controller->start_pulse > 0)
	{
		controller->start_pulse--;
		controls |= CONTROL_PAUSE;
	}

	/* the sticks */
	if (second_stick)
	{
		*move_x = stick_axis(pad->stick_x);
		*move_y = stick_axis(-pad->stick_y);
		*look_x = stick_axis(pad->stick2_x);
		*look_y = stick_axis(-pad->stick2_y);
	}
	else if (second_dpad)
	{
		digital_stick((buttons & HALO_DC_PAD_UP) != 0, (buttons & HALO_DC_PAD_DOWN) != 0,
			(buttons & HALO_DC_PAD_LEFT) != 0, (buttons & HALO_DC_PAD_RIGHT) != 0, controller->crouched,
			move_x, move_y);
		digital_stick((buttons & HALO_DC_PAD2_UP) != 0, (buttons & HALO_DC_PAD2_DOWN) != 0,
			(buttons & HALO_DC_PAD2_LEFT) != 0, (buttons & HALO_DC_PAD2_RIGHT) != 0, FALSE, look_x, look_y);
	}
	else if (stick)
	{
		*look_x = stick_axis(pad->stick_x);
		*look_y = stick_axis(-pad->stick_y);
	}
	else
	{
		digital_stick((buttons & HALO_DC_PAD_UP) != 0, (buttons & HALO_DC_PAD_DOWN) != 0,
			(buttons & HALO_DC_PAD_LEFT) != 0, (buttons & HALO_DC_PAD_RIGHT) != 0, FALSE, look_x, look_y);
	}

	/* the face buttons and the triggers */
	if (face_moves)
	{
		unsigned long face = HALO_DC_PAD_A | HALO_DC_PAD_B | HALO_DC_PAD_X | HALO_DC_PAD_Y;

		layer = (buttons & PAD_L) != 0;
		if (layer && !controller->layer)
		{
			digital_stick((controller->held & HALO_DC_PAD_Y) != 0, (controller->held & HALO_DC_PAD_A) != 0,
				(controller->held & HALO_DC_PAD_X) != 0, (controller->held & HALO_DC_PAD_B) != 0,
				controller->crouched, &controller->latched_x, &controller->latched_y);
		}
		/* the thumb on a face button as L goes down (moving) or up (in the
		layer) is on its way to another: the button waits to be let go of */
		if (layer != controller->layer)
			controller->layer_ignored = buttons & face;
		controller->layer_ignored &= buttons;
		buttons &= ~controller->layer_ignored;
		controller->layer = layer;
		if (layer)
		{
			*move_x = controller->latched_x;
			*move_y = controller->latched_y;
			if (buttons & HALO_DC_PAD_A) controls |= CONTROL_JUMP;
			if (buttons & HALO_DC_PAD_B) controls |= CONTROL_MELEE;
			if (buttons & HALO_DC_PAD_X) controls |= CONTROL_ACTION;
			if (buttons & HALO_DC_PAD_Y) controls |= CONTROL_SWITCH_WEAPON;
			if (buttons & PAD_R) controls |= CONTROL_GRENADE;
		}
		else
		{
			digital_stick((buttons & HALO_DC_PAD_Y) != 0, (buttons & HALO_DC_PAD_A) != 0,
				(buttons & HALO_DC_PAD_X) != 0, (buttons & HALO_DC_PAD_B) != 0, controller->crouched,
				move_x, move_y);
			if (buttons & PAD_R) controls |= CONTROL_FIRE;
		}
	}
	else
	{
		controller->layer = FALSE;
		if (buttons & HALO_DC_PAD_A) controls |= CONTROL_JUMP;
		if (buttons & HALO_DC_PAD_B) controls |= CONTROL_MELEE;
		if (buttons & HALO_DC_PAD_X) controls |= CONTROL_ACTION;
		if (buttons & HALO_DC_PAD_Y) controls |= CONTROL_SWITCH_WEAPON;
		if (buttons & PAD_L) controls |= CONTROL_GRENADE;
		if (buttons & PAD_R) controls |= CONTROL_FIRE;
	}

	/* the D-pad (held as the Xbox's buttons are: the game zooms and
	switches once a press, on its first tick) */
	if (dpad_acts)
	{
		if (buttons & HALO_DC_PAD_UP) controls |= CONTROL_ZOOM;
		if (pressed & HALO_DC_PAD_DOWN) controls |= CONTROL_CROUCH_TOGGLE;
		if (buttons & HALO_DC_PAD_LEFT) controls |= CONTROL_SWITCH_GRENADE;
		if (buttons & HALO_DC_PAD_RIGHT) controls |= CONTROL_FLASHLIGHT;
	}

	/* the extended buttons: a pad with a second stick's bumpers and its
	sticks' clicks (the second D-pad's left and right, read whatever the
	controller advertises); else with triggers C and Z (without, they are R
	and L) */
	if (second_stick)
	{
		/* (the user, 2026-10-22: Black on RB, White on LB) */
		if (buttons & HALO_DC_PAD_Z) controls |= CONTROL_FLASHLIGHT;
		if (buttons & HALO_DC_PAD_C) controls |= CONTROL_SWITCH_GRENADE;
		if (buttons & HALO_DC_PAD2_LEFT) controls |= CONTROL_CROUCH;
		if (buttons & HALO_DC_PAD2_RIGHT) controls |= CONTROL_ZOOM;
	}
	else if (pad->capabilities & HALO_DC_HAS_TRIGGERS)
	{
		if (buttons & HALO_DC_PAD_C) controls |= CONTROL_ZOOM;
		if (pressed & HALO_DC_PAD_Z) controls |= CONTROL_CROUCH_TOGGLE;
	}
	if (buttons & HALO_DC_PAD_D) controls |= CONTROL_SCORES;

	/* the crouch is a toggle: the stick's click is held while it is on */
	if (controls & CONTROL_CROUCH_TOGGLE)
		controller->crouched = !controller->crouched;
	if (controller->crouched)
		controls |= CONTROL_CROUCH;
	return controls;
}

static void gamepad_from_controls(unsigned long controls, const struct halo_dc_pad *pad, XINPUT_GAMEPAD *gamepad)
{
	BOOL face_moves = !(pad->capabilities & (HALO_DC_HAS_SECOND_STICK | HALO_DC_HAS_SECOND_DPAD));

	if (controls & CONTROL_JUMP) press_analog(gamepad, XINPUT_GAMEPAD_A, 255);
	if (controls & CONTROL_MELEE) press_analog(gamepad, XINPUT_GAMEPAD_B, 255);
	if (controls & CONTROL_ACTION) press_analog(gamepad, XINPUT_GAMEPAD_X, 255);
	if (controls & CONTROL_SWITCH_WEAPON) press_analog(gamepad, XINPUT_GAMEPAD_Y, 255);
	if (controls & CONTROL_SWITCH_GRENADE) press_analog(gamepad, XINPUT_GAMEPAD_BLACK, 255);
	if (controls & CONTROL_FLASHLIGHT) press_analog(gamepad, XINPUT_GAMEPAD_WHITE, 255);
	/* (the trigger's pull: R throws the grenade in the standard pad's layer) */
	if (controls & CONTROL_GRENADE)
		press_analog(gamepad, XINPUT_GAMEPAD_LEFT_TRIGGER, trigger_value(pad, !face_moves));
	if (controls & CONTROL_FIRE)
		press_analog(gamepad, XINPUT_GAMEPAD_RIGHT_TRIGGER, trigger_value(pad, FALSE));
	if (controls & CONTROL_PAUSE) gamepad->wButtons |= XINPUT_GAMEPAD_START;
	if (controls & CONTROL_SCORES) gamepad->wButtons |= XINPUT_GAMEPAD_BACK;
	if (controls & CONTROL_CROUCH) gamepad->wButtons |= XINPUT_GAMEPAD_LEFT_THUMB;
	if (controls & CONTROL_ZOOM) gamepad->wButtons |= XINPUT_GAMEPAD_RIGHT_THUMB;
}

/* ---------- the keyboard and the mouse (the first player's) */

extern int halo_dc_local_player_seated(void); /* dc_input_vehicle.c */

static BOOL key(const struct halo_dc_keyboard *keyboard, int code)
{
	return keyboard->down[code] != 0;
}

static void keyboard_mouse_gamepad(struct controller *controller, int context, XINPUT_GAMEPAD *gamepad)
{
	struct halo_dc_keyboard keyboard;
	struct halo_dc_mouse mouse;
	BOOL have_keyboard = halo_dc_keyboard_read(&keyboard);
	BOOL have_mouse = halo_dc_mouse_read(&mouse);
	short x, y;

#ifdef HALO_DC_NO_INPUT
	memset(&keyboard, 0, sizeof(keyboard));
	memset(&mouse, 0, sizeof(mouse));
#endif
	if (!have_keyboard)
		memset(&keyboard, 0, sizeof(keyboard));
	if (!have_mouse)
		memset(&mouse, 0, sizeof(mouse));
	/* (phase KBM: a test disc's script holds keys and mouse buttons too) */
	halo_dc_script_keyboard_mouse(&keyboard, &mouse);

	if (context == HALO_DC_CONTEXT_MENU)
	{
		if (key(&keyboard, HALO_DC_KEY_UP)) gamepad->wButtons |= XINPUT_GAMEPAD_DPAD_UP;
		if (key(&keyboard, HALO_DC_KEY_DOWN)) gamepad->wButtons |= XINPUT_GAMEPAD_DPAD_DOWN;
		if (key(&keyboard, HALO_DC_KEY_LEFT)) gamepad->wButtons |= XINPUT_GAMEPAD_DPAD_LEFT;
		if (key(&keyboard, HALO_DC_KEY_RIGHT)) gamepad->wButtons |= XINPUT_GAMEPAD_DPAD_RIGHT;
		digital_stick(key(&keyboard, HALO_DC_KEY_W), key(&keyboard, HALO_DC_KEY_S), key(&keyboard, HALO_DC_KEY_A),
			key(&keyboard, HALO_DC_KEY_D), FALSE, &x, &y);
		gamepad->sThumbLX = stronger(gamepad->sThumbLX, x);
		gamepad->sThumbLY = stronger(gamepad->sThumbLY, y);
		if (key(&keyboard, HALO_DC_KEY_ENTER) || key(&keyboard, HALO_DC_KEY_SPACE) ||
			(mouse.buttons & HALO_DC_MOUSE_LEFT))
			press_analog(gamepad, XINPUT_GAMEPAD_A, 255);
		if (key(&keyboard, HALO_DC_KEY_ESCAPE) || key(&keyboard, HALO_DC_KEY_BACKSPACE) ||
			(mouse.buttons & HALO_DC_MOUSE_RIGHT))
			press_analog(gamepad, XINPUT_GAMEPAD_B, 255);
		if (key(&keyboard, HALO_DC_KEY_E)) press_analog(gamepad, XINPUT_GAMEPAD_X, 255);
		if (key(&keyboard, HALO_DC_KEY_TAB)) press_analog(gamepad, XINPUT_GAMEPAD_Y, 255);
		return;
	}

	/* the game, MCC's Halo CE layout (phase KBM, the user, 2026-12-18): W A S D move, the mouse looks
	(halo_linux_mouse_look), and the arrows look too */
	digital_stick(key(&keyboard, HALO_DC_KEY_W), key(&keyboard, HALO_DC_KEY_S), key(&keyboard, HALO_DC_KEY_A),
		key(&keyboard, HALO_DC_KEY_D), (keyboard.modifiers & HALO_DC_KEY_MOD_CTRL) || key(&keyboard, HALO_DC_KEY_C),
		&x, &y);
	gamepad->sThumbLX = stronger(gamepad->sThumbLX, x);
	gamepad->sThumbLY = stronger(gamepad->sThumbLY, y);
	digital_stick(key(&keyboard, HALO_DC_KEY_UP), key(&keyboard, HALO_DC_KEY_DOWN), key(&keyboard, HALO_DC_KEY_LEFT),
		key(&keyboard, HALO_DC_KEY_RIGHT), FALSE, &x, &y);
	gamepad->sThumbRX = stronger(gamepad->sThumbRX, x);
	gamepad->sThumbRY = stronger(gamepad->sThumbRY, y);
	/* jump: Space [A]; melee: Q, the mouse's side button [B]; action and reload: E, R (the Xbox's X); switch weapon:
	1 [Y]; switch grenade: G, 2, 3 [Black]; flashlight: 4 [White]; throw grenade: F [L trigger] */
	if (key(&keyboard, HALO_DC_KEY_SPACE)) press_analog(gamepad, XINPUT_GAMEPAD_A, 255);
	if (key(&keyboard, HALO_DC_KEY_Q) || (mouse.buttons & HALO_DC_MOUSE_SIDE))
		press_analog(gamepad, XINPUT_GAMEPAD_B, 255);
	if (key(&keyboard, HALO_DC_KEY_E) || key(&keyboard, HALO_DC_KEY_R)) press_analog(gamepad, XINPUT_GAMEPAD_X, 255);
	if (key(&keyboard, HALO_DC_KEY_1)) press_analog(gamepad, XINPUT_GAMEPAD_Y, 255);
	if (key(&keyboard, HALO_DC_KEY_G) || key(&keyboard, HALO_DC_KEY_2) || key(&keyboard, HALO_DC_KEY_3))
		press_analog(gamepad, XINPUT_GAMEPAD_BLACK, 255);
	if (key(&keyboard, HALO_DC_KEY_4)) press_analog(gamepad, XINPUT_GAMEPAD_WHITE, 255);
	if (key(&keyboard, HALO_DC_KEY_F)) press_analog(gamepad, XINPUT_GAMEPAD_LEFT_TRIGGER, 255);
	/* the right mouse button: the zoom on foot [right stick click], in a vehicle (driver or gunner) its secondary fire
	[L trigger] */
	if (mouse.buttons & HALO_DC_MOUSE_RIGHT)
	{
		if (halo_dc_local_player_seated())
			press_analog(gamepad, XINPUT_GAMEPAD_LEFT_TRIGGER, 255);
		else
			gamepad->wButtons |= XINPUT_GAMEPAD_RIGHT_THUMB;
	}
	if (mouse.buttons & HALO_DC_MOUSE_LEFT) press_analog(gamepad, XINPUT_GAMEPAD_RIGHT_TRIGGER, 255);
	if (key(&keyboard, HALO_DC_KEY_ESCAPE) || key(&keyboard, HALO_DC_KEY_ENTER))
		gamepad->wButtons |= XINPUT_GAMEPAD_START;
	if (key(&keyboard, HALO_DC_KEY_TAB)) gamepad->wButtons |= XINPUT_GAMEPAD_BACK;
	if ((keyboard.modifiers & HALO_DC_KEY_MOD_CTRL) || key(&keyboard, HALO_DC_KEY_C))
		gamepad->wButtons |= XINPUT_GAMEPAD_LEFT_THUMB;
	if (key(&keyboard, HALO_DC_KEY_Z) || (mouse.buttons & HALO_DC_MOUSE_MIDDLE))
		gamepad->wButtons |= XINPUT_GAMEPAD_RIGHT_THUMB;
	/* a turn of the wheel switches weapons once */
	if (mouse.dz && controller->switch_pulse == 0)
		controller->switch_pulse = PULSE_POLLS;
	if (controller->switch_pulse > 0)
	{
		controller->switch_pulse--;
		if (controller->switch_pulse > 0)
			press_analog(gamepad, XINPUT_GAMEPAD_Y, 255);
	}
}

static BOOL keyboard_or_mouse(void)
{
	struct halo_dc_keyboard keyboard;
	struct halo_dc_mouse mouse;

	return halo_dc_keyboard_read(&keyboard) || halo_dc_mouse_read(&mouse);
}

/* ---------- the diagnostic */

static void log_state(int port, int context, const struct halo_dc_pad *pad, const XINPUT_GAMEPAD *gamepad)
{
	static const char *contexts[] = { "other", "menu", "game" };

	halo_dc_input_log("input: port=%d %s dc=%04lx L=%d R=%d stick=%d,%d stick2=%d,%d -> xbox=%04x "
		"A=%d B=%d X=%d Y=%d black=%d white=%d LT=%d RT=%d left=%d,%d right=%d,%d",
		port, contexts[context], pad->buttons, pad->left_trigger, pad->right_trigger, pad->stick_x, pad->stick_y,
		pad->stick2_x, pad->stick2_y, gamepad->wButtons,
		gamepad->bAnalogButtons[XINPUT_GAMEPAD_A], gamepad->bAnalogButtons[XINPUT_GAMEPAD_B],
		gamepad->bAnalogButtons[XINPUT_GAMEPAD_X], gamepad->bAnalogButtons[XINPUT_GAMEPAD_Y],
		gamepad->bAnalogButtons[XINPUT_GAMEPAD_BLACK], gamepad->bAnalogButtons[XINPUT_GAMEPAD_WHITE],
		gamepad->bAnalogButtons[XINPUT_GAMEPAD_LEFT_TRIGGER], gamepad->bAnalogButtons[XINPUT_GAMEPAD_RIGHT_TRIGGER],
		gamepad->sThumbLX, gamepad->sThumbLY, gamepad->sThumbRX, gamepad->sThumbRY);
}

/* what the game made of it: the port's player's controls and view (the first
player's, or in split screen each player's, "input: game port=N"), each half
second while the game is played and when its controls change */
static void log_game(int port)
{
	static unsigned long logged_ms[HALO_DC_PORT_COUNT];
	static unsigned char logged_buttons[HALO_DC_PORT_COUNT][12];
	unsigned long now = halo_dc_milliseconds();
	const struct dc_game_input_state *state;
	const struct dc_observer_result *camera;
	unsigned char buttons[12];
	char prefix[24];
	int index;

	if (port < 0 || port >= HALO_DC_PORT_COUNT)
		return;
	state = input_abstraction_get_input_state(port);
	if (!state)
		return;
	for (index = 0; index < 12; index++)
		buttons[index] = state->buttons[index] != 0;
	if (now - logged_ms[port] < 500 && !memcmp(buttons, logged_buttons[port], sizeof(buttons)))
		return;
	logged_ms[port] = now;
	memcpy(logged_buttons[port], buttons, sizeof(buttons));
	camera = observer_get_camera(port);
	if (!camera)
		return;
	/* (port 0's line is as it was, input_test.py reads it) */
	if (port)
		snprintf(prefix, sizeof(prefix), "game port=%d ", port);
	else
		snprintf(prefix, sizeof(prefix), "game ");
	halo_dc_input_log("input: %sforward=%.2f strafe=%.2f yaw=%.2f pitch=%.2f buttons=%d%d%d%d%d%d%d%d%d%d%d%d "
		"camera=%.2f,%.2f,%.2f facing=%.2f,%.2f,%.2f", prefix,
		state->forward_movement, state->strafe, state->yaw, state->pitch,
		state->buttons[0] != 0, state->buttons[1] != 0, state->buttons[2] != 0, state->buttons[3] != 0,
		state->buttons[4] != 0, state->buttons[5] != 0, state->buttons[6] != 0, state->buttons[7] != 0,
		state->buttons[8] != 0, state->buttons[9] != 0, state->buttons[10] != 0, state->buttons[11] != 0,
		camera->position[0], camera->position[1], camera->position[2],
		camera->forward[0], camera->forward[1], camera->forward[2]);
}

/* ---------- the port's state */

static int controller_port(HANDLE device)
{
	int port;

	for (port = 0; port < HALO_DC_PORT_COUNT; port++)
	{
		if (device == (HANDLE)&controllers[port] && controllers[port].open)
			return port;
	}
	return -1;
}

/* the port's controller (or the script's): nonzero when there is one */
static int port_pad(int port, int context, struct halo_dc_pad *pad)
{
	int connected = halo_dc_pad_read(port, pad);

#ifdef HALO_DC_NO_INPUT
	{
		unsigned long capabilities = pad->capabilities;

		memset(pad, 0, sizeof(*pad));
		pad->capabilities = capabilities;
	}
#endif
	if (halo_dc_script_pad(port, context, pad))
		return 1;
#ifdef HALO_DC_NO_INPUT
	if (!connected && port == 0)
		return 1;
#endif
	if (!connected && port == 0 && keyboard_or_mouse())
	{
		/* a keyboard and mouse alone: the first player's gamepad */
		memset(pad, 0, sizeof(*pad));
		return 1;
	}
	return connected;
}

static void gamepad_from_pad(struct controller *controller, int port, int context, const struct halo_dc_pad *pad,
	XINPUT_GAMEPAD *gamepad)
{
	unsigned long buttons;
	unsigned long pressed;

	memset(gamepad, 0, sizeof(*gamepad));
	buttons = pad_buttons(controller, pad);
	if ((context == HALO_DC_CONTEXT_MENU) != (controller->context == HALO_DC_CONTEXT_MENU))
	{
		/* what is held as the game goes into or out of a menu waits to be
		let go of; the game's own state starts again */
		controller->ignored = buttons;
		controller->layer = FALSE;
		controller->layer_ignored = 0;
		controller->crouched = FALSE;
		controller->start_combined = FALSE;
		controller->start_pulse = 0;
	}
	controller->context = context;
	controller->ignored &= buttons;
	buttons &= ~controller->ignored;
	pressed = buttons & ~controller->held;

	if (context == HALO_DC_CONTEXT_MENU)
	{
		menu_gamepad(pad, buttons, gamepad);
	}
	else
	{
		short move_x, move_y, look_x, look_y;
		unsigned long controls = game_controls(controller, pad, buttons, pressed, &move_x, &move_y, &look_x, &look_y);

		gamepad_from_controls(controls, pad, gamepad);
		gamepad->sThumbLX = move_x;
		gamepad->sThumbLY = move_y;
		gamepad->sThumbRX = look_x;
		gamepad->sThumbRY = look_y;
	}
	controller->held = buttons;

	if (port == 0)
	{
		keyboard_mouse_gamepad(controller, context, gamepad);
		if (abs(gamepad->sThumbRX) > STICK_AIMING_DEFLECTION || abs(gamepad->sThumbRY) > STICK_AIMING_DEFLECTION)
			stick_aimed_ms = halo_dc_milliseconds();
	}
}

/* phase CTL (the profile's Controller Setup screen, ui_widget.c): whether the controller on the gamepad's port (the
keyboard and mouse are port 0's) has a second stick: the pad whose layout the profile's thumbstick and button
settings are for. The standard pad, or no pad, is not */
int halo_dc_controller_two_stick(short controller_index)
{
	struct halo_dc_pad pad;

	if (controller_index < 0 || controller_index >= HALO_DC_PORT_COUNT)
		return 0;
	/* (as the gamepad is made of it: the script's pad where a test plays one) */
	port_pad(controller_index, HALO_DC_CONTEXT_MENU, &pad);
	return (pad.capabilities & HALO_DC_HAS_SECOND_STICK) != 0;
}

/* ---------- XAPI */

VOID WINAPI XInitDevices(DWORD preallocation_type_count, PXDEVICE_PREALLOC_TYPE preallocation_types)
{
	/* KOS enumerates the Maple bus at start-up */
	(void)preallocation_type_count;
	(void)preallocation_types;
}

BOOL WINAPI XGetDeviceChanges(PXPP_DEVICE_TYPE device_type, PDWORD insertions, PDWORD removals)
{
	*insertions = 0;
	*removals = 0;
	if (device_type == XDEVICE_TYPE_GAMEPAD)
	{
		DWORD connected = halo_dc_pads_connected();
		struct halo_dc_pad pad;

		/* (the keyboard and mouse, or the script, make a gamepad of port 0;
		the script's port is connected while it plays) */
		if (!(connected & 1) && keyboard_or_mouse())
			connected |= 1;
#ifdef HALO_DC_NO_INPUT
		/* port: (phase WL) a bench's or test's first player is port 0 with
		a still pad wherever the console's pad is plugged in (port B on the
		dcload console): its scripted hooks run as in Flycast */
		connected |= 1;
#endif
		{
			int port;

			for (port = 0; port < HALO_DC_PORT_COUNT; port++)
			{
				if (!(connected & (1UL << port)) && halo_dc_script_pad(port, controllers[port].context, &pad))
					connected |= 1UL << port;
			}
		}
		*insertions = connected & ~reported_gamepads;
		*removals = reported_gamepads & ~connected;
		reported_gamepads = connected;
	}
	return *insertions || *removals;
}

HANDLE WINAPI XInputOpen(PXPP_DEVICE_TYPE device_type, DWORD port, DWORD slot,
	PXINPUT_POLLING_PARAMETERS polling_parameters)
{
	(void)slot;
	(void)polling_parameters;
	if (device_type == XDEVICE_TYPE_GAMEPAD && port < HALO_DC_PORT_COUNT)
	{
		memset(&controllers[port], 0, sizeof(controllers[port]));
		controllers[port].open = TRUE;
		return (HANDLE)&controllers[port];
	}
	SetLastError(ERROR_DEVICE_NOT_CONNECTED);
	return NULL;
}

VOID WINAPI XInputClose(HANDLE device)
{
	struct controller *controller = (struct controller *)device;

	if (controller)
		controller->open = FALSE;
}

DWORD WINAPI XInputGetState(HANDLE device, PXINPUT_STATE state)
{
	int port = controller_port(device);
	struct controller *controller;
	struct halo_dc_pad pad;
	int context;

	memset(state, 0, sizeof(*state));
	if (port < 0)
		return ERROR_DEVICE_NOT_CONNECTED;
	controller = &controllers[port];
	context = game_context(port);
	if (!port_pad(port, context, &pad))
		return ERROR_DEVICE_NOT_CONNECTED;
	gamepad_from_pad(controller, port, context, &pad, &state->Gamepad);
#ifdef HALO_DC_TEST_BOTS
	/* (--test-bots: the bench's other players, moved each frame) */
	if (port == 0 && context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern void halo_dc_test_bots_update(int count, unsigned long frame, unsigned long milliseconds); /* dc_game_test.c */

		halo_dc_test_bots_update(HALO_DC_TEST_BOTS, halo_dc_frames_presented, halo_dc_milliseconds());
	}
#endif
#ifdef HALO_DC_PLAYTEST
	/* (--playtest: a player profile at the first menu; the target's spawns
	and deaths logged) */
	if (port == 0 && context == HALO_DC_CONTEXT_MENU)
	{
		extern void halo_dc_playtest_menu(void); /* dc_game_test.c */

		halo_dc_playtest_menu();
	}
	if (port == 0 && context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern void halo_dc_playtest_update(unsigned long frame); /* dc_game_test.c */

		halo_dc_playtest_update(halo_dc_frames_presented);
	}
#endif
#ifdef HALO_DC_AUTOFIRE
	/* (--autofire: the first player fires two seconds in four, from frame
	120, for the bench) */
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */

		/* (and looks down first, frames 100 to 112, so the shots land near:
		the decals and the muzzle flash seen close) */
#ifdef HALO_DC_TEST_VEHICLE
		/* (--test-vehicle: into the vehicle at frame 60, then driving
		forward and turning gently from frame 120) */
		{
			static const char *const names[] = { "", "warthog", "ghost", "scorpion" };
			extern int halo_dc_test_enter_vehicle(const char *which); /* dc_game_test.c */
			static int seated;

			if (port == 0 && context == HALO_DC_CONTEXT_GAME && halo_dc_frames_presented >= 60 && !seated)
				seated = halo_dc_test_enter_vehicle(names[HALO_DC_TEST_VEHICLE]);
#ifndef HALO_DC_TEST_VEHICLE_STILL /* (--test-vehicle-still: parked) */
			if (seated && port == 0 && context == HALO_DC_CONTEXT_GAME && halo_dc_frames_presented >= 120)
			{
				state->Gamepad.sThumbLY = 32767;
				state->Gamepad.sThumbRX = 9000;
			}
#endif
		}
#elif !defined(HALO_DC_PLAYTEST)
		/* (with --playtest the view stays level, at the target put before the
		player: its shield hit, dc_game_test.c) */
		if (port == 0 && context == HALO_DC_CONTEXT_GAME && halo_dc_frames_presented >= 100 &&
			halo_dc_frames_presented < 112)
			state->Gamepad.sThumbRY = -32767;
#endif
#ifndef HALO_DC_TEST_VEHICLE_STILL /* (--test-vehicle-still: no wall-clock trigger: the two builds' frames are the same) */
		if (port == 0 && context == HALO_DC_CONTEXT_GAME && halo_dc_frames_presented >= 120 &&
			(halo_dc_milliseconds() / 2000) % 2 == 0)
			press_analog(&state->Gamepad, XINPUT_GAMEPAD_RIGHT_TRIGGER, 255);
#endif
	}
#endif
#ifdef HALO_DC_TEST_WEAPON
	/* (--test-weapon NAME: the weapon in the first player's hands from
	frame 90: dc_game_test.c) */
	if (port == 0 && context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern int halo_dc_test_give_weapon(char const *which); /* dc_game_test.c */
		static int held;

		if (!held && halo_dc_frames_presented >= 90)
			held = halo_dc_test_give_weapon(HALO_DC_TEST_WEAPON);
	}
#endif
#ifdef HALO_DC_TEST_WEAPON_EVERY
	/* (--test-weapon-every NAME: from frame 90 every local player holds a
	new weapon of that tag; tried until frame 300: dc_game_test.c) */
	if (port == 0 && context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern int halo_dc_test_give_weapon_every(char const *which); /* dc_game_test.c */
		static int held;

		if (!held && halo_dc_frames_presented >= 90 && halo_dc_frames_presented < 300)
			held = halo_dc_test_give_weapon_every(HALO_DC_TEST_WEAPON_EVERY);
	}
#endif
#ifdef HALO_DC_GALLERY
	/* (--test-gallery PLAN: the weapon gallery's trigger and zoom, dc_game_test.c) */
	if (port == 0 && context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern int halo_dc_gallery_input(unsigned long frame, int *zoom); /* dc_game_test.c */
		int zoom;

		if (halo_dc_gallery_input(halo_dc_frames_presented, &zoom))
			press_analog(&state->Gamepad, XINPUT_GAMEPAD_RIGHT_TRIGGER, 255);
		if (zoom == 2)
			press_analog(&state->Gamepad, XINPUT_GAMEPAD_X, 255);
		else if (zoom)
			state->Gamepad.wButtons |= XINPUT_GAMEPAD_RIGHT_THUMB;
	}
#endif
#ifdef HALO_DC_TEST_POWERUPS
	/* (--test-powerups: the floor's equipment before the first player at
	frame 150: dc_game_test.c) */
	if (port == 0 && context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern int halo_dc_test_place_powerups(float distance); /* dc_game_test.c */
		static int placed;

		/* (again each frame until something is placed: on the console the
		player may not be in the game yet at frame 150, phase WL) */
		if (!placed && halo_dc_frames_presented >= 150)
			placed = halo_dc_test_place_powerups(HALO_DC_TEST_POWERUPS);
#ifdef HALO_DC_WL_TOUR
		/* (--wl-tour: a stop of the walk about the row every 60 frames from
		frame 240: dc_game_test.c; dc_pvr.c writes each stop's frames) */
		{
			extern void halo_dc_test_powerups_tour(int stop); /* dc_game_test.c */
			static int next_stop;

			if (placed && next_stop < HALO_DC_WL_TOUR && halo_dc_frames_presented >= 240 + 60 * (unsigned long)next_stop)
				halo_dc_test_powerups_tour(next_stop++);
		}
#endif
	}
#endif
#ifdef HALO_DC_TEST_FIGHT
	/* (--test-fight, PROBE: the local players fight each other from the
	game's tick 240: dc_game_test.c) */
	if (context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern int halo_dc_test_fight_input(int port, unsigned long frame, short *move_x, short *move_y);
		short move_x, move_y;
		int buttons = halo_dc_test_fight_input(port, halo_dc_frames_presented, &move_x, &move_y);

		if (buttons >= 0)
		{
			state->Gamepad.sThumbLX = move_x;
			state->Gamepad.sThumbLY = move_y;
			state->Gamepad.sThumbRX = 0;
			state->Gamepad.sThumbRY = 0;
			if (buttons & 1)
				press_analog(&state->Gamepad, XINPUT_GAMEPAD_RIGHT_TRIGGER, 255);
			if (buttons & 2)
				press_analog(&state->Gamepad, XINPUT_GAMEPAD_LEFT_TRIGGER, 255);
			if (buttons & 4)
				press_analog(&state->Gamepad, XINPUT_GAMEPAD_B, 255);
		}
	}
#endif
#ifdef HALO_DC_TEST_CAMO_POSE
	/* (--test-camo-pose, PROBE: the first player camouflaged, the others looking at it: dc_camo_pose.c) */
	if (context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern int halo_dc_test_camo_pose_input(int port, unsigned long frame, short *move_x, short *move_y);
		short move_x, move_y;

		if (halo_dc_test_camo_pose_input(port, halo_dc_frames_presented, &move_x, &move_y) >= 0)
		{
			state->Gamepad.sThumbLX = move_x;
			state->Gamepad.sThumbLY = move_y;
			state->Gamepad.sThumbRX = 0;
			state->Gamepad.sThumbRY = 0;
		}
	}
#endif
#ifdef HALO_DC_TEST_VEHICLE_POSE
	/* (--test-vehicle-pose, PROBE: each player on foot or seated in a Warthog at a slot of the field: dc_vehicle_pose.c) */
	if (context == HALO_DC_CONTEXT_GAME)
	{
		extern int halo_dc_test_vehicle_pose_input(int port, short *move_x, short *move_y, short *look_x);
		short move_x, move_y, look_x;

		if (halo_dc_test_vehicle_pose_input(port, &move_x, &move_y, &look_x) >= 0)
		{
			state->Gamepad.sThumbLX = move_x;
			state->Gamepad.sThumbLY = move_y;
			state->Gamepad.sThumbRX = look_x;
			state->Gamepad.sThumbRY = 0;
		}
	}
#endif
#ifdef HALO_DC_TEST_CENSUS
	/* (--test-census, PROBE: every local player through the census's
	phases from frame 300: dc_game_test.c) */
	if (context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern int halo_dc_test_census_input(int port, unsigned long frame, short *move_y); /* dc_game_test.c */
		short move_y = 0;
		int buttons = halo_dc_test_census_input(port, halo_dc_frames_presented, &move_y);

		if (buttons >= 0)
		{
			state->Gamepad.sThumbLX = 0;
			state->Gamepad.sThumbLY = move_y;
			state->Gamepad.sThumbRX = 0;
			state->Gamepad.sThumbRY = 0;
			if (buttons & 1)
				press_analog(&state->Gamepad, XINPUT_GAMEPAD_RIGHT_TRIGGER, 255);
			if (buttons & 2)
				press_analog(&state->Gamepad, XINPUT_GAMEPAD_LEFT_TRIGGER, 255);
			if (buttons & 8)
				state->Gamepad.wButtons |= XINPUT_GAMEPAD_RIGHT_THUMB;
		}
	}
#endif
#ifdef HALO_DC_TEST_TURN
	/* (--test-turn: the local players' views turning, dc_game_test.c) */
	if (port == 0 && context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern void halo_dc_test_turn(unsigned long frame); /* dc_game_test.c */

		halo_dc_test_turn(halo_dc_frames_presented);
	}
#endif
#ifdef HALO_DC_SKY_LOOK
	/* (--sky-look, PROBE: the local players' views held in the sky's shots, dc_game_test.c) */
	if (port == 0 && context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern void halo_dc_sky_look(unsigned long frame); /* dc_game_test.c */

		halo_dc_sky_look(halo_dc_frames_presented);
	}
#endif
#ifdef HALO_DC_TEST_WALK
	/* (--test-walk, PROBE: from frame 120 every local player walks forward,
	turning: dc_game_test.c) */
	if (context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern void halo_dc_test_walk(unsigned long frame); /* dc_game_test.c */

		if (port == 0)
			halo_dc_test_walk(halo_dc_frames_presented);
		if (halo_dc_frames_presented >= HALO_DC_TEST_WALK_START)
			state->Gamepad.sThumbLY = 24000;
	}
#endif
#ifdef HALO_DC_TEST_KING_LOOK
	/* (--test-king-look: the players about the hill at frame 150:
	dc_game_test.c) */
	if (port == 0 && context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern void halo_dc_test_king_look(void); /* dc_game_test.c */
		static int placed;

		if (!placed && halo_dc_frames_presented >= 150)
		{
			halo_dc_test_king_look();
			placed = 1;
		}
	}
#endif
#ifdef HALO_DC_TEST_SIGHTLINE
	/* (--test-sightline: the first player put at the sightline's place at frame 120, once: dc_game_test.c) */
	if (port == 0 && context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern int halo_dc_test_sightline(int stop); /* dc_game_test.c */
		static const float stops[] = { HALO_DC_TEST_SIGHTLINE };
		static int next_stop;

		if (next_stop < (int)(sizeof(stops) / sizeof(stops[0]) / 6) && halo_dc_frames_presented >= 120 + 60 * next_stop)
		{
			next_stop = halo_dc_test_sightline(next_stop);
		}
	}
#endif
#ifdef HALO_DC_PROBE_HV_EVERY
	/* (PROBE, phase HV3: a live game stopped a few seconds at a fixed set of frames for its pictures: dc_game_test.c) */
	if (port == 0 && context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern void halo_dc_hv_every(unsigned long frame); /* dc_game_test.c */

		halo_dc_hv_every(halo_dc_frames_presented);
	}
#endif
#ifdef HALO_DC_TEST_TOUR
	/* (--test-tour, phase MX's probe: the map census's tour, every local player put at its stops: dc_game_test.c) */
	if (port == 0 && context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern void halo_dc_test_tour(unsigned long frame); /* dc_game_test.c */

		halo_dc_test_tour(halo_dc_frames_presented);
	}
	/* (and the stress bench's trigger, each port's player: dc_game_test.c) */
	if (context == HALO_DC_CONTEXT_GAME)
	{
		extern int halo_dc_test_tour_input(int port); /* dc_game_test.c */
		int buttons = halo_dc_test_tour_input(port);

		if (buttons >= 0)
		{
			state->Gamepad.sThumbLX = 0;
			state->Gamepad.sThumbLY = 0;
			state->Gamepad.sThumbRX = 0;
			state->Gamepad.sThumbRY = 0;
			if (buttons & 1)
				press_analog(&state->Gamepad, XINPUT_GAMEPAD_RIGHT_TRIGGER, 255);
		}
	}
#endif
#ifdef HALO_DC_TEST_FLAG_LOOK
	/* (--test-flag-look: the players about the flags at frame 150:
	dc_game_test.c) */
	if (port == 0 && context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern void halo_dc_test_flag_look(void); /* dc_game_test.c */
		static int placed;

		if (!placed && halo_dc_frames_presented >= 150)
		{
			halo_dc_test_flag_look();
			placed = 1;
		}
#ifdef HALO_DC_TEST_FLAG_TURN
		{
			extern void halo_dc_test_flag_turn(unsigned long frame); /* dc_game_test.c */

			if (placed)
				halo_dc_test_flag_turn(halo_dc_frames_presented);
		}
#endif
	}
#endif
#ifdef HALO_DC_TEST_GLASS_PHASES
	/* (--test-glass-phases: the sniper's zoom pressed as the phases' second
	round begins (2x), and twice as it ends (10x, then out): each press held
	4 frames, then 4 frames released) */
	if (port == 0 && context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern int dc_native_glass_slot(void); /* dc_xbox_native.c */
		static int last_slot = -1, presses;
		static unsigned long pressed_at;
		int slot = dc_native_glass_slot();

		if (last_slot >= 0 && slot != last_slot && (slot == 6 || slot == 0) && halo_dc_frames_presented > 200)
		{
			presses += slot == 6 ? 1 : 2;
			if (!pressed_at)
				pressed_at = halo_dc_frames_presented;
		}
		last_slot = slot;
		if (presses && pressed_at)
		{
			unsigned long held = halo_dc_frames_presented - pressed_at;

			if (held < 4)
				state->Gamepad.wButtons |= XINPUT_GAMEPAD_RIGHT_THUMB;
			else if (held >= 8)
			{
				presses--;
				pressed_at = presses ? halo_dc_frames_presented : 0;
			}
		}
	}
#endif
#ifdef HALO_DC_TEST_ZOOM
	/* (--test-zoom: the first player switches to the second weapon, the
	pistol at a multiplayer spawn, at frame 60, and zooms at frame 150: the
	scope's mask, for the bench; with --test-weapon, its weapon zoomed) */
	if (port == 0 && context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */

#ifndef HALO_DC_TEST_WEAPON
		if (halo_dc_frames_presented >= 60 && halo_dc_frames_presented < 64)
			press_analog(&state->Gamepad, XINPUT_GAMEPAD_Y, 255);
#endif
		if (halo_dc_frames_presented >= 150 && halo_dc_frames_presented < 154)
			state->Gamepad.wButtons |= XINPUT_GAMEPAD_RIGHT_THUMB;
	}
#endif
#ifdef HALO_DC_ROUTE
	/* (--route: the playthrough route steers the first player and fires:
	dc_game_test.c) */
	if (port == 0 && context == HALO_DC_CONTEXT_GAME)
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		extern int halo_dc_route_input(unsigned long frame, short *move_x, short *move_y, int *fire);
		short move_x, move_y;
		int fire;

		if (halo_dc_route_input(halo_dc_frames_presented, &move_x, &move_y, &fire))
		{
			state->Gamepad.sThumbLX = move_x;
			state->Gamepad.sThumbLY = move_y;
			state->Gamepad.sThumbRX = 0;
			state->Gamepad.sThumbRY = 0;
			if (fire)
				press_analog(&state->Gamepad, XINPUT_GAMEPAD_RIGHT_TRIGGER, 255);
		}
	}
#endif
	if (memcmp(&state->Gamepad, &controller->previous, sizeof(state->Gamepad)))
	{
		controller->packet_number++;
		controller->previous = state->Gamepad;
		if (halo_dc_input_logging())
			log_state(port, context, &pad, &state->Gamepad);
	}
	else if (halo_dc_input_logging() && memcmp(&pad, &controller->last_pad, sizeof(pad)))
	{
		log_state(port, context, &pad, &state->Gamepad);
	}
#ifdef HALO_DC_PLAYTEST
	/* (--playtest: Back with the D-pad's right or left, the next or the
	previous map; with its up, the other game type: dc_game_test.c) */
	if (port == 0 && context == HALO_DC_CONTEXT_GAME && (pad.buttons & HALO_DC_PAD_D))
	{
		extern void halo_dc_playtest_switch_map(int step); /* dc_game_test.c */
		extern void halo_dc_playtest_switch_gametype(void); /* dc_game_test.c */
		unsigned long pressed = pad.buttons & ~controller->last_pad.buttons;

		if (pressed & HALO_DC_PAD_RIGHT)
			halo_dc_playtest_switch_map(1);
		else if (pressed & HALO_DC_PAD_LEFT)
			halo_dc_playtest_switch_map(-1);
		else if (pressed & HALO_DC_PAD_UP)
			halo_dc_playtest_switch_gametype();
	}
#endif
	controller->last_pad = pad;
	if (context == HALO_DC_CONTEXT_GAME && halo_dc_input_logging())
		log_game(port);
	state->dwPacketNumber = controller->packet_number;
	return ERROR_SUCCESS;
}

DWORD WINAPI XInputSetState(HANDLE device, PXINPUT_FEEDBACK feedback)
{
	if (!feedback)
		return ERROR_INVALID_PARAMETER;
	feedback->Header.dwStatus = ERROR_SUCCESS;
	return controller_port(device) < 0 ? ERROR_DEVICE_NOT_CONNECTED : ERROR_SUCCESS;
}

DWORD WINAPI XInputDebugInitKeyboardQueue(PXINPUT_DEBUG_KEYQUEUE_PARAMETERS parameters)
{
	(void)parameters;
	return ERROR_SUCCESS;
}

DWORD WINAPI XInputDebugGetKeystroke(PXINPUT_DEBUG_KEYSTROKE keystroke)
{
	/* no debug keyboard */
	memset(keystroke, 0, sizeof(*keystroke));
	return ERROR_HANDLE_EOF;
}

/* ---------- the game's look code's hooks (source/game/player_control.c,
source/input/input_abstraction.c) */

/* the mouse's turn since the last call, radians, for the player on gamepad
0; and, for every gamepad, that the game is being played */
int halo_linux_mouse_look(short gamepad_index, float *yaw, float *pitch)
{
	struct halo_dc_mouse mouse;
	unsigned long now = halo_dc_milliseconds();
	float polls;

	*yaw = 0.0f;
	*pitch = 0.0f;
	if (gamepad_index >= 0 && gamepad_index < HALO_DC_PORT_COUNT)
	{
		game_look_ms[gamepad_index] = now;
		game_looked[gamepad_index] = TRUE;
	}
	if (gamepad_index != 0)
		return FALSE;
	/* (the Maple bus's poll's motion, each poll's replacing the last: the
	mouse's speed, over the time since the last call) */
	polls = mouse_read_ms ? (float)(now - mouse_read_ms) / MAPLE_POLL_MILLISECONDS : 1.0f;
	mouse_read_ms = now;
	if (polls > 6.0f)
		polls = 6.0f;
	if (!halo_dc_mouse_read(&mouse))
		return FALSE;
#ifdef HALO_DC_NO_INPUT
	return FALSE;
#endif
	if (mouse.dx == 0 && mouse.dy == 0)
		return FALSE;
	mouse_moved_ms = now;
	*yaw = -(float)mouse.dx * MOUSE_RADIANS_PER_COUNT * polls;
	*pitch = -(float)mouse.dy * MOUSE_RADIANS_PER_COUNT * polls;
	return TRUE;
}

/* whether the player on the gamepad aims with the mouse (it moved after the
right stick last did): the view's magnetism leaves them be */
int halo_linux_mouse_aiming(short gamepad_index)
{
	return gamepad_index == 0 && mouse_moved_ms != 0 && mouse_moved_ms >= stick_aimed_ms;
}

/* the keyboard's own actions (OpenCE's halo_keyboard.h): none, the keyboard
presses the first player's gamepad */
unsigned long halo_keyboard_actions(short controller_index)
{
	(void)controller_index;
	return 0;
}
