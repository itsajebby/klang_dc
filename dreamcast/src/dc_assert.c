/* port: a failed assertion in the image's lean form (game/source/cseries/cseries.h,
HALO_DC_LEAN_ASSERT; build.py --assert-messages keeps the full text). The
check and what follows it are the game's (a fatal one stops through
system_exit, a warning goes on); this says where, by the address of the call:
sh-elf-addr2line -e halo.elf ADDRESS gives the file and line.
"EXCEPTION halt" is the line bench.py and dc_screen_log.c look for. A place
is told once (up to 64 of them): a warning that fires every frame would
otherwise fill the serial port. */

#include <stdio.h>

void dc_assert_failed(int fatal)
{
	static unsigned long told[64];
	static int count;
	unsigned long at = (unsigned long)__builtin_return_address(0);
	int index;

#ifdef HALO_DC_BUG_REPORT
	/* port: a warning's site, in the bug report's record (phase BR1, dc_bug_report.c) */
	if (!fatal)
	{
		void halo_dc_bug_report_warning(void *at);

		halo_dc_bug_report_warning((void *)at);
	}
#endif
	for (index = 0; index < count; index++)
	{
		if (told[index] == at)
			return;
	}
	if (count < 64)
		told[count++] = at;
	printf("EXCEPTION %s at %08lx\n", fatal ? "halt" : "warn", at);
	/* (a fatal one: the code addresses on the stack above it, the callers among them, for sh-elf-addr2line; LAN M2,
	2026-11-13) */
	if (fatal)
	{
		unsigned long *sp = (unsigned long *)__builtin_frame_address(0);
		int scanned, found = 0;

		printf("EXCEPTION stack:");
		for (scanned = 0; scanned < 1024 && found < 24; scanned++)
		{
			extern char _etext[];

			if (sp[scanned] >= 0x8c010000UL && sp[scanned] < (unsigned long)_etext && !(sp[scanned] & 1))
			{
				printf(" %08lx", sp[scanned]);
				found++;
			}
		}
		printf("\n");
	}
}
