/* port: pieces of the C library the console's image does without.

The scanf family is three engines, 26,270 bytes of the image (newlib's
vfscanf, svfscanf and svfiscanf). The game's own callers read by
halo_parse.h now; the two that are left are KOS's pseudo-terminal path
parser (fs_pty.c: "/%*2c%02x", for /pty, which nothing here opens) and
newlib's TZ string parser (tzset_r.o: siscanf, reached only when the TZ
environment variable is set, and nothing sets it). These two stand where
newlib's sscanf and siscanf would be linked (the units of this directory
come before the libraries, so a library member that only these two symbols
would pull stays out): both read nothing and say so (EOF), which is what a
path that is not a pty and a TZ that is not set mean. */

#include <stdarg.h>
#include <stdio.h>

/* The printf family is two engines in newlib: svfprintf (snprintf's, 12,412
bytes) and vfprintf (the streams', 13,132). printf, vprintf, fprintf and
vfprintf here format by vsnprintf into a buffer of the stack and write it to
the stream, so the second engine is not linked: the same formatting, floats
and all. A line longer than 1,023 characters is cut there (the longest the
program prints, the bench's A/B window lines, run to about 450); the length
returned is what the whole line would have been, as printf's is. */
int vfprintf(FILE *stream, const char *format, va_list arguments)
{
	char buffer[1024];
	int length = vsnprintf(buffer, sizeof(buffer), format, arguments);
	size_t count;

	if (length < 0)
		return length;
	count = (size_t)length < sizeof(buffer) ? (size_t)length : sizeof(buffer) - 1;
	if (count && fwrite(buffer, 1, count, stream) != count)
		return EOF;

	return length;
}

int vprintf(const char *format, va_list arguments)
{
	return vfprintf(stdout, format, arguments);
}

int printf(const char *format, ...)
{
	va_list arguments;
	int length;

	va_start(arguments, format);
	length = vfprintf(stdout, format, arguments);
	va_end(arguments);

	return length;
}

int fprintf(FILE *stream, const char *format, ...)
{
	va_list arguments;
	int length;

	va_start(arguments, format);
	length = vfprintf(stream, format, arguments);
	va_end(arguments);

	return length;
}

int sscanf(const char *text, const char *format, ...)
{
	(void)text;
	(void)format;

	return EOF;
}

int siscanf(const char *text, const char *format, ...)
{
	(void)text;
	(void)format;

	return EOF;
}
