/* port: the largest use of a table, found by a build (build.py --highwater,
off): HIGHWATER("name", value) in the game's code says "halo: highwater NAME
VALUE" on the serial port whenever the value is a new largest for that name, so
a run's log holds each table's largest use. For sizing the image's arrays by
what the 13 maps and the play need (an internal note, step 14). */

#ifndef DC_HIGHWATER_H
#define DC_HIGHWATER_H

#ifdef HALO_DC_HIGHWATER
void dc_highwater(char const *name, long value);
#define HIGHWATER(name, value) dc_highwater(name, (long)(value))
#else
#define HIGHWATER(name, value) ((void)0)
#endif

#endif
