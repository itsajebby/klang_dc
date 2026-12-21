/*
DC_VERTEX_PROGRAMS.H

The game's NV2A vertex programs as C, generated at build time from the
microcode it creates them from (source/rasterizer/xbox/
rasterizer_xbox_vertex_shaders_data.inc; dreamcast/tools/
gen_vertex_programs.py): each does what dc_xbox_pvr.c's interpreter
(vertex_program_run) does for that program, without decoding it at each
vertex.
*/

#ifndef __HALO_DC_VERTEX_PROGRAMS_H
#define __HALO_DC_VERTEX_PROGRAMS_H

/* the NV2A's outputs the device reads (o[]): 13 registers of 4 */
#define DC_VERTEX_PROGRAM_OUTPUT_COUNT 13

/* inputs: the 16 attribute registers; constants: the 192 constant registers
(hardware numbering, Direct3D's -96 is 0); outputs: set as the interpreter
sets them (defaults first); clip: the clip-space position the program
converts to the screen, and whether there was one (the rcc of r12.w) */
typedef void (*dc_vertex_program_function)(const float (*inputs)[4], const float (*constants)[4],
	float (*outputs)[4], float *clip, int *clip_captured);

/* the function for a program of these instruction words (4 a
instruction, the header not among them), NULL for one not generated */
dc_vertex_program_function dc_vertex_program_find(const unsigned long *words, unsigned long instruction_count);

#endif
