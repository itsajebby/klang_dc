/* port: HIGHWATER (dc_highwater.h), for a build with --highwater */

#include <stdio.h>
#include <string.h>

#include "dc_highwater.h"

#ifdef HALO_DC_HIGHWATER
void dc_highwater(char const *name, long value)
{
	static struct
	{
		char const *name;
		long largest;
	} table[48];
	static int count;
	int index;

	for (index = 0; index < count; index++)
	{
		if (table[index].name == name || !strcmp(table[index].name, name))
		{
			if (value > table[index].largest)
			{
				table[index].largest = value;
				printf("halo: highwater %s %ld\n", name, value);
			}
			return;
		}
	}
	if (count < 48)
	{
		table[count].name = name;
		table[count].largest = value;
		count++;
		printf("halo: highwater %s %ld\n", name, value);
	}
}
#endif
