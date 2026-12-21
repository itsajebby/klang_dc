/*
DC_MAPLE.C

The Dreamcast's controllers, keyboard and mouse on the Maple bus
(dc_maple.h), for the XInput calls of dc_xbox_input.c, and a test disc's
scripted input (input.txt).
*/

#include <kos.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "dc_maple.h"
#include "halo_parse.h"

static maple_device_t *port_device(int port, uint32_t function)
{
	maple_device_t *device;
	int index;

	for (index = 0; (device = maple_enum_type(index, function)) != NULL; index++)
	{
		if (device->port == port)
			return device;
	}
	return NULL;
}

unsigned long halo_dc_pads_connected(void)
{
	unsigned long mask = 0;
	int port;

	for (port = 0; port < HALO_DC_PORT_COUNT; port++)
	{
		if (port_device(port, MAPLE_FUNC_CONTROLLER))
			mask |= 1UL << port;
	}
	return mask;
}

int halo_dc_pad_read(int port, struct halo_dc_pad *pad)
{
	static const struct
	{
		uint32_t kos;
		unsigned long halo;
	} buttons[] =
	{
		{ CONT_A, HALO_DC_PAD_A }, { CONT_B, HALO_DC_PAD_B }, { CONT_X, HALO_DC_PAD_X },
		{ CONT_Y, HALO_DC_PAD_Y }, { CONT_START, HALO_DC_PAD_START },
		{ CONT_DPAD_UP, HALO_DC_PAD_UP }, { CONT_DPAD_DOWN, HALO_DC_PAD_DOWN },
		{ CONT_DPAD_LEFT, HALO_DC_PAD_LEFT }, { CONT_DPAD_RIGHT, HALO_DC_PAD_RIGHT },
		{ CONT_C, HALO_DC_PAD_C }, { CONT_Z, HALO_DC_PAD_Z }, { CONT_D, HALO_DC_PAD_D },
		{ CONT_DPAD2_UP, HALO_DC_PAD2_UP }, { CONT_DPAD2_DOWN, HALO_DC_PAD2_DOWN },
		{ CONT_DPAD2_LEFT, HALO_DC_PAD2_LEFT }, { CONT_DPAD2_RIGHT, HALO_DC_PAD2_RIGHT },
	};
	maple_device_t *device = port_device(port, MAPLE_FUNC_CONTROLLER);
	cont_state_t *state;
	size_t index;

	memset(pad, 0, sizeof(*pad));
	if (!device || (state = (cont_state_t *)maple_dev_status(device)) == NULL)
		return 0;
	for (index = 0; index < sizeof(buttons) / sizeof(buttons[0]); index++)
	{
		if (state->buttons & buttons[index].kos)
			pad->buttons |= buttons[index].halo;
	}
	if (cont_has_capabilities(device, CONT_CAPABILITIES_ANALOG))
		pad->capabilities |= HALO_DC_HAS_STICK;
	if (cont_has_capabilities(device, CONT_CAPABILITIES_TRIGGERS))
		pad->capabilities |= HALO_DC_HAS_TRIGGERS;
	if (cont_has_capabilities(device, CONT_CAPABILITIES_SECONDARY_ANALOG))
		pad->capabilities |= HALO_DC_HAS_SECOND_STICK;
	if (cont_has_capabilities(device, CONT_CAPABILITIES_SECONDARY_DPAD))
		pad->capabilities |= HALO_DC_HAS_SECOND_DPAD;
	pad->left_trigger = state->ltrig;
	pad->right_trigger = state->rtrig;
	pad->stick_x = state->joyx;
	pad->stick_y = state->joyy;
	pad->stick2_x = state->joy2x;
	pad->stick2_y = state->joy2y;
	/* (--log-input: each port's controller as the game sees it, once each
	time it changes: which layout dc_xbox_input.c gives it) */
	{
		static const maple_device_t *logged[4];

		if (port >= 0 && port < 4 && logged[port] != device)
		{
			logged[port] = device;
			halo_dc_input_log("input: port %c: %.30s, functions %08lx, capabilities %08lx -> stick %d, triggers %d, "
				"second stick %d, second d-pad %d", 'A' + port, device->info.product_name,
				(unsigned long)device->info.functions, (unsigned long)device->info.function_data[0],
				(pad->capabilities & HALO_DC_HAS_STICK) != 0, (pad->capabilities & HALO_DC_HAS_TRIGGERS) != 0,
				(pad->capabilities & HALO_DC_HAS_SECOND_STICK) != 0, (pad->capabilities & HALO_DC_HAS_SECOND_DPAD) != 0);
		}
	}
	return 1;
}

int halo_dc_keyboard_read(struct halo_dc_keyboard *keyboard)
{
	maple_device_t *device = maple_enum_type(0, MAPLE_FUNC_KEYBOARD);
	kbd_state_t *state;
	int key;

	memset(keyboard, 0, sizeof(*keyboard));
	if (!device || (state = (kbd_state_t *)maple_dev_status(device)) == NULL)
		return 0;
	{
		static const maple_device_t *logged;

		if (logged != device)
		{
			logged = device;
			halo_dc_input_log("input: a keyboard: %.30s (port %c)", device->info.product_name, 'A' + device->port);
		}
	}
	for (key = 0; key < HALO_DC_KEY_COUNT && key < KBD_MAX_KEYS; key++)
		keyboard->down[key] = state->key_states[key].is_down;
	keyboard->modifiers = state->cond.modifiers.raw;
	return 1;
}

int halo_dc_mouse_read(struct halo_dc_mouse *mouse)
{
	maple_device_t *device = maple_enum_type(0, MAPLE_FUNC_MOUSE);
	mouse_state_t *state;

	memset(mouse, 0, sizeof(*mouse));
	if (!device || (state = (mouse_state_t *)maple_dev_status(device)) == NULL)
		return 0;
	{
		static const maple_device_t *logged;

		if (logged != device)
		{
			logged = device;
			halo_dc_input_log("input: a mouse: %.30s (port %c)", device->info.product_name, 'A' + device->port);
		}
	}
	if (state->buttons & MOUSE_LEFTBUTTON) mouse->buttons |= HALO_DC_MOUSE_LEFT;
	if (state->buttons & MOUSE_RIGHTBUTTON) mouse->buttons |= HALO_DC_MOUSE_RIGHT;
	if (state->buttons & MOUSE_MIDDLEBUTTON) mouse->buttons |= HALO_DC_MOUSE_MIDDLE;
	if (state->buttons & MOUSE_SIDEBUTTON) mouse->buttons |= HALO_DC_MOUSE_SIDE;
	mouse->dx = state->dx;
	mouse->dy = state->dy;
	mouse->dz = state->dz;
	return 1;
}

unsigned long halo_dc_milliseconds(void)
{
	return (unsigned long)timer_ms_gettime64();
}

void halo_dc_input_log(const char *format, ...)
{
	char line[256];
	va_list arguments;

	va_start(arguments, format);
	vsnprintf(line, sizeof(line), format, arguments);
	va_end(arguments);
	printf("%s\n", line);
}

/* ---------- the scripted input */

#ifdef HALO_DC_DCLOAD_CONSOLE
const char *halo_dc_scene_file(const char *path); /* dc_stub.c: --dcload-console, /pc/ before /cd/ */
#define SCRIPT_PATH halo_dc_scene_file("/cd/input.txt")
#else
#define SCRIPT_PATH "/cd/input.txt"
#endif
#define MAXIMUM_SCRIPT_STEPS 256
#define MAXIMUM_MARK_LENGTH 32

enum
{
	_step_state,
	_step_mark,
	_step_end,
};

#define MAXIMUM_SCRIPT_KEYS 8

/* phase KBM: the first player's keyboard and mouse in a script ("key=W", "ctrl", "mouse=right", "wheel") */
struct script_kbm
{
	int key_count;
	unsigned char keys[MAXIMUM_SCRIPT_KEYS];
	int ctrl;
	unsigned long mouse; /* HALO_DC_MOUSE_* */
	int wheel;
};

struct script_step
{
	unsigned long time;
	int kind;
	int port; /* port: the port a state step is for (the script's "port" line, or its "pN" word) */
	struct halo_dc_pad pad;
	struct script_kbm kbm;
	char mark[MAXIMUM_MARK_LENGTH];
};

static struct
{
	int loaded;
	int present;
	int log;
	int port;
	unsigned ports; /* port: the ports the script plays on (the "port" line's, and every "pN" word's) */
	int anchor; /* HALO_DC_CONTEXT_* (OTHER: at once) */
	int step_count;
	struct script_step *steps;
	int started;
	unsigned long start;
	int next; /* the first step not yet begun */
	struct halo_dc_pad pad[HALO_DC_PORT_COUNT]; /* port: each port's, set by its own steps */
	struct script_kbm kbm; /* phase KBM: the keyboard and mouse the last state step held */
	int ended;
} script;

/* a script's key name: a letter, a digit, or one of a few named keys; 0 for none */
static int script_key_code(const char *name)
{
	static const struct
	{
		const char *name;
		int code;
	} named[] =
	{
		{ "Enter", HALO_DC_KEY_ENTER }, { "Escape", HALO_DC_KEY_ESCAPE }, { "Backspace", HALO_DC_KEY_BACKSPACE },
		{ "Tab", HALO_DC_KEY_TAB }, { "Space", HALO_DC_KEY_SPACE }, { "ArrowUp", HALO_DC_KEY_UP },
		{ "ArrowDown", HALO_DC_KEY_DOWN }, { "ArrowLeft", HALO_DC_KEY_LEFT }, { "ArrowRight", HALO_DC_KEY_RIGHT },
	};
	size_t index;

	if (name[0] && !name[1])
	{
		if (name[0] >= 'A' && name[0] <= 'Z')
			return 0x04 + (name[0] - 'A');
		if (name[0] >= 'a' && name[0] <= 'z')
			return 0x04 + (name[0] - 'a');
		if (name[0] >= '1' && name[0] <= '9')
			return 0x1e + (name[0] - '1');
		if (name[0] == '0')
			return 0x27;
	}
	for (index = 0; index < sizeof(named) / sizeof(named[0]); index++)
	{
		if (!strcasecmp(name, named[index].name))
			return named[index].code;
	}
	return 0;
}

static int parse_pair(const char *text, int *x, int *y)
{
	/* ("%d,%d" without the scanf family's 26 KB: halo_parse.h) */
	long first, second;
	char const *at = text;

	if (!halo_parse_long(&at, &first) || !halo_parse_character(&at, ',') || !halo_parse_long(&at, &second))
		return 0;
	*x = (int)first;
	*y = (int)second;

	return 1;
}

static int parse_step(char *line, struct script_step *step)
{
	static const struct
	{
		const char *name;
		unsigned long button;
	} names[] =
	{
		{ "A", HALO_DC_PAD_A }, { "B", HALO_DC_PAD_B }, { "X", HALO_DC_PAD_X }, { "Y", HALO_DC_PAD_Y },
		{ "C", HALO_DC_PAD_C }, { "Z", HALO_DC_PAD_Z }, { "D", HALO_DC_PAD_D },
		{ "Start", HALO_DC_PAD_START }, { "Up", HALO_DC_PAD_UP }, { "Down", HALO_DC_PAD_DOWN },
		{ "Left", HALO_DC_PAD_LEFT }, { "Right", HALO_DC_PAD_RIGHT },
		{ "Up2", HALO_DC_PAD2_UP }, { "Down2", HALO_DC_PAD2_DOWN },
		{ "Left2", HALO_DC_PAD2_LEFT }, { "Right2", HALO_DC_PAD2_RIGHT },
	};
	char *word;
	char *rest;
	size_t index;

	memset(step, 0, sizeof(*step));
	step->kind = _step_state;
	step->port = -1;
	step->pad.capabilities = HALO_DC_HAS_STICK | HALO_DC_HAS_TRIGGERS;
	word = strtok_r(line, " \t", &rest);
	if (!word)
		return 0;
	step->time = strtoul(word, NULL, 10);
	while ((word = strtok_r(NULL, " \t", &rest)) != NULL)
	{
		if (!strcmp(word, "-"))
			continue;
		/* port: "pN" (p0..p3) the port the step's state is for, as in "38000 p1 A" */
		if (word[0] == 'p' && word[1] >= '0' && word[1] < '0' + HALO_DC_PORT_COUNT && !word[2])
		{
			step->port = word[1] - '0';
			continue;
		}
		if (!strcmp(word, "end"))
		{
			step->kind = _step_end;
			continue;
		}
		if (!strcmp(word, "mark"))
		{
			word = strtok_r(NULL, " \t", &rest);
			step->kind = _step_mark;
			snprintf(step->mark, sizeof(step->mark), "%s", word ? word : "");
			continue;
		}
		if (!strncmp(word, "L=", 2))
		{
			step->pad.left_trigger = atoi(word + 2);
			continue;
		}
		if (!strncmp(word, "R=", 2))
		{
			step->pad.right_trigger = atoi(word + 2);
			continue;
		}
		/* phase KBM: the first player's keyboard and mouse */
		if (!strncmp(word, "key=", 4))
		{
			int code = script_key_code(word + 4);

			if (code && step->kbm.key_count < MAXIMUM_SCRIPT_KEYS)
				step->kbm.keys[step->kbm.key_count++] = (unsigned char)code;
			else
				halo_dc_input_log("input-script: unknown key '%s'", word + 4);
			continue;
		}
		if (!strcmp(word, "ctrl"))
		{
			step->kbm.ctrl = 1;
			continue;
		}
		if (!strncmp(word, "mouse=", 6))
		{
			if (!strcasecmp(word + 6, "left")) step->kbm.mouse |= HALO_DC_MOUSE_LEFT;
			else if (!strcasecmp(word + 6, "right")) step->kbm.mouse |= HALO_DC_MOUSE_RIGHT;
			else if (!strcasecmp(word + 6, "middle")) step->kbm.mouse |= HALO_DC_MOUSE_MIDDLE;
			else if (!strcasecmp(word + 6, "side")) step->kbm.mouse |= HALO_DC_MOUSE_SIDE;
			else halo_dc_input_log("input-script: unknown mouse button '%s'", word + 6);
			continue;
		}
		if (!strcmp(word, "wheel"))
		{
			step->kbm.wheel = 1;
			continue;
		}
		if (!strncmp(word, "stick=", 6) && parse_pair(word + 6, &step->pad.stick_x, &step->pad.stick_y))
			continue;
		if (!strncmp(word, "stick2=", 7) &&
			parse_pair(word + 7, &step->pad.stick2_x, &step->pad.stick2_y))
		{
			step->pad.capabilities |= HALO_DC_HAS_SECOND_STICK;
			continue;
		}
		for (index = 0; index < sizeof(names) / sizeof(names[0]); index++)
		{
			if (!strcasecmp(word, names[index].name))
			{
				step->pad.buttons |= names[index].button;
				break;
			}
		}
		if (index == sizeof(names) / sizeof(names[0]))
			halo_dc_input_log("input-script: unknown word '%s'", word);
	}
	return 1;
}

static void script_load(void)
{
	FILE *file;
	char line[256];

	script.loaded = 1;
	script.anchor = HALO_DC_CONTEXT_GAME;
	if ((file = fopen(SCRIPT_PATH, "r")) == NULL)
		return;
	script.steps = (struct script_step *)calloc(MAXIMUM_SCRIPT_STEPS, sizeof(*script.steps));
	if (!script.steps)
	{
		fclose(file);
		return;
	}
	script.present = 1;
	while (fgets(line, sizeof(line), file))
	{
		char *text = line;
		char *end;

		if ((end = strpbrk(text, "#\r\n")) != NULL)
			*end = '\0';
		while (*text == ' ' || *text == '\t')
			text++;
		if (!*text)
			continue;
		if (!strncmp(text, "log", 3))
			script.log = 1;
		else if (!strncmp(text, "port ", 5))
			script.port = atoi(text + 5);
		else if (!strncmp(text, "anchor ", 7))
		{
			text += 7;
			script.anchor = !strncmp(text, "menu", 4) ? HALO_DC_CONTEXT_MENU :
				!strncmp(text, "boot", 4) ? HALO_DC_CONTEXT_OTHER : HALO_DC_CONTEXT_GAME;
		}
		else if (script.step_count < MAXIMUM_SCRIPT_STEPS &&
			parse_step(text, &script.steps[script.step_count]))
		{
			struct script_step *step = &script.steps[script.step_count++];

			if (step->port < 0)
				step->port = script.port;
			script.ports |= 1u << step->port;
		}
	}
	fclose(file);
	halo_dc_input_log("input-script: %d steps on port %d, from the first %s", script.step_count, script.port,
		script.anchor == HALO_DC_CONTEXT_GAME ? "game" : script.anchor == HALO_DC_CONTEXT_MENU ? "menu" : "poll");
	{
		/* (what is on the bus: the test's devices) */
		int port;

		for (port = 0; port < HALO_DC_PORT_COUNT; port++)
		{
			maple_device_t *device = maple_enum_dev(port, 0);

			if (device)
				halo_dc_input_log("input-script: port %c: %.30s (functions %08lx)", 'A' + port,
					device->info.product_name, (unsigned long)device->info.functions);
		}
	}
}

int halo_dc_input_logging(void)
{
#ifdef HALO_DC_LOG_INPUT
	return 1;
#else
	if (!script.loaded)
		script_load();
	return script.log;
#endif
}

int halo_dc_script_pad(int port, int context, struct halo_dc_pad *pad)
{
	unsigned long elapsed;

	if (!script.loaded)
		script_load();
	/* (port: the script plays on every port a step names; the clock is the script's, so a step is begun by
	whichever port asks first) */
	if (!script.present || script.ended || port < 0 || port >= HALO_DC_PORT_COUNT || !(script.ports & (1u << port)))
		return 0;
	if (!script.started)
	{
		if (script.anchor != HALO_DC_CONTEXT_OTHER && context != script.anchor)
			return 0;
		script.started = 1;
		script.start = halo_dc_milliseconds();
		memset(script.pad, 0, sizeof(script.pad));
		memset(&script.kbm, 0, sizeof(script.kbm));
		for (elapsed = 0; elapsed < HALO_DC_PORT_COUNT; elapsed++)
			script.pad[elapsed].capabilities = HALO_DC_HAS_STICK | HALO_DC_HAS_TRIGGERS;
		halo_dc_input_log("input-script: started");
	}
	elapsed = halo_dc_milliseconds() - script.start;
	while (script.next < script.step_count && script.steps[script.next].time <= elapsed)
	{
		struct script_step *step = &script.steps[script.next++];

		switch (step->kind)
		{
			case _step_mark:
				halo_dc_input_log("input-script: mark %s at %lu ms", step->mark, elapsed);
				break;
			case _step_end:
				halo_dc_input_log("input-script: end at %lu ms", elapsed);
				script.ended = 1;
				return 0;
			default:
				script.pad[step->port] = step->pad;
				if (step->port == 0)
					script.kbm = step->kbm;
				break;
		}
	}
	*pad = script.pad[port];
	return 1;
}

/* phase KBM: the keys and mouse buttons the script holds (set by halo_dc_script_pad's steps on port 0), added to the
keyboard's and the mouse's: nonzero while a script plays */
int halo_dc_script_keyboard_mouse(struct halo_dc_keyboard *keyboard, struct halo_dc_mouse *mouse)
{
	int index;

	if (!script.loaded || !script.present || !script.started || script.ended)
		return 0;
	for (index = 0; index < script.kbm.key_count; index++)
		keyboard->down[script.kbm.keys[index]] = 1;
	if (script.kbm.ctrl)
		keyboard->modifiers |= HALO_DC_KEY_MOD_CTRL;
	mouse->buttons |= script.kbm.mouse;
	if (script.kbm.wheel)
		mouse->dz = 1;
	return 1;
}
