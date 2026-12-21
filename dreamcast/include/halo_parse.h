/* port: the few things the game and the ports read with sscanf and fscanf,
by strtol and strtod. The libc scanf family is 26 KB of a 16 MB console's
image (vfscanf, svfscanf and svfiscanf), linked for three callers
(camera/director.c, menu_tags.c, dc_maple.c) and nothing else; strtod stays
for atof (hs_compile.c). Each function takes the text's address, reads one
value after any white space, and moves the address past it: 1 if it read one,
0 if there was none (the text unmoved). */

#ifndef HALO_PARSE_H
#define HALO_PARSE_H

#include <ctype.h>
#include <stdlib.h>

/* a decimal integer, as sscanf's %ld and %d read it (an optional sign) */
static inline int halo_parse_long(char const **text, long *value)
{
	char *end;
	long result = strtol(*text, &end, 10);

	if (end == *text)
		return 0;
	*value = result;
	*text = end;

	return 1;
}

/* a decimal number, as sscanf's %f reads it */
static inline int halo_parse_float(char const **text, float *value)
{
	char *end;
	double result = strtod(*text, &end);

	if (end == *text)
		return 0;
	*value = (float)result;
	*text = end;

	return 1;
}

/* a character (not white space) the next read must find, white space before it skipped: sscanf's " ," */
static inline int halo_parse_character(char const **text, char character)
{
	char const *at = *text;

	while (*at && isspace((unsigned char)*at))
		at++;
	if (*at != character)
		return 0;
	*text = at + 1;

	return 1;
}

/* 1 if nothing but white space is left (what a trailing " %c" not finding a character asks) */
static inline int halo_parse_end(char const *text)
{
	while (*text && isspace((unsigned char)*text))
		text++;

	return *text == '\0';
}

#endif
