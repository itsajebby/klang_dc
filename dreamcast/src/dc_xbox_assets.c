/*
DC_XBOX_ASSETS.C

OpenCE's high-resolution assets for PC displays (port/linux/src: text_hires,
hud_hires, menu_files) as the Dreamcast has them: none. At 640x480 the
maps' own fonts, HUD and menus are the right ones, and the assets would take
memory the Dreamcast does not have. Every call answers that there is no
such asset, and the game draws its own.
*/

#include "platform.h"
#include "text_hires.h"

/* ---------- text_hires.h: the maps' bitmap fonts are drawn */

long text_hires_font(char const *tag_name, float cap_height, short const *letter_widths, float oversample)
{
	(void)tag_name;
	(void)cap_height;
	(void)letter_widths;
	(void)oversample;
	return -1;
}

int text_hires_covers(long font, unsigned long code)
{
	(void)font;
	(void)code;
	return 0;
}

int text_hires_glyph(long font, unsigned long code, struct text_hires_glyph *glyph)
{
	(void)font;
	(void)code;
	(void)glyph;
	return 0;
}

void text_hires_register_atlas(const unsigned long *texture, unsigned long width, unsigned long height)
{
	(void)texture;
	(void)width;
	(void)height;
}

unsigned int text_hires_atlas_texture(unsigned long data)
{
	(void)data;
	return 0;
}

void text_hires_set_reset_hook(void (*hook)(void))
{
	(void)hook;
}

/* ---------- hud_hires.h and hud_hires_tags.c: the maps' HUD bitmaps are drawn */

long hud_hires_override_find(unsigned long address, unsigned long width, unsigned long height,
	unsigned long level0_size)
{
	(void)address;
	(void)width;
	(void)height;
	(void)level0_size;
	return -1;
}

unsigned int hud_hires_override_texture(long asset, unsigned long *levels)
{
	(void)asset;
	(void)levels;
	return 0;
}

int hud_hires_override_coverage(long asset)
{
	(void)asset;
	return 0;
}

int hud_hires_override_point_threshold(long asset)
{
	(void)asset;
	return 0;
}

unsigned int hud_hires_placeholder_texture(unsigned long data, unsigned long *levels)
{
	(void)data;
	(void)levels;
	return 0;
}

long hud_hires_asset_count(void)
{
	return 0;
}

char const *hud_hires_asset_tag(long asset)
{
	(void)asset;
	return "";
}

long hud_hires_asset_bitmap(long asset)
{
	(void)asset;
	return -1;
}

long hud_hires_asset_fits(long asset, long width, long height)
{
	(void)asset;
	(void)width;
	(void)height;
	return 0;
}

unsigned long hud_hires_asset_sprites(long asset)
{
	(void)asset;
	return 0;
}

void hud_hires_register_placeholder(long asset, unsigned long const *texture)
{
	(void)asset;
	(void)texture;
}

int hud_hires_sprites_drawable(long asset, unsigned long address, unsigned long level0_size)
{
	(void)asset;
	(void)address;
	(void)level0_size;
	return 0;
}

/* ---------- menu_files.h and halo_menus.h: the Xbox's menus are kept */

unsigned int menu_art_texture(unsigned long data, unsigned long *levels)
{
	(void)data;
	(void)levels;
	return 0;
}

struct halo_menus const *halo_menus_load(void)
{
	return NULL;
}

void halo_menus_art_forget(void)
{
}

void halo_menus_art_register(void const *texture, char const *png)
{
	(void)texture;
	(void)png;
}

void halo_menus_log(char const *file, long line, char const *message, char const *detail)
{
	platform_log("menus: %s:%ld: %s %s", file, line, message, detail ? detail : "");
}

/* UTF-8 to UTF-16, as many units as fit (capacity counts the terminator) */
long halo_menus_utf16(char const *utf8, unsigned short *out, long capacity)
{
	const unsigned char *in = (const unsigned char *)utf8;
	long length = 0;

	while (*in && length + 1 < capacity)
	{
		unsigned long code = *in++;

		if (code >= 0xF0 && in[0] && in[1] && in[2])
		{
			code = ((code & 0x07) << 18) | ((in[0] & 0x3F) << 12) | ((in[1] & 0x3F) << 6) | (in[2] & 0x3F);
			in += 3;
		}
		else if (code >= 0xE0 && in[0] && in[1])
		{
			code = ((code & 0x0F) << 12) | ((in[0] & 0x3F) << 6) | (in[1] & 0x3F);
			in += 2;
		}
		else if (code >= 0xC0 && in[0])
		{
			code = ((code & 0x1F) << 6) | (in[0] & 0x3F);
			in += 1;
		}
		if (code >= 0x10000)
		{
			if (length + 2 >= capacity)
				break;
			code -= 0x10000;
			out[length++] = (unsigned short)(0xD800 + (code >> 10));
			out[length++] = (unsigned short)(0xDC00 + (code & 0x3FF));
		}
		else
		{
			out[length++] = (unsigned short)code;
		}
	}
	if (capacity > 0)
		out[length] = 0;
	return length;
}
