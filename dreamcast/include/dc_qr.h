/*
DC_QR.H

A QR code encoder (ISO/IEC 18004): byte mode, error correction level M,
versions 1 to 13 (up to 331 bytes), the mask chosen by the standard's
penalty. For the perf overlay's bench line (dc_perf_overlay.c), which a
phone's photo reads back (dreamcast/tools/bench.py hardware --photo).
Plain C: it builds on the host for its test as well. Its tables (4 KB)
are taken from the heap at the first code.
*/

#ifndef __HALO_DC_QR_H
#define __HALO_DC_QR_H

#define DC_QR_MAXIMUM_VERSION 13
#define DC_QR_MAXIMUM_SIZE (17 + 4 * DC_QR_MAXIMUM_VERSION)
#define DC_QR_MAXIMUM_BYTES 331

/* text's length bytes as a code: modules[row * size + column], 1 dark,
size x size of them (no quiet zone). The version used, or 0 when the text
is too long for version 13 (or the tables found no memory) */
int dc_qr_encode(const char *text, int length, unsigned char modules[DC_QR_MAXIMUM_SIZE * DC_QR_MAXIMUM_SIZE],
	int *size);
#if defined(HALO_DC_BUG_REPORT)
/* port (phase BR1, build.py --bug-report): the same with its tables in the caller's workspace, DC_QR_WORKSPACE bytes
(dc_qr_encode keeps one from the heap for good). Text whose every character is in the alphanumeric set (digits,
upper-case letters, " $%*+-./:") is coded in the alphanumeric mode, 5.5 bits a character */
#define DC_QR_WORKSPACE (512 + 256 + DC_QR_MAXIMUM_SIZE * DC_QR_MAXIMUM_SIZE)
int dc_qr_encode_into(const char *text, int length, unsigned char *workspace,
	unsigned char modules[DC_QR_MAXIMUM_SIZE * DC_QR_MAXIMUM_SIZE], int *size);
#endif

#endif
