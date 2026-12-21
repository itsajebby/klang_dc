/*
DC_XBOX_PVR.C

The Xbox Direct3D 8 device on the Dreamcast's PowerVR, in place of OpenCE's
OpenGL one (port/linux/src/d3d8_gl.c, whose state handling this follows).

The NV2A runs the game's vertex programs and register combiners; the PVR
has neither. At each draw:
- the vertex program runs on the CPU for each vertex, as the NV2A ran it
  (vertex_program_run: the instruction fields as nv2a_vsh.c decodes them);
- the register combiners are evaluated for each vertex, with the draw's
  primary texture taken as black and as white (combiners_run). Most of the
  game's combiners are linear in their texture: the PVR's color, the
  difference of the two, modulates the texture, and its offset color, the
  first, is added. Combiners of two textures keep the primary one; the
  others are taken as white;
- the clip-space position each program converts to the screen (the rcc of
  r12.w, as nv2a_vsh.c finds it) is clipped at the near plane, and the
  screen position and 1/w (the PVR's depth) are made from it.
The triangles go to the PVR's lists (dc_pvr.c) by their blending and alpha
test. A map's bitmaps are the PVR textures of its container (maps/<map>.dcm,
the offline map converter's: twiddled, VQ, mipmapped), loaded into video
memory when first drawn; other textures (the text's glyph cache) are
converted from their Xbox texels to the PVR's 16-bit formats, at 256 texels
a side at most (texture_get).

The viewport on the back buffer is the PVR's view (dc_pvr_view): split
screen's views are clipped to their rectangles there.

Not yet: render targets other than the back buffer (their draws are
dropped), lines and points, fog, stencil.
*/

#include "xgpu.h"
#include "dc_xgpu.h"
#include "dc_pvr.h"
#include "dc_highwater.h" /* build.py --highwater */
#include "dc_dcmap.h"
#include "dc_tag_tail.h" /* (phase TB: the map's arena) */
#include "dc_bench.h"
#include "dc_geometry.h"
#if defined(HALO_DC_HV) || defined(HALO_DC_HV_AB)
#include "dc_hv.h"
#endif
#include "halo_ui_pointer.h"

#include <arch/arch.h> /* (DBL_MEM: a 32 MB console) */

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

void d3d8_surface_initialize(D3DSurface *surface, D3DFORMAT format, unsigned long width, unsigned long height);
void halo_dc_stack_paint(const char *label); /* dc_stack.c */
int halo_interpolation_enabled(void);
/* (the map's converted bitmaps, below: called by the game's cache_files.c
and xbox_texture_cache.c port: hunks) */
int halo_dc_map_textures_open(const char *path, unsigned long tag_checksum);
void halo_dc_map_textures_close(void);
/* (the map's material types: dc_xbox_native.c) */
void dc_native_materials_open(void *payload, unsigned long size);
void dc_native_materials_close(void);
/* the native HUD (dc_native_hud.c; on unless build.py --no-native-hud): its art from the map's HUDA section (its to free) */
void dc_native_hud_open(void *payload, unsigned long size);
void dc_native_hud_close(void);
int dc_native_immediate_draw(int primitive_type, unsigned long count, const float (*vertices)[16][4]);
D3DBaseTexture *halo_dc_converted_bitmap_header(long tag_index, long bitmap_index);

#define SCREEN_WIDTH 640
#define SCREEN_HEIGHT 480

/* ---------- state the XDK header's inline functions read and write */

DWORD D3D__RenderState[D3DRS_MAX];
DWORD D3D__TextureState[D3DTSS_MAXSTAGES][D3DTSS_MAX];
WORD *D3D__IndexData;
BYTE D3D__StateBlockDirty[1024];

/* ---------- vertex programs: what the device keeps of them

The NV2A's vertex programs are not run (the project plan D1: the native paths,
dc_xbox_native.c, do each material type's vertex work; the interpreter is a
host tool, dreamcast/tools/host/nv2a_device.c). A program is kept for its
number (the native paths take a draw by it) and for the placeholder's
positions: the constant rows its first four instructions take v0 into
clip space by (dph to o0.x, .y, .z and .w), where they do. */

#define VERTEX_SHADER_SIGNATURE 0x76736864UL /* 'vshd' */
#define VERTEX_PROGRAM_SLOTS 136
#define ATTRIBUTE_COUNT XGPU_VERTEX_ATTRIBUTE_COUNT
#define CONSTANT_COUNT XGPU_VERTEX_CONSTANT_COUNT
#define CONSTANT_BIAS XGPU_VERTEX_CONSTANT_BIAS
/* (the instruction fields read: nv2a_vsh.c's) */
#define MAC_DPH 6
#define MUX_INPUT 2
#define MUX_CONSTANT 3
#define POSITION_ROWS_UNKNOWN (-2)

struct vertex_element
{
	unsigned char reg;
	unsigned char stream;
	unsigned char type;
	unsigned char bytes;
	unsigned short offset;
};

struct vertex_shader_object
{
	unsigned long signature;
	unsigned long id;
	/* the program's words (the game's vertex_shader_table, static) */
	const DWORD *words;
	unsigned long instruction_count;
	/* the first of the four constant rows that take v0 into clip space, -1
	for none (a skinned program's), POSITION_ROWS_UNKNOWN until found */
	int position_rows;
	struct vertex_element elements[ATTRIBUTE_COUNT];
	unsigned long element_count;
};

static unsigned long field(const DWORD *instruction, int word, int low_bit, int bit_count)
{
	return (instruction[word] >> low_bit) & ((1UL << bit_count) - 1);
}

/* the program's position rows (vertex_shader_object.position_rows) */
static int program_position_rows(struct vertex_shader_object *program)
{
	unsigned long index;
	int first = -1;

	if (program->position_rows != POSITION_ROWS_UNKNOWN)
		return program->position_rows;
	program->position_rows = -1;
	if (!program->words || program->instruction_count < 4)
		return -1;
	for (index = 0; index < 4; index++)
	{
		const DWORD *word = program->words + index * 4;
		unsigned long constant = field(word, 1, 13, 8);

		/* dph, its A operand v0 (an input, register 0), its B a constant
		row, written to o0 (an output register, address 0) */
		if (field(word, 1, 21, 4) != MAC_DPH || field(word, 2, 26, 2) != MUX_INPUT || field(word, 1, 9, 4) != 0 ||
			field(word, 2, 11, 2) != MUX_CONSTANT || !field(word, 3, 11, 1) || field(word, 3, 3, 8) != 0 ||
			(index == 0 ? constant + 3 >= CONSTANT_COUNT : constant != (unsigned long)first + index))
		{
			return -1;
		}
		if (index == 0)
			first = (int)constant;
	}
	program->position_rows = first;
	return first;
}

/* ---------- the device */

struct stream
{
	DWORD data;
	UINT stride;
};

static struct
{
	BOOL created;
	D3DPRESENT_PARAMETERS presentation;
	D3DSurface back_buffer;
	D3DSurface depth_buffer;
	D3DSurface *render_target;
	D3DSurface *depth_stencil;
	D3DVIEWPORT8 viewport;
	D3DMATRIX transforms[D3DTS_MAX];
	DWORD shader_constant_mode;
	float constants[CONSTANT_COUNT][4];

	struct vertex_shader_object *vertex_shader;
	struct vertex_shader_object *program_slots[VERTEX_PROGRAM_SLOTS];
	DWORD program_address;
	unsigned long next_vertex_shader_id;

	struct stream streams[16];
	UINT base_vertex_index;
	D3DBaseTexture *textures[D3DTSS_MAXSTAGES];
	D3DPalette *palettes[D3DTSS_MAXSTAGES];

	/* the attribute registers' values where no stream gives them, and the
	vertices of Begin and End */
	float attributes[ATTRIBUTE_COUNT][4];
	BOOL immediate_active;
	D3DPRIMITIVETYPE immediate_type;
	float (*immediate_vertices)[ATTRIBUTE_COUNT][4];
	unsigned long immediate_count, immediate_capacity;
	/* port: (a draw in pieces, immediate_piece: the vertices the piece
	shares with the last, and the draw's caller, said once) */
	unsigned long immediate_shared;
	void *immediate_caller;

	/* whether this frame has drawn yet (a clear before is the background) */
	BOOL frame_drawn;
	unsigned long frame;
} device;

static struct
{
	unsigned long draws, triangles, dropped_targets, dropped_lines, presents;
	unsigned long textures_converted, textures_failed, composites;
	/* microseconds: in draws (shading and sending), and between presents */
	unsigned long long draw_time, frame_time, last_present;
} stats;

static unsigned long long microseconds(void)
{
	struct timespec now;

	clock_gettime(CLOCK_MONOTONIC, &now);
	return (unsigned long long)now.tv_sec * 1000000ULL + (unsigned long long)now.tv_nsec / 1000ULL;
}

static D3DDevice *device_pointer(void)
{
	return (D3DDevice *)&device;
}

static float dword_to_float(DWORD value)
{
	union { DWORD d; float f; } u;

	u.d = value;
	return u.f;
}

static void color_to_vec4(D3DCOLOR color, float *out)
{
	out[0] = ((color >> 16) & 0xff) / 255.0f;
	out[1] = ((color >> 8) & 0xff) / 255.0f;
	out[2] = (color & 0xff) / 255.0f;
	out[3] = ((color >> 24) & 0xff) / 255.0f;
}

static float clamp01(float value)
{
	return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
}

static uint32_t vec4_to_argb(const float *color)
{
	return ((uint32_t)(clamp01(color[3]) * 255.0f + 0.5f) << 24) |
		((uint32_t)(clamp01(color[0]) * 255.0f + 0.5f) << 16) |
		((uint32_t)(clamp01(color[1]) * 255.0f + 0.5f) << 8) |
		(uint32_t)(clamp01(color[2]) * 255.0f + 0.5f);
}

/* ---------- the screen */

long halo_screen_width(void)
{
	return SCREEN_WIDTH;
}

float halo_screen_scale(void)
{
	return 1.0f;
}

long halo_screen_commit(void)
{
	return SCREEN_WIDTH;
}

long halo_shadow_map_scale(void)
{
	return 1;
}

void halo_screen_ui_offset(unsigned char centered)
{
	(void)centered;
}

void halo_screen_anti_alias(short x0, short y0, short x1, short y1)
{
	(void)x0;
	(void)y0;
	(void)x1;
	(void)y1;
}

/* no pointer on the Dreamcast: the menus are driven by the controller */
int halo_ui_pointer_update(int menus_active, struct halo_ui_pointer *pointer)
{
	(void)menus_active;
	(void)pointer;
	return 0;
}

int halo_scoreboard_pointer_update(int offered, struct halo_ui_pointer *pointer)
{
	(void)offered;
	(void)pointer;
	return 0;
}

/* (lit for each vertex, as the programs light) */
void halo_vertex_shader_lighting(unsigned long handle)
{
	(void)handle;
}

/* ---------- vertical blank emulation, as d3d8_gl.c has it */

#define VERTICAL_BLANK_NANOSECONDS (1000000000L / 60)

static pthread_mutex_t vertical_blank_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t vertical_blank_condition = PTHREAD_COND_INITIALIZER;
static D3DCALLBACK vertical_blank_callback;
static unsigned long vertical_blank_count;
static volatile unsigned int flip_count;
static unsigned long pending_flips;
static BOOL vertical_blank_thread_started = FALSE;

/* the Dreamcast's thread stacks are real memory: 16 KB, what the game asks
for its own threads (xbox_kernel.c). This one reached 360 bytes in
bloodgulch and at the menu (build.py --stacks); 64 KB took 48 KB of the heap
for nothing */
static pthread_attr_t *thread_attributes(void)
{
	static pthread_attr_t attributes;
	static BOOL made = FALSE;

	if (!made)
	{
		pthread_attr_init(&attributes);
		pthread_attr_setstacksize(&attributes, 16 * 1024);
		made = TRUE;
	}
	return &attributes;
}

static void *vertical_blank_thread(void *unused)
{
	struct timespec next;

	(void)unused;
	halo_dc_stack_paint("vertical blank");
	clock_gettime(CLOCK_MONOTONIC, &next);
	for (;;)
	{
		D3DCALLBACK callback;

		next.tv_nsec += VERTICAL_BLANK_NANOSECONDS;
		if (next.tv_nsec >= 1000000000L)
		{
			next.tv_nsec -= 1000000000L;
			next.tv_sec++;
		}
		clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);

		pthread_mutex_lock(&vertical_blank_lock);
		vertical_blank_count++;
		/* a presented frame becomes visible at the next vertical blank */
		if (pending_flips)
		{
			pending_flips--;
			flip_count++;
		}
		callback = vertical_blank_callback;
		pthread_cond_broadcast(&vertical_blank_condition);
		pthread_mutex_unlock(&vertical_blank_lock);
		if (callback)
			callback(0);
	}
	return NULL;
}

static void vertical_blank_start(void)
{
	pthread_mutex_lock(&vertical_blank_lock);
	if (!vertical_blank_thread_started)
	{
		pthread_t thread;

		if (pthread_create(&thread, thread_attributes(), vertical_blank_thread, NULL) == 0)
		{
			pthread_detach(thread);
			vertical_blank_thread_started = TRUE;
		}
		else
		{
			platform_log("cannot start the vertical blank thread");
		}
	}
	pthread_mutex_unlock(&vertical_blank_lock);
}

/* replaces main/d3d_intimacy.cpp, which reads the counter out of the Xbox
Direct3D runtime's private device structure */
volatile unsigned int *d3d_find_flipcount(void)
{
	return &flip_count;
}

void WINAPI D3DDevice_SetVerticalBlankCallback(D3DCALLBACK callback)
{
	pthread_mutex_lock(&vertical_blank_lock);
	vertical_blank_callback = callback;
	pthread_mutex_unlock(&vertical_blank_lock);
	vertical_blank_start();
}

void WINAPI D3DDevice_BlockUntilVerticalBlank(void)
{
	unsigned long count;

	vertical_blank_start();
	pthread_mutex_lock(&vertical_blank_lock);
	count = vertical_blank_count;
	while (vertical_blank_count == count)
		pthread_cond_wait(&vertical_blank_condition, &vertical_blank_lock);
	pthread_mutex_unlock(&vertical_blank_lock);
}

/* ---------- the device's creation and constants */

Direct3D *WINAPI Direct3DCreate8(UINT sdk_version)
{
	(void)sdk_version;
	return (Direct3D *)1;
}

void WINAPI Direct3D_SetPushBufferSize(DWORD push_buffer_size, DWORD segment_count)
{
	(void)push_buffer_size;
	(void)segment_count;
}

#ifdef HALO_DC_DECAL_Z_BIAS
/* port: (phase MF4, build.py --decal-z-bias, the project plan D193) the Xbox's D3DRS_ZBIAS on the PVR, which has no depth bias:
while the state is set (a decal-flagged transparent shader's draw, a bullet hole, a light's pass: the game's own
SetRenderState calls), the clip-space rows (c[-96..-93], the world-to-screen matrix every path reads by
dc_xbox_pvr_constants) are the game's times s = 1 / (1 + ZBIAS * 2^-15). x/w and y/w are as before; 1/w, the PVR's
depth, is (1 + ZBIAS * 2^-15) times, a hair nearer (the game's 8: 2^-12), so a decal coplanar with the surface it
lies on wins the depth test as on the Xbox, where two transform paths (the menu ring's shadow: the transparent
path's world-space vertices, its band's node matrix) round 1/w apart. The game's rows are kept and put back
exactly when the state goes back to 0 */
static struct
{
	DWORD value;
	float scale;
	float saved[4][4];
} decal_bias;

static void decal_bias_rows(unsigned long first, unsigned long end)
{
	unsigned long row;
	int column;

	for (row = first; row < end; row++)
	{
		memcpy(decal_bias.saved[row], device.constants[row], sizeof(decal_bias.saved[row]));
		for (column = 0; column < 4; column++)
			device.constants[row][column] *= decal_bias.scale;
	}
}

/* the rows as the game's D3DRS_ZBIAS wants them now */
static void decal_bias_sync(void)
{
	DWORD want = D3D__RenderState[D3DRS_ZBIAS];

#ifdef HALO_DC_PROBE_N121_AB
	/* (PROBE, phase N121: the bias not applied in the windows that name it) */
	if (DC_AB3(DC_AB3_N121_ZBIAS_OFF))
		want = 0;
#endif
	if (want == decal_bias.value)
		return;
	if (decal_bias.value)
		memcpy(device.constants[0], decal_bias.saved, sizeof(decal_bias.saved));
	decal_bias.value = want;
	if (want)
	{
		static int told;

		decal_bias.scale = 1.0f / (1.0f + (float)want * (1.0f / 32768.0f));
		decal_bias_rows(0, 4);
		if (!told)
		{
			printf("halo: PVR: decal z bias %lu applied (1/w x %.6f)\n", (unsigned long)want, 1.0 / decal_bias.scale);
			told = 1;
		}
	}
}
#endif

static void constants_store(unsigned long first, const void *data, unsigned long count)
{
	memcpy(device.constants[first], data, count * sizeof(device.constants[0]));
#ifdef HALO_DC_DECAL_Z_BIAS
	/* (the game's new rows while the bias is on: kept, and scaled) */
	if (decal_bias.value && first < 4)
		decal_bias_rows(first, first + count < 4 ? first + count : 4);
#endif
}

/* the viewport set on the back buffer is the PVR's view (dc_pvr.c: split
screen's views, a scene each). Not the whole target a SetRenderTarget
makes the viewport: the game sets its own next (rasterizer_set_target),
and the whole screen in between ended each view's scene as the frame's
last, shown: the console's flashing views */
static void viewport_view(void)
{
	if (device.render_target == &device.back_buffer)
		dc_pvr_view((int)device.viewport.X, (int)device.viewport.Y, (int)(device.viewport.X + device.viewport.Width),
			(int)(device.viewport.Y + device.viewport.Height));
}

static void viewport_update_constants(void)
{
	/* Direct3D's reserved constants c[-38] and c[-37] map clip space to the
	screen; zscale is the depth buffer's range (24 bits) */
	float zscale = 16777215.0f;
	float scale[4], offset[4];

	scale[0] = device.viewport.Width * 0.5f;
	scale[1] = -(float)device.viewport.Height * 0.5f;
	scale[2] = zscale * (device.viewport.MaxZ - device.viewport.MinZ);
	scale[3] = 0.0f;
	offset[0] = device.viewport.X + device.viewport.Width * 0.5f;
	offset[1] = device.viewport.Y + device.viewport.Height * 0.5f;
	offset[2] = zscale * device.viewport.MinZ;
	offset[3] = 0.0f;
#ifdef HALO_DC_MENU_SUPERSAMPLE
	/* port: phase MF: the menu's TA is 1280 pixels wide (dc_pvr.c, supersample) */
	scale[0] *= (float)dc_pvr_x_scale;
	offset[0] *= (float)dc_pvr_x_scale;
#endif
	if (!(device.shader_constant_mode & D3DSCM_NORESERVEDCONSTANTS))
	{
		constants_store(CONSTANT_BIAS - 38, scale, 1);
		constants_store(CONSTANT_BIAS - 37, offset, 1);
	}
}

#ifdef HALO_DC_MENU_SUPERSAMPLE
/* port: phase MF: the screen's constants again, for the TA's width just switched (dc_pvr.c, supersample_switch) */
void halo_dc_viewport_refresh(void)
{
	viewport_update_constants();
}
#endif

HRESULT WINAPI Direct3D_CreateDevice(UINT adapter, D3DDEVTYPE device_type, void *unused, DWORD behavior_flags,
	D3DPRESENT_PARAMETERS *presentation_parameters, D3DDevice **returned_device)
{
	int index;

	(void)adapter;
	(void)device_type;
	(void)unused;
	(void)behavior_flags;
	if (!device.created)
	{
		memset(&device, 0, sizeof(device));
		if (presentation_parameters)
			device.presentation = *presentation_parameters;
		d3d8_surface_initialize(&device.back_buffer, D3DFMT_LIN_A8R8G8B8, SCREEN_WIDTH, SCREEN_HEIGHT);
		d3d8_surface_initialize(&device.depth_buffer, D3DFMT_LIN_D24S8, SCREEN_WIDTH, SCREEN_HEIGHT);
		device.render_target = &device.back_buffer;
		device.depth_stencil = &device.depth_buffer;
		for (index = 0; index < D3DTS_MAX; index++)
		{
			device.transforms[index]._11 = 1.0f;
			device.transforms[index]._22 = 1.0f;
			device.transforms[index]._33 = 1.0f;
			device.transforms[index]._44 = 1.0f;
		}
		device.viewport.Width = SCREEN_WIDTH;
		device.viewport.Height = SCREEN_HEIGHT;
		device.viewport.MaxZ = 1.0f;
		device.next_vertex_shader_id = 1;
		for (index = 0; index < ATTRIBUTE_COUNT; index++)
			device.attributes[index][3] = 1.0f;
		D3D__RenderState[D3DRS_ZENABLE] = TRUE;
		D3D__RenderState[D3DRS_ZWRITEENABLE] = TRUE;
		D3D__RenderState[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
		D3D__RenderState[D3DRS_COLORWRITEENABLE] = D3DCOLORWRITEENABLE_ALL;
		D3D__RenderState[D3DRS_SRCBLEND] = D3DBLEND_ONE;
		D3D__RenderState[D3DRS_DESTBLEND] = D3DBLEND_ZERO;
		D3D__RenderState[D3DRS_BLENDOP] = D3DBLENDOP_ADD;
		D3D__RenderState[D3DRS_CULLMODE] = D3DCULL_CCW;
		D3D__RenderState[D3DRS_FRONTFACE] = D3DFRONT_CW;
		D3D__RenderState[D3DRS_FILLMODE] = D3DFILL_SOLID;
		D3D__RenderState[D3DRS_ALPHAFUNC] = D3DCMP_ALWAYS;
		D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_ALWAYS;
		D3D__RenderState[D3DRS_STENCILMASK] = 0xff;
		D3D__RenderState[D3DRS_STENCILWRITEMASK] = 0xff;
		for (index = 0; index < D3DTSS_MAXSTAGES; index++)
		{
			D3D__TextureState[index][D3DTSS_ADDRESSU] = D3DTADDRESS_WRAP;
			D3D__TextureState[index][D3DTSS_ADDRESSV] = D3DTADDRESS_WRAP;
			D3D__TextureState[index][D3DTSS_ADDRESSW] = D3DTADDRESS_WRAP;
			D3D__TextureState[index][D3DTSS_MAGFILTER] = D3DTEXF_POINT;
			D3D__TextureState[index][D3DTSS_MINFILTER] = D3DTEXF_POINT;
			D3D__TextureState[index][D3DTSS_MAXANISOTROPY] = 1;
		}
		viewport_update_constants();
		dc_pvr_initialize();
		platform_log("Direct3D: the PowerVR at %dx%d", SCREEN_WIDTH, SCREEN_HEIGHT);
		device.created = TRUE;
	}
	*returned_device = device_pointer();
	return S_OK;
}

ULONG WINAPI D3DDevice_Release(void)
{
	return 1;
}

void WINAPI D3DDevice_GetDeviceCaps(D3DCAPS8 *caps)
{
	memset(caps, 0, sizeof(*caps));
	caps->DeviceType = D3DDEVTYPE_HAL;
	caps->MaxTextureWidth = 4096;
	caps->MaxTextureHeight = 4096;
	caps->MaxVolumeExtent = 512;
	caps->MaxTextureRepeat = 8192;
	caps->MaxTextureAspectRatio = 4096;
	caps->MaxAnisotropy = 4;
	caps->MaxTextureBlendStages = 4;
	caps->MaxSimultaneousTextures = 4;
	caps->MaxActiveLights = 8;
	caps->MaxVertexBlendMatrices = 4;
	caps->MaxPointSize = 64.0f;
	caps->MaxPrimitiveCount = 0xfffff;
	caps->MaxVertexIndex = 0xffff;
	caps->MaxStreams = 16;
	caps->MaxStreamStride = 255;
	caps->VertexShaderVersion = D3DVS_VERSION(1, 1);
	caps->MaxVertexShaderConst = 192;
	caps->PixelShaderVersion = D3DPS_VERSION(1, 1);
	caps->MaxPixelShaderValue = 1.0f;
}

void WINAPI D3DDevice_GetBackBuffer(INT back_buffer, D3DBACKBUFFER_TYPE type, D3DSurface **result)
{
	(void)back_buffer;
	(void)type;
	/* like Direct3D, the caller gets a reference it must release */
	device.back_buffer.Common++;
	*result = &device.back_buffer;
}

HRESULT WINAPI D3DDevice_GetDepthStencilSurface(D3DSurface **result)
{
	*result = device.depth_stencil;
	if (!*result)
		return D3DERR_NOTFOUND;
	(*result)->Common++;
	return S_OK;
}

static BOOL trace_frame(void);
void halo_dc_perf_overlay_draw(void); /* dc_perf_overlay.c */

void WINAPI D3DDevice_SetRenderTarget(D3DSurface *render_target, D3DSurface *depth_stencil)
{
	if (trace_frame())
	{
		struct xgpu_texture_description traced;

		if (render_target && render_target != &device.back_buffer)
			xgpu_texture_describe(render_target->Format, render_target->Size, &traced);
		platform_log("render target %s%s, from %p", !render_target ? "unchanged" :
			render_target == &device.back_buffer ? "back buffer" : "a texture",
			render_target && render_target != &device.back_buffer ? (traced.width >= 512 ? " (large)" : " (small)") : "",
			__builtin_return_address(0));
	}
	if (render_target)
		device.render_target = render_target;
	device.depth_stencil = depth_stencil;
	/* like Direct3D, the viewport becomes the whole new target */
	if (device.render_target)
	{
		struct xgpu_texture_description description;

		xgpu_texture_describe(device.render_target->Format, device.render_target->Size, &description);
		device.viewport.X = 0;
		device.viewport.Y = 0;
		device.viewport.Width = description.width;
		device.viewport.Height = description.height;
		device.viewport.MinZ = 0.0f;
		device.viewport.MaxZ = 1.0f;
	}
	viewport_update_constants();
}

void WINAPI D3DDevice_SetViewport(CONST D3DVIEWPORT8 *viewport)
{
	device.viewport = *viewport;
	viewport_update_constants();
	viewport_view();
}

void WINAPI D3DDevice_SetTransform(D3DTRANSFORMSTATETYPE state, CONST D3DMATRIX *matrix)
{
	if ((unsigned long)state < D3DTS_MAX)
		device.transforms[state] = *matrix;
}

void WINAPI D3DDevice_GetTransform(D3DTRANSFORMSTATETYPE state, D3DMATRIX *matrix)
{
	if ((unsigned long)state < D3DTS_MAX)
		*matrix = device.transforms[state];
}

void WINAPI D3DDevice_SetFlickerFilter(DWORD filter) { (void)filter; }
void WINAPI D3DDevice_SetSoftDisplayFilter(BOOL enable) { (void)enable; }

void WINAPI D3DDevice_SetShaderConstantMode(D3DSHADERCONSTANTMODE mode)
{
	device.shader_constant_mode = mode;
	viewport_update_constants();
}

/* ---------- synchronisation: the PVR draws a frame once it is presented */

BOOL WINAPI D3DDevice_IsBusy(void)
{
	return FALSE;
}

void WINAPI D3DDevice_KickPushBuffer(void)
{
}

void WINAPI D3DDevice_InsertCallback(D3DCALLBACKTYPE type, D3DCALLBACK callback, DWORD context)
{
	(void)type;
	if (callback)
		callback(context);
}

/* ---------- visibility tests: everything is seen (the lens flares at full
brightness) */

#define VISIBILITY_ALL_SAMPLES 1000000

void WINAPI D3DDevice_BeginVisibilityTest(void)
{
}

HRESULT WINAPI D3DDevice_EndVisibilityTest(DWORD index)
{
	(void)index;
	return S_OK;
}

HRESULT WINAPI D3DDevice_GetVisibilityTestResult(DWORD index, UINT *result, ULONGLONG *time_stamp)
{
	(void)index;
	if (result)
		*result = VISIBILITY_ALL_SAMPLES;
	if (time_stamp)
		*time_stamp = 0;
	return S_OK;
}

/* ---------- render and texture stage state */

void D3DFASTCALL D3DDevice_SetRenderState_Simple(DWORD method, DWORD value)
{
	/* callers also store the value in D3D__RenderState themselves */
	(void)method;
	(void)value;
}

void D3DFASTCALL D3DDevice_SetRenderState_Deferred(D3DRENDERSTATETYPE state, DWORD value)
{
	if ((unsigned long)state < D3DRS_MAX)
		D3D__RenderState[state] = value;
}

void WINAPI D3DDevice_SetRenderState_ZBias(DWORD value)
{
	D3D__RenderState[D3DRS_ZBIAS] = value;
}

void WINAPI D3DDevice_SetRenderStateNotInline(D3DRENDERSTATETYPE state, DWORD value)
{
	if ((unsigned long)state < D3DRS_MAX)
		D3D__RenderState[state] = value;
}

#define COMPLEX_RENDER_STATE(name, state) \
	void WINAPI D3DDevice_SetRenderState_##name(DWORD value) { D3D__RenderState[state] = value; }

COMPLEX_RENDER_STATE(PSTextureModes, D3DRS_PSTEXTUREMODES)
COMPLEX_RENDER_STATE(VertexBlend, D3DRS_VERTEXBLEND)
COMPLEX_RENDER_STATE(FogColor, D3DRS_FOGCOLOR)
COMPLEX_RENDER_STATE(FillMode, D3DRS_FILLMODE)
COMPLEX_RENDER_STATE(BackFillMode, D3DRS_BACKFILLMODE)
COMPLEX_RENDER_STATE(TwoSidedLighting, D3DRS_TWOSIDEDLIGHTING)
COMPLEX_RENDER_STATE(NormalizeNormals, D3DRS_NORMALIZENORMALS)
COMPLEX_RENDER_STATE(ZEnable, D3DRS_ZENABLE)
COMPLEX_RENDER_STATE(StencilEnable, D3DRS_STENCILENABLE)
COMPLEX_RENDER_STATE(StencilFail, D3DRS_STENCILFAIL)
COMPLEX_RENDER_STATE(FrontFace, D3DRS_FRONTFACE)
COMPLEX_RENDER_STATE(CullMode, D3DRS_CULLMODE)
COMPLEX_RENDER_STATE(TextureFactor, D3DRS_TEXTUREFACTOR)
COMPLEX_RENDER_STATE(LogicOp, D3DRS_LOGICOP)
COMPLEX_RENDER_STATE(EdgeAntiAlias, D3DRS_EDGEANTIALIAS)
COMPLEX_RENDER_STATE(MultiSampleAntiAlias, D3DRS_MULTISAMPLEANTIALIAS)
COMPLEX_RENDER_STATE(MultiSampleMask, D3DRS_MULTISAMPLEMASK)
COMPLEX_RENDER_STATE(MultiSampleType, D3DRS_MULTISAMPLETYPE)
COMPLEX_RENDER_STATE(ShadowFunc, D3DRS_SHADOWFUNC)
COMPLEX_RENDER_STATE(LineWidth, D3DRS_LINEWIDTH)
COMPLEX_RENDER_STATE(Dxt1NoiseEnable, D3DRS_DXT1NOISEENABLE)
COMPLEX_RENDER_STATE(YuvEnable, D3DRS_YUVENABLE)
COMPLEX_RENDER_STATE(OcclusionCullEnable, D3DRS_OCCLUSIONCULLENABLE)
COMPLEX_RENDER_STATE(StencilCullEnable, D3DRS_STENCILCULLENABLE)
COMPLEX_RENDER_STATE(RopZCmpAlwaysRead, D3DRS_ROPZCMPALWAYSREAD)
COMPLEX_RENDER_STATE(RopZRead, D3DRS_ROPZREAD)
COMPLEX_RENDER_STATE(DoNotCullUncompressed, D3DRS_DONOTCULLUNCOMPRESSED)

void D3DFASTCALL D3DDevice_SetTextureState_Deferred(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value)
{
	if (stage < D3DTSS_MAXSTAGES && (unsigned long)type < D3DTSS_MAX)
		D3D__TextureState[stage][type] = value;
}

void WINAPI D3DDevice_SetTextureState_TexCoordIndex(DWORD stage, DWORD value)
{
	if (stage < D3DTSS_MAXSTAGES)
		D3D__TextureState[stage][D3DTSS_TEXCOORDINDEX] = value;
}

void WINAPI D3DDevice_SetTextureState_BorderColor(DWORD stage, DWORD value)
{
	if (stage < D3DTSS_MAXSTAGES)
		D3D__TextureState[stage][D3DTSS_BORDERCOLOR] = value;
}

void WINAPI D3DDevice_SetTextureState_ColorKeyColor(DWORD stage, DWORD value)
{
	if (stage < D3DTSS_MAXSTAGES)
		D3D__TextureState[stage][D3DTSS_COLORKEYCOLOR] = value;
}

void WINAPI D3DDevice_SetTextureState_BumpEnv(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value)
{
	if (stage < D3DTSS_MAXSTAGES && (unsigned long)type < D3DTSS_MAX)
		D3D__TextureState[stage][type] = value;
}

void WINAPI D3DDevice_SetTexture(DWORD stage, D3DBaseTexture *texture)
{
	if (stage < D3DTSS_MAXSTAGES)
		device.textures[stage] = texture;
}

void WINAPI D3DDevice_SetPalette(DWORD stage, D3DPalette *palette)
{
	if (stage < D3DTSS_MAXSTAGES)
		device.palettes[stage] = palette;
}

void WINAPI D3DDevice_SetPixelShaderProgram(D3DPIXELSHADERDEF *definition)
{
	/* the definition's members are the pixel shader render states */
	if (!definition)
		return;
	memcpy(&D3D__RenderState[D3DRS_PSALPHAINPUTS0], definition->PSAlphaInputs, sizeof(definition->PSAlphaInputs));
	D3D__RenderState[D3DRS_PSFINALCOMBINERINPUTSABCD] = definition->PSFinalCombinerInputsABCD;
	D3D__RenderState[D3DRS_PSFINALCOMBINERINPUTSEFG] = definition->PSFinalCombinerInputsEFG;
	memcpy(&D3D__RenderState[D3DRS_PSCONSTANT0_0], definition->PSConstant0, sizeof(definition->PSConstant0));
	memcpy(&D3D__RenderState[D3DRS_PSCONSTANT1_0], definition->PSConstant1, sizeof(definition->PSConstant1));
	memcpy(&D3D__RenderState[D3DRS_PSALPHAOUTPUTS0], definition->PSAlphaOutputs, sizeof(definition->PSAlphaOutputs));
	memcpy(&D3D__RenderState[D3DRS_PSRGBINPUTS0], definition->PSRGBInputs, sizeof(definition->PSRGBInputs));
	D3D__RenderState[D3DRS_PSCOMPAREMODE] = definition->PSCompareMode;
	D3D__RenderState[D3DRS_PSFINALCOMBINERCONSTANT0] = definition->PSFinalCombinerConstant0;
	D3D__RenderState[D3DRS_PSFINALCOMBINERCONSTANT1] = definition->PSFinalCombinerConstant1;
	memcpy(&D3D__RenderState[D3DRS_PSRGBOUTPUTS0], definition->PSRGBOutputs, sizeof(definition->PSRGBOutputs));
	D3D__RenderState[D3DRS_PSCOMBINERCOUNT] = definition->PSCombinerCount;
	D3D__RenderState[D3DRS_PSTEXTUREMODES] = definition->PSTextureModes;
	D3D__RenderState[D3DRS_PSDOTMAPPING] = definition->PSDotMapping;
	D3D__RenderState[D3DRS_PSINPUTTEXTURE] = definition->PSInputTexture;
}

/* ---------- vertex shaders */

static unsigned long vertex_type_bytes(unsigned long type)
{
	switch (type)
	{
	case D3DVSDT_FLOAT1: return 4;
	case D3DVSDT_FLOAT2: return 8;
	case D3DVSDT_FLOAT3: return 12;
	case D3DVSDT_FLOAT4: return 16;
	case D3DVSDT_D3DCOLOR: return 4;
	case D3DVSDT_SHORT1: return 2;
	case D3DVSDT_SHORT2: return 4;
	case D3DVSDT_SHORT3: return 6;
	case D3DVSDT_SHORT4: return 8;
	case D3DVSDT_NORMSHORT1: return 2;
	case D3DVSDT_NORMSHORT2: return 4;
	case D3DVSDT_NORMSHORT3: return 6;
	case D3DVSDT_NORMSHORT4: return 8;
	case D3DVSDT_NORMPACKED3: return 4;
	case D3DVSDT_PBYTE1: return 1;
	case D3DVSDT_PBYTE2: return 2;
	case D3DVSDT_PBYTE3: return 3;
	case D3DVSDT_PBYTE4: return 4;
	case D3DVSDT_FLOAT2H: return 12;
	default: return 0;
	}
}

static void parse_declaration(struct vertex_shader_object *object, const DWORD *declaration)
{
	unsigned long stream = 0;
	unsigned long offsets[16] = { 0 };

	for (; declaration && *declaration != D3DVSD_END(); declaration++)
	{
		DWORD token = *declaration;
		unsigned long token_type = (token & D3DVSD_TOKENTYPEMASK) >> D3DVSD_TOKENTYPESHIFT;

		switch (token_type)
		{
		case D3DVSD_TOKEN_STREAM:
			stream = token & D3DVSD_STREAMNUMBERMASK;
			break;
		case D3DVSD_TOKEN_STREAMDATA:
			if (token & D3DVSD_DATALOADTYPEMASK)
			{
				/* skip: the count is in dwords, or in bytes with bit 27 */
				unsigned long count = (token & D3DVSD_SKIPCOUNTMASK) >> D3DVSD_SKIPCOUNTSHIFT;

				offsets[stream] += (token & 0x08000000) ? count : count * 4;
			}
			else if (object->element_count < ATTRIBUTE_COUNT)
			{
				struct vertex_element *element = &object->elements[object->element_count++];

				element->reg = (unsigned char)(token & D3DVSD_VERTEXREGMASK);
				element->stream = (unsigned char)stream;
				element->type = (unsigned char)((token & D3DVSD_DATATYPEMASK) >> D3DVSD_DATATYPESHIFT);
				element->bytes = (unsigned char)vertex_type_bytes(element->type);
				element->offset = (unsigned short)offsets[stream];
				offsets[stream] += element->bytes;
			}
			break;
		case D3DVSD_TOKEN_CONSTMEM:
			declaration += ((token & D3DVSD_CONSTCOUNTMASK) >> D3DVSD_CONSTCOUNTSHIFT) * 4;
			break;
		case D3DVSD_TOKEN_EXT:
			declaration += (token & D3DVSD_EXTCOUNTMASK) >> D3DVSD_EXTCOUNTSHIFT;
			break;
		default:
			break;
		}
	}
}

HRESULT WINAPI D3DDevice_CreateVertexShader(CONST DWORD *declaration, CONST DWORD *function, DWORD *handle, DWORD usage)
{
	struct vertex_shader_object *object = calloc(1, sizeof(*object));

	(void)usage;
	if (!object)
		return E_OUTOFMEMORY;
	object->signature = VERTEX_SHADER_SIGNATURE;
	object->id = device.next_vertex_shader_id++;
	/* header: program type in the low word, instruction count in the high */
	if (function)
	{
		object->words = function + 1;
		object->instruction_count = function[0] >> 16;
	}
	object->position_rows = POSITION_ROWS_UNKNOWN;
	parse_declaration(object, declaration);
	/* odd values are FVF codes; programmable shader handles are even */
	*handle = (DWORD)object;
	return S_OK;
}

static struct vertex_shader_object *vertex_shader_from_handle(DWORD handle)
{
	struct vertex_shader_object *object = (struct vertex_shader_object *)handle;

	if (!handle || (handle & 1) || object->signature != VERTEX_SHADER_SIGNATURE)
		return NULL;
	return object;
}

void WINAPI D3DDevice_DeleteVertexShader(DWORD handle)
{
	(void)handle;
}

void WINAPI D3DDevice_SetVertexShader(DWORD handle)
{
	struct vertex_shader_object *object = vertex_shader_from_handle(handle);

	if (object)
	{
		device.vertex_shader = object;
		device.program_address = 0;
		device.program_slots[0] = object;
	}
}

void WINAPI D3DDevice_LoadVertexShader(DWORD handle, DWORD address)
{
	if (address < VERTEX_PROGRAM_SLOTS)
		device.program_slots[address] = vertex_shader_from_handle(handle);
}

void WINAPI D3DDevice_SelectVertexShader(DWORD handle, DWORD address)
{
	struct vertex_shader_object *object = vertex_shader_from_handle(handle);

	if (object)
		device.vertex_shader = object;
	if (address < VERTEX_PROGRAM_SLOTS)
		device.program_address = address;
}

void WINAPI D3DDevice_GetVertexShaderSize(DWORD handle, UINT *size)
{
	struct vertex_shader_object *object = vertex_shader_from_handle(handle);

	*size = object ? object->instruction_count : 0;
}

void WINAPI D3DDevice_SetVertexShaderConstant(INT reg, CONST void *constant_data, DWORD constant_count)
{
	long first = reg + CONSTANT_BIAS;

	if (first < 0 || first >= CONSTANT_COUNT)
		return;
	if (first + (long)constant_count > CONSTANT_COUNT)
		constant_count = CONSTANT_COUNT - first;
	constants_store((unsigned long)first, constant_data, constant_count);
}

/* the program that runs: the one loaded at the selected address, else the
current shader's own */
static struct vertex_shader_object *current_program(void)
{
	struct vertex_shader_object *program = device.program_slots[device.program_address];

	return program ? program : device.vertex_shader;
}

/* ---------- vertex attributes */

static float read_float(const unsigned char *source)
{
	float value;

	memcpy(&value, source, sizeof(value));
	return value;
}

static float read_short(const unsigned char *source)
{
	return (float)(short)(source[0] | (source[1] << 8));
}

/* an element of a vertex as the attribute register sees it */
static void element_read(const struct vertex_element *element, const unsigned char *source, float *out)
{
	unsigned long index;

	out[0] = out[1] = out[2] = 0.0f;
	out[3] = 1.0f;
	switch (element->type)
	{
	case D3DVSDT_FLOAT1: case D3DVSDT_FLOAT2: case D3DVSDT_FLOAT3: case D3DVSDT_FLOAT4: case D3DVSDT_FLOAT2H:
		for (index = 0; index < element->bytes / 4u; index++)
			out[index] = read_float(source + index * 4);
		break;
	case D3DVSDT_D3DCOLOR:
		out[0] = source[2] / 255.0f;
		out[1] = source[1] / 255.0f;
		out[2] = source[0] / 255.0f;
		out[3] = source[3] / 255.0f;
		break;
	case D3DVSDT_SHORT1: case D3DVSDT_SHORT2: case D3DVSDT_SHORT3: case D3DVSDT_SHORT4:
		for (index = 0; index < element->bytes / 2u; index++)
			out[index] = read_short(source + index * 2);
		break;
	case D3DVSDT_NORMSHORT1: case D3DVSDT_NORMSHORT2: case D3DVSDT_NORMSHORT3: case D3DVSDT_NORMSHORT4:
		for (index = 0; index < element->bytes / 2u; index++)
			out[index] = read_short(source + index * 2) / 32767.0f;
		break;
	case D3DVSDT_NORMPACKED3:
	{
		uint32_t packed = (uint32_t)source[0] | ((uint32_t)source[1] << 8) | ((uint32_t)source[2] << 16) |
			((uint32_t)source[3] << 24);

		out[0] = (float)((int32_t)(packed << 21) >> 21) / 1023.0f;
		out[1] = (float)((int32_t)(packed << 10) >> 21) / 1023.0f;
		out[2] = (float)((int32_t)packed >> 22) / 511.0f;
		break;
	}
	case D3DVSDT_PBYTE1: case D3DVSDT_PBYTE2: case D3DVSDT_PBYTE3: case D3DVSDT_PBYTE4:
		for (index = 0; index < element->bytes; index++)
			out[index] = source[index] / 255.0f;
		break;
	default:
		break;
	}
}

/* the attribute registers of vertex `vertex` of the streams */
static void vertex_inputs(const struct vertex_shader_object *declaration, unsigned long vertex, float (*inputs)[4])
{
	unsigned long index;

	memcpy(inputs, device.attributes, sizeof(device.attributes));
	for (index = 0; index < declaration->element_count; index++)
	{
		const struct vertex_element *element = &declaration->elements[index];
		const struct stream *stream = &device.streams[element->stream];

		if (!stream->data || element->type == D3DVSDT_NONE || element->reg >= ATTRIBUTE_COUNT)
			continue;
		element_read(element, (const unsigned char *)PLATFORM_PHYSICAL_TO_VIRTUAL(stream->data) +
			vertex * stream->stride + element->offset, inputs[element->reg]);
	}
}

/* ---------- textures in the PVR's memory

A map's bitmaps come from its container (maps/<map>.dcm, the offline map
converter's: dc_dcmap.h), already in the PVR's formats: the game's texture
cache gives such a bitmap a header of the converted bitmaps' own
(halo_dc_converted_bitmap_header) and reads none of its Xbox texels, and
the texture is loaded from the disc when it is first drawn.

Any other texture (the glyph cache the CPU draws text into, a bitmap the
container lacks) is converted from its Xbox texels. It is known by its
header (data, format, size) and its palette, and a checksum of some of its
texels: the game's texture cache gives other bitmaps the same memory.

Textures not drawn for a while are freed when their budget or video memory
runs short. */

/* (the most entries any scene used: 272, the Blood Gulch route; 238 at a spawn: build.py
--highwater, 36 scenes, 2026-10-30. 384: 1.4x it, 55,296 -> 41,472 bytes. A full table frees the
entry least recently used, as a texture's budget does) */
/* (448 since 2026-11-09, from 384: Wizard at 4 views needs 416, so at 384 it gave 114 entries up and loaded 82 textures
again, about 1.1 s of its first window; Putput needs 371 and Blood Gulch 4 views 357. 108 bytes an entry) */
#define TEXTURE_ENTRY_COUNT 448
#define TEXTURE_MAXIMUM_SIZE 256
#define TEXTURE_MINIMUM_SIZE 8
/* the video memory textures leave free (converted and loaded), least
recently drawn freed first to keep it. Textures may take the rest: a
composite frees textures for its own room (texture_memory_make). A cap of
4 MB kept 750 KB for composites, which a multiplayer game draws none of,
and refused split screen's textures with it free: 2 players' views on
Blood Gulch draw more than 4 MB a frame (bloodgulch's spawn, one view:
about 3.4 MB) */
#define TEXTURE_MARGIN (64 * 1024)
/* a texture that found no room is tried again after this many frames (one
drawn once video memory is short would otherwise never be) */
#define TEXTURE_RETRY_FRAMES 30

/* phase N82 (build.py --mip-drop-3-4, below: "the largest mip level left out at 3 and 4 views") */
#if defined(HALO_DC_MIP_DROP) || defined(HALO_DC_MIP_DROP_AB) || defined(HALO_DC_FP_MIP_BIAS)
#define MIP_DROP_BUILT 1
#endif

struct texture_entry
{
	DWORD data, format, size, palette;
	unsigned long checksum;
	unsigned long last_used;
	BOOL failed;
	unsigned long failed_frame;
	struct dc_pvr_texture pvr;
	unsigned long bytes;
	/* a converted bitmap's record (the entry is keyed by its data's
	offset, which bitmaps of the same texels share) and its texture, or
	NULL for one converted from Xbox texels */
	const struct dc_dcmap_bitmap *record;
	struct dc_dcmap_texture converted;
	/* its texels' mean (a cube map's for the structure's reflection) */
	float average[4];
	/* a linear texture's size: its coordinates are texels */
	float coordinate_scale[2];
	/* an Xbox texture's: the frame its texels were last checksummed (once a
	frame, not a draw: texture_get) */
	unsigned long checked_frame;
#ifdef MIP_DROP_BUILT
	/* a converted bitmap's: loaded without its largest mip level */
	unsigned char dropped;
#endif
#ifdef HALO_DC_GLYPH_CACHE_CHECK
	unsigned long real_checksum;
	BOOL real_checksum_valid;
#endif
};

#define TEXTURE_GRID_SIZE 8

static struct texture_entry texture_entries[TEXTURE_ENTRY_COUNT];
static unsigned long texture_entry_count;

/* The lookups, constant time (each was a scan of every entry, on every
draw's every stage): a converted bitmap's entry by its record's index
(converted_memo, for the map whose records it was made for), an Xbox
texture's by a hash of its data's address (xbox_memo). Each is a hint,
checked against the entry before it is used. */
#define NO_ENTRY 0xffff
#define XBOX_MEMO_SLOTS 64
static uint16_t *converted_memo;
static const void *converted_memo_records;
static unsigned long converted_memo_count;
static uint16_t xbox_memo[XBOX_MEMO_SLOTS];
static int xbox_memo_ready;
static unsigned long texture_bytes;

/* the map's container, and a header for each of its bitmaps that the game
has drawn (by record) */
static struct
{
	BOOL open;
	struct dc_dcmap map;
	D3DBaseTexture *headers;
	unsigned long loads, load_bytes;
} converted;

#ifdef MIP_DROP_BUILT
/* ---------- the largest mip level left out at 3 and 4 views (phase N82, build.py --mip-drop-3-4; off until its
console A/B: cut tier 1-2)

A map's drawn textures (6.4-7.7 MB) are more than video memory's room for them (4.59 MB), so they evict and load
again from the disc in play. At 3 and 4 views each view is 320x240, a quarter of the screen, and samples a
texture's largest level only very close; that level is 3/4 of a mipmapped texture's bytes. A PVR mipmapped texture
stores its levels smallest first, so the data up to the largest (after a VQ codebook) is the whole texture at half
the size: the load reads that much and gives the PVR half the size (dc_dcmap.c, DC_DCMAP_LOAD_DROP_TOP).
- Where it decides: each load (converted_load), by the mode the textures are in (mip_drop.mode): 1 when the game
  has 3 or 4 views (main_get_window_count; the A/B build's window too). 1 and 2 views load as before.
- A change of mode (a game of another view count on the same map, an A/B window) is made at a present: nothing
  rendering (dc_pvr_idle), every converted texture freed, and the map-start preload run again (preload_frame), so
  that no texture of the other mode is left. A map's own open frees them all anyway.
- Kept whole: the first person's (drawn near 1:1): the bitmaps every weapon's first person predicts
  (halo_dc_first_person_bitmaps_keep, first_person_weapons.c's port: hunk), and any texture a first-person model's
  draw binds (dc_xbox_pvr_first_person, rasterizer.c's): one already loaded without its level is loaded whole again
  and its old memory freed two frames later (the render of the frame that drew it done). The interface's class
  (the native HUD's art is its atlas, not these). Unmipmapped textures (the lightmap pages, the sky's) have no
  level to leave out, nor do textures under 16 a side (the PVR's smallest is 8).
- Video memory: an entry's bytes are what it loaded (the shorter size); the eviction and the preload's room count
  those. */
int dc_xbox_pvr_first_person; /* (rasterizer.c's port: a first-person model's begin to its end) */
#define MIP_DROP_RETIRED 8
static struct
{
	int mode; /* (-1 until the map's first load: the game's view count is not set at its open) */
	unsigned long preload_at; /* (after a switch: the frame whose present runs the preload) */
	int marked; /* (the weapons' first-person bitmaps marked, for the map open) */
	uint8_t *keep; /* by record: bit 0 keeps its largest level, bit 1 (phase MB) a first-person model's draw bound it */
	unsigned long keep_count;
	struct dc_dcmap_texture retired[MIP_DROP_RETIRED];
	unsigned long retired_frame[MIP_DROP_RETIRED];
	unsigned long drops, dropped_bytes, promotions, switches;
} mip_drop;

void halo_dc_first_person_bitmaps_keep(void); /* first_person_weapons.c's port: */
int dc_pvr_idle(void); /* dc_pvr.c */
void thd_pass(void); /* KOS */

static int mip_drop_wanted(void)
{
#ifdef HALO_DC_MIP_DROP_AB
	return DC_AB4(DC_AB4_MIP_DROP) != 0 && main_get_window_count() >= 3;
#elif defined(HALO_DC_MIP_DROP)
	return main_get_window_count() >= 3;
#else
	return 0; /* (HALO_DC_FP_MIP_BIAS alone: the first person's marks, no level left out) */
#endif
}

/* the textures' mode, settled at the map's first load (its first frame's draws: the view count is set by then) */
static int mip_drop_mode(void)
{
	if (mip_drop.mode < 0)
	{
		mip_drop.mode = mip_drop_wanted();
		platform_log("PVR: mip drop: %s from frame %lu (%d views)", mip_drop.mode ? "on" : "off",
			(unsigned long)device.frame, (int)main_get_window_count());
	}
	return mip_drop.mode;
}

/* every bitmap of a bitmap tag keeps its largest level (the counter's digits are a tag's sequence) */
void halo_dc_converted_bitmap_keep_top(long tag_index)
{
	const struct dc_dcmap_bitmap *record = dc_dcmap_find_bitmap(&converted.map, tag_index, 0, 0), *end;
	unsigned tag;

	if (!converted.open || !mip_drop.keep || !record)
		return;
	end = converted.map.bitmaps + converted.map.bitmap_count;
	tag = record->tag_index;
	while (record > converted.map.bitmaps && record[-1].tag_index == tag)
		record--;
	for (; record < end && record->tag_index == tag; record++)
	{
		if ((unsigned long)(record - converted.map.bitmaps) < mip_drop.keep_count)
			mip_drop.keep[record - converted.map.bitmaps] |= 1;
	}
}
#endif

static unsigned long power_of_two_at_least(unsigned long value)
{
	unsigned long result = TEXTURE_MINIMUM_SIZE;

	while (result < value && result < TEXTURE_MAXIMUM_SIZE)
		result <<= 1;
	return result;
}

/* every word of a small texture (the text's glyph cache, which the CPU
draws characters into as they are first used), some of a larger one's */
#define TEXTURE_CHECKSUM_WHOLE 0x10000
#define TEXTURE_CHECKSUM_SAMPLES 256

static unsigned long texture_checksum(const unsigned char *texels, unsigned long size)
{
	unsigned long sum = 0x9e3779b9UL;
	unsigned long sample;

	if (size < 4)
		return sum;
	if (size <= TEXTURE_CHECKSUM_WHOLE && !((unsigned long)texels & 3))
	{
		const unsigned long *words = (const unsigned long *)texels;

		for (sample = 0; sample < size / 4; sample++)
			sum = (sum ^ words[sample]) * 16777619UL;
		return sum;
	}
	for (sample = 0; sample < TEXTURE_CHECKSUM_SAMPLES; sample++)
	{
		unsigned long offset = ((size - 4) * sample / (TEXTURE_CHECKSUM_SAMPLES - 1)) & ~3UL;

		sum = (sum ^ (texels[offset] | (texels[offset + 1] << 8) | ((unsigned long)texels[offset + 2] << 16) |
			((unsigned long)texels[offset + 3] << 24))) * 16777619UL;
	}
	return sum;
}

#ifdef HALO_DC_STRUCTURE_LIST
/* phase N48 (--structure-list): a count of the texture entries freed, a
draw's kept textures valid while it holds */
static unsigned long texture_frees;
#endif

static void texture_entry_free(struct texture_entry *entry)
{
#ifdef HALO_DC_STRUCTURE_LIST
	if (entry->record && entry->pvr.texels)
		texture_frees++;
#endif
	if (entry->record)
	{
		dc_dcmap_texture_free(&entry->converted);
		entry->pvr.texels = NULL;
	}
	else
	{
		dc_pvr_texture_free(&entry->pvr);
	}
	texture_bytes -= entry->bytes;
	entry->bytes = 0;
	entry->failed = FALSE;
}

/* frees the textures least recently drawn (none of this frame's or the
last's) until bytes more fit video memory with TEXTURE_MARGIN to spare, in
one block; FALSE if they cannot. None is freed when all of them together
would not make the room: a texture freed for a load that then fails is
loaded again from the disc when it is next drawn (the Blood Gulch route,
2026-10-21: 47 failed loads, up to 42 textures freed by each) */
static unsigned long textures_evicted; /* (the route's notes: converted_get) */

#ifdef HALO_DC_LISTS_BUFFERED
/* port: phase N132B (--lists-buffered): at 1 view the CPU draws a frame while the last waits for the TA, so a texture last used two
frames back may still be rendering: before one is freed for another, the renders before the last scene's have ended (a wait only
when a texture is evicted: a load that needs the room) */
void dc_pvr_render_barrier(void); /* dc_pvr.c */
#endif

static BOOL texture_memory_make(unsigned long bytes)
{
	unsigned long available = dc_pvr_texture_memory_available(), freeable = 0, index;

	if (available < bytes)
	{
		for (index = 0; index < texture_entry_count; index++)
		{
			struct texture_entry *entry = &texture_entries[index];

			if (entry->pvr.texels && entry->last_used + 1 < device.frame)
				freeable += entry->bytes;
		}
		if (available + freeable < bytes)
			return FALSE;
	}
	while (dc_pvr_texture_memory_available() < bytes + TEXTURE_MARGIN || !dc_dcmap_texture_memory_fits(bytes))
	{
		struct texture_entry *oldest = NULL;

		for (index = 0; index < texture_entry_count; index++)
		{
			struct texture_entry *entry = &texture_entries[index];

			if (entry->pvr.texels && entry->last_used + 1 < device.frame &&
				(!oldest || entry->last_used < oldest->last_used))
			{
				oldest = entry;
			}
		}
		if (!oldest)
			return dc_pvr_texture_memory_available() >= bytes && dc_dcmap_texture_memory_fits(bytes);
#ifdef HALO_DC_LISTS_BUFFERED
		dc_pvr_render_barrier();
#endif
		texture_entry_free(oldest);
		textures_evicted++;
	}
	return TRUE;
}

int dc_xbox_pvr_texture_room(unsigned long bytes)
{
	return texture_memory_make(bytes);
}

/* the texture count (build.py --texture-count, phase N82): what the frames of a bench interval drew, read and
evicted (texture_count_frame) */
#ifdef HALO_DC_TEXTURE_COUNT
static struct
{
	int preloading;
	unsigned long frames, drawn_sum_kb, drawn_max, reads, read_bytes, evicted_at, failed_at, drops_at,
		dropped_at, promotions_at;
} texture_count;
#endif

#ifdef MIP_DROP_BUILT
/* whether a record keeps its largest level */
static int mip_drop_keeps(const struct dc_dcmap_bitmap *record)
{
	unsigned long record_index = (unsigned long)(record - converted.map.bitmaps);

	return record->bitmap_class == DC_DCMAP_CLASS_INTERFACE ||
		(record_index < mip_drop.keep_count && mip_drop.keep[record_index]);
}

/* an entry loaded without its largest level loaded whole: its old memory freed once the frames that drew it are
rendered (mip_drop_frame) */
static void mip_drop_promote(struct texture_entry *entry, const struct dc_dcmap_bitmap *record)
{
	struct dc_dcmap_texture whole;
	unsigned long size = (record->size + 31) & ~31UL;
	int slot;

	for (slot = 0; slot < MIP_DROP_RETIRED && mip_drop.retired[slot].memory; slot++)
		;
	if (slot == MIP_DROP_RETIRED || !texture_memory_make(size) ||
		!dc_dcmap_load_bitmap(&converted.map, record, &whole, 0))
	{
		return;
	}
	mip_drop.retired[slot] = entry->converted;
	mip_drop.retired_frame[slot] = (unsigned long)device.frame;
	texture_bytes -= entry->bytes;
	entry->converted = whole;
	entry->pvr.texels = whole.address;
	entry->pvr.width = whole.width;
	entry->pvr.height = whole.height;
	entry->bytes = whole.memory_size;
	entry->dropped = 0;
	texture_bytes += entry->bytes;
	converted.loads++;
	converted.load_bytes += entry->bytes;
	mip_drop.promotions++;
#if defined(HALO_DC_TEXTURE_COUNT) || defined(HALO_DC_TEXTURE_LOG)
	{
		extern char *tag_get_name(long tag_index); /* cache_files.c */

		printf("halo: mip drop: loaded whole again at frame %lu: %s#%u (%ux%u, class %u)\n", (unsigned long)device.frame,
			tag_get_name((long)((unsigned long)record->tag_salt << 16 | record->tag_index)), record->bitmap_index,
			record->width, record->height, record->bitmap_class);
	}
#endif
#ifdef HALO_DC_TEXTURE_COUNT
	if (!texture_count.preloading)
	{
		texture_count.reads++;
		texture_count.read_bytes += entry->bytes;
	}
#endif
}

static void preload_reset(void);

#ifdef HALO_DC_SETUP_AT_LOAD
static void kept_states_forget(void);
#endif

/* each present, before the preload's: the retired memory freed, and a change of mode made */
static void mip_drop_frame(void)
{
	unsigned long index, freed = 0;
	int wanted;

	for (index = 0; index < MIP_DROP_RETIRED; index++)
	{
		if (mip_drop.retired[index].memory && mip_drop.retired_frame[index] + 2 <= (unsigned long)device.frame)
			dc_dcmap_texture_free(&mip_drop.retired[index]);
	}
	/* (the preload a frame after a switch, as at a map's start: that frame's draws have read what it shows, and
	what the preload reads is the least recently drawn, the first evicted) */
	if (mip_drop.preload_at && (unsigned long)device.frame >= mip_drop.preload_at)
	{
		mip_drop.preload_at = 0;
		preload_reset();
	}
	if (!converted.open || mip_drop.mode < 0 || (wanted = mip_drop_wanted()) == mip_drop.mode)
		return;
	/* (the frame's scenes rendered: nothing reads the textures freed) */
	dc_pvr_dma_wait();
	while (!dc_pvr_idle())
		thd_pass();
	for (index = 0; index < texture_entry_count; index++)
	{
		struct texture_entry *entry = &texture_entries[index];

		if (entry->record && (entry->pvr.texels || entry->failed))
		{
			if (entry->pvr.texels)
				freed++;
			texture_entry_free(entry);
		}
	}
	for (index = 0; index < MIP_DROP_RETIRED; index++)
		dc_dcmap_texture_free(&mip_drop.retired[index]);
#ifdef HALO_DC_SETUP_AT_LOAD
	kept_states_forget();
#endif
	mip_drop.mode = wanted;
	mip_drop.switches++;
	mip_drop.preload_at = (unsigned long)device.frame + 1;
#ifdef HALO_DC_MIP_DROP_AB
	dc_bench_ab_discard_interval();
#endif
	printf("halo: mip drop: %s at frame %lu (%d views): %lu textures freed, the preload at the next frame's end\n",
		wanted ? "on" : "off", (unsigned long)device.frame, (int)main_get_window_count(), freed);
}
#endif

/* a texture's mean, from texels that fetch gives as ARGB8888 (4x4 texels
of each cell of an 8x8 grid, or all of a small texture's) */
static void texture_means(struct texture_entry *entry, unsigned long width, unsigned long height,
	uint32_t (*fetch)(const void *source, unsigned long x, unsigned long y), const void *source)
{
	/* (4x4 texels of each cell, or all of a small texture's) */
	unsigned long per_cell_x = width / TEXTURE_GRID_SIZE < 4 ? (width / TEXTURE_GRID_SIZE ? width / TEXTURE_GRID_SIZE : 1) : 4;
	unsigned long per_cell_y = height / TEXTURE_GRID_SIZE < 4 ? (height / TEXTURE_GRID_SIZE ? height / TEXTURE_GRID_SIZE : 1) : 4;
	unsigned long sums[4] = { 0, 0, 0, 0 }, cell, count = 0;
	int channel;

	for (cell = 0; cell < TEXTURE_GRID_SIZE * TEXTURE_GRID_SIZE; cell++)
	{
		unsigned long cell_x = cell % TEXTURE_GRID_SIZE, cell_y = cell / TEXTURE_GRID_SIZE;
		unsigned long cell_sums[4] = { 0, 0, 0, 0 }, sx, sy;

		for (sy = 0; sy < per_cell_y; sy++)
		{
			for (sx = 0; sx < per_cell_x; sx++)
			{
				unsigned long x = ((cell_x * per_cell_x + sx) * 2 + 1) * width / (2 * TEXTURE_GRID_SIZE * per_cell_x);
				unsigned long y = ((cell_y * per_cell_y + sy) * 2 + 1) * height / (2 * TEXTURE_GRID_SIZE * per_cell_y);
				uint32_t color = fetch(source, x, y);

				cell_sums[0] += (color >> 16) & 0xff;
				cell_sums[1] += (color >> 8) & 0xff;
				cell_sums[2] += color & 0xff;
				cell_sums[3] += color >> 24;
			}
		}
		for (channel = 0; channel < 4; channel++)
			sums[channel] += cell_sums[channel];
		count += per_cell_x * per_cell_y;
	}
	for (channel = 0; channel < 4; channel++)
		entry->average[channel] = sums[channel] / (255.0f * (float)count);
}

/* port: (small-wins step 19, build.py --glyph-cache; N52 find 1) the text's character cache (a 128 by 128
A4R4G4B4 linear texture the CPU writes characters into: rasterizer_text.c): its writes counted, so that
the texture is not checksummed whole every frame, and the rows written known, so that a new character
converts and uploads its rows, not the whole texture (20 ms a character). The converted texels are kept
(glyph_buffer) from the last whole conversion. */
#if defined(HALO_DC_SMALL_WINS_6_AB) || defined(HALO_DC_GLYPH_CACHE_AB)
#define GLYPH_CACHE_ON (DC_AB3(DC_AB3_GLYPH_CACHE) != 0)
#elif defined(HALO_DC_GLYPH_CACHE)
#define GLYPH_CACHE_ON 1
#else
#define GLYPH_CACHE_ON 0
#endif
#if defined(HALO_DC_GLYPH_CACHE) || defined(HALO_DC_SMALL_WINS_6_AB) || defined(HALO_DC_GLYPH_CACHE_AB)
#define HALO_DC_GLYPH_CACHE_CODE 1
extern unsigned long halo_dc_text_cache_serial;
extern void const *halo_dc_text_cache_texels;
extern void const *halo_dc_text_cache_texture;
static const unsigned char *glyph_texels;
int halo_dc_text_cache_take_dirty(short *y0, short *y1);
enum { GLYPH_SIZE = 128 };
static unsigned short glyph_buffer[GLYPH_SIZE * GLYPH_SIZE];
static BOOL glyph_buffer_valid;
static int glyph_buffer_format;
#ifdef HALO_DC_GLYPH_CACHE_CHECK
static unsigned long glyph_stats[8]; /* texture gets, serial skips, partial updates, wrong sums, wrong texels */
#endif
#endif

#ifdef HALO_DC_GLYPH_DEFER
/* port: (phase HM, build.py --glyph-defer; MX's G6: a new HUD message's frame 40-95 console ms longer) the
character cache's new rows are uploaded once a frame, at present, not at each draw of the cache: a string's new
character flushes the string's characters before it (rasterizer_text.c), so each new character was a draw, and
each such draw converted the new rows, averaged all 16,384 texels and twiddled the whole texture into video
memory with KOS's loop (about 9 console ms a character). The PVR renders a frame's lists once, after present, from
the texels then in video memory: the same texels as the last of those uploads made. Now: the new rows converted
into the kept texels, the average kept by sums (the rows' old texels out, their new in: the same sums, the same
average), and only those rows twiddled into video memory. */
static struct texture_entry *glyph_pending;
static DWORD glyph_pending_data;
static struct xgpu_texture_description glyph_pending_description;
static const unsigned char *glyph_pending_texels;
static const D3DCOLOR *glyph_pending_palette;
static unsigned long glyph_sums[4];
#endif

#ifdef HALO_DC_HUD_GLYPH_COUNT
/* PROBE (phase HM, build.py --hud-glyph-count): a frame's glyphs added, evicted and the flushes they forced
(rasterizer_text.c), and the character cache texture's uploads, rows and microseconds, noted at present */
extern unsigned long halo_dc_glyph_counts[3];
static unsigned long glyph_uploads, glyph_upload_rows, glyph_upload_us, glyph_whole;
#endif

/* the converted texels' sums by channel (0-255 each), added to sums */
static void texture_sums(unsigned long sums[4], const unsigned short *buffer, unsigned long count, int format)
{
	unsigned long index;

	for (index = 0; index < count; index++)
	{
		unsigned long texel = buffer[index];

		switch (format)
		{
		case XGPU_DC_TEXELS_RGB565:
			sums[0] += (texel >> 11) * 255 / 31;
			sums[1] += ((texel >> 5) & 63) * 255 / 63;
			sums[2] += (texel & 31) * 255 / 31;
			sums[3] += 255;
			break;
		case XGPU_DC_TEXELS_ARGB1555:
			sums[0] += ((texel >> 10) & 31) * 255 / 31;
			sums[1] += ((texel >> 5) & 31) * 255 / 31;
			sums[2] += (texel & 31) * 255 / 31;
			sums[3] += (texel >> 15) * 255;
			break;
		default:
			sums[0] += ((texel >> 8) & 15) * 17;
			sums[1] += ((texel >> 4) & 15) * 17;
			sums[2] += (texel & 15) * 17;
			sums[3] += (texel >> 12) * 17;
			break;
		}
	}
}

/* the entry's average from its texels' sums */
static void texture_average_of_sums(struct texture_entry *entry, const unsigned long sums[4], unsigned long count)
{
	unsigned long index;

	for (index = 0; index < 4; index++)
		entry->average[index] = sums[index] / (255.0f * (float)count);
}

/* the mean of the converted texels (the entry's average) */
static void texture_average(struct texture_entry *entry, const unsigned short *buffer, unsigned long count, int format)
{
	unsigned long sums[4] = { 0, 0, 0, 0 };

	texture_sums(sums, buffer, count, format);
	texture_average_of_sums(entry, sums, count);
}

static BOOL texture_convert(struct texture_entry *entry, const struct xgpu_texture_description *description,
	const unsigned char *texels, const D3DCOLOR *palette)
{
	unsigned long level = 0, width, height, out_width, out_height;
	int format = xgpu_dc_texture_format(description);
	unsigned short *buffer;
	BOOL converted_texels;

	/* the largest level that fits, or the smallest there is */
	while (level + 1 < description->levels &&
		((description->width >> level) > TEXTURE_MAXIMUM_SIZE || (description->height >> level) > TEXTURE_MAXIMUM_SIZE))
	{
		level++;
	}
	width = description->width >> level ? description->width >> level : 1;
	height = description->height >> level ? description->height >> level : 1;
	out_width = power_of_two_at_least(width);
	out_height = power_of_two_at_least(height);
	if (!texture_memory_make(out_width * out_height * 2))
		return FALSE;
	buffer = malloc(out_width * out_height * sizeof(unsigned short));
	if (!buffer)
		return FALSE;
	converted_texels = xgpu_dc_texture_convert(description, level, texels, palette, out_width, out_height, format, buffer);
	if (converted_texels)
	{
		texture_average(entry, buffer, out_width * out_height, format);
#ifdef HALO_DC_GLYPH_CACHE_CODE
		/* (the character cache's: kept, for the rows a new character writes) */
		if (glyph_texels && texels == glyph_texels && out_width == GLYPH_SIZE && out_height == GLYPH_SIZE)
		{
			short y0, y1;

			memcpy(glyph_buffer, buffer, sizeof(glyph_buffer));
#ifdef HALO_DC_GLYPH_DEFER
			glyph_sums[0] = glyph_sums[1] = glyph_sums[2] = glyph_sums[3] = 0;
			texture_sums(glyph_sums, buffer, GLYPH_SIZE * GLYPH_SIZE, format);
			glyph_pending = NULL; /* (converted whole: nothing pending) */
#endif
#ifdef HALO_DC_HUD_GLYPH_COUNT
			glyph_whole++;
#endif
			glyph_buffer_valid = TRUE;
			glyph_buffer_format = format;
			halo_dc_text_cache_take_dirty(&y0, &y1);
		}
#endif
		converted_texels = dc_pvr_texture_load(&entry->pvr, buffer, out_width, out_height, format);
		if (converted_texels)
		{
			entry->bytes = out_width * out_height * 2;
			texture_bytes += entry->bytes;
		}
	}
	free(buffer);
	stats.textures_converted++;
	return converted_texels;
}

/* ---------- the map's converted bitmaps */

/* opens the map's container (path: /cd/maps/<map>.dcm), whose bitmaps the
game's texture cache then reads none of; FALSE when it has none, and its
bitmaps are read and converted as before */
static void preload_reset(void);

/* port: (VIS item 5, 2026-11-17) the caches kept by the map's records, forgotten at every open and close: each was
checked only by the records' address, and the next map's records can be allocated where the last map's were (the
menu's ui.map, then the game's map: Blood Gulch's base drawn with the lens flare's texture, its bitmap found by the
menu's record of the same tag datum) */
static void map_caches_forget(void);
static unsigned long converted_opens; /* (phase SRB: dc_xbox_pvr_map_opens) */

int halo_dc_map_textures_open(const char *path, unsigned long tag_checksum)
{
	halo_dc_map_textures_close();
#if defined(HALO_DC_MENU_SUPERSAMPLE) || defined(HALO_DC_MENU_TA_ROOM)
	/* port: phase MF: the PVR laid out for the main menu (supersampled, and its smaller TA buffers' room for the
	textures) from its first frame and before its first texture loads (whether its container opens or not; the last
	map's textures freed above); every other map as KOS lays it out */
	{
		const char *name = strrchr(path, '/');

		dc_pvr_menu_layout(name && !strcmp(name, "/ui.dcm"));
	}
#endif
	map_caches_forget();
	converted_opens++;
	/* port: (the bitmaps' records, and the material types the native paths
	keep: the sounds' index is dc_sounds.c's) */
	if (!dc_dcmap_open_sections(&converted.map, path, DC_DCMAP_OPEN_BITMAPS | DC_DCMAP_OPEN_MATERIALS
#ifdef HALO_DC_NATIVE_HUD
		/* port: (and the native HUD's art: dc_native_hud.c) */
		| DC_DCMAP_OPEN_HUD
#endif
#if defined(HALO_DC_HV) || defined(HALO_DC_HV_AB)
		/* port: (phase HV2: and the visibility sets: dc_hv.c) */
		| DC_DCMAP_OPEN_HVIS
#endif
#ifdef HALO_DC_HV_PIECES
		/* port: (phase HPB: and the sets by piece) */
		| DC_DCMAP_OPEN_HVPS
#endif
		))
	{
		platform_log("PVR: %s can't be opened: the map's bitmaps are converted as they load", path);
		return FALSE;
	}
	if (converted.map.tag_checksum != tag_checksum)
	{
		platform_log("PVR: %s is another map's (tag checksum %08lx, the map's %08lx): not used", path,
			(unsigned long)converted.map.tag_checksum, tag_checksum);
		dc_dcmap_close(&converted.map);
		return FALSE;
	}
	/* (phase TB: in the map's arena) */
	converted.headers = dc_map_calloc(converted.map.bitmap_count ? converted.map.bitmap_count : 1,
		sizeof(D3DBaseTexture));
	if (!converted.headers)
	{
		dc_dcmap_close(&converted.map);
		return FALSE;
	}
	converted.open = TRUE;
	preload_reset();
#ifdef MIP_DROP_BUILT
	free(mip_drop.keep);
	mip_drop.keep = calloc(converted.map.bitmap_count ? converted.map.bitmap_count : 1, 1);
	mip_drop.keep_count = mip_drop.keep ? converted.map.bitmap_count : 0;
	mip_drop.marked = FALSE;
	mip_drop.mode = -1;
	mip_drop.preload_at = 0;
	mip_drop.drops = mip_drop.dropped_bytes = mip_drop.promotions = 0;
#endif
	/* (the material types are the native paths': dc_material_types.h) */
	dc_native_materials_open(converted.map.materials, converted.map.materials_size);
	converted.map.materials = NULL;
#ifdef HALO_DC_CAMO_RESERVE
	/* port: (phase ND, B5) the cloak's deferral buffer, made while the heap is whole */
	dc_pvr_camo_reserve();
#endif
#ifdef HALO_DC_NATIVE_HUD
	dc_native_hud_open(converted.map.hud, converted.map.hud_size);
	converted.map.hud = NULL;
#endif
#if defined(HALO_DC_HV) || defined(HALO_DC_HV_AB)
	/* port: (phase HV2) the map's visibility sets, or none: the section's bytes are dc_hv.c's from here */
	dc_hv_open(converted.map.hvis, converted.map.hvis_size);
	converted.map.hvis = NULL;
#endif
#ifdef HALO_DC_HV_PIECES
	/* port: (phase HPB) the sets by piece, beside the meshlets': dc_hv.c's from here (the map's arena) */
	dc_hv_pieces_open(converted.map.hvps, converted.map.hvps_size);
	converted.map.hvps = NULL;
#endif
	platform_log("PVR: %s: %lu converted bitmaps, %lu KB of textures; %lu KB of video memory free", path,
		(unsigned long)converted.map.bitmap_count, (unsigned long)converted.map.bitmap_data_size / 1024,
		dc_pvr_texture_memory_available() / 1024);
	return TRUE;
}

void halo_dc_map_textures_close(void)
{
	unsigned long index;
	int stage;

	if (!converted.open)
		return;
	for (index = 0; index < texture_entry_count; index++)
	{
		struct texture_entry *entry = &texture_entries[index];

		if (entry->record)
		{
			texture_entry_free(entry);
			entry->record = NULL;
			entry->data = 0;
		}
	}
	for (stage = 0; stage < D3DTSS_MAXSTAGES; stage++)
	{
		if (device.textures[stage] >= converted.headers &&
			device.textures[stage] < converted.headers + converted.map.bitmap_count)
		{
			device.textures[stage] = NULL;
		}
	}
	dc_native_materials_close();
#ifdef HALO_DC_CAMO_RESERVE
	dc_pvr_camo_release();
#endif
#ifdef HALO_DC_NATIVE_HUD
	dc_native_hud_close();
#endif
#if defined(HALO_DC_HV) || defined(HALO_DC_HV_AB)
	dc_hv_close();
#endif
	platform_log("PVR: the map's converted bitmaps closed: %lu loaded (%lu KB)", converted.loads,
		converted.load_bytes / 1024);
#ifdef MIP_DROP_BUILT
	platform_log("PVR: mip drop: %lu loads without their largest level (%lu KB not read), %lu loaded whole again "
		"(the first person's), %lu switches", mip_drop.drops, mip_drop.dropped_bytes / 1024, mip_drop.promotions,
		mip_drop.switches);
	for (index = 0; index < MIP_DROP_RETIRED; index++)
		dc_dcmap_texture_free(&mip_drop.retired[index]);
	free(mip_drop.keep);
	mip_drop.keep = NULL;
	mip_drop.keep_count = 0;
#endif
	dc_map_free(converted.headers);
	dc_dcmap_close(&converted.map);
	memset(&converted, 0, sizeof(converted));
	map_caches_forget();
}

/* the header the game's texture cache gives a converted bitmap (tag_index
the game's datum, bitmap_index in its bitmaps block; a cube map's first
face, a 3D texture's first slice), or NULL if the map's container has none.
A header the game has not had yet is zeroed: the texture cache describes
the bitmap in it and gives it any Data but 0 (no texels of it are read). */
#ifdef HALO_DC_SETUP_ONCE
/* (--setup-once-ab: on in odd frames, off in even ones, the same code: the
cache model's A/B, frame by frame) */
#if defined(HALO_DC_SMALL_WINS_4_AB)
/* (--small-wins-4-ab: an A/B window's switch, dc_bench.h) */
#define SETUP_ONCE_ON (DC_AB3(DC_AB3_SETUP_ONCE) != 0)
#elif defined(HALO_DC_SETUP_ONCE_AB)
int dc_setup_once_on;
#define SETUP_ONCE_ON dc_setup_once_on
#else
#define SETUP_ONCE_ON 1
#endif

/* port: (phase N35, --setup-once-a-frame: a prototype) the map's records
by tag and bitmap, kept for the map: each draw that binds a converted
bitmap looked it up again by a binary search of the map's records (the
game's texture cache, each view). A slot a key, by its hash; the map's
records are the same until it closes, so a kept record is the search's.
--setup-once-check searches again and compares */
#define RECORD_SLOTS 512

static struct
{
	const void *records;
	struct
	{
		long tag_index, bitmap_index;
		const struct dc_dcmap_bitmap *record;
	} slots[RECORD_SLOTS];
	unsigned long hits, misses, wrong;
} records_kept;

static const struct dc_dcmap_bitmap *converted_find(long tag_index, long bitmap_index)
{
	unsigned long slot = ((unsigned long)tag_index * 2654435761UL ^ (unsigned long)bitmap_index * 40503UL) >> 7 &
		(RECORD_SLOTS - 1);
	const struct dc_dcmap_bitmap *record;

	if (records_kept.records != converted.map.bitmaps)
	{
		/* (an empty slot's tag is -1: no datum's) */
		memset(records_kept.slots, 0xff, sizeof(records_kept.slots));
		records_kept.records = converted.map.bitmaps;
	}
	if (!SETUP_ONCE_ON)
		return dc_dcmap_find_bitmap(&converted.map, tag_index, (int)bitmap_index, 0);
	if (records_kept.slots[slot].tag_index == tag_index && records_kept.slots[slot].bitmap_index == bitmap_index)
	{
		records_kept.hits++;
		record = records_kept.slots[slot].record;
#ifdef HALO_DC_SETUP_ONCE_CHECK
		if (record != dc_dcmap_find_bitmap(&converted.map, tag_index, (int)bitmap_index, 0) && records_kept.wrong++ < 8)
			printf("halo: setup once: a kept record differs: tag %08lx bitmap %ld\n", (unsigned long)tag_index,
				bitmap_index);
#endif
		return record;
	}
	records_kept.misses++;
	record = dc_dcmap_find_bitmap(&converted.map, tag_index, (int)bitmap_index, 0);
	records_kept.slots[slot].tag_index = tag_index;
	records_kept.slots[slot].bitmap_index = bitmap_index;
	records_kept.slots[slot].record = record;
	return record;
}
#else
#define converted_find(tag_index, bitmap_index) dc_dcmap_find_bitmap(&converted.map, (tag_index), (int)(bitmap_index), 0)
#endif

D3DBaseTexture *halo_dc_converted_bitmap_header(long tag_index, long bitmap_index)
{
	const struct dc_dcmap_bitmap *record;

	if (!converted.open || bitmap_index < 0 || bitmap_index > 0xFFFF)
		return NULL;
	record = converted_find(tag_index, bitmap_index);
	return record ? &converted.headers[record - converted.map.bitmaps] : NULL;
}

static struct texture_entry *converted_get(const struct dc_dcmap_bitmap *record);

#ifdef HALO_DC_SETUP_ONCE
/* (converted_get's records got again in a frame: phase N35's count) */
static struct
{
	unsigned long hits, misses, wrong;
} converted_kept;

#endif

/* a converted bitmap's pixel at (u, v), as A8R8G8B8, for the game's own
reads of a bitmap's pixels (bitmap_2d_get_pixel: the objects' lighting,
sampled from the structure's lightmaps under them). Its Xbox texels are
never in memory: the texel is its PVR texture's, of its largest level,
loaded as a draw would load it. FALSE if the map's container has none */
int halo_dc_converted_bitmap_pixel(long tag_index, long bitmap_index, float u, float v, unsigned long *pixel)
{
	const struct dc_dcmap_bitmap *record;
	struct texture_entry *entry;
	long x, y;

	if (!converted.open || bitmap_index < 0 || bitmap_index > 0xFFFF)
		return FALSE;
	record = converted_find(tag_index, bitmap_index);
	if (!record || !(entry = converted_get(record)))
		return FALSE;
	/* (bitmap_2d_get_pixel's nearest texel, wrapped: the fetch masks it) */
	x = (long)floorf((float)entry->converted.width * u);
	y = (long)floorf((float)entry->converted.height * v);
	*pixel = dc_dcmap_texture_fetch(&entry->converted, (unsigned long)x, (unsigned long)y);
	return TRUE;
}

/* a header's converted bitmap, NULL if it is not one */
static const struct dc_dcmap_bitmap *converted_record(const D3DBaseTexture *texture)
{
	if (!converted.open || texture < converted.headers || texture >= converted.headers + converted.map.bitmap_count)
		return NULL;
	return &converted.map.bitmaps[texture - converted.headers];
}

static uint32_t converted_fetch(const void *source, unsigned long x, unsigned long y)
{
	return dc_dcmap_texture_fetch((const struct dc_dcmap_texture *)source, x, y);
}

#ifdef HALO_DC_SETUP_ONCE
static struct texture_entry *converted_load(const struct dc_dcmap_bitmap *record);

/* port: (phase N35, --setup-once-a-frame) a record already got this frame,
resident, by its memo: converted_load would make each field what it is (its
record, memo, checksum, last use and scale), so it is returned as it is,
without the call. --setup-once-check gets it again and compares */
static inline struct texture_entry *converted_get(const struct dc_dcmap_bitmap *record)
{
	unsigned long record_index = (unsigned long)(record - converted.map.bitmaps);

#ifdef MIP_DROP_BUILT
	/* (a first-person model's bind takes the whole load until its bitmap is marked first-person-bound, bit 1 of
	mip_drop.keep: the load marks it, promotes a dropped level and sets the bias (phase MB). After that, and
	while the entry is not one loaded without its largest level, it is the memo's like any other: a first-person
	frame binds a texture many times, and the whole load each time cost 0.2 ms at four views in Flycast) */
	if (SETUP_ONCE_ON &&
		(!dc_xbox_pvr_first_person || (record_index < mip_drop.keep_count && (mip_drop.keep[record_index] & 2))) &&
		converted_memo && converted_memo_records == converted.map.bitmaps &&
		record_index < converted_memo_count && converted_memo[record_index] != NO_ENTRY)
#else
	if (SETUP_ONCE_ON && converted_memo && converted_memo_records == converted.map.bitmaps &&
		record_index < converted_memo_count && converted_memo[record_index] != NO_ENTRY)
#endif
	{
		struct texture_entry *hint = &texture_entries[converted_memo[record_index]];

		if (hint->record == record && hint->last_used == device.frame && hint->pvr.texels
#ifdef MIP_DROP_BUILT
			&& !(dc_xbox_pvr_first_person && hint->dropped)
#endif
			)
		{
			converted_kept.hits++;
#ifdef HALO_DC_SETUP_ONCE_CHECK
			if (converted_load(record) != hint && converted_kept.wrong++ < 8)
				printf("halo: setup once: a kept texture differs: record %lu\n", record_index);
#endif
			return hint;
		}
	}
	converted_kept.misses++;
	return converted_load(record);
}
#else
#define converted_load converted_get
#endif

/* port: (phase N38 part 2) the frame number the texture eviction counts by (every view of a frame has the
same): a texture found in it is not freed in it */
unsigned long dc_xbox_pvr_frame(void)
{
	return (unsigned long)device.frame;
}
#ifdef HALO_DC_TEXTURE_LOG
static int texture_log_preloading; /* PROBE (build.py --texture-log): preload_frame's */
#endif

#ifdef HALO_DC_SQUARE_MIP_BIAS
/* port: (phase MF3, build.py --square-mip-bias, the project plan D192) a surface bitmap the converter made square
(D181: a mipmapped square whose Xbox bitmap is two to one or longer) samples the PVR's mipmap levels at a
D-adjust below 1.00. The PVR picks a level by the faster-changing axis, here the short one, made sqrt(aspect)
times its texels by the resample: the level falls that many times too early, and along the long axis the band
smears (the menu ring's inside, 2048x128 as 512x512: at level 3, 64 texels along it against the Xbox's 1024).
D-adjust 4 >> k (1 = 0.25 the least), k = half the aspect's log2 rounded up: 2:1 and 4:1 0.50, 16:1 0.25 */
static unsigned char square_mip_bias(const struct dc_dcmap_bitmap *record)
{
	unsigned long long_side, short_side, k;

	if (record->width != record->height || record->bitmap_class != DC_DCMAP_CLASS_SURFACE ||
			!(record->texture_word & DC_DCMAP_WORD_MIPMAPPED) || record->source_width == record->source_height)
		return 0;
	long_side = record->source_width > record->source_height ? record->source_width : record->source_height;
	short_side = record->source_width > record->source_height ? record->source_height : record->source_width;
	if (!short_side || long_side < 2 * short_side)
		return 0;
	for (k = 1; (short_side << (2 * k)) < long_side; k++)
		;
	return (unsigned char)(k >= 3 ? 1 : 4 >> k);
}
#endif

/* a converted bitmap's texture, loaded from the disc into video memory when
it is first drawn after it was freed */
static struct texture_entry *converted_load(const struct dc_dcmap_bitmap *record)
{
	struct texture_entry *entry = NULL, *free_entry = NULL;
	unsigned long index, record_index = (unsigned long)(record - converted.map.bitmaps);

	if (converted_memo_records != converted.map.bitmaps || converted_memo_count != converted.map.bitmap_count)
	{
		free(converted_memo);
		converted_memo = malloc(converted.map.bitmap_count * sizeof(*converted_memo));
		if (converted_memo)
			memset(converted_memo, 0xff, converted.map.bitmap_count * sizeof(*converted_memo));
		converted_memo_records = converted.map.bitmaps;
		converted_memo_count = converted.map.bitmap_count;
	}
	if (converted_memo && record_index < converted_memo_count && converted_memo[record_index] != NO_ENTRY)
	{
		struct texture_entry *hint = &texture_entries[converted_memo[record_index]];

		if (hint->record && hint->record->offset == record->offset)
			entry = hint;
	}
	for (index = 0; !entry && index < texture_entry_count; index++)
	{
		struct texture_entry *candidate = &texture_entries[index];

		if (candidate->record && candidate->record->offset == record->offset)
		{
			entry = candidate;
			break;
		}
		if (!candidate->pvr.texels && !candidate->failed && !free_entry)
			free_entry = candidate;
	}
	if (!entry)
	{
		if (!free_entry && texture_entry_count < TEXTURE_ENTRY_COUNT)
			free_entry = &texture_entries[texture_entry_count++];
		HIGHWATER("texture_entries", texture_entry_count);
		if (!free_entry)
		{
			for (index = 0; index < texture_entry_count; index++)
			{
				if (!free_entry || texture_entries[index].last_used < free_entry->last_used)
					free_entry = &texture_entries[index];
			}
		}
		texture_entry_free(free_entry);
		entry = free_entry;
		entry->data = entry->format = entry->size = entry->palette = 0;
		entry->failed = FALSE;
	}
	entry->record = record;
	if (converted_memo && record_index < converted_memo_count)
		converted_memo[record_index] = (uint16_t)(entry - texture_entries);
	entry->checksum = record->offset ^ 0x5bd1e995UL;
	entry->last_used = device.frame;
#ifdef MIP_DROP_BUILT
	/* (the weapons' first-person bitmaps marked at the map's first load, its tags in memory) */
	if (!mip_drop.marked)
	{
		mip_drop.marked = TRUE;
		halo_dc_first_person_bitmaps_keep();
	}
	if (dc_xbox_pvr_first_person && record_index < mip_drop.keep_count)
		mip_drop.keep[record_index] |= 3;
	if (entry->pvr.texels && entry->dropped && mip_drop_keeps(record))
		mip_drop_promote(entry, record);
#endif
#ifdef HALO_DC_FP_MIP_BIAS
	/* (phase MB, build.py --fp-mip-bias) the bitmaps a first-person model's draw binds (not the weapons' predicted
	ones, which hold their third-person and pickup models' too) sample the PVR's mipmap levels at D-adjust
	HALO_DC_FP_MIP_BIAS, not 1.00: a small detail (the rifle's counter) at the usual hold is a larger level. A
	bitmap loaded before its first first-person draw has it from its next converted_load */
	{
		unsigned char bias = (unsigned char)(record_index < mip_drop.keep_count && (mip_drop.keep[record_index] & 2) &&
			record->bitmap_class != DC_DCMAP_CLASS_INTERFACE ? HALO_DC_FP_MIP_BIAS : 0);

		if (bias && !entry->pvr.mip_bias)
			platform_log("PVR: first-person mip bias %d: bitmap %lu (tag %u, bitmap %u) %ux%u, %u levels, %lu bytes",
				(int)bias, record_index, (unsigned)record->tag_index, (unsigned)record->bitmap_index,
				(unsigned)record->width, (unsigned)record->height, (unsigned)record->levels, (unsigned long)record->size);
		entry->pvr.mip_bias = bias;
	}
#endif
#ifdef HALO_DC_SQUARE_MIP_BIAS
	/* (phase MF3, D192; the first person's bias, above, first) */
#ifdef HALO_DC_FP_MIP_BIAS
	if (!entry->pvr.mip_bias)
#endif
		entry->pvr.mip_bias = square_mip_bias(record);
#endif
	/* a linear bitmap's coordinates were texels of its Xbox size */
	entry->coordinate_scale[0] = record->flags & DC_DCMAP_BITMAP_LINEAR ? 1.0f / (float)record->source_width : 1.0f;
	entry->coordinate_scale[1] = record->flags & DC_DCMAP_BITMAP_LINEAR ? 1.0f / (float)record->source_height : 1.0f;
	if (entry->failed && entry->failed_frame + TEXTURE_RETRY_FRAMES < device.frame)
		entry->failed = FALSE;
	if (!entry->pvr.texels && !entry->failed)
	{
		unsigned long size = (record->size + 31) & ~31UL;
		unsigned long long load_began = dc_bench_now();
#ifdef MIP_DROP_BUILT
		unsigned long without_top = mip_drop_mode() && !mip_drop_keeps(record) ?
			dc_dcmap_bitmap_size_without_top(record) : 0;
		unsigned long whole_size = size;

		if (without_top)
			size = (without_top + 31) & ~31UL;
#endif
		unsigned long evicted = textures_evicted;
		static uint8_t *record_loads;
		static unsigned long record_loads_count;

		if (record_loads_count != converted.map.bitmap_count)
		{
			free(record_loads);
			record_loads = calloc(converted.map.bitmap_count, 1);
			record_loads_count = record_loads ? converted.map.bitmap_count : 0;
		}
		dc_bench_begin(DC_BENCH_TEXTURES);
#ifdef MIP_DROP_BUILT
		if (texture_memory_make(size) && dc_dcmap_load_bitmap(&converted.map, record, &entry->converted,
			without_top ? DC_DCMAP_LOAD_DROP_TOP : 0))
#else
		if (texture_memory_make(size) && dc_dcmap_load_bitmap(&converted.map, record, &entry->converted, 0))
#endif
		{
			entry->pvr.texels = entry->converted.address;
			entry->pvr.width = entry->converted.width;
			entry->pvr.height = entry->converted.height;
			entry->pvr.format = (unsigned char)((record->texture_word & DC_DCMAP_WORD_FORMAT_MASK) >> 27);
			entry->pvr.vq = (record->texture_word & DC_DCMAP_WORD_VQ) != 0;
			entry->pvr.mipmapped = entry->converted.mipmapped != 0;
			entry->bytes = entry->converted.memory_size;
			texture_bytes += entry->bytes;
#ifdef MIP_DROP_BUILT
			entry->dropped = without_top != 0;
			if (without_top)
			{
				mip_drop.drops++;
				mip_drop.dropped_bytes += whole_size - size;
			}
#endif
#ifdef HALO_DC_TEXTURE_COUNT
			if (!texture_count.preloading)
			{
				texture_count.reads++;
				texture_count.read_bytes += entry->bytes;
			}
#endif
			/* (the PVR's code 6: a self-illumination's plasma, PAL8, its
			indices no colour to sample) */
			if (entry->pvr.format == 6)
				entry->pvr.format = DC_PVR_TEXELS_PALETTE8;
			else
				texture_means(entry, entry->pvr.width, entry->pvr.height, converted_fetch, &entry->converted);
			converted.loads++;
			converted.load_bytes += entry->bytes;
#ifdef HALO_DC_SQUARE_MIP_BIAS
			if (square_mip_bias(record))
				platform_log("PVR: squared mip bias %d: bitmap %lu (tag %u) %ux%u from %ux%u", (int)entry->pvr.mip_bias,
					record_index, (unsigned)record->tag_index, (unsigned)record->width, (unsigned)record->height,
					(unsigned)record->source_width, (unsigned)record->source_height);
#endif
		}
		else
		{
			entry->failed = TRUE;
			entry->failed_frame = device.frame;
			stats.textures_failed++;
			dc_bench_add(DC_BENCH_TEXTURES_REFUSED, 1);
			if (stats.textures_failed <= 8)
			{
				extern char *tag_get_name(long tag_index); /* cache_files.c */

				printf("halo: PVR: no room for a %ux%u texture, %s bitmap %u (%lu KB; %lu KB of textures, %lu KB of "
					"video memory free): it is tried again in %d frames\n", record->width, record->height,
					tag_get_name((long)((unsigned long)record->tag_salt << 16 | record->tag_index)),
					record->bitmap_index, size / 1024, texture_bytes / 1024, dc_pvr_texture_memory_available() / 1024,
					TEXTURE_RETRY_FRAMES);
			}
		}
		dc_bench_end(DC_BENCH_TEXTURES);
#ifdef HALO_DC_TEXTURE_LOG
		/* PROBE (build.py --texture-log): each load, its frame, class (0 surface, 3 lightmap, 4 sprite), size and
		read time; pre=1 the map-start preload's */
		{
			extern char *tag_get_name(long tag_index); /* cache_files.c */

			printf("halo: texture-log: f=%lu pre=%d c=%u %ux%u%s kb=%lu us=%lu ev=%lu vram_kb=%lu%s %s#%u\n",
				(unsigned long)device.frame, texture_log_preloading, record->bitmap_class, record->width,
				record->height,
#ifdef MIP_DROP_BUILT
				entry->dropped ? " dropped" : (record->texture_word & DC_DCMAP_WORD_MIPMAPPED ? " whole" : ""),
#else
				"",
#endif
				size / 1024, (unsigned long)(dc_bench_now() - load_began), textures_evicted - evicted,
				dc_pvr_texture_memory_available() / 1024, entry->pvr.texels ? "" : " failed",
				tag_get_name((long)((unsigned long)record->tag_salt << 16 | record->tag_index)), record->bitmap_index);
		}
#endif
		/* (a route's record of each load: its frame, bitmap, class, size, time,
		how many times it has been loaded and how many textures it evicted) */
		if (record_index < record_loads_count && record_loads[record_index] < 255)
			record_loads[record_index]++;
		if (dc_bench_route_state() == 1)
			dc_bench_route_note("route: texture f=%lu t=%u b=%u c=%u %ux%u kb=%lu us=%lu n=%u ev=%lu%s",
				(unsigned long)device.frame, record->tag_index, record->bitmap_index, record->bitmap_class,
				record->width, record->height, size / 1024, (unsigned long)(dc_bench_now() - load_began),
				record_index < record_loads_count ? record_loads[record_index] : 0, textures_evicted - evicted,
				entry->pvr.texels ? "" : " failed");
	}
	return entry->pvr.texels ? entry : NULL;
}

/* ---------- the map's placed objects' textures, preloaded

At a map's first present, the game predicts every object its scenario
places (objects.c's port: halo_dc_predict_placed_objects), and each
predicted converted bitmap not in video memory is loaded now
(halo_dc_converted_bitmap_predict, from predicted_resources.c's port:
hunk), while video memory keeps PRELOAD_RESERVE free; the rest load as
they are drawn. Outside the preload a prediction loads nothing, as before.
The picture is the same: a texture is only there sooner; the map's load is
longer by the reads. An object's first sight read its textures from the
disc in its frame: the Blood Gulch route's worst frame on the console
(241 ms of structure, frame 292: the red base's Warthog, Scorpion and rock
first seen, about 440 KB). Then the map's sprites (its effects' particles,
contrails, flashes and decals), which no object's predicted resources
list: a weapon's lists its models' bitmaps only, so its first shot read
13 textures in one frame (Hang 'Em High's route on the console, frame
310: 105 ms of effects). Preloaded textures are the least recently used,
so one never drawn is the first evicted */
#ifdef HALO_DC_PRELOAD_FIRST_SIGHT
/* (build.py --preload-first-sight, phase N60: the structure's and the
multiplayer items' textures read first, the sprites last, and video memory
filled to this reserve: a texture first drawn in play frees the least
recently drawn, as it would anyway) */
#define PRELOAD_RESERVE (HALO_DC_PRELOAD_FIRST_SIGHT * 1024)
/* (and the heap too: a resident converted texture takes main memory as well, so Putput at 4 views, whose
textures are many and small, read 203 KB of heap free once it filled video memory, under the project plan's 384 KB
floor for four players: the preload stops where the heap would pass this) */
#define PRELOAD_HEAP_MINIMUM (512 * 1024)

unsigned long halo_dc_heap_free(void); /* dc_bench.c: the heap's free bytes, as the bench line's heap_free_kb */
#define preload_heap_free halo_dc_heap_free

void halo_dc_predict_structure(void); /* objects.c's port: */
void halo_dc_predict_netgame_items(void); /* objects.c's port: */
#else
#define PRELOAD_RESERVE (512 * 1024)
#endif

void halo_dc_predict_placed_objects(void); /* objects.c's port: */

/* SK (build.py --sky-preload-skip): the map-start preload does not read a bitmap only a baked sky's shaders use
(DC_DCMAP_BITMAP_SKY_ONLY, set by the converter), which the dome in the sky's place never samples: Damnation's 221 KB
of video memory and about 0.13 s of its load. Not with --sky-panorama-clouds (the clouds are drawn over the dome),
and not in the dome's A/B build (a window has the dome off) */
#if defined(HALO_DC_SKY_PRELOAD_SKIP) && defined(HALO_DC_SKY_PANORAMA) && !defined(HALO_DC_SKY_PANORAMA_CLOUDS)
#define SKY_PRELOAD_SKIP 1
#endif

static struct
{
	BOOL preloading, done;
	unsigned long loaded, bytes, skipped;
#ifdef SKY_PRELOAD_SKIP
	unsigned long sky_skipped, sky_bytes;
#endif
	/* (phase FPR: other view counts' first-person atlases, each once: a tag is predicted by several objects) */
	unsigned long fp_skipped, fp_bytes;
	const struct dc_dcmap_bitmap *fp_seen[8];
} preload;

#if defined(HALO_DC_PRELOAD_FIRST_SIGHT) && defined(HALO_DC_NATIVE_HUD)
int dc_native_hud_has_record(unsigned tag_index, unsigned bitmap_index); /* dc_native_hud.c */
#endif

static void preload_bitmap(const struct dc_dcmap_bitmap *record)
{
	unsigned long size = (record->size + 31) & ~31UL;
#ifdef MIP_DROP_BUILT
	unsigned long without_top = mip_drop_mode() && !mip_drop_keeps(record) ? dc_dcmap_bitmap_size_without_top(record) : 0;

	if (without_top)
		size = (without_top + 31) & ~31UL;
#endif

#ifdef SKY_PRELOAD_SKIP
	/* (SK: a bitmap only a baked sky's shaders use; the dome is drawn in the sky's place, so nothing ever samples it) */
	if (record->flags & DC_DCMAP_BITMAP_SKY_ONLY)
	{
		preload.sky_skipped++;
		preload.sky_bytes += size;
		return;
	}
#endif

	/* (phase FPR: a redesigned first person's atlas of another view count than the game's is never drawn in it) */
	if (record->flags & (DC_DCMAP_BITMAP_FP_1VIEW | DC_DCMAP_BITMAP_FP_2VIEW | DC_DCMAP_BITMAP_FP_34VIEW))
	{
		int windows = main_get_window_count();
		unsigned views = windows <= 1 ? DC_DCMAP_BITMAP_FP_1VIEW : windows == 2 ? DC_DCMAP_BITMAP_FP_2VIEW :
			DC_DCMAP_BITMAP_FP_34VIEW;

		if (!(record->flags & views))
		{
			unsigned long seen;

			for (seen = 0; seen < preload.fp_skipped && seen < 8 && preload.fp_seen[seen] != record; seen++)
				;
			if (seen == preload.fp_skipped && seen < 8)
			{
				preload.fp_seen[preload.fp_skipped++] = record;
				preload.fp_bytes += size;
			}
			return;
		}
	}

#if defined(HALO_DC_PRELOAD_FIRST_SIGHT) && defined(HALO_DC_NATIVE_HUD)
	/* (the HUD's art is the atlas's: dc_native_hud.c) */
	if (dc_native_hud_has_record(record->tag_index, record->bitmap_index))
		return;
#endif

	if (dc_pvr_texture_memory_available() < size + PRELOAD_RESERVE
#ifdef HALO_DC_PRELOAD_FIRST_SIGHT
		|| preload_heap_free() < PRELOAD_HEAP_MINIMUM
#endif
		)
	{
#ifdef HALO_DC_TEXTURE_LOG
		extern char *tag_get_name(long tag_index); /* cache_files.c */

		printf("halo: texture-log: skipped c=%u %ux%u kb=%lu %s#%u\n", record->bitmap_class, record->width,
			record->height, size / 1024, tag_get_name((long)((unsigned long)record->tag_salt << 16 | record->tag_index)),
			record->bitmap_index);
#endif
		preload.skipped++;
		return;
	}
	if (converted_get(record))
	{
		preload.loaded++;
		preload.bytes += size;
	}
}

void halo_dc_converted_bitmap_predict(long tag_index, long bitmap_index)
{
	const struct dc_dcmap_bitmap *record;

	if (!preload.preloading || !converted.open || bitmap_index < 0 || bitmap_index > 0xFFFF)
		return;
	record = dc_dcmap_find_bitmap(&converted.map, tag_index, (int)bitmap_index, 0);
#ifdef HALO_DC_PRELOAD_FIRST_SIGHT
	/* (and every other bitmap of its tag: a predicted resource names one, and a
	sequence's others, as the first person's counter digits, were each read at
	their first sight) */
	if (record)
	{
		const struct dc_dcmap_bitmap *first = record, *end = converted.map.bitmaps + converted.map.bitmap_count;

		while (first > converted.map.bitmaps && first[-1].tag_index == record->tag_index)
			first--;
		for (; first < end && first->tag_index == record->tag_index; first++)
			preload_bitmap(first);
	}
#else
	if (record)
		preload_bitmap(record);
#endif
}

static void preload_reset(void)
{
	preload.done = FALSE;
}

/* (each present: once a map, at its first) */
static void preload_frame(void)
{
	unsigned long loads = converted.loads, index;

	if (preload.done || !converted.open)
		return;
	preload.done = TRUE;
	preload.preloading = TRUE;
#ifdef HALO_DC_TEXTURE_COUNT
	texture_count.preloading = 1;
#endif
#ifdef MIP_DROP_BUILT
	if (!mip_drop.marked)
	{
		mip_drop.marked = TRUE;
		halo_dc_first_person_bitmaps_keep();
	}
	{
		unsigned long kept = 0, kept_bytes = 0;

		for (index = 0; index < mip_drop.keep_count; index++)
		{
			if (mip_drop.keep[index] && dc_dcmap_bitmap_size_without_top(&converted.map.bitmaps[index]))
			{
				kept++;
				kept_bytes += converted.map.bitmaps[index].size;
			}
		}
		platform_log("PVR: mip drop: the preload at frame %lu, %d views: %s; %lu mipmapped bitmaps keep their largest "
			"level (the first person's, %lu KB)", (unsigned long)device.frame, (int)main_get_window_count(),
			mip_drop_mode() ? "on" : "off", kept, kept_bytes / 1024);
	}
#endif
#ifdef HALO_DC_TEXTURE_LOG
	texture_log_preloading = 1;
#endif
	preload.loaded = preload.bytes = preload.skipped = 0;
	preload.fp_skipped = preload.fp_bytes = 0;
#ifdef SKY_PRELOAD_SKIP
	preload.sky_skipped = preload.sky_bytes = 0;
#endif
#ifdef HALO_DC_TEXTURE_LOG
#define TEXTURE_LOG_GROUP(name) printf("halo: texture-log: group %s: %lu read, %lu KB, %lu skipped, %lu KB free\n", \
		name, converted.loads - loads, preload.bytes / 1024, preload.skipped, dc_pvr_texture_memory_available() / 1024)
#else
#define TEXTURE_LOG_GROUP(name)
#endif
#ifdef HALO_DC_PRELOAD_FIRST_SIGHT
	halo_dc_predict_structure();
	TEXTURE_LOG_GROUP("structure");
	halo_dc_predict_netgame_items();
	TEXTURE_LOG_GROUP("items");
	/* (every other bitmap of a tag already drawn: the first person's counter
	digits, a sequence's frames) */
	for (index = 0; index < texture_entry_count; index++)
	{
		const struct dc_dcmap_bitmap *record = texture_entries[index].record, *other;

		if (!record || !texture_entries[index].pvr.texels)
			continue;
		for (other = record; other > converted.map.bitmaps && other[-1].tag_index == record->tag_index; other--)
			;
		for (; other < converted.map.bitmaps + converted.map.bitmap_count && other->tag_index == record->tag_index;
			other++)
		{
			preload_bitmap(other);
		}
	}
	TEXTURE_LOG_GROUP("siblings");
#endif
	halo_dc_predict_placed_objects();
	TEXTURE_LOG_GROUP("placed");
	for (index = 0; index < converted.map.bitmap_count; index++)
	{
		if (converted.map.bitmaps[index].bitmap_class == DC_DCMAP_CLASS_SPRITE)
			preload_bitmap(&converted.map.bitmaps[index]);
	}
#ifdef HALO_DC_PRELOAD_FIRST_SIGHT
	TEXTURE_LOG_GROUP("sprites");
	/* (then the rest of the map's textures while there is room: the effects'
	contrails, lens flares and decals, and the game type's flag, which nothing
	predicts; a map with room left holds every texture it has) */
	for (index = 0; index < converted.map.bitmap_count; index++)
	{
		if (converted.map.bitmaps[index].bitmap_class != DC_DCMAP_CLASS_SPRITE &&
			!(converted.map.bitmaps[index].flags & DC_DCMAP_BITMAP_SHARED))
		{
			preload_bitmap(&converted.map.bitmaps[index]);
		}
	}
#endif
	preload.preloading = FALSE;
#ifdef HALO_DC_TEXTURE_LOG
	texture_log_preloading = 0;
#endif
#ifdef HALO_DC_TEXTURE_COUNT
	texture_count.preloading = 0;
#endif
#ifdef SKY_PRELOAD_SKIP
	platform_log("PVR: %lu bitmaps (%lu KB) only the baked sky uses not preloaded", preload.sky_skipped,
		preload.sky_bytes / 1024);
#endif
	if (preload.fp_skipped)
		platform_log("PVR: %lu first-person atlases of other view counts (%lu KB) not preloaded", preload.fp_skipped,
			preload.fp_bytes / 1024);
	platform_log("PVR: the placed objects' textures and the sprites preloaded: %lu read (%lu KB), %lu left to "
		"their first draw (video memory short); %lu KB free", converted.loads - loads, preload.bytes / 1024, preload.skipped,
		dc_pvr_texture_memory_available() / 1024);
}

#ifdef HALO_DC_TEXTURE_COUNT
/* PROBE (build.py --texture-count, phase N82): each frame the converted textures it drew (the entries it bound,
each texture once), and every 60 frames a line of their mean and most, what is resident and free, and what the
interval read in play (the preload's reads left out), evicted, failed to find room for and loaded without its
largest mip level */
static void texture_count_frame(void)
{
	unsigned long index, drawn = 0, resident = 0;

	if (!converted.open)
		return;
	for (index = 0; index < texture_entry_count; index++)
	{
		const struct texture_entry *entry = &texture_entries[index];

		if (!entry->record || !entry->pvr.texels)
			continue;
		resident += entry->bytes;
		if (entry->last_used == device.frame)
			drawn += entry->bytes;
	}
	texture_count.frames++;
	texture_count.drawn_sum_kb += drawn / 1024;
	if (drawn > texture_count.drawn_max)
		texture_count.drawn_max = drawn;
	if (texture_count.frames < 60)
		return;
	printf("halo: texture-count: f=%lu views=%d mode=%d drawn_kb=%lu drawn_max_kb=%lu resident_kb=%lu free_kb=%lu "
		"reads=%lu read_kb=%lu evicted=%lu failed=%lu dropped=%lu dropped_kb=%lu promoted=%lu\n",
		(unsigned long)device.frame, (int)main_get_window_count(),
#ifdef MIP_DROP_BUILT
		mip_drop.mode,
#else
		0,
#endif
		texture_count.drawn_sum_kb / texture_count.frames, texture_count.drawn_max / 1024, resident / 1024,
		dc_pvr_texture_memory_available() / 1024, texture_count.reads, texture_count.read_bytes / 1024,
		textures_evicted - texture_count.evicted_at, stats.textures_failed - texture_count.failed_at,
#ifdef MIP_DROP_BUILT
		mip_drop.drops - texture_count.drops_at, (mip_drop.dropped_bytes - texture_count.dropped_at) / 1024,
		mip_drop.promotions - texture_count.promotions_at
#else
		0UL, 0UL, 0UL
#endif
		);
	texture_count.frames = texture_count.drawn_sum_kb = texture_count.drawn_max = 0;
	texture_count.reads = texture_count.read_bytes = 0;
	texture_count.evicted_at = textures_evicted;
	texture_count.failed_at = stats.textures_failed;
#ifdef MIP_DROP_BUILT
	texture_count.drops_at = mip_drop.drops;
	texture_count.dropped_at = mip_drop.dropped_bytes;
	texture_count.promotions_at = mip_drop.promotions;
#endif
}
#endif

#ifdef HALO_DC_GLYPH_CACHE_CODE
/* the character cache's new rows converted into the kept texels and the texture's video memory written
again (twiddled): the same texels a whole conversion would make (xgpu_dc_texture_convert of rows is the
whole's rows), without the conversion of the rest. FALSE: the whole is converted as before */
static BOOL glyph_update_now(struct texture_entry *entry, const struct xgpu_texture_description *description,
	const unsigned char *texels, const D3DCOLOR *palette);
static BOOL glyph_update(struct texture_entry *entry, const struct xgpu_texture_description *description,
	const unsigned char *texels, const D3DCOLOR *palette)
{
#ifdef HALO_DC_HUD_GLYPH_COUNT
	unsigned long long start = microseconds();
	BOOL updated = glyph_update_now(entry, description, texels, palette);

	glyph_uploads++;
	glyph_upload_us += (unsigned long)(microseconds() - start);
	return updated;
#else
	return glyph_update_now(entry, description, texels, palette);
#endif
}

static BOOL glyph_update_now(struct texture_entry *entry, const struct xgpu_texture_description *description,
	const unsigned char *texels, const D3DCOLOR *palette)
{
	short y0, y1;

	if (!glyph_buffer_valid || description->levels != 1 || description->width != GLYPH_SIZE ||
		description->height != GLYPH_SIZE || xgpu_dc_texture_format(description) != glyph_buffer_format ||
		!entry->pvr.texels || entry->pvr.width != GLYPH_SIZE || entry->pvr.height != GLYPH_SIZE)
		return FALSE;
	if (!halo_dc_text_cache_take_dirty(&y0, &y1) || y0 < 0 || y1 > GLYPH_SIZE || y1 <= y0)
		return FALSE;
#ifdef HALO_DC_HUD_GLYPH_COUNT
	glyph_upload_rows += (unsigned long)(y1 - y0);
#endif
#ifdef HALO_DC_GLYPH_DEFER
	/* (the rows' old texels out of the sums) */
	{
		unsigned long old_sums[4] = { 0, 0, 0, 0 }, channel;

		texture_sums(old_sums, glyph_buffer + (unsigned long)y0 * GLYPH_SIZE, (unsigned long)(y1 - y0) * GLYPH_SIZE,
			glyph_buffer_format);
		for (channel = 0; channel < 4; channel++)
			glyph_sums[channel] -= old_sums[channel];
	}
#endif
	if (!xgpu_dc_texture_convert_rows(description, 0, texels, palette, GLYPH_SIZE, GLYPH_SIZE, glyph_buffer_format,
		glyph_buffer, (unsigned long)y0, (unsigned long)y1))
	{
#ifdef HALO_DC_GLYPH_DEFER
		/* (the kept texels no longer known: the whole converted, its sums made again) */
		glyph_buffer_valid = FALSE;
#endif
		return FALSE;
	}
#ifdef HALO_DC_GLYPH_CACHE_CHECK
	{
		static unsigned short whole[GLYPH_SIZE * GLYPH_SIZE];

		if (xgpu_dc_texture_convert(description, 0, texels, palette, GLYPH_SIZE, GLYPH_SIZE, glyph_buffer_format, whole) &&
			memcmp(whole, glyph_buffer, sizeof(whole)))
		{
			if (!glyph_stats[4]++)
				printf("halo: glyph cache check: rows %d-%d: the kept texels differ from a whole conversion\n", y0, y1);
		}
		glyph_stats[2]++;
	}
#endif
#ifdef HALO_DC_GLYPH_DEFER
	texture_sums(glyph_sums, glyph_buffer + (unsigned long)y0 * GLYPH_SIZE, (unsigned long)(y1 - y0) * GLYPH_SIZE,
		glyph_buffer_format);
	texture_average_of_sums(entry, glyph_sums, GLYPH_SIZE * GLYPH_SIZE);
	if (!dc_pvr_texture_reload_twiddled_rows(&entry->pvr, glyph_buffer, (unsigned long)y0, (unsigned long)y1))
		dc_pvr_texture_reload_twiddled(&entry->pvr, glyph_buffer);
#else
	texture_average(entry, glyph_buffer, GLYPH_SIZE * GLYPH_SIZE, glyph_buffer_format);
	dc_pvr_texture_reload_twiddled(&entry->pvr, glyph_buffer);
#endif
	return TRUE;
}

#ifdef HALO_DC_GLYPH_DEFER
/* the character cache's upload left for present: TRUE (its checksum may be taken as the texels'), or FALSE as
glyph_update's (the whole converted now, as before) */
static BOOL glyph_defer(struct texture_entry *entry, const struct xgpu_texture_description *description,
	const unsigned char *texels, const D3DCOLOR *palette)
{
	if (!glyph_buffer_valid || description->levels != 1 || description->width != GLYPH_SIZE ||
		description->height != GLYPH_SIZE || xgpu_dc_texture_format(description) != glyph_buffer_format ||
		!entry->pvr.texels || entry->pvr.width != GLYPH_SIZE || entry->pvr.height != GLYPH_SIZE)
		return FALSE;
	glyph_pending = entry;
	glyph_pending_data = entry->data;
	glyph_pending_description = *description;
	glyph_pending_texels = texels;
	glyph_pending_palette = palette;
	return TRUE;
}

#ifdef HALO_DC_GLYPH_DEFER_CHECK
/* (build.py --glyph-defer-check) after each upload: the texture's video memory against KOS's whole twiddle of the
kept texels (what the uploads before the switch wrote), and the average kept by sums against one counted whole */
static unsigned long glyph_check_counts[4]; /* uploads checked, video memory differs, average differs, notes */
static void glyph_defer_check(struct texture_entry *entry)
{
	static unsigned short whole[GLYPH_SIZE * GLYPH_SIZE];
	float average[4];
	BOOL memory_differs, average_differs;

	dc_pvr_twiddle_into(glyph_buffer, whole, GLYPH_SIZE, GLYPH_SIZE);
	memory_differs = memcmp(whole, (const void *)entry->pvr.texels, sizeof(whole)) != 0;
	memcpy(average, entry->average, sizeof(average));
	texture_average(entry, glyph_buffer, GLYPH_SIZE * GLYPH_SIZE, glyph_buffer_format);
	average_differs = memcmp(average, entry->average, sizeof(average)) != 0;
	glyph_check_counts[0]++;
	glyph_check_counts[1] += memory_differs;
	glyph_check_counts[2] += average_differs;
	if ((memory_differs || average_differs) && glyph_check_counts[3]++ < 4)
		dc_bench_route_note("glyph-defer-check: f=%lu video memory %s, average %s", (unsigned long)device.frame,
			memory_differs ? "DIFFERS" : "the same", average_differs ? "DIFFERS" : "the same");
	if (glyph_check_counts[0] % 50 == 1)
		dc_bench_route_note("glyph-defer-check: %lu uploads checked, video memory differs %lu, average differs %lu",
			glyph_check_counts[0], glyph_check_counts[1], glyph_check_counts[2]);
}
#endif

/* at present, before the PVR is given the frame: the rows written since the last upload, uploaded */
static void glyph_upload_pending(void)
{
	struct texture_entry *entry = glyph_pending;

	if (!entry)
		return;
	glyph_pending = NULL;
	/* (the entry given to another texture, or freed, since: converted whole when next drawn) */
	if (entry->data != glyph_pending_data || !entry->pvr.texels || entry->record)
		return;
	if (!glyph_update(entry, &glyph_pending_description, glyph_pending_texels, glyph_pending_palette) &&
		!glyph_buffer_valid)
	{
		/* (the rows' conversion refused: the whole converted into the same video memory, which this frame's lists
		name) */
		if (xgpu_dc_texture_convert(&glyph_pending_description, 0, glyph_pending_texels, glyph_pending_palette,
			GLYPH_SIZE, GLYPH_SIZE, glyph_buffer_format, glyph_buffer))
		{
			glyph_sums[0] = glyph_sums[1] = glyph_sums[2] = glyph_sums[3] = 0;
			texture_sums(glyph_sums, glyph_buffer, GLYPH_SIZE * GLYPH_SIZE, glyph_buffer_format);
			texture_average_of_sums(entry, glyph_sums, GLYPH_SIZE * GLYPH_SIZE);
			dc_pvr_texture_reload_twiddled(&entry->pvr, glyph_buffer);
			glyph_buffer_valid = TRUE;
		}
	}
#ifdef HALO_DC_GLYPH_DEFER_CHECK
	if (glyph_buffer_valid)
		glyph_defer_check(entry);
#endif
}
#endif
#endif

/* the texture of stage `stage`, loaded or converted, NULL if it has none */
static struct texture_entry *texture_get(int stage, struct xgpu_texture_description *description)
{
	D3DBaseTexture *texture = device.textures[stage];
	DWORD palette = device.palettes[stage] ? device.palettes[stage]->Data : 0;
	const unsigned char *texels;
	const struct dc_dcmap_bitmap *record;
	struct texture_entry *entry = NULL, *free_entry = NULL;
	unsigned long checksum, index;
#ifdef HALO_DC_GLYPH_CACHE_CODE
	BOOL glyph;
#endif

	if (!texture || !texture->Data)
		return NULL;
	xgpu_texture_describe(texture->Format, texture->Size, description);
	record = converted_record(texture);
	if (record)
		return converted_get(record);
	texels = (const unsigned char *)PLATFORM_PHYSICAL_TO_VIRTUAL(texture->Data);
	if (!xbox_memo_ready)
	{
		memset(xbox_memo, 0xff, sizeof(xbox_memo));
		xbox_memo_ready = 1;
	}
	{
		uint16_t hint_index = xbox_memo[(texture->Data >> 5) & (XBOX_MEMO_SLOTS - 1)];

		if (hint_index != NO_ENTRY && hint_index < texture_entry_count)
		{
			struct texture_entry *hint = &texture_entries[hint_index];

			if (!hint->record && hint->data == texture->Data && hint->format == texture->Format &&
				hint->size == texture->Size && hint->palette == palette)
			{
				entry = hint;
			}
		}
	}
	/* (its texels checksummed once a frame: the glyph cache gains characters
	as text is drawn, a texture drawn every draw would cost a read of all of
	it each time) */
#ifdef HALO_DC_GLYPH_CACHE_CODE
	/* (the character cache's: its writes' count, not its texels) */
	glyph = GLYPH_CACHE_ON && (const void *)texture == halo_dc_text_cache_texture && halo_dc_text_cache_texture;
	glyph_texels = glyph ? texels : NULL;
#ifdef HALO_DC_GLYPH_CACHE_CHECK
	if (((const void *)texture == halo_dc_text_cache_texture || (description->width == GLYPH_SIZE && description->height == GLYPH_SIZE)) &&
		glyph_stats[5]++ < 6)
		printf("halo: glyph cache check: a texture %lux%lu linear %d format %08lx at %p, the character cache's texels at %p (%s)\n",
			description->width, description->height, (int)description->linear, (unsigned long)description->format,
			(void const *)texels, halo_dc_text_cache_texels, glyph ? "the same" : "not the same");
#endif
	if (glyph)
	{
		checksum = 0x9e3779b9UL + halo_dc_text_cache_serial * 16777619UL;
#ifdef HALO_DC_GLYPH_CACHE_CHECK
		glyph_stats[0]++;
		if (entry && entry->checksum == checksum)
		{
			/* (nothing written since it was converted: its texels' checksum is the same as then) */
			unsigned long real = texture_checksum(texels, xgpu_texture_level_offset(description, 1));

			glyph_stats[1]++;
			if (!entry->real_checksum_valid)
			{
				entry->real_checksum = real;
				entry->real_checksum_valid = TRUE;
			}
			else if (entry->real_checksum != real && !glyph_stats[3]++)
				printf("halo: glyph cache check: the texels changed with no write counted\n");
			if (glyph_stats[0] % 2000 == 1)
				printf("halo: glyph cache check: %lu gets, %lu on the count, %lu rows converted, %lu changed unseen, %lu rows wrong\n",
					glyph_stats[0], glyph_stats[1], glyph_stats[2], glyph_stats[3], glyph_stats[4]);
		}
		else if (entry)
			entry->real_checksum_valid = FALSE;
#endif
	}
	else
#endif
	checksum = entry && entry->checked_frame == device.frame ? entry->checksum :
		texture_checksum(texels, xgpu_texture_level_offset(description, 1));
	for (index = 0; !entry && index < texture_entry_count; index++)
	{
		struct texture_entry *candidate = &texture_entries[index];

		if (!candidate->record && candidate->data == texture->Data && candidate->format == texture->Format &&
			candidate->size == texture->Size && candidate->palette == palette)
		{
			entry = candidate;
			break;
		}
		if (!candidate->pvr.texels && !candidate->failed && !free_entry)
			free_entry = candidate;
	}
#ifdef HALO_DC_GLYPH_CACHE_CODE
	if (glyph && entry && entry->pvr.texels && entry->checksum != checksum &&
#ifdef HALO_DC_GLYPH_DEFER
		glyph_defer(entry, description, texels, palette ? (const D3DCOLOR *)PLATFORM_PHYSICAL_TO_VIRTUAL(palette) : NULL))
#else
		glyph_update(entry, description, texels, palette ? (const D3DCOLOR *)PLATFORM_PHYSICAL_TO_VIRTUAL(palette) : NULL))
#endif
	{
		entry->checksum = checksum;
#ifdef HALO_DC_GLYPH_CACHE_CHECK
		entry->real_checksum_valid = FALSE;
#endif
	}
#endif
	if (entry && entry->checksum != checksum)
		texture_entry_free(entry);
	if (!entry)
	{
		if (!free_entry && texture_entry_count < TEXTURE_ENTRY_COUNT)
			free_entry = &texture_entries[texture_entry_count++];
		HIGHWATER("texture_entries", texture_entry_count);
		if (!free_entry)
		{
			/* the least recently drawn makes room */
			for (index = 0; index < texture_entry_count; index++)
			{
				if (!free_entry || texture_entries[index].last_used < free_entry->last_used)
					free_entry = &texture_entries[index];
			}
		}
		texture_entry_free(free_entry);
		entry = free_entry;
		entry->record = NULL;
		entry->data = texture->Data;
		entry->format = texture->Format;
		entry->size = texture->Size;
		entry->palette = palette;
		entry->failed = FALSE;
	}
	entry->last_used = device.frame;
	entry->checked_frame = device.frame;
	xbox_memo[(texture->Data >> 5) & (XBOX_MEMO_SLOTS - 1)] = (uint16_t)(entry - texture_entries);
	entry->coordinate_scale[0] = description->linear ? 1.0f / (float)description->width : 1.0f;
	entry->coordinate_scale[1] = description->linear ? 1.0f / (float)description->height : 1.0f;
	if (entry->failed && entry->failed_frame + TEXTURE_RETRY_FRAMES < device.frame)
		entry->failed = FALSE;
	if (!entry->pvr.texels && !entry->failed)
	{
		dc_bench_begin(DC_BENCH_TEXTURES);
		entry->checksum = checksum;
		if (!texture_convert(entry, description, texels,
			palette ? (const D3DCOLOR *)PLATFORM_PHYSICAL_TO_VIRTUAL(palette) : NULL))
		{
			entry->failed = TRUE;
			entry->failed_frame = device.frame;
			stats.textures_failed++;
			dc_bench_add(DC_BENCH_TEXTURES_REFUSED, 1);
		}
		dc_bench_end(DC_BENCH_TEXTURES);
	}
	return entry->pvr.texels ? entry : NULL;
}

/* ---------- the polygon state */

static unsigned char source_blend(DWORD blend)
{
	switch (blend)
	{
	case D3DBLEND_ZERO: return DC_PVR_BLEND_ZERO;
	case D3DBLEND_SRCALPHA: case D3DBLEND_SRCALPHASAT: return DC_PVR_BLEND_SOURCE_ALPHA;
	case D3DBLEND_INVSRCALPHA: return DC_PVR_BLEND_INVERSE_SOURCE_ALPHA;
	case D3DBLEND_DESTALPHA: return DC_PVR_BLEND_DESTINATION_ALPHA;
	case D3DBLEND_INVDESTALPHA: return DC_PVR_BLEND_INVERSE_DESTINATION_ALPHA;
	case D3DBLEND_DESTCOLOR: return DC_PVR_BLEND_OTHER_COLOR;
	case D3DBLEND_INVDESTCOLOR: return DC_PVR_BLEND_INVERSE_OTHER_COLOR;
	/* (the source's own color, and constant colors: the PVR has neither) */
	default: return DC_PVR_BLEND_ONE;
	}
}

static unsigned char destination_blend(DWORD blend)
{
	switch (blend)
	{
	case D3DBLEND_ONE: return DC_PVR_BLEND_ONE;
	case D3DBLEND_SRCCOLOR: return DC_PVR_BLEND_OTHER_COLOR;
	case D3DBLEND_INVSRCCOLOR: return DC_PVR_BLEND_INVERSE_OTHER_COLOR;
	case D3DBLEND_SRCALPHA: case D3DBLEND_SRCALPHASAT: return DC_PVR_BLEND_SOURCE_ALPHA;
	case D3DBLEND_INVSRCALPHA: return DC_PVR_BLEND_INVERSE_SOURCE_ALPHA;
	case D3DBLEND_DESTALPHA: return DC_PVR_BLEND_DESTINATION_ALPHA;
	case D3DBLEND_INVDESTALPHA: return DC_PVR_BLEND_INVERSE_DESTINATION_ALPHA;
	/* (the destination's own color, and constant colors) */
	case D3DBLEND_DESTCOLOR: return DC_PVR_BLEND_ONE;
	default: return DC_PVR_BLEND_ZERO;
	}
}

/* the depth comparison of 1/w, larger nearer, for Direct3D's of z */
static unsigned char depth_compare(DWORD function)
{
	switch (function)
	{
	case D3DCMP_NEVER: return DC_PVR_DEPTH_NEVER;
	case D3DCMP_LESS: return DC_PVR_DEPTH_GREATER;
	case D3DCMP_EQUAL: return DC_PVR_DEPTH_EQUAL;
	case D3DCMP_LESSEQUAL: return DC_PVR_DEPTH_GREATER_EQUAL;
	case D3DCMP_GREATER: return DC_PVR_DEPTH_LESS;
	case D3DCMP_NOTEQUAL: return DC_PVR_DEPTH_NOT_EQUAL;
	case D3DCMP_GREATEREQUAL: return DC_PVR_DEPTH_LESS_EQUAL;
	default: return DC_PVR_DEPTH_ALWAYS;
	}
}

static unsigned char cull_mode(void)
{
	DWORD cull = D3D__RenderState[D3DRS_CULLMODE];

	if (cull == D3DCULL_NONE)
		return DC_PVR_CULL_NONE;
	/* Direct3D culls the winding named, on the screen */
	return cull == D3DCULL_CW ? DC_PVR_CULL_CLOCKWISE : DC_PVR_CULL_COUNTER_CLOCKWISE;
}

/* the primary texture stage: the first that fetches a 2D texture */
static int primary_stage(void)
{
	DWORD modes = D3D__RenderState[D3DRS_PSTEXTUREMODES];
	int stage;

	for (stage = 0; stage < 4; stage++)
	{
		unsigned long mode = (modes >> (5 * stage)) & 0x1f;

		if ((mode == 0x01 || mode == 0x02) && device.textures[stage])
			return stage;
	}
	return -1;
}

static void state_make(struct dc_pvr_state *state, const struct dc_pvr_texture *texture, int stage)
{
	BOOL blend = D3D__RenderState[D3DRS_ALPHABLENDENABLE] &&
		!(D3D__RenderState[D3DRS_SRCBLEND] == D3DBLEND_ONE && D3D__RenderState[D3DRS_DESTBLEND] == D3DBLEND_ZERO);
	BOOL alpha_test = D3D__RenderState[D3DRS_ALPHATESTENABLE] && D3D__RenderState[D3DRS_ALPHAFUNC] != D3DCMP_ALWAYS;
	BOOL depth = D3D__RenderState[D3DRS_ZENABLE] != 0;

	memset(state, 0, sizeof(*state));
	if (blend)
	{
		state->list = DC_PVR_LIST_TRANSLUCENT;
		state->source_blend = source_blend(D3D__RenderState[D3DRS_SRCBLEND]);
		state->destination_blend = destination_blend(D3D__RenderState[D3DRS_DESTBLEND]);
	}
	else
	{
		state->list = alpha_test ? DC_PVR_LIST_PUNCH_THROUGH : DC_PVR_LIST_OPAQUE;
		state->source_blend = alpha_test ? DC_PVR_BLEND_SOURCE_ALPHA : DC_PVR_BLEND_ONE;
		state->destination_blend = alpha_test ? DC_PVR_BLEND_INVERSE_SOURCE_ALPHA : DC_PVR_BLEND_ZERO;
		if (alpha_test)
			dc_pvr_alpha_reference(D3D__RenderState[D3DRS_ALPHAREF] & 0xff);
	}
	state->depth_compare = depth ? depth_compare(D3D__RenderState[D3DRS_ZFUNC]) : DC_PVR_DEPTH_ALWAYS;
	state->depth_write = depth && D3D__RenderState[D3DRS_ZWRITEENABLE];
	state->cull = cull_mode();
	if (texture)
	{
		DWORD address_u = D3D__TextureState[stage][D3DTSS_ADDRESSU];
		DWORD address_v = D3D__TextureState[stage][D3DTSS_ADDRESSV];

		state->texture = *texture;
		state->bilinear = D3D__TextureState[stage][D3DTSS_MAGFILTER] != D3DTEXF_POINT ||
			D3D__TextureState[stage][D3DTSS_MINFILTER] != D3DTEXF_POINT;
		state->clamp_u = address_u == D3DTADDRESS_CLAMP || address_u == D3DTADDRESS_BORDER ||
			address_u == D3DTADDRESS_CLAMPTOEDGE;
		state->clamp_v = address_v == D3DTADDRESS_CLAMP || address_v == D3DTADDRESS_BORDER ||
			address_v == D3DTADDRESS_CLAMPTOEDGE;
		state->mirror_u = address_u == D3DTADDRESS_MIRROR;
		state->mirror_v = address_v == D3DTADDRESS_MIRROR;
	}
}

/* ---------- drawing: the placeholder

The console draws nothing of its own here (the project plan D1): the native paths
(dc_xbox_native.c) take every draw of a material type the runtime has,
before it reaches the device. A draw that does reach it is of no type the
runtime has, and is drawn flat magenta: its positions through its program's
own rows into clip space where the program has them (program_position_rows:
a skinned program's are not known, and such a draw is counted and not
drawn), its triangles as the primitive makes them (lines and points not
drawn), each wholly in front of the near plane, in the draw's list with its
depth test, opaque. Each program's first such draw is said on the serial
log with the game's call that made it, and every one is counted in the
bench line's fallbacks. */

#define PLACEHOLDER_COLOR 0xffff00ffUL
/* (a batch of triangles sent at once) */
#define PLACEHOLDER_BATCH 64

static struct dc_pvr_vertex placeholder_triangles[PLACEHOLDER_BATCH * 3] __attribute__((aligned(32)));
static unsigned long placeholder_count;
static struct dc_pvr_state placeholder_state;
/* (programs said, by number; and draws of unknown positions said) */
static unsigned char placeholder_told[VERTEX_PROGRAM_SLOTS / 8 + 1];
static void *draw_caller; /* (the game's call: D3DDevice_DrawVertices', _DrawIndexedVertices' or _End's) */
static void device_census_add(void *caller, unsigned long vertices, unsigned long long elapsed);

/* (one frame's placeholder draws logged: the frame HALO_DC_TRACE_FRAME names) */
static BOOL trace_frame(void)
{
#ifdef HALO_DC_TRACE_FRAME
	return device.frame == HALO_DC_TRACE_FRAME;
#else
	return FALSE;
#endif
}

static void placeholder_flush(void)
{
	if (!placeholder_count)
		return;
	dc_pvr_kind = DC_PVR_KIND_OTHER; dc_pvr_owner = NULL; /* (the TA census) */
	dc_pvr_triangles(&placeholder_state, placeholder_triangles, placeholder_count);
	stats.triangles += placeholder_count / 3;
	placeholder_count = 0;
}

/* a vertex's position (v0) into the screen by the rows from rows: FALSE
behind the near plane */
static BOOL placeholder_vertex(const float *position, int rows, struct dc_pvr_vertex *out)
{
	const float *scale = device.constants[CONSTANT_BIAS - 38];
	const float *offset = device.constants[CONSTANT_BIAS - 37];
	float clip[4], reciprocal;
	int row;

	for (row = 0; row < 4; row++)
	{
		const float *r = device.constants[rows + row];

		clip[row] = r[0] * position[0] + r[1] * position[1] + r[2] * position[2] + r[3] * position[3];
	}
	if (clip[3] < 1.0e-3f || clip[2] < 0.0f)
		return FALSE;
	reciprocal = 1.0f / clip[3];
	memset(out, 0, sizeof(*out));
	out->x = clip[0] * scale[0] * reciprocal + offset[0] + 0.5f;
	out->y = clip[1] * scale[1] * reciprocal + offset[1] + 0.5f;
	out->z = reciprocal;
	out->argb = PLACEHOLDER_COLOR;
	return TRUE;
}

static void placeholder_triangle(const float *a, const float *b, const float *c, int rows)
{
	struct dc_pvr_vertex *out = &placeholder_triangles[placeholder_count];

	if (!placeholder_vertex(a, rows, &out[0]) || !placeholder_vertex(b, rows, &out[1]) ||
		!placeholder_vertex(c, rows, &out[2]))
	{
		return;
	}
	placeholder_count += 3;
	if (placeholder_count == PLACEHOLDER_BATCH * 3)
		placeholder_flush();
}

/* the draw's state for its placeholder: the draw's list and depth test, no
texture, opaque. FALSE: nothing to draw (another render target, or no
colour written) */
static BOOL placeholder_begin(int *rows)
{
	struct vertex_shader_object *program = current_program();
	unsigned long id = program ? program->id : 0;

	dc_bench_add(DC_BENCH_FALLBACKS, 1);
	stats.draws++;
	if (device.render_target != &device.back_buffer)
	{
		stats.dropped_targets++;
		return FALSE;
	}
	/* (a draw of the frame's alpha alone: nothing for the PVR) */
	if (!(D3D__RenderState[D3DRS_COLORWRITEENABLE] & (D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN |
		D3DCOLORWRITEENABLE_BLUE)))
	{
		return FALSE;
	}
	*rows = program ? program_position_rows(program) : -1;
	if (id < VERTEX_PROGRAM_SLOTS && !(placeholder_told[id / 8] & (1 << (id % 8))))
	{
		placeholder_told[id / 8] |= (unsigned char)(1 << (id % 8));
		platform_log("PVR: a draw of no material type, program %lu, from %p: %s", id, draw_caller,
			*rows >= 0 ? "drawn as the placeholder" : "its positions unknown: not drawn");
	}
	if (trace_frame())
		platform_log("placeholder: program %lu rows %d from %p", id, *rows, draw_caller);
	if (*rows < 0)
		return FALSE;
	state_make(&placeholder_state, NULL, 0);
	memset(&placeholder_state.texture, 0, sizeof(placeholder_state.texture));
	placeholder_state.source_blend = DC_PVR_BLEND_ONE;
	placeholder_state.destination_blend = DC_PVR_BLEND_ZERO;
	placeholder_state.cull = DC_PVR_CULL_NONE;
	placeholder_state.offset_color = FALSE;
	placeholder_state.texture_alpha = FALSE;
	if (placeholder_state.list == DC_PVR_LIST_PUNCH_THROUGH)
		placeholder_state.list = DC_PVR_LIST_OPAQUE;
	placeholder_count = 0;
	device.frame_drawn = TRUE;
	return TRUE;
}

/* a primitive's triangles, of count primitives, by their vertices' positions
(position(context, n): vertex n's v0) */
static void placeholder_primitives(D3DPRIMITIVETYPE type, unsigned long vertex_count, int rows,
	const float *(*position)(void *context, unsigned long vertex, float *scratch), void *context)
{
	float scratch[3][4];
	unsigned long k;

	switch (type)
	{
	case D3DPT_TRIANGLELIST:
		for (k = 0; k + 2 < vertex_count; k += 3)
			placeholder_triangle(position(context, k, scratch[0]), position(context, k + 1, scratch[1]),
				position(context, k + 2, scratch[2]), rows);
		break;
	case D3DPT_TRIANGLESTRIP:
	case D3DPT_QUADSTRIP:
		for (k = 0; k + 2 < vertex_count; k++)
			placeholder_triangle(position(context, k + (k & 1), scratch[0]), position(context, k + 1 - (k & 1), scratch[1]),
				position(context, k + 2, scratch[2]), rows);
		break;
	case D3DPT_TRIANGLEFAN:
	case D3DPT_POLYGON:
		for (k = 1; k + 1 < vertex_count; k++)
			placeholder_triangle(position(context, 0, scratch[0]), position(context, k, scratch[1]),
				position(context, k + 1, scratch[2]), rows);
		break;
	case D3DPT_QUADLIST:
		for (k = 0; k + 3 < vertex_count; k += 4)
		{
			placeholder_triangle(position(context, k, scratch[0]), position(context, k + 1, scratch[1]),
				position(context, k + 2, scratch[2]), rows);
			placeholder_triangle(position(context, k, scratch[0]), position(context, k + 2, scratch[1]),
				position(context, k + 3, scratch[2]), rows);
		}
		break;
	default:
		/* (lines and points: not drawn) */
		stats.dropped_lines++;
		break;
	}
	placeholder_flush();
}

/* a stream draw's vertex: the bound streams' v0, by the draw's indices */
struct stream_draw
{
	unsigned long first;
	const WORD *indices;
	unsigned long minimum;
};

static const float *stream_position(void *context, unsigned long vertex, float *scratch)
{
	const struct stream_draw *draw = (const struct stream_draw *)context;
	unsigned long index = draw->indices ? draw->first + draw->indices[vertex] - draw->minimum : draw->first + vertex;
	float inputs[ATTRIBUTE_COUNT][4];

	vertex_inputs(device.vertex_shader, index, inputs);
	memcpy(scratch, inputs[0], 4 * sizeof(float));
	return scratch;
}

/* a draw no native path took (a vertex buffer's, or Begin/End's): told
once a caller, the first 16. Since the cutover it is drawn as the
placeholder or not at all */
static void unhandled_told(const char *what, int type, unsigned long count, const void *caller)
{
	static const void *told[16];
	int slot;

	for (slot = 0; slot < 16 && told[slot] && told[slot] != caller; slot++)
		;
	if (slot < 16 && !told[slot])
	{
		told[slot] = caller;
		platform_log("GPU: a %s draw (type %d, %lu vertices, from %p) has no native path", what, type, count,
			caller);
	}
}

static void draw_streams(D3DPRIMITIVETYPE type, unsigned long first, unsigned long vertex_count,
	unsigned long primitive_count, const WORD *indices, unsigned long minimum)
{
	struct stream_draw draw;
	unsigned long long start = dc_pvr_census_interval() ? microseconds() : 0;
	unsigned long count;
	int rows;

	(void)vertex_count;
	unhandled_told(indices ? "indexed vertex buffer" : "vertex buffer", (int)type, primitive_count, draw_caller);
	dc_bench_detail_begin(DC_BENCH_DRAWS);
#ifdef HALO_DC_DECAL_Z_BIAS
	decal_bias_sync();
#endif
	if (device.vertex_shader && placeholder_begin(&rows))
	{
		draw.first = first;
		draw.indices = indices;
		draw.minimum = minimum;
		/* (the entries: a list's or strip's indices, or vertices) */
		count = type == D3DPT_TRIANGLELIST ? primitive_count : type == D3DPT_TRIANGLESTRIP ? primitive_count :
			primitive_count;
		placeholder_primitives(type, count, rows, stream_position, &draw);
	}
	if (start)
		device_census_add(draw_caller, vertex_count, microseconds() - start);
	dc_bench_detail_end(DC_BENCH_DRAWS);
}

/* The device census (build.py --ta-census): the device's draws by the game's
call that made them (D3DDevice_DrawVertices', _DrawIndexedVertices' or
_End's caller), their CPU time and vertices, logged with the TA census: the
draws that still cost the SH-4 most, to take native next */
#define DEVICE_CENSUS_CALLERS 48
static struct
{
	void *caller;
	unsigned long draws, vertices;
	unsigned long long microseconds;
} device_census[DEVICE_CENSUS_CALLERS];
static int device_census_count;
static unsigned long device_census_frames;

static void device_census_add(void *caller, unsigned long vertices, unsigned long long elapsed)
{
	int index;

	if (!dc_pvr_census_interval())
		return;
	for (index = 0; index < device_census_count && device_census[index].caller != caller; index++)
		;
	if (index == device_census_count)
	{
		if (device_census_count == DEVICE_CENSUS_CALLERS)
			return;
		memset(&device_census[index], 0, sizeof(device_census[index]));
		device_census[index].caller = caller;
		device_census_count++;
	}
	device_census[index].draws++;
	device_census[index].vertices += vertices;
	device_census[index].microseconds += elapsed;
}

/* at present: every HALO_DC_TA_CENSUS frames, the heaviest callers since */
static void device_census_frame(void)
{
	int shown;

	if (!dc_pvr_census_interval() || ++device_census_frames < (unsigned long)dc_pvr_census_interval())
		return;
	for (shown = 0; shown < 10; shown++)
	{
		int best = -1, index;

		for (index = 0; index < device_census_count; index++)
			if (device_census[index].microseconds && (best < 0 ||
				device_census[index].microseconds > device_census[best].microseconds))
				best = index;
		if (best < 0)
			break;
		printf("halo: device census: %5.2f ms a frame, %4lu draws, %6lu vertices, from %p\n",
			(double)device_census[best].microseconds / 1000.0 / device_census_frames,
			device_census[best].draws / device_census_frames, device_census[best].vertices / device_census_frames,
			device_census[best].caller);
		device_census[best].microseconds = 0;
	}
	device_census_count = 0;
	device_census_frames = 0;
}

void WINAPI D3DDevice_SetStreamSource(UINT stream_number, D3DVertexBuffer *stream_data, UINT stride)
{
	if (stream_number >= 16)
		return;
	device.streams[stream_number].data = stream_data ? stream_data->Data : 0;
	device.streams[stream_number].stride = stride;
	/* port: a converted buffer's GEOM block, read back (dc_geometry.h) */
	if (device.streams[stream_number].data)
	{
		const void *data = (const void *)PLATFORM_PHYSICAL_TO_VIRTUAL(device.streams[stream_number].data);
		const void *read = dc_geometry_device_data(data, stride);

		if (read != data)
			device.streams[stream_number].data = PLATFORM_VIRTUAL_TO_PHYSICAL((unsigned long)read);
	}
}

void WINAPI D3DDevice_SetIndices(D3DIndexBuffer *index_data, UINT base_vertex_index)
{
	device.base_vertex_index = base_vertex_index;
	D3D__IndexData = index_data ? (WORD *)index_data->Data : NULL;
	/* port: a converted part's GEOM block: its device strip (dc_geometry.h) */
	if (D3D__IndexData)
		D3D__IndexData = (WORD *)dc_geometry_device_data(D3D__IndexData, 2);
}

void WINAPI D3DDevice_DrawVertices(D3DPRIMITIVETYPE primitive_type, UINT start_vertex, UINT vertex_count)
{
	if (!vertex_count)
		return;
	draw_caller = __builtin_return_address(0);
	draw_streams(primitive_type, start_vertex, vertex_count, vertex_count, NULL, 0);
}

void WINAPI D3DDevice_DrawIndexedVertices(D3DPRIMITIVETYPE primitive_type, UINT vertex_count, CONST WORD *index_data)
{
	unsigned long minimum = 0xffff, index;

	if (!vertex_count || !index_data)
		return;
	draw_caller = __builtin_return_address(0);
	for (index = 0; index < vertex_count; index++)
	{
		if (index_data[index] < minimum)
			minimum = index_data[index];
	}
	/* (index i is vertex base + i) */
	draw_streams(primitive_type, device.base_vertex_index + minimum, 0, vertex_count, index_data, minimum);
}

/* ---------- immediate mode */

void WINAPI D3DDevice_Begin(D3DPRIMITIVETYPE primitive_type)
{
	device.immediate_active = TRUE;
	device.immediate_type = primitive_type;
	device.immediate_count = 0;
	device.immediate_shared = 0;
	device.immediate_caller = __builtin_return_address(0);
}

/* port: a Begin/End draw of more vertices than this is drawn in pieces as
its vertices come: each piece the primitive's whole triangles, the next
one begun with the vertices they share (a strip's last two, on an even
vertex so its triangles keep their winding; a fan's first and last). Its
vertices, 256 bytes each, grew to the longest such draw: a10's opening
cutscene's decals (rasterizer_decals_draw_batch, a quad list), 256 KB held
for the map (an internal note, "The campaign's heap"). 240 is whole
triangles, quads and lines */
#define IMMEDIATE_PIECE_VERTICES 240

static void immediate_draw_vertices(void);

/* the vertices so far drawn, and those the next piece shares with them
kept */
static void immediate_piece(void)
{
	static BOOL told = FALSE;
	unsigned long count = device.immediate_count, kept = 0;

	if (!told)
	{
		platform_log("GPU: a Begin/End draw of more than %d vertices (type %d, from %p) is drawn in pieces",
			IMMEDIATE_PIECE_VERTICES, (int)device.immediate_type, device.immediate_caller);
		told = TRUE;
	}
	dc_bench_detail_begin(DC_BENCH_DRAWS);
	dc_bench_add(DC_BENCH_VERTICES, count - device.immediate_shared);
	immediate_draw_vertices();
	dc_bench_detail_end(DC_BENCH_DRAWS);
	switch (device.immediate_type)
	{
	case D3DPT_TRIANGLESTRIP:
	case D3DPT_QUADSTRIP:
		/* (count is even: the next piece's first triangle is even, as it was) */
		memmove(device.immediate_vertices[0], device.immediate_vertices[count - 2], 2 * sizeof(device.immediate_vertices[0]));
		kept = 2;
		break;
	case D3DPT_TRIANGLEFAN:
	case D3DPT_POLYGON:
		memmove(device.immediate_vertices[1], device.immediate_vertices[count - 1], sizeof(device.immediate_vertices[0]));
		kept = 2;
		break;
	case D3DPT_LINESTRIP:
		memmove(device.immediate_vertices[0], device.immediate_vertices[count - 1], sizeof(device.immediate_vertices[0]));
		kept = 1;
		break;
	default:
		/* (lists: whole primitives; a line loop and points are not drawn) */
		break;
	}
	device.immediate_count = kept;
	device.immediate_shared = kept;
}

static void immediate_emit(void)
{
	if (device.immediate_count == IMMEDIATE_PIECE_VERTICES)
		immediate_piece();
	if (device.immediate_count == device.immediate_capacity)
	{
		unsigned long capacity = device.immediate_capacity ? device.immediate_capacity * 2 : 64;
		float (*vertices)[ATTRIBUTE_COUNT][4];

		if (capacity > IMMEDIATE_PIECE_VERTICES)
			capacity = IMMEDIATE_PIECE_VERTICES;
		vertices = realloc(device.immediate_vertices, capacity * sizeof(*vertices));

		/* (out of memory: the vertex is dropped) */
		if (!vertices)
			return;
		device.immediate_vertices = vertices;
		device.immediate_capacity = capacity;
	}
	memcpy(device.immediate_vertices[device.immediate_count], device.attributes, sizeof(device.attributes));
	device.immediate_count++;
}

/* the Begin/End draw's vertices so far (all of them, or a piece:
immediate_piece), as the placeholder */
static const float *immediate_position(void *context, unsigned long vertex, float *scratch)
{
	(void)context;
	(void)scratch;
	return device.immediate_vertices[vertex][0];
}

static void immediate_draw_vertices(void)
{
	int rows;

	/* port: a Begin/End draw of a material type the native paths have (the
	lens flares' glow, the motion sensor, whose own target is kept for its
	draw on the HUD: dc_xbox_native.c) */
	if (device.immediate_count &&
		dc_native_immediate_draw((int)device.immediate_type, device.immediate_count,
			(const float (*)[ATTRIBUTE_COUNT][4])device.immediate_vertices))
	{
		return;
	}
	if (device.immediate_count)
		unhandled_told("Begin/End", (int)device.immediate_type, device.immediate_count, device.immediate_caller);
	if (device.immediate_count && placeholder_begin(&rows))
		placeholder_primitives(device.immediate_type, device.immediate_count, rows, immediate_position, NULL);
}

void WINAPI D3DDevice_End(void)
{
	/* (timed for the device census only when it is kept) */
	unsigned long long start = dc_pvr_census_interval() ? microseconds() : 0;

	draw_caller = __builtin_return_address(0);
	device.immediate_active = FALSE;
	dc_bench_detail_begin(DC_BENCH_DRAWS);
	dc_bench_add(DC_BENCH_VERTICES, device.immediate_count - device.immediate_shared);
	immediate_draw_vertices();
	dc_bench_detail_end(DC_BENCH_DRAWS);
	if (start)
		device_census_add(__builtin_return_address(0), device.immediate_count, microseconds() - start);
}

static void set_attribute(INT reg, float a, float b, float c, float d)
{
	BOOL emit = FALSE;

	if (reg == D3DVSDE_VERTEX)
	{
		reg = 0;
		emit = TRUE;
	}
	if (reg < 0 || reg >= ATTRIBUTE_COUNT)
		return;
	device.attributes[reg][0] = a;
	device.attributes[reg][1] = b;
	device.attributes[reg][2] = c;
	device.attributes[reg][3] = d;
	/* like the hardware, writing register 0 completes a vertex */
	if (device.immediate_active && (emit || reg == 0))
		immediate_emit();
}

void WINAPI D3DDevice_SetVertexData2f(INT reg, FLOAT a, FLOAT b)
{
	set_attribute(reg, a, b, 0.0f, 1.0f);
}

void WINAPI D3DDevice_SetVertexData4f(INT reg, FLOAT a, FLOAT b, FLOAT c, FLOAT d)
{
	set_attribute(reg, a, b, c, d);
}

void WINAPI D3DDevice_SetVertexData2s(INT reg, SHORT a, SHORT b)
{
	set_attribute(reg, (float)a, (float)b, 0.0f, 1.0f);
}

void WINAPI D3DDevice_SetVertexData4ub(INT reg, BYTE a, BYTE b, BYTE c, BYTE d)
{
	set_attribute(reg, a / 255.0f, b / 255.0f, c / 255.0f, d / 255.0f);
}

void WINAPI D3DDevice_SetVertexDataColor(INT reg, D3DCOLOR color)
{
	float value[4];

	color_to_vec4(color, value);
	set_attribute(reg, value[0], value[1], value[2], value[3]);
}

/* ---------- for the native paths (dc_xbox_native.c, an internal note)

What they share with the device, so the two cannot drift: the vertex
constants as the game set them, and the textures as the game bound them,
converted. */

/* port: phase N45: the vertex registers a lens flare's sprite leaves when it is drawn by Begin/End (the last corner's
position, its map coordinates (0, 1), the colour), which a later draw that sets fewer registers reads as they were left */
void dc_xbox_pvr_flare_attributes(float x, float y, float z, unsigned long color)
{
	device.attributes[0][0] = x;
	device.attributes[0][1] = y;
	device.attributes[0][2] = z;
	device.attributes[0][3] = 1.0f;
	device.attributes[4][0] = 0.0f;
	device.attributes[4][1] = 1.0f;
	device.attributes[4][2] = 0.0f;
	device.attributes[4][3] = 1.0f;
	color_to_vec4((D3DCOLOR)color, device.attributes[9]);
}

/* the 192 constant registers (hardware numbering: Direct3D's -96 is 0) */
const float (*dc_xbox_pvr_constants(void))[4]
{
#ifdef HALO_DC_DECAL_Z_BIAS
	decal_bias_sync();
#endif
	return (const float (*)[4])device.constants;
}

/* the texture bound to stage `stage`, converted (NULL for none); a linear
texture's coordinates are texels, so its scale to [0, 1] is given */
#ifdef HALO_DC_SELF_ILLUMINATION_PLASMA
/* a self-illumination map's plasma texture (the converter's PAL8 record at
layer 0x80 of its first bitmap), loaded as any converted texture is; NULL
where the map has none (converted without --self-illumination-plasma) */
const struct dc_pvr_texture *dc_xbox_pvr_plasma_texture(long bitmap_tag_index)
{
	const struct dc_dcmap_bitmap *record = dc_dcmap_find_bitmap(&converted.map, bitmap_tag_index, 0, 0x80);
	struct texture_entry *entry;

	if (!record)
		return NULL;
	entry = converted_get(record);
	return entry && entry->pvr.texels && entry->pvr.format == DC_PVR_TEXELS_PALETTE8 ? &entry->pvr : NULL;
}
#endif

#if defined(HALO_DC_TRANSPARENT_COMPOSITE) || defined(HALO_DC_SKY_CLOUD_DECK) || defined(HALO_DC_PLASMA_PATTERN)
/* (build.py --transparent-composite, --sky-cloud-deck) a bitmap tag's first bitmap's texture,
loaded as any converted texture is, and its coordinates' scale: a
composite's layer (dc_xbox_native.c) */
const struct dc_pvr_texture *dc_xbox_pvr_bitmap_texture(long bitmap_tag_index, float coordinate_scale[2])
{
	const struct dc_dcmap_bitmap *record = dc_dcmap_find_bitmap(&converted.map, bitmap_tag_index, 0, 0);
	struct texture_entry *entry;

	if (!record || !(entry = converted_get(record)) || !entry->pvr.texels)
		return NULL;
	coordinate_scale[0] = entry->coordinate_scale[0];
	coordinate_scale[1] = entry->coordinate_scale[1];
	return &entry->pvr;
}
#endif

/* port: (phase FO3, build.py --small-pickups) a bitmap tag's first bitmap's mean texel (0-1), its converted texture
loaded as any is, without binding it (a stage the device's draws keep is left as it is). FALSE: none */
int dc_xbox_pvr_bitmap_mean(long bitmap_tag_index, float out[4])
{
	const struct dc_dcmap_bitmap *record;
	struct texture_entry *entry;

	if (!converted.open || !(record = dc_dcmap_find_bitmap(&converted.map, bitmap_tag_index, 0, 0)) ||
		!(entry = converted_get(record)) || !entry->pvr.texels || entry->pvr.format == DC_PVR_TEXELS_PALETTE8)
	{
		return FALSE;
	}
	memcpy(out, entry->average, sizeof(entry->average));
	return TRUE;
}

const struct dc_pvr_texture *dc_xbox_pvr_stage_texture(int stage, float coordinate_scale[2])
{
	struct xgpu_texture_description description;
	struct texture_entry *entry;

	if (stage < 0 || stage >= D3DTSS_MAXSTAGES || !device.textures[stage] || !device.textures[stage]->Data)
		return NULL;
	entry = texture_get(stage, &description);
	if (!entry)
		return NULL;
	coordinate_scale[0] = entry->coordinate_scale[0];
	coordinate_scale[1] = entry->coordinate_scale[1];
	return &entry->pvr;
}

/* port: (phase N18, the set-up at load: dc_xbox_native.c's memo of the
textures a material binds) the header bound to a stage; and a converted
bitmap's texture by its header, as dc_xbox_pvr_stage_texture finds it bound
(loaded when it is not resident, its last use this frame), without binding
it: NULL for a header that is not a converted bitmap's */
const void *dc_xbox_pvr_stage_header(int stage)
{
	return stage >= 0 && stage < D3DTSS_MAXSTAGES ? device.textures[stage] : NULL;
}

const struct dc_pvr_texture *dc_xbox_pvr_record_texture(long tag_index, int bitmap_index, int layer)
{
	const struct dc_dcmap_bitmap *record;
	struct texture_entry *entry;

	if (!converted.open || !(record = dc_dcmap_find_bitmap(&converted.map, tag_index, bitmap_index, layer)) ||
		!(entry = converted_get(record)))
	{
		return NULL;
	}
	return &entry->pvr;
}

/* port: phase SRB (build.py --sky-ring-strip): the last bytes of a record's data into buffer (32-byte aligned), where the
converter put a block after the record's texture (the sky ring strip's geometry, convert_map/sky_ring.py): TRUE, or 0 if
there is no such record or it can't be read */
/* port: phase SRB: how many maps' containers have been opened (a reader that keeps a record's data tells a new map's) */
unsigned long dc_xbox_pvr_map_opens(void)
{
	return converted_opens;
}

int dc_xbox_pvr_record_tail(long tag_index, int bitmap_index, int layer, unsigned long bytes, void *buffer)
{
	const struct dc_dcmap_bitmap *record;
	unsigned long size;

	if (!converted.open || !(record = dc_dcmap_find_bitmap(&converted.map, tag_index, bitmap_index, layer)))
		return 0;
	size = (record->size + 31) & ~31UL;
	return bytes <= size && dc_dcmap_read_bitmap_range(&converted.map, record, size - bytes, bytes, buffer);
}

const struct dc_pvr_texture *dc_xbox_pvr_header_texture(const void *header, float coordinate_scale[2])
{
	const D3DBaseTexture *texture = (const D3DBaseTexture *)header;
	const struct dc_dcmap_bitmap *record;
	struct texture_entry *entry;

	if (!texture || !texture->Data || !(record = converted_record(texture)) || !(entry = converted_get(record)))
		return NULL;
	coordinate_scale[0] = entry->coordinate_scale[0];
	coordinate_scale[1] = entry->coordinate_scale[1];
	return &entry->pvr;
}

/* port: (phase DSQ) a converted bitmap's texel (x, y) as A8R8G8B8 as the PVR holds it (the 4-bit or 5-bit channels expanded),
by its header: the decals' neutral grey, which a 16-bit texture cannot hold at 128. FALSE: not a converted bitmap */
int dc_xbox_pvr_header_texel(const void *header, unsigned long x, unsigned long y, uint32_t *pixel)
{
	const D3DBaseTexture *texture = (const D3DBaseTexture *)header;
	const struct dc_dcmap_bitmap *record;
	struct texture_entry *entry;

	if (!texture || !texture->Data || !(record = converted_record(texture)) || !(entry = converted_get(record)))
		return 0;
	*pixel = dc_dcmap_texture_fetch(&entry->converted, x, y);
	return 1;
}

/* whether the device draws to the back buffer (the native paths draw
nothing else) */
#ifdef HALO_DC_STRUCTURE_LIST
/* phase N48: changes a draw's kept textures may have seen (entries freed,
converted bitmaps loaded) */
unsigned long dc_xbox_pvr_texture_changes(void)
{
	return texture_frees + converted.loads;
}
#endif

int dc_xbox_pvr_drawing_back_buffer(void)
{
	return device.render_target == &device.back_buffer;
}

/* a native draw's work, counted as the device counts its own */
void dc_xbox_pvr_native_drawn(unsigned long triangles)
{
	device.frame_drawn = TRUE;
	dc_bench_add(DC_BENCH_TRIANGLES, triangles);
	dc_bench_add(DC_BENCH_DRAW_CALLS, 1);
}

/* the program that would run a draw now: its number (the trace's, from 1:
vertex_shader_table's index plus one) and instructions; 0 for none */
unsigned long dc_xbox_pvr_program(unsigned long *instruction_count)
{
	const struct vertex_shader_object *program = current_program();

	*instruction_count = program && program->words ? program->instruction_count : 0;
	return program && program->words ? program->id : 0;
}

/* a draw's polygon state from the render states, as the device makes it
for its own draws (state_make): with stage `stage`'s texture and
addressing, or none for -1. FALSE: that stage's texture is not loaded, or
the draw writes no color (it draws nothing) */
/* port: a translucent draw of the world with no depth test (the muzzle
flash) is tested, though not written: the Xbox draws it before the
first-person weapon, which then covers it; the PVR draws the weapon's
opaque parts before every translucent draw, so untested it covered the
weapon. The weapon is nearest (FIRST_PERSON_DEPTH_SCALE) and hides it.
(66a5e25 had it in the device's draw path, which the cutover, f0fa98f,
took out: the native effects and transparent shaders take it here) */
void dc_xbox_pvr_world_translucent_depth(struct dc_pvr_state *state)
{
	if (state->list == DC_PVR_LIST_TRANSLUCENT && state->depth_compare == DC_PVR_DEPTH_ALWAYS)
		state->depth_compare = DC_PVR_DEPTH_GREATER_EQUAL;
}

#ifdef HALO_DC_SETUP_AT_LOAD
/* port: (phase N18's set-up at load; N4's count, the transparent set-up's
largest part) a draw's texture state kept: a converted bitmap's on a stage,
found again by its header and stage, its render and texture states (all
that state_make reads) compared with what they were, its entry still the
bitmap's and resident; then marked used this frame (the eviction reads
it) and its state copied, not made again (texture_get's description and
lookups, state_make's). Xbox-texel textures are made each time (their
texels can change: the glyph cache) */
#ifdef HALO_DC_SETUP_AT_LOAD_AB
#define TEXTURE_STATES_KEPT DC_AB(DC_AB_SETUP_AT_LOAD)
#else
#define TEXTURE_STATES_KEPT 1
#endif
#define KEPT_STATES 128

static const int kept_render_states[] =
{
	D3DRS_ALPHABLENDENABLE, D3DRS_SRCBLEND, D3DRS_DESTBLEND, D3DRS_ALPHATESTENABLE, D3DRS_ALPHAFUNC, D3DRS_ZENABLE,
	D3DRS_ZFUNC, D3DRS_ZWRITEENABLE, D3DRS_CULLMODE,
};
#define KEPT_RENDER_STATES (sizeof(kept_render_states) / sizeof(kept_render_states[0]))

static const int kept_texture_states[] = { D3DTSS_MAGFILTER, D3DTSS_MINFILTER, D3DTSS_ADDRESSU, D3DTSS_ADDRESSV };
#define KEPT_TEXTURE_STATES (sizeof(kept_texture_states) / sizeof(kept_texture_states[0]))

struct kept_state
{
	const D3DBaseTexture *texture;
	const struct dc_dcmap_bitmap *record;
	struct texture_entry *entry;
	int stage;
	DWORD render[KEPT_RENDER_STATES], texture_states[KEPT_TEXTURE_STATES];
	struct dc_pvr_state state;
	float coordinate_scale[2];
};

static struct kept_state *kept_states;
#ifdef MIP_DROP_BUILT
/* (the mip drop's switch: a texture loaded again may be at its old address at another size, which a kept state's
check (its texels' address) would not see) */
static void kept_states_forget(void)
{
	if (kept_states)
		memset(kept_states, 0, KEPT_STATES * sizeof(*kept_states));
}
#endif

static inline struct kept_state *kept_state_slot(const D3DBaseTexture *texture, int stage)
{
	uintptr_t key = (uintptr_t)texture ^ (uintptr_t)stage;

	return &kept_states[(key >> 4 ^ key >> 12) & (KEPT_STATES - 1)];
}

/* (its render and texture states as they were) */
static inline BOOL kept_state_current(const struct kept_state *kept, int stage)
{
	unsigned long index;

	for (index = 0; index < KEPT_RENDER_STATES; index++)
	{
		if (kept->render[index] != D3D__RenderState[kept_render_states[index]])
			return FALSE;
	}
	for (index = 0; index < KEPT_TEXTURE_STATES; index++)
	{
		if (kept->texture_states[index] != D3D__TextureState[stage][kept_texture_states[index]])
			return FALSE;
	}
	return TRUE;
}

static void kept_state_keep(const D3DBaseTexture *texture, int stage, struct texture_entry *entry,
	const struct dc_pvr_state *state, const float coordinate_scale[2])
{
	struct kept_state *kept;
	unsigned long index;

	if (!entry->record || !entry->pvr.texels)
		return;
	if (!kept_states && !(kept_states = calloc(KEPT_STATES, sizeof(*kept_states))))
		return;
	kept = kept_state_slot(texture, stage);
	kept->texture = texture;
	kept->record = converted_record(texture);
	kept->entry = entry;
	kept->stage = stage;
	for (index = 0; index < KEPT_RENDER_STATES; index++)
		kept->render[index] = D3D__RenderState[kept_render_states[index]];
	for (index = 0; index < KEPT_TEXTURE_STATES; index++)
		kept->texture_states[index] = D3D__TextureState[stage][kept_texture_states[index]];
	kept->state = *state;
	kept->coordinate_scale[0] = coordinate_scale[0];
	kept->coordinate_scale[1] = coordinate_scale[1];
}
#endif

/* (map_caches_forget, declared above: the record cache by tag and bitmap, the entries' memo by record and the
device's kept texture states. Each is made again from the open map as it is drawn) */
static void map_caches_forget(void)
{
#ifdef HALO_DC_SETUP_ONCE
	records_kept.records = NULL;
#endif
	free(converted_memo);
	converted_memo = NULL;
	converted_memo_records = NULL;
	converted_memo_count = 0;
#ifdef HALO_DC_SETUP_AT_LOAD
	if (kept_states)
		memset(kept_states, 0, KEPT_STATES * sizeof(*kept_states));
#endif
}

int dc_xbox_pvr_draw_state(int stage, struct dc_pvr_state *state, float coordinate_scale[2])
{
	struct xgpu_texture_description description;
	struct texture_entry *entry = NULL;

	if (!D3D__RenderState[D3DRS_COLORWRITEENABLE])
		return FALSE;
	coordinate_scale[0] = coordinate_scale[1] = 1.0f;
	if (stage >= 0)
	{
		if (stage >= D3DTSS_MAXSTAGES || !device.textures[stage] || !device.textures[stage]->Data)
			return FALSE;
#ifdef HALO_DC_SETUP_AT_LOAD
		if (TEXTURE_STATES_KEPT && kept_states)
		{
			const D3DBaseTexture *texture = device.textures[stage];
			struct kept_state *kept = kept_state_slot(texture, stage);
			const struct dc_dcmap_bitmap *record;

			/* (the same bitmap's entry, resident: entries are keyed by their
			texels' offset) */
			if (kept->texture == texture && kept->stage == stage && (record = converted_record(texture)) != NULL &&
				kept->record == record && kept->entry->record && kept->entry->record->offset == record->offset &&
				kept->entry->pvr.texels == kept->state.texture.texels && kept_state_current(kept, stage))
			{
				kept->entry->last_used = device.frame;
				*state = kept->state;
				coordinate_scale[0] = kept->coordinate_scale[0];
				coordinate_scale[1] = kept->coordinate_scale[1];
				/* (state_make's one side effect) */
				if (state->list == DC_PVR_LIST_PUNCH_THROUGH)
					dc_pvr_alpha_reference(D3D__RenderState[D3DRS_ALPHAREF] & 0xff);
				return TRUE;
			}
		}
#endif
		entry = texture_get(stage, &description);
		if (!entry)
			return FALSE;
		coordinate_scale[0] = entry->coordinate_scale[0];
		coordinate_scale[1] = entry->coordinate_scale[1];
	}
	state_make(state, entry ? &entry->pvr : NULL, stage >= 0 ? stage : 0);
#ifdef HALO_DC_SETUP_AT_LOAD
	if (TEXTURE_STATES_KEPT && entry)
		kept_state_keep(device.textures[stage], stage, entry, state, coordinate_scale);
#endif
	return TRUE;
}

/* a stage's texture's texel at (u, v) (0-1, clamped), bilinear, from its
converted texture in video memory (four reads of it: slow, for what is
sampled once and kept): FALSE where the stage has none */
int dc_xbox_pvr_stage_fetch(int stage, float u, float v, float out[4])
{
	struct xgpu_texture_description description;
	struct texture_entry *entry;
	float x, y, fx, fy;
	long x0, y0, x1, y1, width, height;
	uint32_t texels[4];
	int channel, corner;

	if (stage < 0 || stage >= D3DTSS_MAXSTAGES || !device.textures[stage] || !device.textures[stage]->Data)
		return FALSE;
	entry = texture_get(stage, &description);
	if (!entry || !entry->record || !entry->converted.width || !entry->converted.height)
		return FALSE;
	width = entry->converted.width;
	height = entry->converted.height;
	u = u < 0.0f ? 0.0f : u > 1.0f ? 1.0f : u;
	v = v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
	x = u * (float)width - 0.5f;
	y = v * (float)height - 0.5f;
	x0 = (long)floorf(x);
	y0 = (long)floorf(y);
	fx = x - (float)x0;
	fy = y - (float)y0;
	x1 = x0 + 1 < width ? x0 + 1 : width - 1;
	y1 = y0 + 1 < height ? y0 + 1 : height - 1;
	x0 = x0 < 0 ? 0 : x0;
	y0 = y0 < 0 ? 0 : y0;
	texels[0] = dc_dcmap_texture_fetch(&entry->converted, (unsigned long)x0, (unsigned long)y0);
	texels[1] = dc_dcmap_texture_fetch(&entry->converted, (unsigned long)x1, (unsigned long)y0);
	texels[2] = dc_dcmap_texture_fetch(&entry->converted, (unsigned long)x0, (unsigned long)y1);
	texels[3] = dc_dcmap_texture_fetch(&entry->converted, (unsigned long)x1, (unsigned long)y1);
	for (channel = 0; channel < 4; channel++)
	{
		/* (ARGB8888: red, green, blue, alpha in out's order) */
		int shift = channel == 3 ? 24 : 16 - 8 * channel;
		float value[4];

		for (corner = 0; corner < 4; corner++)
			value[corner] = (float)((texels[corner] >> shift) & 0xff) * (1.0f / 255.0f);
		out[channel] = (value[0] * (1.0f - fx) + value[1] * fx) * (1.0f - fy) + (value[2] * (1.0f - fx) + value[3] * fx) * fy;
	}
	return TRUE;
}

/* a stage's texture's mean texel (0-1), as the emulation reads a cube map.
FALSE: none is loaded */
int dc_xbox_pvr_stage_average(int stage, float out[4])
{
	struct xgpu_texture_description description;
	struct texture_entry *entry;

	if (stage < 0 || stage >= D3DTSS_MAXSTAGES || !device.textures[stage] || !device.textures[stage]->Data)
		return FALSE;
	entry = texture_get(stage, &description);
	if (!entry)
		return FALSE;
	memcpy(out, entry->average, sizeof(entry->average));
	return TRUE;
}

int dc_xbox_pvr_stage_source(int stage, unsigned *tag_index, unsigned *bitmap_index, float coordinate_scale[2])
{
	const struct dc_dcmap_bitmap *record;

	if (stage < 0 || stage >= D3DTSS_MAXSTAGES || !device.textures[stage] ||
		!(record = converted_record(device.textures[stage])))
	{
		return FALSE;
	}
	*tag_index = record->tag_index;
	*bitmap_index = record->bitmap_index;
	coordinate_scale[0] = record->flags & DC_DCMAP_BITMAP_LINEAR ? 1.0f / (float)record->source_width : 1.0f;
	coordinate_scale[1] = record->flags & DC_DCMAP_BITMAP_LINEAR ? 1.0f / (float)record->source_height : 1.0f;
	return TRUE;
}

/* ---------- clearing

A clear of the back buffer's color before anything is drawn is the
frame's background; later, an opaque rectangle at the far plane that
writes depth. A clear of depth alone, later, writes the far plane's depth
through an invisible translucent rectangle. The PVR keeps no destination
alpha: a clear of the alpha alone (split screen's window end, the fog
screen's) clears nothing. A frame whose first clear is a view's (split
screen) has a black background, around and between the views. */

/* (small-wins step 12, build.py --clear-quad; N30 row 12: a 4-view frame
clears 4 rectangles, 44,000 cycles each by dc_pvr_triangles) a clear of depth
alone is an invisible rectangle in the translucent list, which is the direct
list: one quad through dc_pvr_quads with a state made once, the same
rectangle at the same depth, no state built or copied a clear */
#if defined(HALO_DC_SMALL_WINS_3_AB)
#define clear_quad() (DC_AB3(DC_AB3_CLEAR_QUAD) != 0)
#elif defined(HALO_DC_CLEAR_QUAD)
#define clear_quad() TRUE
#else
#define clear_quad() FALSE
#endif

static void clear_rectangle(long left, long top, long right, long bottom, BOOL color, D3DCOLOR value)
{
	struct dc_pvr_state state;
	struct dc_pvr_vertex corners[6];
	float x0 = (float)(left * dc_pvr_x_scale), y0 = (float)top, x1 = (float)(right * dc_pvr_x_scale), y1 = (float)bottom;
	const float z = 1.0e-6f;
	int index;

#if defined(HALO_DC_CLEAR_QUAD) || defined(HALO_DC_SMALL_WINS_3_AB)
	if (!color && clear_quad())
	{
		static struct dc_pvr_state quad_state;
		static struct dc_pvr_vertex quad[4];
		static int made;

		if (!made)
		{
			quad_state.list = DC_PVR_LIST_TRANSLUCENT;
			quad_state.source_blend = DC_PVR_BLEND_ZERO;
			quad_state.destination_blend = DC_PVR_BLEND_ONE;
			quad_state.depth_compare = DC_PVR_DEPTH_ALWAYS;
			quad_state.depth_write = 1;
			quad_state.cull = DC_PVR_CULL_NONE;
			for (index = 0; index < 4; index++)
			{
				quad[index].z = z;
				quad[index].argb = (value | 0xff000000UL);
			}
			made = 1;
		}
		/* (the corners round it: x0 y0, x1 y0, x1 y1, x0 y1) */
		quad[0].x = x0; quad[0].y = y0;
		quad[1].x = x1; quad[1].y = y0;
		quad[2].x = x1; quad[2].y = y1;
		quad[3].x = x0; quad[3].y = y1;
		dc_pvr_kind = DC_PVR_KIND_CLEAR; dc_pvr_owner = NULL; /* (the TA census) */
		dc_pvr_quads(&quad_state, quad, 1);
		return;
	}
#endif

	memset(&state, 0, sizeof(state));
	state.list = color ? DC_PVR_LIST_OPAQUE : DC_PVR_LIST_TRANSLUCENT;
	state.source_blend = color ? DC_PVR_BLEND_ONE : DC_PVR_BLEND_ZERO;
	state.destination_blend = color ? DC_PVR_BLEND_ZERO : DC_PVR_BLEND_ONE;
	state.depth_compare = DC_PVR_DEPTH_ALWAYS;
	state.depth_write = 1;
	state.cull = DC_PVR_CULL_NONE;
	memset(corners, 0, sizeof(corners));
	corners[0].x = x0; corners[0].y = y0;
	corners[1].x = x1; corners[1].y = y0;
	corners[2].x = x0; corners[2].y = y1;
	corners[3].x = x1; corners[3].y = y0;
	corners[4].x = x1; corners[4].y = y1;
	corners[5].x = x0; corners[5].y = y1;
	for (index = 0; index < 6; index++)
	{
		corners[index].z = z;
		corners[index].argb = value | 0xff000000UL;
	}
	dc_pvr_kind = DC_PVR_KIND_CLEAR; dc_pvr_owner = NULL; /* (the TA census) */
	dc_pvr_triangles(&state, corners, 6);
}

#if defined(DC_PRESENT_HIDE_BUILT) && defined(HALO_DC_FLOOR_KERNELS)
/* port: (phase N67's W, build.py --present-hide) a split view's clear, its first draw, drawn at the view's next draw
(dc_pvr_before, as the floor kernels' batches are, which run it first): the view's preparation (render.c
render_window) runs in between, while the last view's lists go to the TA by DMA, which a view's first draw waits for */
static struct
{
	long left, top, right, bottom;
	D3DCOLOR value;
} clear_pending;

static void clear_pending_run(void)
{
	clear_rectangle(clear_pending.left, clear_pending.top, clear_pending.right, clear_pending.bottom, TRUE,
		clear_pending.value);
}
#endif

void WINAPI D3DDevice_Clear(DWORD count, CONST D3DRECT *rectangles, DWORD flags, D3DCOLOR color, float z, DWORD stencil)
{
	long left = device.viewport.X, top = device.viewport.Y;
	long right = device.viewport.X + device.viewport.Width, bottom = device.viewport.Y + device.viewport.Height;
	BOOL whole = TRUE;
	DWORD index;

	(void)z;
	(void)stencil;
#ifdef DC_DEAD_VIEW_BUILT
	if (dc_dead_view_hud_only)
		color = dc_dead_view_black_now ? 0xff000000 : 0xff0c0e12; /* (phase DV's DV-F: a frozen view's HUD band on a dark plain box, not the fog's colour; DV-B: black) */
#endif
	if (trace_frame())
		platform_log("clear flags %lx color %08lx count %lu target %s", (unsigned long)flags, (unsigned long)color,
			(unsigned long)count, device.render_target == &device.back_buffer ? "back" : "other");
	if (device.render_target != &device.back_buffer)
		return;
	if (count && rectangles)
	{
		whole = FALSE;
		for (index = 0; index < count; index++)
		{
			if (!(flags & (D3DCLEAR_TARGET_R | D3DCLEAR_TARGET_G | D3DCLEAR_TARGET_B)) && !(flags & D3DCLEAR_ZBUFFER))
				break;
			clear_rectangle(rectangles[index].x1, rectangles[index].y1, rectangles[index].x2, rectangles[index].y2,
				(flags & (D3DCLEAR_TARGET_R | D3DCLEAR_TARGET_G | D3DCLEAR_TARGET_B)) != 0, color);
			device.frame_drawn = TRUE;
		}
		return;
	}
	if (flags & (D3DCLEAR_TARGET_R | D3DCLEAR_TARGET_G | D3DCLEAR_TARGET_B))
	{
		if (!device.frame_drawn && whole && left <= 0 && top <= 0 && right >= SCREEN_WIDTH && bottom >= SCREEN_HEIGHT)
		{
			dc_pvr_background(color);
			return;
		}
		if (!device.frame_drawn)
			dc_pvr_background(0);
#if defined(DC_PRESENT_HIDE_BUILT) && defined(HALO_DC_FLOOR_KERNELS)
		if (DC_PRESENT_HIDE && !dc_pvr_before)
		{
			clear_pending.left = left;
			clear_pending.top = top;
			clear_pending.right = right;
			clear_pending.bottom = bottom;
			clear_pending.value = color;
			dc_pvr_before = clear_pending_run;
		}
		else
#endif
		clear_rectangle(left, top, right, bottom, TRUE, color);
		device.frame_drawn = TRUE;
	}
	else if ((flags & D3DCLEAR_ZBUFFER) && device.frame_drawn)
	{
		clear_rectangle(left, top, right, bottom, FALSE, 0);
	}
}

/* a view cleared again to a colour before anything is drawn in it (render_sky's rays' equivalent: the sky left out,
its mean colour in the fog's place): the clear of the whole window as the frame's background, a view's as a rectangle */
void dc_pvr_view_clear(unsigned long argb)
{
	D3DDevice_Clear(0, NULL, D3DCLEAR_TARGET_R | D3DCLEAR_TARGET_G | D3DCLEAR_TARGET_B, argb, 1.0f, 0);
}

#ifdef DC_DEAD_VIEW_BUILT
/* port: (phase DV's DV-B, render.c) a black quad over the view, alpha 0-255, drawn last of the world's translucent
list (the game's order is kept: autosort is off), before the HUD */
void dc_pvr_view_fade(unsigned long alpha)
{
	struct dc_pvr_state state;
	struct dc_pvr_vertex quad[4];
	float x0 = (float)(device.viewport.X * dc_pvr_x_scale), y0 = (float)device.viewport.Y;
	float x1 = (float)((device.viewport.X + device.viewport.Width) * dc_pvr_x_scale);
	float y1 = (float)(device.viewport.Y + device.viewport.Height);
	int index;

	memset(&state, 0, sizeof(state));
	state.list = DC_PVR_LIST_TRANSLUCENT;
	state.source_blend = DC_PVR_BLEND_SOURCE_ALPHA;
	state.destination_blend = DC_PVR_BLEND_INVERSE_SOURCE_ALPHA;
	state.depth_compare = DC_PVR_DEPTH_ALWAYS;
	state.depth_write = 0;
	state.cull = DC_PVR_CULL_NONE;
	memset(quad, 0, sizeof(quad));
	quad[0].x = x0; quad[0].y = y0;
	quad[1].x = x1; quad[1].y = y0;
	quad[2].x = x1; quad[2].y = y1;
	quad[3].x = x0; quad[3].y = y1;
	for (index = 0; index < 4; index++)
	{
		quad[index].z = 1.0f;
		quad[index].argb = (alpha > 255 ? 255 : alpha) << 24;
	}
	dc_pvr_kind = DC_PVR_KIND_CLEAR; dc_pvr_owner = NULL; /* (the TA census) */
	dc_pvr_quads(&state, quad, 1);
}
#endif

/* ---------- presentation */

void WINAPI D3DDevice_Present(CONST RECT *source_rectangle, CONST RECT *destination_rectangle,
	void *unused, void *unused2)
{
	(void)source_rectangle;
	(void)destination_rectangle;
	(void)unused;
	(void)unused2;
	unsigned long long now;

#ifdef HALO_DC_FRAME_CAP_BLANKS
	vertical_blank_start(); /* port: (the cap counts its blanks) */
#endif
	halo_dc_perf_overlay_draw(); /* (--perf-overlay: the bench line, drawn last) */
#ifdef HALO_DC_BUG_REPORT
	{
		void halo_dc_bug_report_panel_draw(void); /* dc_bug_report.c */
		/* (phase BR2: an open report panel's code, in the one view; the split views' are drawn in dc_pvr.c's scenes) */
		if (main_get_window_count() == 1)
			halo_dc_bug_report_panel_draw();
	}
#endif
#ifdef HALO_DC_GLYPH_DEFER
	glyph_upload_pending(); /* (the text's new characters, once a frame) */
#endif
#ifdef HALO_DC_HUD_GLYPH_COUNT
	if (halo_dc_glyph_counts[0] || halo_dc_glyph_counts[1] || glyph_uploads || glyph_whole)
	{
		dc_bench_route_note("glyphs: f=%lu added=%lu evicted=%lu flushes=%lu uploads=%lu rows=%lu upload_us=%lu whole=%lu",
			(unsigned long)device.frame, halo_dc_glyph_counts[0], halo_dc_glyph_counts[1], halo_dc_glyph_counts[2],
			glyph_uploads, glyph_upload_rows, glyph_upload_us, glyph_whole);
		halo_dc_glyph_counts[0] = halo_dc_glyph_counts[1] = halo_dc_glyph_counts[2] = 0;
		glyph_uploads = glyph_upload_rows = glyph_upload_us = glyph_whole = 0;
	}
#endif
	device_census_frame();
	dc_bench_begin(DC_BENCH_PRESENT);
	dc_pvr_present();
#ifdef HALO_DC_TEXTURE_COUNT
	texture_count_frame(); /* (before the preload's loads: what this frame drew) */
#endif
#ifdef MIP_DROP_BUILT
	mip_drop_frame();
#endif
	preload_frame(); /* (once a map: its placed objects' textures) */
	dc_bench_end(DC_BENCH_PRESENT);
	dc_bench_frame();
	now = microseconds();
#ifdef HALO_DC_TEXTURE_LOG
	/* PROBE (build.py --texture-log): each frame over 50 ms, present to present */
	if (stats.last_present && now - stats.last_present > 50000)
		printf("halo: texture-log: long f=%lu ms=%.1f\n", (unsigned long)device.frame,
			(double)(now - stats.last_present) / 1000.0);
#endif
	if (stats.last_present)
		stats.frame_time += now - stats.last_present;
	stats.last_present = now;
	device.frame++;
#ifdef HALO_DC_SPIN_US
	/* PROBE (build.py --spin-us): a frame made slower by as many microseconds, to give two builds the same frame time */
	{
		unsigned long long until = microseconds() + HALO_DC_SPIN_US;

		while (microseconds() < until)
			;
	}
#endif
#ifdef HALO_DC_SETUP_ONCE_AB
	dc_setup_once_on = (int)(device.frame & 1);
#endif
	device.frame_drawn = FALSE;
	stats.presents++;
	if (device.frame % 300 == 0)
	{
		halo_dc_print_queue("halo-linux: frame %lu: %lu draws, %lu triangles a frame, %lu ms a frame (%lu in draws); %lu dropped for "
			"other targets, %lu lines; %lu textures converted (%lu failed), %lu KB of video memory free\n",
			device.frame, stats.draws / stats.presents, stats.triangles / stats.presents,
			(unsigned long)(stats.frame_time / stats.presents / 1000), (unsigned long)(stats.draw_time / stats.presents / 1000),
			stats.dropped_targets / stats.presents, stats.dropped_lines / stats.presents,
			stats.textures_converted, stats.textures_failed, dc_pvr_texture_memory_available() / 1024);
#ifdef HALO_DC_SETUP_ONCE
		halo_dc_print_queue("halo: setup once: textures %lu kept, %lu got (%lu wrong); records %lu kept, %lu searched (%lu wrong)\n",
			converted_kept.hits, converted_kept.misses, converted_kept.wrong, records_kept.hits, records_kept.misses,
			records_kept.wrong);
#endif
		{
			unsigned long long last_present = stats.last_present;

			memset(&stats, 0, sizeof(stats));
			stats.last_present = last_present;
		}
	}

	pthread_mutex_lock(&vertical_blank_lock);
	/* the Xbox keeps at most two frames queued behind its 60 Hz display */
	if (halo_interpolation_enabled())
	{
		flip_count++;
	}
	else
	{
		while (pending_flips >= 2)
			pthread_cond_wait(&vertical_blank_condition, &vertical_blank_lock);
		pending_flips++;
	}
#ifdef HALO_DC_FRAME_CAP_BLANKS
	/* port: build.py --frame-cap-66 (phase N11, a feel test) and --frame-cap-50
	(phase N15): a frame is held to four vertical blanks (66.7 ms), or three
	(50 ms), since the last one was let go; a frame that took longer is let
	go at once and starts the next count */
	{
		static unsigned long released;

		while (vertical_blank_count - released < HALO_DC_FRAME_CAP_BLANKS)
			pthread_cond_wait(&vertical_blank_condition, &vertical_blank_lock);
		released = vertical_blank_count;
	}
#endif
	pthread_mutex_unlock(&vertical_blank_lock);
}

HRESULT WINAPI D3DDevice_PersistDisplay(void)
{
	return S_OK;
}
