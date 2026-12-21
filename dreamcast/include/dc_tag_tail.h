/*
DC_TAG_TAIL.H

Phase TB (an internal note, build.py --tag-tail-arena): the tag cache's unused room, between the
map's tag data and its structure BSP, as an arena for the blocks whose life is the map's. Opened in
scenario_tags_load once the tags are read and checked, closed at the end of scenario_tags_unload: a block still held
at the close is a strict failure (one "halo: TAG TAIL:" line). The moved sites call dc_map_malloc, dc_map_memalign,
dc_map_calloc and dc_map_free in place of malloc, memalign, calloc and free. With the arena closed, or full, they take
the heap; dc_map_free frees a heap block by its address. With the switch off they are the heap's own calls.
*/

#ifndef DC_TAG_TAIL_H
#define DC_TAG_TAIL_H

#include <stddef.h>

#ifdef HALO_DC_TAG_TAIL_ARENA

/* scenario_tags_load: [floor, ceiling) is the room (the tag data's end, the lowest BSP's base); name: the map's */
void dc_tag_tail_open(void *floor, void *ceiling, const char *name);
/* scenario_tags_unload, at its end: every block must have been let go */
void dc_tag_tail_close(void);
/* the one program's restart into a network mode: the image is copied over the room, and nothing returns */
void dc_tag_tail_abandon(void);
/* the room's ceiling while open (the BSP's fill starts there), else NULL */
void *dc_tag_tail_ceiling(void);
/* the bench line's tail_kb (held in the arena now) and tail_heap_kb (held on the heap by these calls now) */
void dc_tag_tail_counts(unsigned long *arena_bytes, unsigned long *heap_bytes);

void *dc_map_malloc(size_t size);
void *dc_map_memalign(size_t alignment, size_t size);
void *dc_map_calloc(size_t count, size_t size);
void dc_map_free(void *pointer);

#else

#include <malloc.h>
#include <stdlib.h>

#define dc_map_malloc(size) malloc(size)
#define dc_map_memalign(alignment, size) memalign((alignment), (size))
#define dc_map_calloc(count, size) calloc((count), (size))
#define dc_map_free(pointer) free(pointer)

#endif

#endif
