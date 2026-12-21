/*
DC_RELEASE_KOS.C

KOS's boot diagnostics as a RELEASE build has them: none (phase REL, an internal note; build.py
--release-cut, on in play_build.py --release and nowhere else). A disc has no dcload to load from or print to, and no
cable's reader for the banner, so:

  - KOS_INIT_FLAGS(INIT_DEFAULT | INIT_NO_DCLOAD): KOS's own default flags, without dcload's console, file system and
    network start-up;
  - kos_get_banner: the licence text KOS prints at boot (3 KB of strings) is not linked: an empty line;
  - dbgio_dcload and dbgio_fb: dbgio handlers that are never detected, in place of the dcload console (fs_dcload.o) and
    the framebuffer console (fb_console.o). The serial port's handler (dbgio_scif) stays: the game's prints go to it;
  - dcload_type is DCLOAD_TYPE_NONE, as it is on a console with no dcload (what scif.o and dc_stub.c read).

Built as KOS's units are (build.py platform flags).
*/

#include <kos/init.h>
#include <kos/dbgio.h>
#include <dc/fs_dcload.h>
#include <dc/fb_console.h>

KOS_INIT_FLAGS(INIT_DEFAULT | INIT_NO_DCLOAD);

const char *kos_get_banner(void)
{
	return "";
}

static int dbgio_never(void)
{
	return 0;
}

dbgio_handler_t dbgio_dcload = { .name = "dcload", .detected = dbgio_never };
dbgio_handler_t dbgio_fb = { .name = "fb", .detected = dbgio_never };

int dcload_type = DCLOAD_TYPE_NONE;

/* (init.c's dcload_init, still linked, and its network start-up, which the flag leaves unused) */
int syscall_dcload_detected(void)
{
	return 0;
}
void fs_dcload_init(void) {}
void fs_dcload_init_console(void) {}
void fs_dcload_shutdown(void) {}
