/*
DC_NETWORK_VOICE.C

OpenCE's voice chat (port/linux/game/network_voice.c) as the Dreamcast has
it: none. There is no network yet (dc_xbox_net.c), and the Dreamcast's
microphone is not a headset the game knows. No machine speaks, none is
muted, and no message is voice.
*/

/* (network_voice.h's prototypes, in the game's types: cseries.h's boolean
and word, real a float; the bounds are only passed through) */
typedef unsigned char boolean;
typedef unsigned short word;
struct rectangle2d;

void network_voice_update(void)
{
}

boolean network_voice_handles_message(word const *message, word size)
{
	(void)message;
	(void)size;
	return 0;
}

void network_voice_handle_message(long machine_index, word const *message, word size)
{
	(void)machine_index;
	(void)message;
	(void)size;
}

void network_voice_machine_joined(long machine_index)
{
	(void)machine_index;
}

boolean network_voice_available(void)
{
	return 0;
}

boolean network_voice_machine_speaking(long machine_index)
{
	(void)machine_index;
	return 0;
}

boolean network_voice_machine_muted(long machine_index)
{
	(void)machine_index;
	return 0;
}

void network_voice_mute_machine(long machine_index, boolean mute)
{
	(void)machine_index;
	(void)mute;
}

void network_voice_draw_icon(struct rectangle2d const *bounds, boolean muted, float alpha)
{
	(void)bounds;
	(void)muted;
	(void)alpha;
}
