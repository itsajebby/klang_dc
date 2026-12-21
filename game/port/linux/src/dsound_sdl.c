/*
DSOUND_SDL.C

Xbox DirectSound for the Linux build: a software mixer on an SDL3 audio
stream.

The game plays everything through DirectSound streams: 16-bit stereo PCM
(music and other uncompressed sounds) and Xbox ADPCM, mono or stereo, at 22
or 44 kHz. A packet is decoded to 16-bit PCM when the game submits it, since
the sound cache may reuse its memory once the packet completes. The mixer
runs on SDL's audio thread; for every voice it resamples to the output rate
with a windowed sinc low pass (which is how SetFrequency changes pitch;
resampling) and applies:
	- the stream volume (millibels),
	- the front left and right mix bin volumes of 2D voices,
	- for 3D voices, DirectSound's inverse distance rolloff between the
	  minimum and maximum distance, an equal power pan from the source's
	  direction in listener space, and the I3DL2 direct path, obstruction
	  and occlusion levels, their high frequency levels a low pass at the
	  environment's HF reference: a sound behind a wall is muffled.
3D voices also send to an I3DL2 reverb of the environment the listener is in
(reverb). Doppler and cones are not modelled. A look-ahead limiter keeps the
sum under full scale (limit).

Packets the mixer has finished are completed from DirectSoundDoWork, which
the game calls every frame, and from Flush, never from the audio thread:
the game's completion callback is not meant to run concurrently with it.

Without an audio device, a clock thread runs the same mixer into a scratch
buffer, so streams still drain at their real rate.

audio.volume sets the master volume (default 1.0); audio.reverb = false
turns the reverb off; audio.enabled = false skips opening a device
(port_config.c).
*/

#include "platform.h"
#include "sdl_platform.h"
#include "port_config.h"
#include "voice_audio.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef HALO_DREAMCAST
/* port: the voices play on the AICA's channels (dreamcast/src/dc_aica_sound.c) */
#include "dc_aica_sound.h"
#include "dc_sound_fixes.h" /* port: phase SND: N145's four fixes, SND_FIX_x */
#endif

#define OUTPUT_RATE 48000
#define OUTPUT_CHANNELS 2
#ifdef HALO_DREAMCAST
/* port: the game queues 4 packets a stream (sound_dsound_xbox.c's
MAXIMUM_SOUND_PACKETS); 64 took 2.5 KB of each of its 81 voices */
#define MAXIMUM_STREAM_PACKETS 8
#else
#define MAXIMUM_STREAM_PACKETS 64
#endif
#define MIX_CHUNK_FRAMES 1024

#define XBOX_ADPCM_BLOCK_BYTES 36
#define XBOX_ADPCM_BLOCK_SAMPLES 64

/* the resampler (resampling) */
#ifdef HALO_DREAMCAST
/* port: the Dreamcast's low pass is 8 taps at 64 phases, not 48 at 256
(the tables took 122 KB, and each voice's history 2 KB; a 48-tap sinc a
sample is more than its CPU has for 81 voices anyway) */
#define RESAMPLER_ZERO_CROSSINGS 4
#define RESAMPLER_TABLE_STEPS 64
#else
#define RESAMPLER_ZERO_CROSSINGS 24
#define RESAMPLER_TABLE_STEPS 256
#endif
#define RESAMPLER_CUTOFF 0.96
#define RESAMPLER_KAISER_BETA 6.5
#define RESAMPLER_MAXIMUM_STRETCH 2
#ifdef HALO_DREAMCAST
/* port: (RESAMPLER_ZERO_CROSSINGS) the 2 * 4 * RESAMPLER_MAXIMUM_STRETCH
frames the low pass reaches, with room */
#define RESAMPLER_HISTORY 32
#else
#define RESAMPLER_HISTORY 128
#endif
#if defined(__GNUC__) || defined(__clang__)
#define RESAMPLER_ALIGNED __attribute__((aligned(16)))
#else
#define RESAMPLER_ALIGNED
#endif

/* ---------- voices */

struct voice_packet
{
	XMEDIAPACKET packet;
	short *samples;           /* interleaved, source channel count */
#ifdef HALO_DREAMCAST
	/* port: or a converted sound's, the AICA's own (dc_aica_packet_converted):
	its blob in the sound cache, and the first of its frames the packet
	holds */
	const struct dc_aica_blob *blob;
	unsigned long first_frame;
#endif
	unsigned long frames;
	BOOL finished;            /* played out by the mixer, not yet completed */
};

#if defined(HALO_DC_SOUND_GAINS) || defined(HALO_DC_SOUND_ITEMS_AB) || defined(SND_B_BUILT) || defined(HALO_DC_PROBE_N145_COUNT)
/* port: phase N50's D (build.py --sound-gains-on-change, or the A/B window of --sound-items-ab): voice_gains is
a pure function of the voice's own numbers, the listener's, the environment's and the master volume and reverb
switch, so a voice's last answer stands while none of them changed: kept with its inputs, which are compared
(a word each, bitwise: the same bits give the same answer; --sound-gains-check makes it fresh and compares).
The listener's, the environment's and the switches' are made one key an update (gains_epoch_update) */
struct gains_key
{
	DWORD channels, has_3d, mode, stereo_positioned;
	float position[3];
	float minimum_distance, maximum_distance;
	LONG direct, direct_hf, room, room_hf;
	float room_rolloff_factor, volume, mix_left, mix_right, stereo_pan, stereo_distance, stereo_distance_fade;
};

struct gains_memo
{
	struct gains_key key;
	unsigned long epoch;
	float left, right, room, direct_lowpass, room_lowpass;
	BOOL valid;
};
#endif

struct sdl_stream
{
	/* must be first: in C an IDirectSoundStream is just { lpVtbl } */
	IDirectSoundStream object;
	struct sdl_stream *next;
	ULONG reference_count;
	LPFNXMEDIAOBJECTCALLBACK callback;
	LPVOID context;

	/* format */
	BOOL adpcm;
	unsigned long channels;
	DWORD sample_rate;
	DWORD frequency;

	BOOL paused;

	/* 2D gains */
	float volume;             /* SetVolume */
	float mix_left, mix_right;
	/* a stereo voice of a sound in the world: panned towards it, -1 left
	to 1 right, its distance, and the fade of its volume with distance that
	the game made (dsound_sdl_stream_set_stereo_position) */
	BOOL stereo_positioned;
	float stereo_pan;
	float stereo_distance;
	float stereo_distance_fade;
	float headroom;

	/* 3D */
	BOOL has_3d;
	DWORD mode;
	float position[3];
	float minimum_distance, maximum_distance;
	/* the I3DL2 direct path's level and high frequency level, in millibels
	with obstruction and occlusion (SetI3DL2Source) */
	LONG direct, direct_hf;
	/* the I3DL2 room (reverb) send's level and high frequency level, in
	millibels with occlusion, and its rolloff factor (SetI3DL2Source) */
	LONG room, room_hf;
	float room_rolloff_factor;

	struct voice_packet packets[MAXIMUM_STREAM_PACKETS];
	unsigned long packet_head;
	unsigned long packet_count;
	/* the next frame to take from the first packet not finished */
	unsigned long cursor;
	/* the resampler's (resampler_reset): the last RESAMPLER_HISTORY frames
	taken, each channel's apart and each frame twice, RESAMPLER_HISTORY apart,
	so that the frames a low pass reaches are side by side however the ring
	wraps (resampler_dot); how many were taken, the frame the output is at and
	how far past it, and the frames of silence taken since the packets ran
	out */
	float history[2][2 * RESAMPLER_HISTORY];
	unsigned long history_count;
	unsigned long center;
	double phase;
	unsigned long silence;
	/* gains and low pass coefficients the mixer is ramping from, to avoid
	clicks */
	float current_left, current_right, current_room;
	float current_direct_lowpass, current_room_lowpass;
	BOOL gains_valid;
	/* the direct path's low pass, for each channel, and the room send's */
	float direct_lowpass[2];
	float room_lowpass;
#ifdef HALO_DREAMCAST
	/* port: its AICA channels (dc_aica_sound.h) */
	struct dc_aica_voice aica;
#if defined(HALO_DC_SOUND_GAINS) || defined(HALO_DC_SOUND_ITEMS_AB) || defined(SND_B_BUILT) || defined(HALO_DC_PROBE_N145_COUNT)
	/* port: phase N50's D: the gains made last and what they were made from (voice_gains_kept) */
	struct gains_memo gains;
#endif
#if defined(HALO_DC_SOUND_UPDATE_20) || defined(HALO_DC_SOUND_ITEMS_AB)
	/* port: phase N50's C: the voice stopped with nothing to play, not stopped again until a packet comes */
	BOOL idle_stopped;
#endif
#if defined(SND_C_BUILT) || defined(HALO_DC_PROBE_N145_COUNT)
	/* port: phase SND's C' (N145): FALSE once the game's channel has queued its sound's last packet (its completion callback
	queues nothing more: dsound_sdl_stream_set_more) */
	BOOL no_more;
#endif
#ifdef SND_A_BUILT
	/* port: phase SND's A (N145): made the serial'th (the list's order is the serials', newest first), and whether it
	is in active_streams */
	unsigned long serial;
	BOOL listed;
#endif
#endif
};

static pthread_mutex_t mixer_lock = PTHREAD_MUTEX_INITIALIZER;
static struct sdl_stream *streams;

#ifdef SND_A_BUILT
/* port: phase SND's A (N145): the streams an update has to visit, in the list's order: those with packets or channels,
and an idle one until it has been stopped once (the Flycast fight walked 81 streams an update, 67 of them idle
and stopped, each a few cold lines). With the mixer's lock. Past ACTIVE_MOST the whole list is walked */
#define ACTIVE_MOST 128
static struct sdl_stream *active_streams[ACTIVE_MOST];
static int active_count, active_overflow;
static unsigned long stream_serials;

static void active_add(struct sdl_stream *stream)
{
	int index;

	if (stream->listed || active_overflow)
		return;
	if (active_count == ACTIVE_MOST)
	{
		active_overflow = 1;
		return;
	}
	for (index = active_count; index > 0 && active_streams[index - 1]->serial < stream->serial; index--)
		active_streams[index] = active_streams[index - 1];
	active_streams[index] = stream;
	active_count++;
	stream->listed = TRUE;
}

static void active_remove(struct sdl_stream *stream)
{
	int index, kept = 0;

	for (index = 0; index < active_count; index++)
		if (active_streams[index] != stream)
			active_streams[kept++] = active_streams[index];
	active_count = kept;
	stream->listed = FALSE;
}
#endif

/* the listener, in DirectSound's left-handed +y up space */
static struct
{
	float position[3];
	float front[3];
	float top[3];
	float rolloff_factor;
	/* meters a unit (SetDistanceFactor): the game sets 3.048, a world unit
	being 10 feet. Only Doppler, which is not modelled, would use it */
	float distance_factor;
} listener = { { 0, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 }, 1.0f, 1.0f };

static float master_volume = 1.0f;

/* the I3DL2 listener properties (SetI3DL2Listener), which the reverb models:
DirectSound's defaults until the game sets an environment, their room level
leaving it silent; serial counts the changes */
static DSI3DL2LISTENER environment =
{
	DSBVOLUME_MIN, 0, 0.0f, 1.49f, 0.83f, -2602, 0.007f, 200, 0.011f, 100.0f, 100.0f, 5000.0f
};
static unsigned long environment_serial;
/* audio.reverb */
static BOOL reverb_enabled = TRUE;

#ifdef HALO_DC_PROBE_N152_APPROX
float halo_dc_n152_pow10f(float x); /* dreamcast/src/dc_n152_probe.c */
void halo_dc_n152_sincosf(float radians, float *sine, float *cosine);
#endif

static float gain_from_millibels(LONG millibels)
{
	if (millibels <= DSBVOLUME_MIN)
		return 0.0f;
#ifdef HALO_DC_PROBE_N152
	/* port: PROBE (phase N152): powf(x, 0) is 1 for every x (C99 F.9.4.4), so a voice at full level makes no call */
	if (!millibels)
		return 1.0f;
#endif
#ifdef HALO_DC_PROBE_N152_APPROX
	/* port: PROBE (phase N152, tier 2): SH4ZAM's shz_pow10f, 3.9% largest relative error (0.33 dB) */
	return halo_dc_n152_pow10f((float)millibels / 2000.0f);
#else
	return powf(10.0f, (float)millibels / 2000.0f);
#endif
}

/* value, or 0 once it is far too small to hear: the state of a filter or of
the reverb fed silence decays into the denormals, which many CPUs work out
slowly, and neither x86 nor ARM flushes them to zero by default */
static float flush_denormal(float value)
{
	return fabsf(value) < 1.0e-20f ? 0.0f : value;
}

/* cos(2 pi f / OUTPUT_RATE) of a filter's frequency f, within what the
output rate holds */
static float frequency_cosine(float frequency)
{
#ifdef HALO_DC_PROBE_N152
	/* port: PROBE (phase N152): the environment's HF reference is the one frequency every voice asks for, so its
	cosine is kept by its input (the same bits) */
	static float last_frequency = -1.0f, last_cosine;

	if (frequency == last_frequency)
		return last_cosine;
	last_frequency = frequency;
	if (frequency < 20.0f)
		frequency = 20.0f;
	if (frequency > 0.45f * OUTPUT_RATE)
		frequency = 0.45f * OUTPUT_RATE;
	return last_cosine = cosf(2.0f * 3.14159265f * frequency / OUTPUT_RATE);
#endif
	if (frequency < 20.0f)
		frequency = 20.0f;
	if (frequency > 0.45f * OUTPUT_RATE)
		frequency = 0.45f * OUTPUT_RATE;
	return cosf(2.0f * 3.14159265f * frequency / OUTPUT_RATE);
}

/* the coefficient a of the one-pole low pass y = x + a (y' - x) whose gain is
gain (at most 1) at the frequency of cosine (frequency_cosine) */
static float lowpass_coefficient(float gain, float cosine)
{
	float a, b;

	if (gain >= 1.0f)
		return 0.0f;
	if (gain < 0.001f)
		gain = 0.001f;
	a = 1.0f - gain * gain;
	b = 1.0f - gain * gain * cosine;
	return (b - sqrtf(b * b - a * a)) / a;
}

/* ---------- decoding */

static const int ima_index_table[16] =
{
	-1, -1, -1, -1, 2, 4, 6, 8,
	-1, -1, -1, -1, 2, 4, 6, 8,
};

static const int ima_step_table[89] =
{
	7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
	50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230,
	253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
	1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
	3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442,
	11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
	32767,
};

static int ima_expand(int nibble, int *predictor, int *index)
{
	int step = ima_step_table[*index];
	int difference = step >> 3;

	if (nibble & 1) difference += step >> 2;
	if (nibble & 2) difference += step >> 1;
	if (nibble & 4) difference += step;
	if (nibble & 8) difference = -difference;
	*predictor += difference;
	if (*predictor > 32767) *predictor = 32767;
	if (*predictor < -32768) *predictor = -32768;
	*index += ima_index_table[nibble];
	if (*index < 0) *index = 0;
	if (*index > 88) *index = 88;
	return *predictor;
}

/* Xbox ADPCM: per block, a 4-byte header per channel (first sample, step
index), then 4-byte groups of eight nibbles, low nibble first, alternating
between channels; 64 samples per channel. The header's sample is the block's
first, and the nibbles code the 63 after it: the 64th nibble only pads the
block (the maps' sounds always have 0 there), and decoding it in place of the
header's sample put a wrong sample in every 64, a buzz at 344 Hz in 22 kHz
sounds. */
static short *decode_adpcm(const unsigned char *source, unsigned long size, unsigned long channels,
	unsigned long *frame_count)
{
	unsigned long block_bytes = XBOX_ADPCM_BLOCK_BYTES * channels;
	unsigned long blocks = size / block_bytes;
	short *samples = malloc((blocks ? blocks : 1) * XBOX_ADPCM_BLOCK_SAMPLES * channels * sizeof(short));
	unsigned long block, channel;

	if (!samples)
	{
		*frame_count = 0;
		return NULL;
	}
	for (block = 0; block < blocks; block++)
	{
		const unsigned char *data = source + block * block_bytes;
		short *output = samples + block * XBOX_ADPCM_BLOCK_SAMPLES * channels;

		for (channel = 0; channel < channels; channel++)
		{
			const unsigned char *header = data + channel * 4;
			int predictor = (short)(header[0] | (header[1] << 8));
			int index = header[2] > 88 ? 88 : header[2];
			unsigned long group, byte;

			output[channel] = (short)predictor;
			for (group = 0; group < 8; group++)
			{
				const unsigned char *nibbles = data + 4 * channels + (group * channels + channel) * 4;

				for (byte = 0; byte < 4; byte++)
				{
					/* nibble n codes sample n + 1 */
					unsigned long sample = group * 8 + byte * 2 + 1;

					output[sample * channels + channel] = (short)ima_expand(nibbles[byte] & 0xf, &predictor, &index);
					if (sample + 1 < XBOX_ADPCM_BLOCK_SAMPLES)
						output[(sample + 1) * channels + channel] = (short)ima_expand(nibbles[byte] >> 4, &predictor, &index);
				}
			}
		}
	}
	*frame_count = blocks * XBOX_ADPCM_BLOCK_SAMPLES;
	return samples;
}

static short *decode_pcm(const unsigned char *source, unsigned long size, unsigned long channels,
	unsigned long *frame_count)
{
	unsigned long frames = size / (2 * channels);
	short *samples = malloc((frames ? frames : 1) * channels * sizeof(short));

	if (samples)
		memcpy(samples, source, frames * channels * sizeof(short));
	*frame_count = samples ? frames : 0;
	return samples;
}

/* ---------- 3D */

static float dot3(const float *a, const float *b)
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/* DirectSound's inverse distance law, held beyond the maximum distance. The
game sets a voice's maximum distance before its minimum, so the maximum can
be under the minimum for a moment: it is held at the minimum */
static float distance_attenuation(const struct sdl_stream *stream, float distance, float rolloff_factor)
{
	float minimum = stream->minimum_distance;
	float maximum = stream->maximum_distance > minimum ? stream->maximum_distance : minimum;

	if (minimum <= 0.0f || distance <= minimum)
		return 1.0f;
	if (distance > maximum)
		distance = maximum;
	return minimum / (minimum + rolloff_factor * (distance - minimum));
}

/* the gains of a 3D voice to the left and right, and the room rolloff's
attenuation of its room send */
static void spatialize(const struct sdl_stream *stream, float *left, float *right, float *room)
{
	float offset[3], right_axis[3], distance, attenuation, pan, side, ahead;
	int axis;

	if (stream->mode == DS3DMODE_HEADRELATIVE)
	{
		for (axis = 0; axis < 3; axis++)
			offset[axis] = stream->position[axis];
		side = offset[0];
		ahead = offset[2];
	}
	else
	{
		for (axis = 0; axis < 3; axis++)
			offset[axis] = stream->position[axis] - listener.position[axis];
		/* left-handed: right = top x front */
		right_axis[0] = listener.top[1] * listener.front[2] - listener.top[2] * listener.front[1];
		right_axis[1] = listener.top[2] * listener.front[0] - listener.top[0] * listener.front[2];
		right_axis[2] = listener.top[0] * listener.front[1] - listener.top[1] * listener.front[0];
		side = dot3(offset, right_axis);
		ahead = dot3(offset, listener.front);
	}
	/* in the game's units, those of the minimum and maximum distances: the
	distance factor turns units into meters for Doppler, and scaling by it
	here put every 3D sound 3 times as far away, up to 10 dB quieter */
	distance = sqrtf(dot3(offset, offset));
	attenuation = distance_attenuation(stream, distance, listener.rolloff_factor);
	*room = distance_attenuation(stream, distance, environment.flRoomRolloffFactor + stream->room_rolloff_factor);

	/* equal power pan; close sources and sources straight ahead or behind
	stay centred, and neither ear drops below a quarter */
	{
		float horizontal = sqrtf(side * side + ahead * ahead);
		float angle;

		pan = horizontal > 1.0e-4f ? side / horizontal : 0.0f;
		if (distance < stream->minimum_distance && stream->minimum_distance > 0.0f)
			pan *= distance / stream->minimum_distance;
		pan *= 0.75f;
		angle = (pan + 1.0f) * 0.25f * 3.14159265f;
#ifdef HALO_DC_PROBE_N152_APPROX
		/* port: PROBE (phase N152, tier 2): SH4ZAM's fsca, up to about 1e-4 absolute */
		{
			float sine, cosine;

			halo_dc_n152_sincosf(angle, &sine, &cosine);
			*left = cosine * 1.41421356f * 0.70710678f;
			*right = sine * 1.41421356f * 0.70710678f;
		}
#else
		*left = cosf(angle) * 1.41421356f * 0.70710678f;
		*right = sinf(angle) * 1.41421356f * 0.70710678f;
#endif
	}
	*left *= attenuation * gain_from_millibels(stream->direct);
	*right *= attenuation * gain_from_millibels(stream->direct);
}

/* the voice's gains to the left and right, and to the reverb (only 3D voices
send to it, as their I3DL2 mix bin did on the Xbox), with the coefficients of
the low passes of its direct path (3D voices: obstruction and occlusion
muffle it) and of the send */
static void voice_gains(const struct sdl_stream *stream, float *left, float *right, float *room,
	float *direct_lowpass, float *room_lowpass)
{
	*room = 0.0f;
	*direct_lowpass = 0.0f;
	*room_lowpass = 0.0f;
	if (stream->has_3d && stream->mode != DS3DMODE_DISABLE)
	{
		/* port: phase SND's B (N145's B0): the AICA plays no low pass (dc_aica_voice_state has none): its
		coefficients and the HF reference's cosine made only for the reverb, which the Dreamcast leaves off */
		float rolloff, cosine = (SND_FIX_B && !reverb_enabled) ? 0.0f : frequency_cosine(environment.flHFReference);

		spatialize(stream, left, right, &rolloff);
		if (!SND_FIX_B && stream->direct_hf < stream->direct)
			*direct_lowpass = lowpass_coefficient(gain_from_millibels(stream->direct_hf - stream->direct), cosine);
		if (reverb_enabled)
		{
			LONG level = environment.lRoom + stream->room;
			LONG high_level = environment.lRoom + environment.lRoomHF + stream->room_hf;

			*room = gain_from_millibels(level) * rolloff;
			if (*room > 0.0f && high_level < level)
				*room_lowpass = lowpass_coefficient(gain_from_millibels(high_level - level), cosine);
		}
	}
	else if (stream->channels == 2 && stream->stereo_positioned)
	{
		/* the equal power pan of a 3D voice, at the gains of a 2D one when
		centred (the game fades it with distance), its direct path muffled
		and its room send made as a 3D voice's are (SetI3DL2Source) */
		float angle = (stream->stereo_pan + 1.0f) * 0.25f * 3.14159265f;
		float direct = gain_from_millibels(stream->direct);
		float cosine = (SND_FIX_B && !reverb_enabled) ? 0.0f : frequency_cosine(environment.flHFReference);

#ifdef HALO_DC_PROBE_N152_APPROX
		{
			float sine, cosine;

			halo_dc_n152_sincosf(angle, &sine, &cosine);
			*left = cosine * 1.41421356f * stream->mix_left * direct;
			*right = sine * 1.41421356f * stream->mix_right * direct;
		}
#else
		*left = cosf(angle) * 1.41421356f * stream->mix_left * direct;
		*right = sinf(angle) * 1.41421356f * stream->mix_right * direct;
#endif
		if (!SND_FIX_B && stream->direct_hf < stream->direct)
			*direct_lowpass = lowpass_coefficient(gain_from_millibels(stream->direct_hf - stream->direct), cosine);
		if (reverb_enabled)
		{
			LONG level = environment.lRoom + stream->room;
			LONG high_level = environment.lRoom + environment.lRoomHF + stream->room_hf;

			/* the room's rolloff with distance, a 3D voice's; the volume
			holds the game's fade with it, which a 3D voice's room send does
			not take, so it is taken back out (no further than a twentieth:
			past that the send fades out with the sound) */
			*room = gain_from_millibels(level) *
				distance_attenuation(stream, stream->stereo_distance,
					environment.flRoomRolloffFactor + stream->room_rolloff_factor) /
				(stream->stereo_distance_fade > 0.05f ? stream->stereo_distance_fade : 0.05f);
			if (*room > 0.0f && high_level < level)
				*room_lowpass = lowpass_coefficient(gain_from_millibels(high_level - level), cosine);
		}
	}
	else
	{
		*left = stream->mix_left;
		*right = stream->mix_right;
	}
	*left *= stream->volume * master_volume;
	*right *= stream->volume * master_volume;
	*room *= stream->volume * master_volume;
}

#ifdef HALO_DREAMCAST
#if defined(HALO_DC_SOUND_GAINS)
#define SOUND_GAINS 1
#elif defined(HALO_DC_SOUND_ITEMS_AB)
extern unsigned int dc_ab_flags3;
#define SOUND_GAINS ((dc_ab_flags3 & (1u << 2)) != 0) /* (DC_AB3_SOUND_GAINS, dc_bench.h) */
#elif defined(SND_B_BUILT)
#define SOUND_GAINS SND_FIX_B /* (phase SND's B: N50's D with the AICA's volumes and pans kept too) */
#else
#define SOUND_GAINS 0
#endif

#if defined(HALO_DC_SOUND_GAINS) || defined(HALO_DC_SOUND_ITEMS_AB) || defined(SND_B_BUILT)
/* what the gains are made from that is not the voice's: the listener's place and way, the environment's
numbers voice_gains reads, the master volume and the reverb's switch; the epoch moves when any changes */
static unsigned long gains_epoch;

struct gains_global
{
	float position[3], front[3], top[3], rolloff_factor;
	float hf_reference, room_rolloff_factor, master_volume;
	LONG room, room_hf;
	BOOL reverb_enabled;
};

static void gains_epoch_update(void)
{
	static struct gains_global last;
	static int started;
	struct gains_global now;

	memset(&now, 0, sizeof(now));
	memcpy(now.position, listener.position, sizeof(now.position));
	memcpy(now.front, listener.front, sizeof(now.front));
	memcpy(now.top, listener.top, sizeof(now.top));
	now.rolloff_factor = listener.rolloff_factor;
	now.hf_reference = environment.flHFReference;
	now.room_rolloff_factor = environment.flRoomRolloffFactor;
	now.master_volume = master_volume;
	now.room = environment.lRoom;
	now.room_hf = environment.lRoomHF;
	now.reverb_enabled = reverb_enabled;
	if (!started || memcmp(&now, &last, sizeof(now)))
	{
		last = now;
		started = 1;
		gains_epoch++;
	}
}

static void voice_gains_kept(struct sdl_stream *stream, float *left, float *right, float *room,
	float *direct_lowpass, float *room_lowpass)
{
	struct gains_key key;
	static unsigned long reused, differences;

	memset(&key, 0, sizeof(key));
	key.channels = stream->channels;
	key.has_3d = stream->has_3d;
	key.mode = stream->mode;
	key.stereo_positioned = stream->stereo_positioned;
	memcpy(key.position, stream->position, sizeof(key.position));
	key.minimum_distance = stream->minimum_distance;
	key.maximum_distance = stream->maximum_distance;
	key.direct = stream->direct;
	key.direct_hf = stream->direct_hf;
	key.room = stream->room;
	key.room_hf = stream->room_hf;
	key.room_rolloff_factor = stream->room_rolloff_factor;
	key.volume = stream->volume;
	key.mix_left = stream->mix_left;
	key.mix_right = stream->mix_right;
	key.stereo_pan = stream->stereo_pan;
	key.stereo_distance = stream->stereo_distance;
	key.stereo_distance_fade = stream->stereo_distance_fade;
	if (stream->gains.valid && stream->gains.epoch == gains_epoch && !memcmp(&stream->gains.key, &key, sizeof(key)))
	{
		*left = stream->gains.left;
		*right = stream->gains.right;
		*room = stream->gains.room;
		*direct_lowpass = stream->gains.direct_lowpass;
		*room_lowpass = stream->gains.room_lowpass;
#ifdef HALO_DC_SOUND_GAINS_CHECK
		{
			float fresh[5];

			voice_gains(stream, &fresh[0], &fresh[1], &fresh[2], &fresh[3], &fresh[4]);
			if (fresh[0] != *left || fresh[1] != *right || fresh[2] != *room || fresh[3] != *direct_lowpass ||
				fresh[4] != *room_lowpass)
			{
				if (differences++ < 8)
					printf("sound-gains: DIFFERENCE\n");
			}
			if (++reused % 5000 == 1)
				printf("sound-gains: %lu reused, %lu differences\n", reused, differences);
		}
#endif
		return;
	}
	voice_gains(stream, left, right, room, direct_lowpass, room_lowpass);
	stream->gains.key = key;
	stream->gains.epoch = gains_epoch;
	stream->gains.left = *left;
	stream->gains.right = *right;
	stream->gains.room = *room;
	stream->gains.direct_lowpass = *direct_lowpass;
	stream->gains.room_lowpass = *room_lowpass;
	stream->gains.valid = TRUE;
}
#endif
#endif

/* ---------- resampling

Each voice is resampled to the output rate by band-limited interpolation (J.
O. Smith's): an output sample is the source frames around its moment, each
weighted by a windowed sinc low pass centred there. The low pass keeps
RESAMPLER_CUTOFF of the source's band (a 22 kHz voice is 0.5 dB down at 10
kHz) and takes the images of it out (80 dB down), but for those of its last
few hundred hertz, which lie beside them, about 20 dB down. Linear
interpolation, which the mixer did before, left the images only 8 to 20 dB
down, a gritty haze above 11 kHz over every 22 kHz voice. A voice
played faster than the output rate takes its frames (a step over 1) gets the
low pass narrowed to match, up to RESAMPLER_MAXIMUM_STRETCH times, so it
does not alias. The frames come from the voice's packets in turn, so the low
pass reads straight across a packet's end into the next. */

/* the low pass's one side, RESAMPLER_TABLE_STEPS values a source frame */
static float resampler_table[RESAMPLER_ZERO_CROSSINGS * RESAMPLER_TABLE_STEPS + 2];
/* the same low pass as the weights of a voice's taps 1 - RESAMPLER_ZERO_CROSSINGS
to RESAMPLER_ZERO_CROSSINGS, at each of RESAMPLER_TABLE_STEPS phases between two
source frames (and one row more, for the last's blend): a voice at the output
rate or slower blends two rows by its phase, which is what the table gave tap
by tap, a third of the work. resampler_deltas holds each row's step to the
next, so the blend is a multiply and an add a tap */
#define RESAMPLER_TAPS (2 * RESAMPLER_ZERO_CROSSINGS)
static float resampler_phases[RESAMPLER_TABLE_STEPS + 1][RESAMPLER_TAPS] RESAMPLER_ALIGNED;
static float resampler_deltas[RESAMPLER_TABLE_STEPS][RESAMPLER_TAPS] RESAMPLER_ALIGNED;

static double bessel_i0(double x)
{
	double sum = 1.0, term = 1.0;
	int k;

	for (k = 1; k < 64 && term > 1.0e-12 * sum; k++)
	{
		term *= (x / (2.0 * k)) * (x / (2.0 * k));
		sum += term;
	}
	return sum;
}

static void resampler_initialize(void)
{
	unsigned long index;

	for (index = 0; index <= RESAMPLER_ZERO_CROSSINGS * RESAMPLER_TABLE_STEPS; index++)
	{
		double distance = (double)index / RESAMPLER_TABLE_STEPS;
		double edge = distance / RESAMPLER_ZERO_CROSSINGS;
		double angle = 3.14159265358979 * RESAMPLER_CUTOFF * distance;
		double sinc = index ? sin(angle) / angle : 1.0;
		double window = bessel_i0(RESAMPLER_KAISER_BETA * sqrt(1.0 - edge * edge)) / bessel_i0(RESAMPLER_KAISER_BETA);

		resampler_table[index] = (float)(RESAMPLER_CUTOFF * sinc * window);
	}
	resampler_table[RESAMPLER_ZERO_CROSSINGS * RESAMPLER_TABLE_STEPS + 1] = 0.0f;
}

/* the low pass, distance source frames from its centre times
RESAMPLER_TABLE_STEPS */
static float resampler_weight(float distance)
{
	unsigned long index = (unsigned long)distance;
	float fraction;

	if (index >= RESAMPLER_ZERO_CROSSINGS * RESAMPLER_TABLE_STEPS)
		return 0.0f;
	fraction = distance - (float)index;
	return resampler_table[index] + (resampler_table[index + 1] - resampler_table[index]) * fraction;
}

static void resampler_phases_initialize(void)
{
	unsigned long phase, tap;

	for (phase = 0; phase <= RESAMPLER_TABLE_STEPS; phase++)
	{
		for (tap = 0; tap < 2 * RESAMPLER_ZERO_CROSSINGS; tap++)
		{
			float distance = fabsf((float)((long)tap + 1 - RESAMPLER_ZERO_CROSSINGS) -
				(float)phase / RESAMPLER_TABLE_STEPS);

			resampler_phases[phase][tap] = resampler_weight(distance * RESAMPLER_TABLE_STEPS);
		}
	}
	for (phase = 0; phase < RESAMPLER_TABLE_STEPS; phase++)
	{
		for (tap = 0; tap < RESAMPLER_TAPS; tap++)
			resampler_deltas[phase][tap] = resampler_phases[phase + 1][tap] - resampler_phases[phase][tap];
	}
}

/* The low pass over a voice's frames, the sum of each frame times its weight:
four taps at a time where the compiler has vectors (SSE, NEON), summed in four
lanes, then the lanes together. Only the order of the additions differs from
tap by tap, a difference of the order of float's rounding (-115 dB or less);
RESAMPLER_SCALAR adds them tap by tap (tools/harness/tests/test_mixer.py). */
#if (defined(__GNUC__) || defined(__clang__)) && !defined(RESAMPLER_SCALAR)
typedef float resampler_vector __attribute__((vector_size(16)));
typedef float resampler_unaligned_vector __attribute__((vector_size(16), aligned(4)));
/* (each row of the phase tables whole vectors, aligned) */
typedef char resampler_taps_in_fours[RESAMPLER_TAPS % 4 ? -1 : 1];
#define RESAMPLER_LANES 4
#else
#define RESAMPLER_LANES 1
#endif

/* frames[0, RESAMPLER_TAPS) weighted by the phase table's row blended blend of
the way to the next */
static float resampler_dot(const float *frames, const float *weights, const float *deltas, float blend)
{
#if RESAMPLER_LANES == 4
	resampler_vector sum = { 0.0f, 0.0f, 0.0f, 0.0f }, blends = { blend, blend, blend, blend };
	int tap;

	for (tap = 0; tap < RESAMPLER_TAPS; tap += 4)
	{
		resampler_vector weight = *(const resampler_vector *)(weights + tap) +
			*(const resampler_vector *)(deltas + tap) * blends;

		sum += *(const resampler_unaligned_vector *)(frames + tap) * weight;
	}
	return (sum[0] + sum[1]) + (sum[2] + sum[3]);
#else
	float sum = 0.0f;
	int tap;

	for (tap = 0; tap < RESAMPLER_TAPS; tap++)
		sum += frames[tap] * (weights[tap] + deltas[tap] * blend);
	return sum;
#endif
}

/* resampler_dot of two channels' frames, with the same weights */
static void resampler_dot2(const float *left_frames, const float *right_frames, const float *weights,
	const float *deltas, float blend, float *left, float *right)
{
#if RESAMPLER_LANES == 4
	resampler_vector left_sum = { 0.0f, 0.0f, 0.0f, 0.0f }, right_sum = left_sum;
	resampler_vector blends = { blend, blend, blend, blend };
	int tap;

	for (tap = 0; tap < RESAMPLER_TAPS; tap += 4)
	{
		resampler_vector weight = *(const resampler_vector *)(weights + tap) +
			*(const resampler_vector *)(deltas + tap) * blends;

		left_sum += *(const resampler_unaligned_vector *)(left_frames + tap) * weight;
		right_sum += *(const resampler_unaligned_vector *)(right_frames + tap) * weight;
	}
	*left = (left_sum[0] + left_sum[1]) + (left_sum[2] + left_sum[3]);
	*right = (right_sum[0] + right_sum[1]) + (right_sum[2] + right_sum[3]);
#else
	*left = resampler_dot(left_frames, weights, deltas, blend);
	*right = resampler_dot(right_frames, weights, deltas, blend);
#endif
}

/* a voice starting (over): silence before its first frame, which the output
starts at */
static void resampler_reset(struct sdl_stream *stream)
{
	memset(stream->history, 0, sizeof(stream->history));
	stream->history_count = RESAMPLER_ZERO_CROSSINGS * RESAMPLER_MAXIMUM_STRETCH;
	stream->center = stream->history_count;
	stream->phase = 0.0;
	stream->silence = 0;
}

/* port: packets marked finished, counted, so the completion pump (below)
can tell at once that none has finished since it last looked */
static unsigned long finished_marks;
static unsigned long finished_seen;
#define packet_mark_finished(packet) \
	do { (packet)->finished = TRUE; __atomic_add_fetch(&finished_marks, 1, __ATOMIC_RELAXED); } while (0)

static float packet_sample(const struct voice_packet *packet, unsigned long frame, unsigned long channel,
	unsigned long channels)
{
	return packet->samples[frame * channels + channel] * (1.0f / 32768.0f);
}

/* the voice's next frame, finishing the packets it passes; FALSE once they
run out */
static BOOL take_frame(struct sdl_stream *stream, float *frame)
{
	for (;;)
	{
		struct voice_packet *packet = NULL;
		unsigned long position;

		for (position = 0; position < stream->packet_count; position++)
		{
			struct voice_packet *candidate = &stream->packets[(stream->packet_head + position) % MAXIMUM_STREAM_PACKETS];

			if (!candidate->finished)
			{
				packet = candidate;
				break;
			}
		}
		if (!packet)
			return FALSE;
		if (stream->cursor < packet->frames)
		{
			frame[0] = packet_sample(packet, stream->cursor, 0, stream->channels);
			frame[1] = packet_sample(packet, stream->cursor, stream->channels - 1, stream->channels);
			stream->cursor++;
			return TRUE;
		}
		stream->cursor = 0;
		packet_mark_finished(packet);
	}
}

/* whether the voice has a frame to take; the packets with none left are
marked finished on the way, as take_frame marks them */
static BOOL voice_has_frames(struct sdl_stream *stream)
{
	unsigned long position;

	for (position = 0; position < stream->packet_count; position++)
	{
		struct voice_packet *packet = &stream->packets[(stream->packet_head + position) % MAXIMUM_STREAM_PACKETS];

		if (packet->finished)
			continue;
		if (stream->cursor < packet->frames)
			return TRUE;
		stream->cursor = 0;
		packet_mark_finished(packet);
	}
	return FALSE;
}

/* ---------- mixing */

/* mixes one voice into output (frames of stereo float), and into the reverb's
send (frames of mono) */
static void mix_voice(struct sdl_stream *stream, float *output, float *send, unsigned long frames)
{
	double step;
	float target_left, target_right, target_room, left, right, room, ramp_left, ramp_right, ramp_room, scale;
	float target_direct_lowpass, target_room_lowpass, direct_lowpass, room_lowpass;
	float ramp_direct_lowpass, ramp_room_lowpass;
	float direct_state[2], room_state;
	long width;
	unsigned long frame;
	/* (a stereo voice panned towards its sound: voice_gains) */
	BOOL positioned = stream->channels == 2 && stream->stereo_positioned;

	if (stream->paused || !stream->packet_count || !stream->sample_rate)
		return;
	step = (double)(stream->frequency ? stream->frequency : stream->sample_rate) / OUTPUT_RATE;
	/* the low pass narrowed for a voice taking frames faster than the output
	rate, and the frames it reaches on each side */
	scale = step > 1.0 ? (float)(1.0 / (step < RESAMPLER_MAXIMUM_STRETCH ? step : RESAMPLER_MAXIMUM_STRETCH)) : 1.0f;
	width = (long)ceilf(RESAMPLER_ZERO_CROSSINGS / scale);
	/* a voice that ran dry and stopped (below) starts over once it has
	frames again: stream_process starts over only a stream with no packets,
	and the next can come before the finished ones are completed */
	if (stream->silence > (unsigned long)(2 * width))
	{
		if (!voice_has_frames(stream))
			return;
		resampler_reset(stream);
		stream->gains_valid = FALSE;
	}
	voice_gains(stream, &target_left, &target_right, &target_room, &target_direct_lowpass, &target_room_lowpass);
	if (!stream->gains_valid)
	{
		stream->current_left = target_left;
		stream->current_right = target_right;
		stream->current_room = target_room;
		stream->current_direct_lowpass = target_direct_lowpass;
		stream->current_room_lowpass = target_room_lowpass;
		stream->direct_lowpass[0] = stream->direct_lowpass[1] = 0.0f;
		stream->room_lowpass = 0.0f;
		stream->gains_valid = TRUE;
	}
	left = stream->current_left;
	right = stream->current_right;
	room = stream->current_room;
	direct_lowpass = stream->current_direct_lowpass;
	room_lowpass = stream->current_room_lowpass;
	/* the low passes' states, here while the mix writes the output (which
	the compiler cannot tell from them) */
	direct_state[0] = stream->direct_lowpass[0];
	direct_state[1] = stream->direct_lowpass[1];
	room_state = stream->room_lowpass;
	ramp_left = (target_left - left) / (float)frames;
	ramp_right = (target_right - right) / (float)frames;
	ramp_room = (target_room - room) / (float)frames;
	ramp_direct_lowpass = (target_direct_lowpass - direct_lowpass) / (float)frames;
	ramp_room_lowpass = (target_room_lowpass - room_lowpass) / (float)frames;

	for (frame = 0; frame < frames; frame++)
	{
		float sample_left = 0.0f, sample_right = 0.0f;
		long tap;

		/* the frames ahead the low pass reaches; after the last packet,
		silence, until what was taken has played out */
		while ((long)(stream->history_count - stream->center) <= width)
		{
			unsigned long slot = stream->history_count % RESAMPLER_HISTORY;
			float taken[2];

			if (take_frame(stream, taken))
			{
				stream->silence = 0;
			}
			else
			{
				taken[0] = taken[1] = 0.0f;
				stream->silence++;
			}
			stream->history[0][slot] = stream->history[0][slot + RESAMPLER_HISTORY] = taken[0];
			stream->history[1][slot] = stream->history[1][slot + RESAMPLER_HISTORY] = taken[1];
			stream->history_count++;
		}
		if (stream->silence > (unsigned long)(2 * width))
			break;

		if (!left && !right && !room && !ramp_left && !ramp_right && !ramp_room)
		{
			/* a voice turned all the way down (out of earshot), and not
			sending to the reverb, only moves on */
		}
		else if (scale == 1.0f)
		{
			double position = stream->phase * RESAMPLER_TABLE_STEPS;
			unsigned long row = (unsigned long)position;
			float blend = (float)(position - (double)row);
			unsigned long first = (stream->center + 1 - RESAMPLER_ZERO_CROSSINGS) % RESAMPLER_HISTORY;

			/* (a mono voice's two channels are the same: take_frame) */
			if (stream->channels == 1)
			{
				sample_left = sample_right = resampler_dot(stream->history[0] + first, resampler_phases[row],
					resampler_deltas[row], blend);
			}
			else
			{
				resampler_dot2(stream->history[0] + first, stream->history[1] + first, resampler_phases[row],
					resampler_deltas[row], blend, &sample_left, &sample_right);
			}
		}
		else
		{
			unsigned long first = (stream->center + 1 - (unsigned long)width) % RESAMPLER_HISTORY;
			const float *left_frames = stream->history[0] + first, *right_frames = stream->history[1] + first;

			for (tap = 1 - width; tap <= width; tap++)
			{
				float weight = scale * resampler_weight(fabsf((float)tap - (float)stream->phase) * scale * RESAMPLER_TABLE_STEPS);

				sample_left += left_frames[tap + width - 1] * weight;
				if (stream->channels == 2)
					sample_right += right_frames[tap + width - 1] * weight;
			}
			if (stream->channels == 1)
				sample_right = sample_left;
		}
		/* the room send, with its own low pass */
		if (room || ramp_room)
		{
			float mono = stream->channels == 1 ? sample_left : 0.5f * (sample_left + sample_right);

			room_state = flush_denormal(mono + room_lowpass * (room_state - mono));
			send[frame] += room_state * room;
		}
		/* the direct path, muffled, or as it is; a mono voice's mix bins or pan
		split it across the speakers */
		if (direct_lowpass || ramp_direct_lowpass)
		{
			sample_left = flush_denormal(sample_left + direct_lowpass * (direct_state[0] - sample_left));
			sample_right = flush_denormal(sample_right + direct_lowpass * (direct_state[1] - sample_right));
		}
		direct_state[0] = sample_left;
		direct_state[1] = sample_right;
		if (stream->channels == 1)
		{
			output[frame * 2] += sample_left * left;
			output[frame * 2 + 1] += sample_left * right;
		}
		else if (positioned)
		{
			/* the channels' middle panned, and their difference kept as
			wide as the far ear's gain: the sound comes from where it is,
			still stereo */
			float middle = 0.5f * (sample_left + sample_right);
			float side = 0.5f * (sample_left - sample_right);
			float far_gain = left < right ? left : right;

			output[frame * 2] += middle * left + side * far_gain;
			output[frame * 2 + 1] += middle * right - side * far_gain;
		}
		else
		{
			output[frame * 2] += sample_left * left;
			output[frame * 2 + 1] += sample_right * right;
		}
		left += ramp_left;
		right += ramp_right;
		room += ramp_room;
		direct_lowpass += ramp_direct_lowpass;
		room_lowpass += ramp_room_lowpass;
		stream->phase += step;
		while (stream->phase >= 1.0)
		{
			stream->phase -= 1.0;
			stream->center++;
		}
	}
	stream->direct_lowpass[0] = direct_state[0];
	stream->direct_lowpass[1] = direct_state[1];
	stream->room_lowpass = room_state;
	stream->current_left = target_left;
	stream->current_right = target_right;
	stream->current_room = target_room;
	stream->current_direct_lowpass = target_direct_lowpass;
	stream->current_room_lowpass = target_room_lowpass;
}

#ifdef HALO_DREAMCAST
/* port: the Dreamcast plays the voices on the AICA's hardware channels
(dreamcast/src/dc_aica_sound.c), not through this mixer: mixing every voice
on the SH-4 took nearly a third of the main menu's instructions (a profile
of it) before a sample was heard. Every 10 ms the sound thread hands it each
voice's gains (voice_gains, once a voice, not a sample) and frequency; it
reads the voice's frames from its packets (aica_voice_span), and moves its
cursor on by the frames the AICA has played (aica_voice_advance), finishing
the packets it passes, so the game sees its completions as it would. A
packet of a converted sound (the map converter's, which the sound cache
holds in place of the Xbox samples: dc_sounds.c) is the AICA's own ADPCM,
copied into the ring as it is; any other is decoded to 16-bit PCM when the
game submits it (stream_process). */

/* where the voice's frames from skip past its cursor are: a run of them,
all in one packet (dc_aica_sound.h) */
static unsigned long aica_voice_span(void *owner, unsigned long skip, struct dc_aica_span *span)
{
	struct sdl_stream *stream = owner;
	unsigned long position, cursor = stream->cursor;

	for (position = 0; position < stream->packet_count; position++)
	{
		struct voice_packet *packet = &stream->packets[(stream->packet_head + position) % MAXIMUM_STREAM_PACKETS];
		unsigned long frame = cursor, count;

		if (packet->finished)
			continue;
		/* (the cursor is in the first packet not finished) */
		cursor = 0;
		if ((!packet->samples && !packet->blob) || frame >= packet->frames)
			continue;
		count = packet->frames - frame;
		if (skip >= count)
		{
			skip -= count;
			continue;
		}
		frame += skip;
		span->blob = packet->blob;
		span->frame = packet->first_frame + frame;
		span->samples = packet->samples ? packet->samples + frame * stream->channels : NULL;
		span->frames = packet->frames - frame;
		return span->frames;
	}
	return 0;
}

/* the voice's cursor moved on by frames, as take_frame moves it */
static void aica_voice_advance(void *owner, unsigned long frames)
{
	struct sdl_stream *stream = owner;
	unsigned long position;

	for (position = 0; position < stream->packet_count && frames; position++)
	{
		struct voice_packet *packet = &stream->packets[(stream->packet_head + position) % MAXIMUM_STREAM_PACKETS];
		unsigned long left;

		if (packet->finished)
			continue;
		left = packet->frames > stream->cursor ? packet->frames - stream->cursor : 0;
		if (frames < left)
		{
			stream->cursor += frames;
			return;
		}
		frames -= left;
		stream->cursor = 0;
		packet_mark_finished(packet);
	}
}

/* the frames past the voice's cursor; the packets before it with none left
are finished on the way, as voice_has_frames finishes them */
static unsigned long aica_voice_available(struct sdl_stream *stream)
{
	unsigned long position, available = 0;
	BOOL first = TRUE;

	for (position = 0; position < stream->packet_count; position++)
	{
		struct voice_packet *packet = &stream->packets[(stream->packet_head + position) % MAXIMUM_STREAM_PACKETS];

		if (packet->finished)
			continue;
		if (!first)
		{
			available += packet->frames;
			continue;
		}
		if (stream->cursor >= packet->frames)
		{
			stream->cursor = 0;
			packet_mark_finished(packet);
			continue;
		}
		available += packet->frames - stream->cursor;
		first = FALSE;
	}
	return available;
}

#if defined(HALO_DC_SOUND_UPDATE_20)
#define SOUND_UPDATE_20 1
#elif defined(HALO_DC_SOUND_ITEMS_AB)
extern unsigned int dc_ab_flags3;
#define SOUND_UPDATE_20 ((dc_ab_flags3 & (1u << 4)) != 0) /* (DC_AB3_SOUND_UPDATE_20, dc_bench.h) */
#else
#define SOUND_UPDATE_20 0
#endif

/* port: phase SND2 (build.py --sound-update-grid, or its A/B windows): C's update on a fixed 20 ms clock. KOS
checks a sleep's timeout only at its scheduler's tick (100 Hz: genwait_check_timeouts from thd_schedule), so C's
"20 ms from the update's end" woke at the third tick, about every 30 ms, and N97's fixes kept that wait. The
deadlines here are 20 ms apart whatever the update took, as the 10 ms path's clock_nanosleep keeps them.
--sound-wake-prompt: a new sound's signal followed by thd_pass once the mixer's lock is let go, so the sound
thread (a priority above the game's) places it at once, not at the next tick */
#if defined(HALO_DC_SOUND_GRID)
#define SOUND_GRID 1
#elif defined(HALO_DC_SOUND_ITEMS_AB)
#define SOUND_GRID ((dc_ab_flags3 & (1u << 7)) != 0) /* (DC_AB3_SOUND_GRID, dc_bench.h) */
#else
#define SOUND_GRID 0
#endif
#if defined(HALO_DC_SOUND_ITEMS_AB)
#define SOUND_GRID_MS ((dc_ab_flags3 & (1u << 9)) ? 30 : 20) /* (DC_AB3_SOUND_GRID_30, dc_bench.h) */
#else
#define SOUND_GRID_MS 20
#endif
/* (SND2's "is" window: only C's idle voice stopped once, at today's 10 ms rate: the console profile read
dc_aica_voice_stop at 0.15-0.20 ms a frame, the idle voices stopped again every update) */
#if defined(HALO_DC_SOUND_ITEMS_AB)
#define SOUND_IDLE_ONCE (SOUND_UPDATE_20 || (dc_ab_flags3 & (1u << 10)) != 0) /* (DC_AB3_SOUND_IDLE_ONCE) */
#else
#define SOUND_IDLE_ONCE SOUND_UPDATE_20
#endif
#if defined(HALO_DC_SOUND_HALF)
#define SOUND_HALF 1
#elif defined(HALO_DC_SOUND_ITEMS_AB)
#define SOUND_HALF ((dc_ab_flags3 & (1u << 11)) != 0) /* (DC_AB3_SOUND_HALF, dc_bench.h) */
#else
#define SOUND_HALF 0
#endif
#if defined(HALO_DC_SOUND_CLOSE)
#define SOUND_CLOSE 1
#elif defined(HALO_DC_SOUND_ITEMS_AB)
#define SOUND_CLOSE ((dc_ab_flags3 & (1u << 12)) != 0) /* (DC_AB3_SOUND_CLOSE, dc_bench.h) */
#else
#define SOUND_CLOSE 0
#endif
#if defined(HALO_DC_SOUND_WAKE_PROMPT)
#define SOUND_PROMPT 1
#elif defined(HALO_DC_SOUND_ITEMS_AB)
#define SOUND_PROMPT ((dc_ab_flags3 & (1u << 8)) != 0) /* (DC_AB3_SOUND_PROMPT, dc_bench.h) */
#else
#define SOUND_PROMPT 0
#endif

#if defined(HALO_DC_SOUND_UPDATE_20) || defined(HALO_DC_SOUND_ITEMS_AB)
/* port: phase N50's C (build.py --sound-update-20ms, or the A/B window of --sound-items-ab): the update every
20 ms where it was every 10 (the voices' leads are 81 ms at the least, 163 or 650 ms for most; a ring is fed
at half its lead), woken at once when a stream that had no packets is given one, so that a new sound starts
no later than before, and a voice with no packets and no channels is stopped once, not every update. KOS's
semaphore with a timeout is the sleep: the first packet's signal ends it early */
#include <kos/sem.h>
#include <kos/thread.h>
#include <arch/timer.h>
static semaphore_t sound_wake;
static int sound_wake_ready;

static int sound_wake_signal(void)
{
	if (!sound_wake_ready)
		return 0;
	sem_signal(&sound_wake);
	return 1;
}
#else
#define sound_wake_signal() 0
#endif

#if defined(HALO_DC_SOUND_UPDATE_20) || defined(HALO_DC_SOUND_ITEMS_AB)
/* port: SND2's close rule (--sound-close-keep, the A/B's hc window), N97's third fix of C on h2's fixed clock: a
packet is finished only at an update after the AICA has played past it, and the game queues a stream's next packet
when one completes, so at a chain's end its four packets can hold 21 ms. While any stream holds under 80 ms of
queued frames past its cursor, no update is left out (N97 ran it on C's drifting wait: 17-33 ms gaps even so) */
#define SOUND_CLOSE_MS 80
static BOOL sound_close;
#ifdef HALO_DC_PROBE_N145_COUNT
static BOOL n145_close_more;
#endif

static void sound_close_note(struct sdl_stream *stream, unsigned long frequency)
{
	unsigned long position, frames = 0;
	BOOL first = TRUE;

#ifdef HALO_DC_PROBE_N145_COUNT
	if (!frequency || stream->paused || !stream->packet_count || (sound_close && n145_close_more))
		return;
#else
	if (!frequency || stream->paused || !stream->packet_count || sound_close)
		return;
#endif
#ifdef SND_C_BUILT
	/* port: phase SND's C' (N145): the rule is for a chain, whose next packet the completion callback queues; a
	stream whose sound is all queued gets nothing from it (the Flycast fight: 789 of 798 updates it kept were for
	those) */
	if (SND_FIX_C && stream->no_more)
		return;
#endif
	for (position = 0; position < stream->packet_count; position++)
	{
		struct voice_packet *packet = &stream->packets[(stream->packet_head + position) % MAXIMUM_STREAM_PACKETS];

		if (packet->finished)
			continue;
		frames += first ? (packet->frames > stream->cursor ? packet->frames - stream->cursor : 0) : packet->frames;
		first = FALSE;
		if (frames * 1000 >= SOUND_CLOSE_MS * frequency)
			return;
	}
	sound_close = TRUE;
#ifdef HALO_DC_PROBE_N145_COUNT
	if (!stream->no_more)
		n145_close_more = TRUE;
#endif
}
#endif

#ifdef HALO_DC_PROBE_N145_COUNT
/* port: phase N145's counts (a probe, never a play build): what of an update's per-voice work repeats */
#include "dc_n145.h"
static void n145_gains_note(struct sdl_stream *stream, float left, float right)
{
	struct gains_key key;

	memset(&key, 0, sizeof(key));
	key.channels = stream->channels;
	key.has_3d = stream->has_3d;
	key.mode = stream->mode;
	key.stereo_positioned = stream->stereo_positioned;
	memcpy(key.position, stream->position, sizeof(key.position));
	key.minimum_distance = stream->minimum_distance;
	key.maximum_distance = stream->maximum_distance;
	key.direct = stream->direct;
	key.direct_hf = stream->direct_hf;
	key.room = stream->room;
	key.room_hf = stream->room_hf;
	key.room_rolloff_factor = stream->room_rolloff_factor;
	key.volume = stream->volume;
	key.mix_left = stream->mix_left;
	key.mix_right = stream->mix_right;
	key.stereo_pan = stream->stereo_pan;
	key.stereo_distance = stream->stereo_distance;
	key.stereo_distance_fade = stream->stereo_distance_fade;
	dc_n145[N145_GAINS]++;
	if (stream->has_3d && stream->mode != DS3DMODE_DISABLE)
		dc_n145[N145_GAINS_3D]++;
	else if (stream->channels == 2 && stream->stereo_positioned)
		dc_n145[N145_GAINS_STEREO]++;
	if (stream->gains.valid && !memcmp(&stream->gains.key, &key, sizeof(key)))
		dc_n145[N145_GAINS_KEY_SAME]++;
	if (stream->gains.valid && stream->gains.left == left && stream->gains.right == right)
		dc_n145[N145_GAINS_OUT_SAME]++;
	stream->gains.key = key;
	stream->gains.left = left;
	stream->gains.right = right;
	stream->gains.valid = TRUE;
}
#endif

/* every voice's gains, frequency and frames to the AICA */
static void aica_voices_update(void)
{
	struct sdl_stream *stream;

	{
		/* (a wait for the game's thread to let the lock go is its time,
		not the sound's: left out of the bench's sound line) */
		extern void dc_bench_leave_out(int timer, unsigned long microseconds);
		extern unsigned long long dc_bench_now(void);
		unsigned long long asleep = dc_bench_now();

		pthread_mutex_lock(&mixer_lock);
		dc_bench_leave_out(4, (unsigned long)(dc_bench_now() - asleep));
	}
	dc_aica_update_begin();
#if defined(HALO_DC_SOUND_UPDATE_20) || defined(HALO_DC_SOUND_ITEMS_AB)
	sound_close = FALSE;
#endif
#ifdef HALO_DC_PROBE_N145_COUNT
	n145_close_more = FALSE;
#endif
#if defined(HALO_DC_SOUND_GAINS) || defined(HALO_DC_SOUND_ITEMS_AB) || defined(SND_B_BUILT)
	if (SOUND_GAINS)
		gains_epoch_update();
#endif
#ifdef HALO_DC_PROBE_N145_COUNT
	dc_n145[N145_UPDATES]++;
#endif
#ifdef SND_A_BUILT
	int active_index = 0, active_dropped = 0;
	const int active_walk = SND_FIX_A && !active_overflow;

	for (stream = active_walk ? (active_count ? active_streams[0] : NULL) : streams; stream;
		stream = active_walk ? (++active_index < active_count ? active_streams[active_index] : NULL) : stream->next)
#else
	for (stream = streams; stream; stream = stream->next)
#endif
	{
		struct dc_aica_voice_state state;
		float room, direct_lowpass, room_lowpass;

#ifdef HALO_DC_PROBE_N145_COUNT
		dc_n145[N145_STREAMS]++;
		if (!stream->packet_count && !stream->aica.channel_count)
			dc_n145[N145_IDLE]++;
#endif
		if (!stream->packet_count && !stream->aica.channel_count)
		{
#if defined(HALO_DC_SOUND_UPDATE_20) || defined(HALO_DC_SOUND_ITEMS_AB)
			if (SOUND_IDLE_ONCE)
			{
				if (!stream->idle_stopped)
				{
					dc_aica_voice_stop(&stream->aica);
					stream->idle_stopped = TRUE;
				}
#ifdef SND_A_BUILT
				/* (stopped: not visited again until a packet comes, stream_process) */
				if (active_walk)
				{
					stream->listed = FALSE;
					active_dropped = 1;
				}
#endif
				continue;
			}
#endif
			dc_aica_voice_stop(&stream->aica);
			continue;
		}
#if defined(HALO_DC_SOUND_UPDATE_20) || defined(HALO_DC_SOUND_ITEMS_AB)
		stream->idle_stopped = FALSE;
#endif
#if defined(HALO_DC_SOUND_GAINS) || defined(HALO_DC_SOUND_ITEMS_AB) || defined(SND_B_BUILT)
		if (SOUND_GAINS)
			voice_gains_kept(stream, &state.left, &state.right, &room, &direct_lowpass, &room_lowpass);
		else
#endif
		voice_gains(stream, &state.left, &state.right, &room, &direct_lowpass, &room_lowpass);
#if defined(HALO_DC_PROBE_N145_COUNT) && !defined(SND_B_BUILT)
		n145_gains_note(stream, state.left, state.right);
#endif
		state.channels = stream->channels;
		state.frequency = stream->frequency ? stream->frequency : stream->sample_rate;
		state.paused = stream->paused;
		state.spatial = stream->has_3d && stream->mode != DS3DMODE_DISABLE;
		state.available = aica_voice_available(stream);
		dc_aica_voice_update(&stream->aica, &state);
#if defined(HALO_DC_SOUND_UPDATE_20) || defined(HALO_DC_SOUND_ITEMS_AB)
		if (SOUND_HALF && SOUND_CLOSE)
			sound_close_note(stream, state.frequency);
#endif
	}
#ifdef HALO_DC_SOUND_ACTIVE_CHECK
	/* (PROBE, --sound-active-check: no stream outside the list has packets or channels) */
	if (active_walk)
	{
		struct sdl_stream *check;
		static unsigned long checked, differences;

		for (check = streams; check; check = check->next)
			if (!check->listed && (check->packet_count || check->aica.channel_count))
			{
				if (differences++ < 8)
					printf("sound-active: DIFFERENCE (update)\n");
			}
		if (++checked % 5000 == 1)
			printf("sound-active: %lu updates checked, %lu differences\n", checked, differences);
	}
#endif
#ifdef SND_A_BUILT
	if (active_dropped)
	{
		int index, kept = 0;

		for (index = 0; index < active_count; index++)
			if (active_streams[index]->listed)
				active_streams[kept++] = active_streams[index];
		active_count = kept;
	}
#endif
	dc_aica_update_end();
	pthread_mutex_unlock(&mixer_lock);
	/* port: the large transfers without the lock: the game's thread takes
	it each frame, and a DMA sleeps */
	dc_aica_update_transfer();
}
#endif

/* ---------- reverb

The Xbox ran an I3DL2 reverb on its audio DSP (the effects image the game
downloads), fed by every 3D voice's I3DL2 mix bin. The game sets the listener
properties from the sound environment the camera is in (sound_dsound_xbox.c
dsound_set_listener_properties), and each 3D voice's room send from its
reverb attenuation and occlusion (dsound_channel_set_I3DL2_properties). This
is a reverb of the I3DL2 model on those properties, not the DSP's program:
	- each 3D voice sends to a mono bus at the listener's and its own room
	  levels, occlusion included, their high frequency levels a low pass at the
	  HF reference, attenuated with distance by the room rolloff factors
	  (voice_gains);
	- the early reflections are REVERB_TAPS taps of the bus, starting the
	  reflections delay later, at the reflections level;
	- the late reverberation starts the reverb delay after the reflections:
	  all-pass diffusers as strong as the diffusion, then a feedback delay
	  network of REVERB_LINES lines, as long as the density makes them, each
	  losing what decays it by 60 dB in the decay time, and its high
	  frequencies in the decay time times the HF ratio, at the reverb level.
Both are normalized to the energy sent, so their levels are relative to the
room level, as I3DL2 gives them. A change of environment crossfades each
delay's read from its old length to its new one, and each gain, over
REVERB_FADE_FRAMES: what is reverberating carries on, without the click of a
jump or the pitch shift of a sliding delay. audio.reverb = false fades the
reverb out over as long and stops it. Once nothing has been sent for
REVERB_QUIET_FRAMES and the reverberation is 120 dB down, the reverb stops
until something is sent again (outdoors, in the menus). */

#ifdef HALO_DREAMCAST
/* port: the Dreamcast plays no reverb (audio.reverb is off: dc_config.c),
and its buffers took 283 KB, then 28 KB (2048, 256, 512 samples); every
index into them is masked by their size, so these smaller ones (4 KB) only
wrap the delays should it be turned on */
#define REVERB_DELAY_SIZE 256
#define REVERB_TAPS 6
#define REVERB_DIFFUSERS 4
#define REVERB_DIFFUSER_SIZE 64
#define REVERB_LINES 8
#define REVERB_LINE_SIZE 64
#else
#define REVERB_DELAY_SIZE 32768 /* the reflections and reverb delays, 0.3 + 0.1 s at most, and the taps */
#define REVERB_TAPS 6
#define REVERB_DIFFUSERS 4
#define REVERB_DIFFUSER_SIZE 1024
#define REVERB_LINES 8
#define REVERB_LINE_SIZE 4096
#endif
#define REVERB_FADE_FRAMES 4096 /* 85 ms */
/* the input delays, then the diffusers, played out */
#define REVERB_QUIET_FRAMES (REVERB_DELAY_SIZE + REVERB_DIFFUSERS * REVERB_DIFFUSER_SIZE)
#define REVERB_QUIET_PEAK 1.0e-6f

/* in milliseconds: the taps after the reflections delay, the diffusers, and
the lines at full density */
static const float reverb_tap_times[REVERB_TAPS] = { 0.0f, 3.1f, 5.3f, 7.9f, 11.2f, 14.9f };
static const float reverb_tap_signs[REVERB_TAPS] = { 1.0f, 1.0f, -1.0f, 1.0f, 1.0f, -1.0f };
static const float reverb_diffuser_times[REVERB_DIFFUSERS] = { 4.7f, 3.6f, 12.7f, 9.3f };
static const float reverb_line_times[REVERB_LINES] = { 29.7f, 37.1f, 41.1f, 43.7f, 53.3f, 59.9f, 67.1f, 73.1f };
/* which lines go in negated, and the two outputs' signs of the lines */
static const float reverb_input_signs[REVERB_LINES] = { 1, -1, -1, 1, 1, -1, -1, 1 };
static const float reverb_left_signs[REVERB_LINES] = { 1, -1, 1, -1, 1, -1, 1, -1 };
static const float reverb_right_signs[REVERB_LINES] = { 1, 1, -1, -1, 1, 1, -1, -1 };

/* what an environment sets: delays in samples, and gains */
struct reverb_parameters
{
	unsigned long taps[REVERB_TAPS];
	unsigned long late_delay;
	unsigned long lengths[REVERB_LINES];
	/* each line's gain a pass, and its low pass's coefficient */
	float feedback[REVERB_LINES];
	float damping[REVERB_LINES];
	float reflections_gain, late_gain;
	float diffusion;
};

static struct
{
	/* the bus of the current mix */
	float send[MIX_CHUNK_FRAMES];
	/* the environment serial and properties of the parameters faded to */
	unsigned long serial;
	DSI3DL2LISTENER properties;
	/* the parameters fading from and to, and the frames of the fade left
	(none: from is to) */
	struct reverb_parameters from, to;
	unsigned long fade;
	/* the output's level, 1 while audio.reverb is on, moving to 0 when it
	is turned off; whether the buffers are silent; and the frames since the
	send or the output was last over REVERB_QUIET_PEAK */
	float level;
	BOOL silent;
	unsigned long quiet;

	/* the bus, delayed for the taps and the late reverberation */
	float delay[REVERB_DELAY_SIZE];
	unsigned long delay_position;

	float diffusers[REVERB_DIFFUSERS][REVERB_DIFFUSER_SIZE];
	unsigned long diffuser_lengths[REVERB_DIFFUSERS];
	unsigned long diffuser_position;

	float lines[REVERB_LINES][REVERB_LINE_SIZE];
	unsigned long line_position;
	/* each line's low pass */
	float lowpass[REVERB_LINES];
} reverb;

static float clamp_real(float value, float minimum, float maximum)
{
	return value < minimum ? minimum : value > maximum ? maximum : value;
}

/* whole samples */
static unsigned long reverb_samples(float seconds)
{
	return (unsigned long)floorf(seconds * OUTPUT_RATE + 0.5f);
}

/* the sample buffer got delay samples before position, crossfaded from the
from delay to the to delay by fade (0 to 1) */
static float reverb_read(const float *buffer, unsigned long mask, unsigned long position,
	unsigned long from_delay, unsigned long to_delay, float fade)
{
	float from_sample = buffer[(position - from_delay) & mask];

	if (from_delay == to_delay)
		return from_sample;
	return from_sample + (buffer[(position - to_delay) & mask] - from_sample) * fade;
}

static float reverb_blend(float from, float to, float fade)
{
	return from + (to - from) * fade;
}

static void reverb_parameters_set(struct reverb_parameters *parameters, const DSI3DL2LISTENER *properties)
{
	float decay = clamp_real(properties->flDecayTime, 0.1f, 20.0f);
	/* a low pass loses high frequencies; a ratio over 1 would need them to
	last longer */
	float high_decay = decay * clamp_real(properties->flDecayHFRatio, 0.1f, 1.0f);
	float scale = 0.25f + 0.75f * clamp_real(properties->flDensity / 100.0f, 0.0f, 1.0f);
	float cosine = frequency_cosine(properties->flHFReference);
	float mean_length = 0.0f, mean_feedback;
	unsigned long reflections_delay;
	int index;

	for (index = 0; index < REVERB_LINES; index++)
	{
		float length = floorf(reverb_line_times[index] * 0.001f * OUTPUT_RATE * scale + 0.5f);
		float high_feedback;

		parameters->lengths[index] = (unsigned long)length;
		parameters->feedback[index] = powf(10.0f, -3.0f * length / (decay * OUTPUT_RATE));
		high_feedback = powf(10.0f, -3.0f * length / (high_decay * OUTPUT_RATE));
		parameters->damping[index] = lowpass_coefficient(high_feedback / parameters->feedback[index], cosine);
		mean_length += length / REVERB_LINES;
	}
	mean_feedback = powf(10.0f, -3.0f * mean_length / (decay * OUTPUT_RATE));
	reflections_delay = reverb_samples(clamp_real(properties->flReflectionsDelay, 0.0f, 0.3f));
	for (index = 0; index < REVERB_TAPS; index++)
		parameters->taps[index] = reflections_delay + reverb_samples(reverb_tap_times[index] * 0.001f);
	parameters->late_delay = reflections_delay + reverb_samples(clamp_real(properties->flReverbDelay, 0.0f, 0.1f));
	/* the taps' energy, half of them to each side; the network's, whose
	sound circulates until it decays */
	parameters->reflections_gain = gain_from_millibels(properties->lReflections) /
		sqrtf((float)REVERB_TAPS / OUTPUT_CHANNELS);
	parameters->late_gain = gain_from_millibels(properties->lReverb) * sqrtf(1.0f - mean_feedback * mean_feedback);
	parameters->diffusion = 0.7f * clamp_real(properties->flDiffusion / 100.0f, 0.0f, 1.0f);
}

/* a new environment, faded to unless the reverb is silent. The game sets the
same one again several times a second in some places (Derelict), which
changes nothing */
static void reverb_update(const DSI3DL2LISTENER *properties, unsigned long serial)
{
	reverb.serial = serial;
	if (!reverb.silent && !memcmp(properties, &reverb.properties, sizeof(*properties)))
		return;
	reverb.properties = *properties;
	reverb_parameters_set(&reverb.to, properties);
	if (reverb.silent)
		reverb.from = reverb.to;
	reverb.fade = reverb.silent ? 0 : REVERB_FADE_FRAMES;
}

static void reverb_clear(void)
{
	memset(reverb.delay, 0, sizeof(reverb.delay));
	memset(reverb.diffusers, 0, sizeof(reverb.diffusers));
	memset(reverb.lines, 0, sizeof(reverb.lines));
	memset(reverb.lowpass, 0, sizeof(reverb.lowpass));
	reverb.from = reverb.to;
	reverb.fade = 0;
	reverb.silent = TRUE;
	reverb.quiet = 0;
}

static void reverb_initialize(void)
{
	int index;

	for (index = 0; index < REVERB_DIFFUSERS; index++)
		reverb.diffuser_lengths[index] = reverb_samples(reverb_diffuser_times[index] * 0.001f);
	reverb.silent = TRUE;
	reverb.level = reverb_enabled ? 1.0f : 0.0f;
	reverb_update(&environment, environment_serial);
}

/* adds the reverberation of send to output, its level moving to
target_level */
static void reverb_process(const float *send, float *output, unsigned long frames, float target_level)
{
	const struct reverb_parameters *from = &reverb.from, *to = &reverb.to;
	float input_scale = 1.0f / sqrtf((float)REVERB_LINES), peak = 0.0f;
	unsigned long frame;
	int index;

	reverb.silent = FALSE;
	for (frame = 0; frame < frames; frame++)
	{
		/* how far the fade from the old environment to the new is */
		float fade = 1.0f - (float)reverb.fade / REVERB_FADE_FRAMES;
		float early[OUTPUT_CHANNELS] = { 0.0f, 0.0f };
		float outputs[REVERB_LINES], late_left = 0.0f, late_right = 0.0f, feedback_sum = 0.0f, value;
		float diffusion = reverb_blend(from->diffusion, to->diffusion, fade);

		reverb.delay[reverb.delay_position & (REVERB_DELAY_SIZE - 1)] = send[frame];
		for (index = 0; index < REVERB_TAPS; index++)
		{
			early[index % OUTPUT_CHANNELS] += reverb_tap_signs[index] * reverb_read(reverb.delay, REVERB_DELAY_SIZE - 1,
				reverb.delay_position, from->taps[index], to->taps[index], fade);
		}

		/* diffusers: w = x + g w', y = w' - g w */
		value = reverb_read(reverb.delay, REVERB_DELAY_SIZE - 1, reverb.delay_position,
			from->late_delay, to->late_delay, fade);
		reverb.delay_position++;
		for (index = 0; index < REVERB_DIFFUSERS; index++)
		{
			float *buffer = reverb.diffusers[index];
			float delayed = buffer[(reverb.diffuser_position - reverb.diffuser_lengths[index]) & (REVERB_DIFFUSER_SIZE - 1)];
			float written = flush_denormal(value + diffusion * delayed);

			buffer[reverb.diffuser_position & (REVERB_DIFFUSER_SIZE - 1)] = written;
			value = delayed - diffusion * written;
		}
		reverb.diffuser_position++;

		/* the network: each line's output is damped and heard, then decayed
		and mixed back into every line by a Householder reflection */
		for (index = 0; index < REVERB_LINES; index++)
		{
			float line_output = reverb_read(reverb.lines[index], REVERB_LINE_SIZE - 1, reverb.line_position,
				from->lengths[index], to->lengths[index], fade);
			float damping = reverb_blend(from->damping[index], to->damping[index], fade);

			reverb.lowpass[index] = flush_denormal(line_output + damping * (reverb.lowpass[index] - line_output));
			late_left += reverb_left_signs[index] * reverb.lowpass[index];
			late_right += reverb_right_signs[index] * reverb.lowpass[index];
			outputs[index] = reverb.lowpass[index] * reverb_blend(from->feedback[index], to->feedback[index], fade);
			feedback_sum += outputs[index];
		}
		feedback_sum *= 2.0f / REVERB_LINES;
		for (index = 0; index < REVERB_LINES; index++)
		{
			reverb.lines[index][reverb.line_position & (REVERB_LINE_SIZE - 1)] =
				flush_denormal(outputs[index] - feedback_sum + value * reverb_input_signs[index] * input_scale);
		}
		reverb.line_position++;

		{
			float reflections_gain = reverb_blend(from->reflections_gain, to->reflections_gain, fade);
			float late_gain = reverb_blend(from->late_gain, to->late_gain, fade);
			float left = early[0] * reflections_gain + late_left * late_gain;
			float right = early[1] * reflections_gain + late_right * late_gain;

			output[frame * 2] += left * reverb.level;
			output[frame * 2 + 1] += right * reverb.level;
			peak = fabsf(left) > peak ? fabsf(left) : peak;
			peak = fabsf(right) > peak ? fabsf(right) : peak;
			peak = fabsf(send[frame]) > peak ? fabsf(send[frame]) : peak;
		}
		if (reverb.fade && !--reverb.fade)
			reverb.from = reverb.to;
		reverb.level = clamp_real(target_level, reverb.level - 1.0f / REVERB_FADE_FRAMES,
			reverb.level + 1.0f / REVERB_FADE_FRAMES);
	}
	reverb.quiet = peak > REVERB_QUIET_PEAK ? 0 : reverb.quiet + frames;
}

/* whether anything is sent to the reverb in send */
static BOOL reverb_sent(const float *send, unsigned long frames)
{
	unsigned long frame;

	for (frame = 0; frame < frames; frame++)
	{
		if (fabsf(send[frame]) > REVERB_QUIET_PEAK)
			return TRUE;
	}
	return FALSE;
}

/* ---------- limiter

The game sets its mix bins' headroom to 0 (sound_dsound_xbox.c), so the voices
sum at their full level, as on the Xbox, and a pile of loud ones goes over
full scale. Clipping each sample, or bending it near full scale, distorts the
sound: dialogue over gunfire crackled. Instead the whole mix is turned down
for as long as it would go over, both channels alike. The output is delayed
LIMITER_LOOKAHEAD - 1 frames (1.3 ms), so that the gain comes down smoothly
before each peak: the smallest gain the frames ahead need, averaged over the
last LIMITER_LOOKAHEAD frames, is never more than a peak needs when it plays.
The gain comes back up over LIMITER_RELEASE_SECONDS. */

#define LIMITER_CEILING 0.891f /* -1 dBFS */
#define LIMITER_LOOKAHEAD 64
#define LIMITER_RELEASE_SECONDS 0.1f

static struct
{
	/* the frames the output is delayed by, and the gain each needs */
	float delay[LIMITER_LOOKAHEAD][OUTPUT_CHANNELS];
	float needed[LIMITER_LOOKAHEAD];
	/* how many of them are under 1: none while nothing is too loud, when the
	smallest is 1 without looking */
	unsigned long limiting;
	/* the gain held down to what the frames ahead need, coming back up */
	float held;
	/* its last LIMITER_LOOKAHEAD values, and their sum */
	float history[LIMITER_LOOKAHEAD];
	double history_sum;
	unsigned long position;
	BOOL initialized;
} limiter;

static void limit(float *output, unsigned long frames)
{
	float release = 1.0f - expf(-1.0f / (LIMITER_RELEASE_SECONDS * OUTPUT_RATE));
	unsigned long frame, index, channel;

	if (!limiter.initialized)
	{
		for (index = 0; index < LIMITER_LOOKAHEAD; index++)
		{
			limiter.needed[index] = 1.0f;
			limiter.history[index] = 1.0f;
		}
		limiter.held = 1.0f;
		limiter.history_sum = LIMITER_LOOKAHEAD;
		limiter.initialized = TRUE;
	}
	for (frame = 0; frame < frames; frame++)
	{
		float *sample = output + frame * OUTPUT_CHANNELS;
		unsigned long position = limiter.position;
		unsigned long oldest = (position + 1) % LIMITER_LOOKAHEAD;
		float peak = 0.0f, lowest, gain;

		/* the new frame takes the slot of the oldest, which has played */
		for (channel = 0; channel < OUTPUT_CHANNELS; channel++)
		{
			if (fabsf(sample[channel]) > peak)
				peak = fabsf(sample[channel]);
			limiter.delay[position][channel] = sample[channel];
		}
		limiter.limiting -= limiter.needed[position] < 1.0f;
		limiter.needed[position] = peak > LIMITER_CEILING ? LIMITER_CEILING / peak : 1.0f;
		limiter.limiting += limiter.needed[position] < 1.0f;
		lowest = 1.0f;
		if (limiter.limiting)
		{
			lowest = limiter.needed[0];
			for (index = 1; index < LIMITER_LOOKAHEAD; index++)
			{
				if (limiter.needed[index] < lowest)
					lowest = limiter.needed[index];
			}
		}
		if (lowest < limiter.held)
			limiter.held = lowest;
		else
			limiter.held += (lowest - limiter.held) * release;
		limiter.history_sum += limiter.held - limiter.history[position];
		limiter.history[position] = limiter.held;
		gain = (float)(limiter.history_sum / LIMITER_LOOKAHEAD);
		/* the frame LIMITER_LOOKAHEAD - 1 frames old plays */
		for (channel = 0; channel < OUTPUT_CHANNELS; channel++)
			sample[channel] = limiter.delay[oldest][channel] * gain;
		limiter.position = oldest;
	}
}

static void mix(float *output, unsigned long frames)
{
	struct sdl_stream *stream;
	DSI3DL2LISTENER properties;
	BOOL enabled = reverb_enabled, changed = FALSE;
	unsigned long serial = 0;

	memset(output, 0, frames * OUTPUT_CHANNELS * sizeof(float));
	memset(reverb.send, 0, frames * sizeof(float));
	pthread_mutex_lock(&mixer_lock);
	for (stream = streams; stream; stream = stream->next)
		mix_voice(stream, output, reverb.send, frames);
	/* a new environment, once the fade to the last is over */
	if (reverb.serial != environment_serial && !reverb.fade)
	{
		properties = environment;
		serial = environment_serial;
		changed = TRUE;
	}
	pthread_mutex_unlock(&mixer_lock);
	if (changed)
		reverb_update(&properties, serial);
	/* the reverb runs while something reverberates, and stops once it is
	turned off and faded out, or quiet */
	if (!reverb.silent || (enabled && reverb_sent(reverb.send, frames)))
	{
		reverb_process(reverb.send, output, frames, enabled ? 1.0f : 0.0f);
		if ((!enabled && reverb.level <= 0.0f) || reverb.quiet > REVERB_QUIET_FRAMES)
			reverb_clear();
	}
	/* the players' voices (voice_audio.c), dry, under the limiter */
	voice_audio_mix(output, frames);
	limit(output, frames);
}

/* ---------- output */

static SDL_AudioStream *audio_stream;
static BOOL audio_started = FALSE;
/* the device it plays on (audio.output_device), and when it was looked at */
static char audio_device_name[PLATFORM_AUDIO_DEVICE_NAME_SIZE];
static unsigned long audio_device_read_at = (unsigned long)-1;

/* audio.output_device ("default": the system's; none on Android) */
static const char *audio_device_setting(void)
{
	const char *name = config_string("audio.output_device");

	return name && name[0] ? name : "default";
}

static void SDLCALL audio_callback(void *userdata, SDL_AudioStream *stream, int additional_amount, int total_amount)
{
	float buffer[MIX_CHUNK_FRAMES * OUTPUT_CHANNELS];

	(void)userdata;
	(void)total_amount;
	while (additional_amount > 0)
	{
		unsigned long frames = (unsigned long)additional_amount / (OUTPUT_CHANNELS * sizeof(float));

		if (frames > MIX_CHUNK_FRAMES)
			frames = MIX_CHUNK_FRAMES;
		if (!frames)
			frames = 1;
		mix(buffer, frames);
		SDL_PutAudioStreamData(stream, buffer, (int)(frames * OUTPUT_CHANNELS * sizeof(float)));
		additional_amount -= (int)(frames * OUTPUT_CHANNELS * sizeof(float));
	}
}

#ifdef HALO_DREAMCAST
/* port: the Dreamcast's thread stacks are real memory: 16 KB, what the game
asks for its own threads (xbox_kernel.c). The AICA plays the converted
sounds, and this thread reached 1.1 KB in bloodgulch and at the menu
(build.py --stacks) */
static pthread_attr_t *dc_thread_attributes(void)
{
	static pthread_attr_t attributes;
	static int initialized = 0;

	if (!initialized)
	{
		pthread_attr_init(&attributes);
		pthread_attr_setstacksize(&attributes, 0x4000);
		initialized = 1;
	}
	return &attributes;
}
#define DC_THREAD_ATTRIBUTES dc_thread_attributes()
#else
#define DC_THREAD_ATTRIBUTES NULL
#endif

/* without a device, drain voices in real time */
#ifdef HALO_DREAMCAST
/* port: each thread paints its stack for dreamcast/src/dc_stack.c */
void halo_dc_stack_paint(const char *label);
#endif
#ifdef HALO_DC_SOUND_SND2_AB
unsigned long dc_sound_updates, dc_sound_gap_most_us;
#endif
static void *silent_clock_thread(void *parameter)
{
	float buffer[480 * OUTPUT_CHANNELS];
	struct timespec next;

	(void)parameter;
#ifdef HALO_DREAMCAST
	halo_dc_stack_paint("silent clock");
	{
		/* port: (the sample profiler samples this thread too) */
		extern void halo_dc_sample_profile_sound_thread(void);

		halo_dc_sample_profile_sound_thread();
	}
#endif
	clock_gettime(CLOCK_MONOTONIC, &next);
	for (;;)
	{
#ifdef HALO_DREAMCAST
		/* port: (played on the AICA, not mixed: aica_voices_update) */
		(void)buffer;
		{
			extern void dc_bench_begin(int timer), dc_bench_end(int timer);

			/* (DC_BENCH_AUDIO, dc_bench.h) */
			dc_bench_begin(4);
#ifdef HALO_DC_SOUND_SND2_AB
			{
				/* (SND2's A/B: the updates and the longest time from one's start to the next's) */
				extern unsigned long dc_sound_updates, dc_sound_gap_most_us;
				static unsigned long long last_us;
				unsigned long long now_us = timer_us_gettime64();

				if (last_us && now_us - last_us > dc_sound_gap_most_us)
					dc_sound_gap_most_us = (unsigned long)(now_us - last_us);
				last_us = now_us;
				dc_sound_updates++;
			}
#endif
#ifdef HALO_DC_PROBE_N145_COUNT
			{
				unsigned long long n145_start = timer_us_gettime64();

				aica_voices_update();
				dc_n145[N145_UPDATE_US] += (unsigned long)(timer_us_gettime64() - n145_start);
			}
#else
			aica_voices_update();
#endif
			dc_bench_end(4);
		}
#else
		mix(buffer, 480);
#endif
#if defined(HALO_DC_SOUND_UPDATE_20) || defined(HALO_DC_SOUND_ITEMS_AB)
		if (SOUND_UPDATE_20)
		{
			/* (20 ms from the update's end, or sooner when a new sound's packet signals; the signals that
			came while it ran are the one wake) */
			if (!sound_wake_ready)
			{
				sem_init(&sound_wake, 0);
				sound_wake_ready = 1;
			}
			if (SOUND_HALF)
			{
				/* (SND2's h2: today's 10 ms clock, its absolute deadlines kept, and the update after one left
				out unless a new sound's packet signalled in the tick between: never more than 20 ms apart, a new
				sound placed at the next tick as today) */
				int skipped = 0;

				for (;;)
				{
					int signalled = 0;

					next.tv_nsec += 10000000L;
					if (next.tv_nsec >= 1000000000L)
					{
						next.tv_nsec -= 1000000000L;
						next.tv_sec++;
					}
					clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
					while (sem_trywait(&sound_wake) == 0)
						signalled = 1;
#ifdef HALO_DC_PROBE_N145_COUNT
					dc_n145[N145_TICKS]++;
					if (!skipped && signalled)
						dc_n145[N145_KEPT_SIGNAL]++;
					else if (!skipped && sound_close)
					{
						dc_n145[N145_KEPT_CLOSE]++;
						if (!n145_close_more)
							dc_n145[N145_KEPT_CLOSE_FINAL]++;
					}
#endif
					if (skipped || signalled || sound_close || !SOUND_HALF)
						break;
					skipped = 1;
				}
				continue;
			}
			if (SOUND_GRID)
			{
				/* (SND2: to the next of the deadlines 20 ms apart (30 in the A/B's g3 window); a woken update keeps them. KOS's
				timeout is now + the wait in its ms clock, so it falls at the deadline itself) */
				static unsigned long long grid_next;
				unsigned long long now = timer_ms_gettime64();

				if (!grid_next || (now > grid_next && now - grid_next > 1000))
					grid_next = now;
				while (grid_next <= now)
					grid_next += SOUND_GRID_MS;
				sem_wait_timed(&sound_wake, (unsigned int)(grid_next - now));
			}
			else
				sem_wait_timed(&sound_wake, 20);
			while (sem_trywait(&sound_wake) == 0)
				;
			clock_gettime(CLOCK_MONOTONIC, &next);
			continue;
		}
#endif
		next.tv_nsec += 10000000L;
		if (next.tv_nsec >= 1000000000L)
		{
			next.tv_nsec -= 1000000000L;
			next.tv_sec++;
		}
		clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
	}
	return NULL;
}

static void audio_start(void)
{
	SDL_AudioSpec spec;

	if (audio_started)
		return;
	audio_started = TRUE;
	master_volume = (float)config_real("audio.volume");
	reverb_enabled = config_boolean("audio.reverb");
	resampler_initialize();
	resampler_phases_initialize();
	reverb_initialize();

	if (config_boolean("audio.enabled") && platform_sdl_initialize())
	{
		spec.format = SDL_AUDIO_F32;
		spec.channels = OUTPUT_CHANNELS;
		spec.freq = OUTPUT_RATE;
#ifdef HALO_ARM64_GUEST
		/* frames per callback: on Android each callback is handed to a thread
		that can run the guest (host_sdl.c): 512 left it too little time and
		the menus' music broke up, which 1024 does not (about 21 ms at 48 kHz,
		11 ms more than 512) */
		SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "1024");
#elif !defined(HALO_WEB)
		/* (a browser's, SDL's own: with room for the page's scheduling, which
		512 frames underran) */
		SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "512");
#endif
		snprintf(audio_device_name, sizeof(audio_device_name), "%s", audio_device_setting());
		audio_device_read_at = config_changes();
		audio_stream = SDL_OpenAudioDeviceStream(platform_audio_device(FALSE, audio_device_name), &spec,
			audio_callback, NULL);
		if (!audio_stream && strcmp(audio_device_name, "default"))
			audio_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, audio_callback, NULL);
		if (audio_stream)
		{
			SDL_ResumeAudioStreamDevice(audio_stream);
			return;
		}
		platform_log("cannot open an audio device (%s); sound is silent", SDL_GetError());
	}
	{
		pthread_t thread;

#ifdef HALO_DREAMCAST
		/* port: the AICA's driver and channels, which the clock thread
		feeds */
		dc_aica_sound_initialize(aica_voice_span, aica_voice_advance);
#endif
		pthread_create(&thread, DC_THREAD_ATTRIBUTES, silent_clock_thread, NULL);
		pthread_detach(thread);
	}
}

/* (the event thread, each frame: sdl_platform.c) audio.output_device
changed (Settings > Audio): the sound goes on on the new device, else the
system's default */
void dsound_sdl_output_device_check(void)
{
	SDL_AudioSpec spec;
	SDL_AudioStream *stream;

	if (!audio_stream || audio_device_read_at == config_changes())
		return;
	audio_device_read_at = config_changes();
	if (!strcmp(audio_device_name, audio_device_setting()))
		return;
	snprintf(audio_device_name, sizeof(audio_device_name), "%s", audio_device_setting());
	spec.format = SDL_AUDIO_F32;
	spec.channels = OUTPUT_CHANNELS;
	spec.freq = OUTPUT_RATE;
	SDL_DestroyAudioStream(audio_stream);
	stream = SDL_OpenAudioDeviceStream(platform_audio_device(FALSE, audio_device_name), &spec, audio_callback, NULL);
	if (!stream)
		stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, audio_callback, NULL);
	audio_stream = stream;
	if (audio_stream)
	{
		SDL_ResumeAudioStreamDevice(audio_stream);
		platform_log("audio: playing on %s", audio_device_name);
	}
	else
	{
		pthread_t thread;

		/* (none at all: the voices drained in real time, as at the start) */
		platform_log("audio: cannot open an audio device (%s); sound is silent", SDL_GetError());
		pthread_create(&thread, DC_THREAD_ATTRIBUTES, silent_clock_thread, NULL);
		pthread_detach(thread);
	}
}

/* ---------- completion */

static void packet_release(struct voice_packet *entry)
{
	free(entry->samples);
	entry->samples = NULL;
}

/* completes the head packet; called with the lock held, which the game's
callback runs without */
static void stream_complete_head(struct sdl_stream *stream, DWORD status, DWORD completed_size)
{
	struct voice_packet *entry = &stream->packets[stream->packet_head];
	XMEDIAPACKET packet = entry->packet;

	/* (one not played to its end, flushed: the cursor was its place, and the
	mixer may take the next while the lock is let go below) */
	if (!entry->finished)
		stream->cursor = 0;
	packet_release(entry);
	entry->finished = FALSE;
	stream->packet_head = (stream->packet_head + 1) % MAXIMUM_STREAM_PACKETS;
	stream->packet_count--;
	if (packet.pdwCompletedSize)
		*packet.pdwCompletedSize = completed_size;
	if (packet.pdwStatus)
		*packet.pdwStatus = status;
	if (stream->callback)
	{
		pthread_mutex_unlock(&mixer_lock);
		stream->callback(stream->context, packet.pContext, status);
		pthread_mutex_lock(&mixer_lock);
	}
	else if (packet.hCompletionEvent)
	{
		SetEvent(packet.hCompletionEvent);
	}
}

#ifdef HALO_DC_SOUND_ACTIVE_CHECK
/* (PROBE, --sound-active-check: after the list's completions no stream is left with a finished head packet) */
static void active_complete_check(void)
{
	struct sdl_stream *stream;
	static unsigned long checked, differences;

	for (stream = streams; stream; stream = stream->next)
		if (stream->packet_count && stream->packets[stream->packet_head].finished)
		{
			if (differences++ < 8)
				printf("sound-active: DIFFERENCE (complete)\n");
		}
	if (++checked % 5000 == 1)
		printf("sound-active: %lu completions checked, %lu differences\n", checked, differences);
}
#endif

#ifdef SND_A_BUILT
/* port: phase SND's A (N145): the finished packets completed as the list's walk would, in its order: only a stream with
packets has any, and every one is in active_streams. The callback lets the lock go and may queue packets (adding
streams), so a copy is walked; a stream is never freed from a callback */
static void active_complete(void)
{
	struct sdl_stream *walk[ACTIVE_MOST];
	int index, count = active_count;

	memcpy(walk, active_streams, count * sizeof(walk[0]));
	for (index = 0; index < count; index++)
	{
		struct sdl_stream *stream = walk[index];

		while (stream->packet_count && stream->packets[stream->packet_head].finished)
			stream_complete_head(stream, XMEDIAPACKET_STATUS_SUCCESS, stream->packets[stream->packet_head].packet.dwMaxSize);
	}
}
#endif

static void streams_complete_finished(void)
{
	struct sdl_stream *stream;

	pthread_mutex_lock(&mixer_lock);
	finished_seen = __atomic_load_n(&finished_marks, __ATOMIC_RELAXED);
#ifdef SND_A_BUILT
	if (SND_FIX_A && !active_overflow)
	{
		active_complete();
#ifdef HALO_DC_SOUND_ACTIVE_CHECK
		active_complete_check();
#endif
		pthread_mutex_unlock(&mixer_lock);
		return;
	}
#endif
	for (stream = streams; stream; stream = stream->next)
	{
		while (stream->packet_count && stream->packets[stream->packet_head].finished)
			stream_complete_head(stream, XMEDIAPACKET_STATUS_SUCCESS, stream->packets[stream->packet_head].packet.dwMaxSize);
	}
	pthread_mutex_unlock(&mixer_lock);
}

#ifdef HALO_DREAMCAST
/* port: the packets played out completed, as DirectSoundDoWork does, at
other points of the game thread's frame (dc_bench.c, where its lines
change), if the mixer's lock is free (the game thread never waits on the
sound thread for it). The game calls DirectSoundDoWork once a frame, and
gives a voice its next packet when one completes: at the console's 60 ms
frames, a sound that follows a short piece (an ambience's chain end, its
last piece sent as two small packets) came a few ms after the ring had run
out, a skip (2026-10-24). Only packets the AICA has played are completed,
and the game's own callback queues the next; what it plays next is chosen
where it was, in sound_render */
void dsound_sdl_complete_finished(void)
{
	struct sdl_stream *stream;
	unsigned long marks = __atomic_load_n(&finished_marks, __ATOMIC_RELAXED);

	/* (nothing finished since the last walk: the streams are not walked, a
	walk of every stream and its packet ring from cold lines that the bench
	line changes paid about 2 ms a frame at 4 views, N7) */
	if (marks == finished_seen)
		return;
	if (pthread_mutex_trylock(&mixer_lock) != 0)
		return;
	finished_seen = marks;
#ifdef SND_A_BUILT
	if (SND_FIX_A && !active_overflow)
	{
		active_complete();
#ifdef HALO_DC_SOUND_ACTIVE_CHECK
		active_complete_check();
#endif
		pthread_mutex_unlock(&mixer_lock);
		return;
	}
#endif
	for (stream = streams; stream; stream = stream->next)
	{
		while (stream->packet_count && stream->packets[stream->packet_head].finished)
			stream_complete_head(stream, XMEDIAPACKET_STATUS_SUCCESS, stream->packets[stream->packet_head].packet.dwMaxSize);
	}
	pthread_mutex_unlock(&mixer_lock);
}
#endif

/* ---------- stream interface */

static struct sdl_stream *stream_from_interface(void *stream)
{
	return (struct sdl_stream *)stream;
}

static ULONG STDMETHODCALLTYPE stream_add_reference(IDirectSoundStream *object)
{
	struct sdl_stream *stream = stream_from_interface(object);
	ULONG count;

	pthread_mutex_lock(&mixer_lock);
	count = ++stream->reference_count;
	pthread_mutex_unlock(&mixer_lock);
	return count;
}

static HRESULT STDMETHODCALLTYPE stream_flush(IDirectSoundStream *object);

static ULONG STDMETHODCALLTYPE stream_release(IDirectSoundStream *object)
{
	struct sdl_stream *stream = stream_from_interface(object);
	struct sdl_stream **link;
	ULONG count;

	pthread_mutex_lock(&mixer_lock);
	count = --stream->reference_count;
	pthread_mutex_unlock(&mixer_lock);
	if (count)
		return count;

	stream_flush(object);
	pthread_mutex_lock(&mixer_lock);
	for (link = &streams; *link; link = &(*link)->next)
	{
		if (*link == stream)
		{
			*link = stream->next;
			break;
		}
	}
#ifdef SND_A_BUILT
	if (stream->listed)
		active_remove(stream);
#endif
	pthread_mutex_unlock(&mixer_lock);
	free(stream);
	return 0;
}

static HRESULT STDMETHODCALLTYPE stream_get_info(IDirectSoundStream *object, LPXMEDIAINFO information)
{
	struct sdl_stream *stream = stream_from_interface(object);

	memset(information, 0, sizeof(*information));
	information->dwFlags = XMO_STREAMF_FIXED_SAMPLE_SIZE | XMO_STREAMF_INPUT_ASYNC;
	information->dwInputSize = stream->adpcm ? XBOX_ADPCM_BLOCK_BYTES * stream->channels : 2 * stream->channels;
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE stream_get_status(IDirectSoundStream *object, LPDWORD status)
{
	struct sdl_stream *stream = stream_from_interface(object);

	pthread_mutex_lock(&mixer_lock);
	*status = stream->packet_count < MAXIMUM_STREAM_PACKETS ? XMO_STATUSF_ACCEPT_INPUT_DATA : 0;
	pthread_mutex_unlock(&mixer_lock);
	return S_OK;
}

#ifdef HALO_DREAMCAST
/* the tally's counts by reason, and the last sound's tag (dc_sample_profile.c
shows them on a console's screen) */
unsigned long halo_dc_sound_decoded[6];
const char *halo_dc_sound_decoded_name;

/* port: a tally of the packets decoded on the SH-4, by why they weren't
converted (dc_aica_packet_converted), logged now and then */
static void sh4_decode_tally(LPCXMEDIAPACKET input, struct sdl_stream *stream)
{
	extern int dc_aica_unconverted_reason;
	unsigned long *decoded = halo_dc_sound_decoded;
	static unsigned long decoded_bytes, told;
	unsigned long total;

	decoded[dc_aica_unconverted_reason < 6 ? dc_aica_unconverted_reason : 0]++;
	decoded_bytes += input->dwMaxSize;
	total = decoded[0] + decoded[1] + decoded[2] + decoded[3] + decoded[4] + decoded[5];
	/* (the sound's name now and then: a scan of the tags) */
	if (total % 16 == 1)
	{
		extern char const *halo_dc_tag_name_containing(void const *address); /* cache_files.c overlay */

		halo_dc_sound_decoded_name = input->pContext ? halo_dc_tag_name_containing(input->pContext) : NULL;
	}
	if (total % 256 == 1 && told++ < 32)
	{
		extern char const *halo_dc_tag_name_containing(void const *address); /* cache_files.c overlay */
		char const *name = halo_dc_sound_decoded_name;
		printf("halo: sound: packets decoded on the SH-4: %lu no permutation, %lu no cache base, %lu not in the "
			"sound cache, %lu not converted, %lu past the end (%lu KB; this one %lu bytes, %s, %lu channels, %s)\n",
			decoded[1], decoded[2], decoded[3], decoded[4], decoded[5], decoded_bytes / 1024,
			(unsigned long)input->dwMaxSize, stream->adpcm ? "ADPCM" : "PCM", (unsigned long)stream->channels,
			name ? name : "?");
	}
}
#endif

static HRESULT STDMETHODCALLTYPE stream_process(IDirectSoundStream *object, LPCXMEDIAPACKET input, LPCXMEDIAPACKET output)
{
	struct sdl_stream *stream = stream_from_interface(object);
	struct voice_packet *entry;
	unsigned long frames = 0;
	short *samples;

#ifdef HALO_DREAMCAST
	const struct dc_aica_blob *blob = NULL;
	unsigned long first_frame = 0;
#endif

	(void)output;
	if (!input)
		return E_INVALIDARG;
#ifdef HALO_DREAMCAST
	/* port: a converted sound's packet goes to the AICA as it is */
	if (dc_aica_packet_converted(input->pContext, input->pvBuffer, input->dwMaxSize, stream->adpcm,
		stream->channels, &blob, &first_frame, &frames))
	{
		samples = NULL;
	}
	else if (dc_aica_sound_cache_contains(input->pvBuffer, input->dwMaxSize))
	{
		/* port: the Xbox's samples in the sound cache, which is in sound RAM
		(dc_aica_sound.c): copied out to be decoded */
		void *copy = malloc(input->dwMaxSize ? input->dwMaxSize : 1);

		if (!copy)
			return E_OUTOFMEMORY;
		dc_aica_sound_cache_read(copy, input->pvBuffer, input->dwMaxSize);
		sh4_decode_tally(input, stream);
		samples = stream->adpcm ?
			decode_adpcm(copy, input->dwMaxSize, stream->channels, &frames) :
			decode_pcm(copy, input->dwMaxSize, stream->channels, &frames);
		free(copy);
	}
	else
	{
		/* port: (braced: the else held only the tally, so every packet was
		decoded here too, a converted sound's on the SH-4 after all and a
		sound cache one twice, its first decode leaked) */
		sh4_decode_tally(input, stream);
#endif
	/* decode outside the lock */
	samples = stream->adpcm ?
		decode_adpcm(input->pvBuffer, input->dwMaxSize, stream->channels, &frames) :
		decode_pcm(input->pvBuffer, input->dwMaxSize, stream->channels, &frames);
#ifdef HALO_DREAMCAST
	}
#endif
	pthread_mutex_lock(&mixer_lock);
	if (stream->packet_count == MAXIMUM_STREAM_PACKETS)
	{
		pthread_mutex_unlock(&mixer_lock);
		free(samples);
		return E_OUTOFMEMORY;
	}
	entry = &stream->packets[(stream->packet_head + stream->packet_count) % MAXIMUM_STREAM_PACKETS];
	entry->packet = *input;
	entry->samples = samples;
	entry->frames = samples ? frames : 0;
#ifdef HALO_DREAMCAST
	entry->blob = blob;
	entry->first_frame = first_frame;
	if (blob)
		entry->frames = frames;
#endif
	entry->finished = FALSE;
	if (input->pdwStatus)
		*input->pdwStatus = XMEDIAPACKET_STATUS_PENDING;
	if (input->pdwCompletedSize)
		*input->pdwCompletedSize = 0;
	if (!stream->packet_count)
	{
		/* a stream that ran dry starts over */
		stream->cursor = 0;
		resampler_reset(stream);
		stream->gains_valid = FALSE;
#if defined(HALO_DC_SOUND_UPDATE_20) || defined(HALO_DC_SOUND_ITEMS_AB)
		stream->idle_stopped = FALSE;
#endif
	}
#ifdef SND_A_BUILT
	active_add(stream);
#endif
#ifdef HALO_DREAMCAST
	/* (a sound's first packet, or the next of a chain whose last is playing: placed at once, not up to 20 ms
	late, where the ring may be near its end) */
	int woken = 0;

	if (stream->packet_count <= 1)
		woken = sound_wake_signal();
#endif
	stream->packet_count++;
	pthread_mutex_unlock(&mixer_lock);
#if defined(HALO_DC_SOUND_UPDATE_20) || defined(HALO_DC_SOUND_ITEMS_AB)
	/* (SND2's prompt wake: the sound thread, woken and a priority above, runs now; KOS would otherwise run it at
	its next tick, 10 ms on) */
	if (woken && SOUND_PROMPT && SOUND_UPDATE_20)
		thd_pass();
#elif defined(HALO_DREAMCAST)
	(void)woken;
#endif
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE stream_discontinuity(IDirectSoundStream *object)
{
	(void)object;
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE stream_flush(IDirectSoundStream *object)
{
	struct sdl_stream *stream = stream_from_interface(object);

	pthread_mutex_lock(&mixer_lock);
#ifdef HALO_DREAMCAST
	/* port: its AICA channels stopped */
	dc_aica_voice_stop(&stream->aica);
#endif
	while (stream->packet_count)
	{
		struct voice_packet *head = &stream->packets[stream->packet_head];

		/* Cancellation is synchronous. SUCCESS would let the game's
		completion callback refill the stream we are stopping. */
		stream_complete_head(stream, XMEDIAPACKET_STATUS_FLUSHED,
			head->finished ? head->packet.dwMaxSize : 0);
	}
	stream->cursor = 0;
	resampler_reset(stream);
	/* (the next sound on the channel says where it is) */
	stream->stereo_positioned = FALSE;
	pthread_mutex_unlock(&mixer_lock);
	return S_OK;
}

#if defined(SND_C_BUILT) || defined(HALO_DC_PROBE_N145_COUNT)
/* port: phase SND's C' (N145): the game's channel says whether its completion callback can queue more (its permutation
not yet all queued); a new packet's stream starts as "more" */
void dsound_sdl_stream_set_more(IDirectSoundStream *object, BOOL more)
{
	stream_from_interface(object)->no_more = !more;
}
#endif

/* A stereo voice of a sound in the world (`positioned`) is panned towards
it, `pan` from -1 (left) to 1 (right), and muffled and reverberated as a 3D
voice is (its I3DL2 source, which the game sets as a 3D channel's), its room
send rolling off from `minimum_distance` with `distance`. The game fades its
volume with distance itself, by `distance_fade`. Not positioned, it plays as
the Xbox played every stereo sound, unpanned and dry. (sound_manager.c,
update_channels: sound_dsound_xbox.c calls this.) */
void dsound_sdl_stream_set_stereo_position(IDirectSoundStream *object, BOOL positioned, float pan,
	float distance, float minimum_distance, float distance_fade)
{
	struct sdl_stream *stream = stream_from_interface(object);

	pthread_mutex_lock(&mixer_lock);
	stream->stereo_positioned = positioned && stream->channels == 2;
	stream->stereo_pan = pan < -1.0f ? -1.0f : (pan > 1.0f ? 1.0f : pan);
	stream->stereo_distance = distance > 0.0f ? distance : 0.0f;
	stream->stereo_distance_fade = distance_fade < 0.0f ? 0.0f : (distance_fade > 1.0f ? 1.0f : distance_fade);
	/* (as the game gives a 3D channel: no maximum) */
	stream->minimum_distance = minimum_distance > 0.0f ? minimum_distance : 0.0f;
	stream->maximum_distance = 3.4e38f;
	pthread_mutex_unlock(&mixer_lock);
}

static IDirectSoundStreamVtbl stream_vtable =
{
	stream_add_reference,
	stream_release,
	stream_get_info,
	stream_get_status,
	stream_process,
	stream_discontinuity,
	stream_flush,
};

/* ---------- the DirectSound object */

struct sdl_direct_sound
{
	ULONG reference_count;
};

static struct sdl_direct_sound direct_sound = { 0 };

HRESULT WINAPI DirectSoundCreate(LPGUID device_id, LPDIRECTSOUND *result, LPUNKNOWN outer)
{
	(void)device_id;
	(void)outer;
	audio_start();
	direct_sound.reference_count++;
	*result = (LPDIRECTSOUND)&direct_sound;
	return DS_OK;
}

ULONG WINAPI IDirectSound_Release(LPDIRECTSOUND sound)
{
	(void)sound;
	return direct_sound.reference_count ? --direct_sound.reference_count : 0;
}

VOID WINAPI DirectSoundDoWork(void)
{
	static unsigned long volume_read_at = (unsigned long)-1;

	/* (audio.volume and audio.reverb read again when the settings change: on
	the game's thread, not the mixer's, whose lock the config's file I/O
	would hold) */
	if (volume_read_at != config_changes())
	{
		volume_read_at = config_changes();
		master_volume = (float)config_real("audio.volume");
		reverb_enabled = config_boolean("audio.reverb");
	}
	streams_complete_finished();
}

VOID WINAPI DirectSoundUseFullHRTF(void)
{
}

HRESULT WINAPI IDirectSound_GetCaps(LPDIRECTSOUND sound, LPDSCAPS caps)
{
	(void)sound;
	memset(caps, 0, sizeof(*caps));
	caps->dwFree2DBuffers = 64;
	caps->dwFree3DBuffers = 64;
	caps->dwFreeBufferSGEs = 2047;
	caps->dwMemoryAllocated = 0;
	return DS_OK;
}

HRESULT WINAPI IDirectSound_GetSpeakerConfig(LPDIRECTSOUND sound, LPDWORD speaker_config)
{
	(void)sound;
	*speaker_config = DSSPEAKER_STEREO;
	return DS_OK;
}

HRESULT WINAPI IDirectSound_DownloadEffectsImage(LPDIRECTSOUND sound, LPCVOID image, DWORD image_size,
	LPCDSEFFECTIMAGELOC image_location, LPDSEFFECTIMAGEDESC *image_description)
{
	(void)sound;
	(void)image;
	(void)image_size;
	(void)image_location;
	if (image_description)
		*image_description = NULL;
	return DS_OK;
}

HRESULT WINAPI IDirectSound_CommitDeferredSettings(LPDIRECTSOUND sound) { (void)sound; return DS_OK; }
HRESULT WINAPI IDirectSound_SetMixBinHeadroom(LPDIRECTSOUND sound, DWORD mix_bin_mask, DWORD headroom) { (void)sound; (void)mix_bin_mask; (void)headroom; return DS_OK; }
HRESULT WINAPI IDirectSound_SetI3DL2Listener(LPDIRECTSOUND sound, LPCDSI3DL2LISTENER listener_properties, DWORD apply)
{
	(void)sound;
	(void)apply;
	pthread_mutex_lock(&mixer_lock);
	environment = *listener_properties;
	environment_serial++;
	pthread_mutex_unlock(&mixer_lock);
	return DS_OK;
}

HRESULT WINAPI IDirectSound_SetDistanceFactor(LPDIRECTSOUND sound, FLOAT factor, DWORD apply)
{
	(void)sound;
	(void)apply;
	pthread_mutex_lock(&mixer_lock);
	listener.distance_factor = factor > 0.0f ? factor : 1.0f;
	pthread_mutex_unlock(&mixer_lock);
	return DS_OK;
}

HRESULT WINAPI IDirectSound_SetRolloffFactor(LPDIRECTSOUND sound, FLOAT factor, DWORD apply)
{
	(void)sound;
	(void)apply;
	pthread_mutex_lock(&mixer_lock);
	listener.rolloff_factor = factor >= 0.0f ? factor : 1.0f;
	pthread_mutex_unlock(&mixer_lock);
	return DS_OK;
}

HRESULT WINAPI IDirectSound_SetPosition(LPDIRECTSOUND sound, FLOAT x, FLOAT y, FLOAT z, DWORD apply)
{
	(void)sound;
	(void)apply;
	pthread_mutex_lock(&mixer_lock);
	listener.position[0] = x;
	listener.position[1] = y;
	listener.position[2] = z;
	pthread_mutex_unlock(&mixer_lock);
	return DS_OK;
}

HRESULT WINAPI IDirectSound_SetVelocity(LPDIRECTSOUND sound, FLOAT x, FLOAT y, FLOAT z, DWORD apply) { (void)sound; (void)x; (void)y; (void)z; (void)apply; return DS_OK; }

static void normalize3(float *vector)
{
	float length = sqrtf(dot3(vector, vector));

	if (length > 1.0e-6f)
	{
		vector[0] /= length;
		vector[1] /= length;
		vector[2] /= length;
	}
}

HRESULT WINAPI IDirectSound_SetOrientation(LPDIRECTSOUND sound, FLOAT x_front, FLOAT y_front, FLOAT z_front,
	FLOAT x_top, FLOAT y_top, FLOAT z_top, DWORD apply)
{
	(void)sound;
	(void)apply;
	pthread_mutex_lock(&mixer_lock);
	listener.front[0] = x_front;
	listener.front[1] = y_front;
	listener.front[2] = z_front;
	listener.top[0] = x_top;
	listener.top[1] = y_top;
	listener.top[2] = z_top;
	normalize3(listener.front);
	normalize3(listener.top);
	pthread_mutex_unlock(&mixer_lock);
	return DS_OK;
}

HRESULT WINAPI IDirectSound_CreateSoundStream(LPDIRECTSOUND sound, LPCDSSTREAMDESC description,
	LPDIRECTSOUNDSTREAM *result, LPUNKNOWN outer)
{
	struct sdl_stream *stream = calloc(1, sizeof(*stream));
	const WAVEFORMATEX *format = description->lpwfxFormat;

	(void)sound;
	(void)outer;
	if (!stream)
		return E_OUTOFMEMORY;
	stream->object.lpVtbl = &stream_vtable;
	stream->reference_count = 1;
	stream->callback = description->lpfnCallback;
	stream->context = description->lpvContext;
	stream->adpcm = format && format->wFormatTag == WAVE_FORMAT_XBOX_ADPCM;
	stream->channels = format && format->nChannels == 2 ? 2 : 1;
	stream->sample_rate = format ? format->nSamplesPerSec : 0;
	stream->frequency = stream->sample_rate;
	stream->volume = 1.0f;
	/* DirectSound's default mix bins: a mono voice to both fronts, a
	stereo voice's channels to the front left and right */
	stream->mix_left = 1.0f;
	stream->mix_right = 1.0f;
	stream->has_3d = (description->dwFlags & DSSTREAMCAPS_CTRL3D) != 0;
	stream->mode = DS3DMODE_NORMAL;
	stream->minimum_distance = DS3D_DEFAULTMINDISTANCE;
	stream->maximum_distance = DS3D_DEFAULTMAXDISTANCE;
	resampler_reset(stream);
#ifdef HALO_DREAMCAST
	/* port: (no AICA channels yet) */
	dc_aica_voice_initialize(&stream->aica, stream);
#endif
	pthread_mutex_lock(&mixer_lock);
	stream->next = streams;
	streams = stream;
#ifdef SND_A_BUILT
	stream->serial = ++stream_serials;
	active_add(stream);
#endif
	pthread_mutex_unlock(&mixer_lock);
	*result = &stream->object;
	return DS_OK;
}

/* January-era DirectSound exports the game declares itself
(sound_dsound_xbox.c); the XDK 3911 headers no longer carry them */

void __stdcall DirectSoundStopStream(LPDIRECTSOUNDSTREAM stream)
{
	stream_flush(stream);
}

unsigned long __stdcall DirectSoundGetStreamVoiceStatus(LPDIRECTSOUNDSTREAM stream)
{
	struct sdl_stream *record = stream_from_interface(stream);
	unsigned long active;

	pthread_mutex_lock(&mixer_lock);
	active = record->packet_count != 0;
	pthread_mutex_unlock(&mixer_lock);
	return active;
}

#define STREAM_SETTER(body) \
	struct sdl_stream *record = stream_from_interface(stream); \
	pthread_mutex_lock(&mixer_lock); \
	body; \
	pthread_mutex_unlock(&mixer_lock); \
	return DS_OK;

HRESULT WINAPI IDirectSoundStream_SetFrequency(LPDIRECTSOUNDSTREAM stream, DWORD frequency)
{
	STREAM_SETTER(record->frequency = frequency ? frequency : record->sample_rate)
}

HRESULT WINAPI IDirectSoundStream_SetVolume(LPDIRECTSOUNDSTREAM stream, LONG volume)
{
	STREAM_SETTER(record->volume = gain_from_millibels(volume))
}

HRESULT WINAPI IDirectSoundStream_SetMixBins(LPDIRECTSOUNDSTREAM stream, DWORD mix_bin_mask)
{
	STREAM_SETTER(
		record->mix_left = (mix_bin_mask & DSMIXBIN_FRONT_LEFT) ? 1.0f : 0.0f;
		record->mix_right = (mix_bin_mask & DSMIXBIN_FRONT_RIGHT) ? 1.0f : 0.0f)
}

/* volumes come in the order of the set bits of the mask */
HRESULT WINAPI IDirectSoundStream_SetMixBinVolumes(LPDIRECTSOUNDSTREAM stream, DWORD mix_bin_mask, const LONG *volumes)
{
	struct sdl_stream *record = stream_from_interface(stream);
	unsigned long bit, index = 0;

	pthread_mutex_lock(&mixer_lock);
	for (bit = 0; bit < 32; bit++)
	{
		if (!(mix_bin_mask & (1UL << bit)))
			continue;
		if ((1UL << bit) == DSMIXBIN_FRONT_LEFT)
			record->mix_left = gain_from_millibels(volumes[index]);
		else if ((1UL << bit) == DSMIXBIN_FRONT_RIGHT)
			record->mix_right = gain_from_millibels(volumes[index]);
		index++;
	}
	pthread_mutex_unlock(&mixer_lock);
	return DS_OK;
}

HRESULT WINAPI IDirectSoundStream_SetMode(LPDIRECTSOUNDSTREAM stream, DWORD mode, DWORD apply)
{
	(void)apply;
	STREAM_SETTER(record->mode = mode)
}

HRESULT WINAPI IDirectSoundStream_SetPosition(LPDIRECTSOUNDSTREAM stream, FLOAT x, FLOAT y, FLOAT z, DWORD apply)
{
	(void)apply;
	STREAM_SETTER(record->position[0] = x; record->position[1] = y; record->position[2] = z)
}

HRESULT WINAPI IDirectSoundStream_SetMinDistance(LPDIRECTSOUNDSTREAM stream, FLOAT distance, DWORD apply)
{
	(void)apply;
	STREAM_SETTER(record->minimum_distance = distance)
}

HRESULT WINAPI IDirectSoundStream_SetMaxDistance(LPDIRECTSOUNDSTREAM stream, FLOAT distance, DWORD apply)
{
	(void)apply;
	STREAM_SETTER(record->maximum_distance = distance)
}

HRESULT WINAPI IDirectSoundStream_SetI3DL2Source(LPDIRECTSOUNDSTREAM stream, LPCDSI3DL2BUFFER source, DWORD apply)
{
	LONG direct, direct_hf, room, room_hf;

	(void)apply;
	/* the direct path: at low frequencies obstruction and occlusion take
	their LF ratio of their high frequency levels, which (with the source's
	own) muffle it above the HF reference */
	direct = source->lDirect +
		(LONG)(source->Obstruction.lHFLevel * source->Obstruction.flLFRatio) +
		(LONG)(source->Occlusion.lHFLevel * source->Occlusion.flLFRatio);
	if (direct > 0)
		direct = 0;
	direct_hf = source->lDirect + source->lDirectHF + source->Obstruction.lHFLevel + source->Occlusion.lHFLevel;
	/* the room send: occlusion muffles it as it does the direct path, and
	obstruction does not reach it */
	room = source->lRoom + (LONG)(source->Occlusion.lHFLevel * source->Occlusion.flLFRatio);
	room_hf = source->lRoom + source->lRoomHF + source->Occlusion.lHFLevel;
	{
		STREAM_SETTER(
			record->direct = direct;
			record->direct_hf = direct_hf;
			record->room = room;
			record->room_hf = room_hf;
			record->room_rolloff_factor = source->flRoomRolloffFactor)
	}
}

HRESULT WINAPI IDirectSoundStream_Pause(LPDIRECTSOUNDSTREAM stream, DWORD pause)
{
	STREAM_SETTER(record->paused = pause == DSSTREAMPAUSE_PAUSE)
}

HRESULT WINAPI IDirectSoundStream_SetVelocity(LPDIRECTSOUNDSTREAM stream, FLOAT x, FLOAT y, FLOAT z, DWORD apply) { (void)stream; (void)x; (void)y; (void)z; (void)apply; return DS_OK; }
HRESULT WINAPI IDirectSoundStream_SetConeAngles(LPDIRECTSOUNDSTREAM stream, DWORD inside, DWORD outside, DWORD apply) { (void)stream; (void)inside; (void)outside; (void)apply; return DS_OK; }
HRESULT WINAPI IDirectSoundStream_SetConeOrientation(LPDIRECTSOUNDSTREAM stream, FLOAT x, FLOAT y, FLOAT z, DWORD apply) { (void)stream; (void)x; (void)y; (void)z; (void)apply; return DS_OK; }
HRESULT WINAPI IDirectSoundStream_SetConeOutsideVolume(LPDIRECTSOUNDSTREAM stream, LONG volume, DWORD apply) { (void)stream; (void)volume; (void)apply; return DS_OK; }

/* ---------- buffers

The game's only buffer is a silent looping one that keeps the voice
processor busy; it needs no mixing. */

struct null_buffer
{
	ULONG reference_count;
	LPVOID data;
	DWORD size;
	BOOL playing;
};

HRESULT WINAPI DirectSoundCreateBuffer(LPCDSBUFFERDESC description, LPDIRECTSOUNDBUFFER *result)
{
	struct null_buffer *buffer = calloc(1, sizeof(*buffer));

	(void)description;
	if (!buffer)
		return E_OUTOFMEMORY;
	buffer->reference_count = 1;
	*result = (LPDIRECTSOUNDBUFFER)buffer;
	return DS_OK;
}

HRESULT WINAPI IDirectSound_CreateSoundBuffer(LPDIRECTSOUND sound, LPCDSBUFFERDESC description,
	LPDIRECTSOUNDBUFFER *result, LPUNKNOWN outer)
{
	(void)sound;
	(void)outer;
	return DirectSoundCreateBuffer(description, result);
}

ULONG WINAPI IDirectSoundBuffer_Release(LPDIRECTSOUNDBUFFER buffer)
{
	struct null_buffer *record = (struct null_buffer *)buffer;
	ULONG count = --record->reference_count;

	if (!count)
		free(record);
	return count;
}

HRESULT WINAPI IDirectSoundBuffer_SetBufferData(LPDIRECTSOUNDBUFFER buffer, LPVOID data, DWORD size)
{
	struct null_buffer *record = (struct null_buffer *)buffer;

	record->data = data;
	record->size = size;
	return DS_OK;
}

HRESULT WINAPI IDirectSoundBuffer_Play(LPDIRECTSOUNDBUFFER buffer, DWORD reserved1, DWORD reserved2, DWORD flags)
{
	(void)reserved1;
	(void)reserved2;
	(void)flags;
	((struct null_buffer *)buffer)->playing = TRUE;
	return DS_OK;
}

HRESULT WINAPI IDirectSoundBuffer_Stop(LPDIRECTSOUNDBUFFER buffer)
{
	((struct null_buffer *)buffer)->playing = FALSE;
	return DS_OK;
}

HRESULT WINAPI IDirectSoundBuffer_SetCurrentPosition(LPDIRECTSOUNDBUFFER buffer, DWORD play_cursor) { (void)buffer; (void)play_cursor; return DS_OK; }
HRESULT WINAPI IDirectSoundBuffer_SetLoopRegion(LPDIRECTSOUNDBUFFER buffer, DWORD loop_start, DWORD loop_length) { (void)buffer; (void)loop_start; (void)loop_length; return DS_OK; }
HRESULT WINAPI IDirectSoundBuffer_SetPitch(LPDIRECTSOUNDBUFFER buffer, LONG pitch) { (void)buffer; (void)pitch; return DS_OK; }
HRESULT WINAPI IDirectSoundBuffer_SetVolume(LPDIRECTSOUNDBUFFER buffer, LONG volume) { (void)buffer; (void)volume; return DS_OK; }
