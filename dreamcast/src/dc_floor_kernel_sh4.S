/*
DC_FLOOR_KERNEL_SH4.S

The floor kernels' loops (phase N14a, dc_floor_kernel.h; build.py
--floor-kernels), from the vertex floor microbench's (dc_vertex_floor_sh4.S,
disc 59) with what the structure's draw keeps: the transform with the
near plane's bit and the fog's density key, and the emission with each
pass's (u, v) decoded from the GEOM vertex and its colours by key.

Groups (dc_vertex_floor_sh4.S has the SH-4's pairing rules): LS loads,
stores, lds/sts, fldi, fmov, pref; FE float arithmetic; EX integer
arithmetic, shifts, dt; MT mov, mov #, cmp, tst; BR. Each loop is annotated
with its counts a vertex (a TA vertex): the bound is the busiest group.
*/

	.text

/* ---------- transform

dc_fk_transform_*(t): t = struct dc_fk_transform (dc_floor_kernel.h): +0
records, +4 stride, +8 staging, +12 count, +16 x0, x1, y0, y1, +32
fog_scale, +36 fog_offset, +40 fog_maximum; out +48 or_codes, +52
and_codes, +56 densest; +60 first_key, the first vertex's index. XMTRX holds the meshlet's matrix: each vertex
(q, 1) gives (x w, y w, z, w); 1/w is fsrra(w w), the screen x w / w and
y w / w (dc_native_transform_int16's arithmetic: the same bits).

Each staging record's line is allocated in the cache (movca.l: no line
fetched) and written whole: the command word, x, y, 1/w, the outcode (bit
4 behind the near plane with NEAR, then x < x0, x > x1, y < y0, y > y1),
the key (the index, with FOG the density << 8) and the GEOM vertex's
address. The density: (long)(w scale + offset) (ftrc truncates toward
zero, as C's cast), clamped to 0..maximum without a branch.

A vertex: LS 17 (3 mov.w, 3 lds, fldi1, movca, 4 fmov.s, 4 mov.l, pref;
fog: fmov, sts), FE 12 (3 float, ftrv, fmul, fsrra, 2 fmul, 4 fcmp; near:
fcmp; fog: fmul, fadd, ftrc), EX 9 (fog: 15 more), MT 5: LS-bound, about
17 cycles; with fog EX and LS about 20. r2 walks at a record's +16. */

	.macro	TRANSFORM name, fog, near
	.align 5
	.global \name
\name:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15
	fmov.s	fr13,@-r15
	mov.l	@r4,r1			! the GEOM vertices
	mov.l	@(4,r4),r11		! the stride
	mov.l	@(8,r4),r2		! the staging records
	mov.l	@(12,r4),r3		! the count
	add	#-4,r11			! (two of the three mov.w move r1)
	add	#16,r2
	mov	r4,r0
	add	#16,r0
	fmov.s	@r0+,fr8		! x0
	fmov.s	@r0+,fr9		! x1
	fmov.s	@r0+,fr10		! y0
	fmov.s	@r0+,fr11		! y1
	fmov.s	@r0+,fr12		! the fog's scale
	fmov.s	@r0+,fr13		! and offset
	mov.l	@r0,r13			! its maximum
	mov	#0,r8			! the outcodes' OR
	mov	#-1,r9			! their AND
	mov.l	@(60,r4),r10		! the first index (first_key)
	mov	#0,r12			! the densities' OR
	fldi0	fr6
	mov.l	\name\()_flags,r14
	tst	r3,r3
	bt	\name\()_out
	.align 5
\name\()_vertex:
	mov.w	@r1+,r5			! LS qx
	mov.w	@r1+,r6			! LS qy
	lds	r5,fpul			! LS
	mov.w	@r1,r5			! LS qz
	float	fpul,fr0		! FE
	lds	r6,fpul			! LS
	float	fpul,fr1		! FE
	lds	r5,fpul			! LS
	float	fpul,fr2		! FE
	fldi1	fr3			! LS
	ftrv	xmtrx,fv0		! FE (4 cycles; its last element about 7)
	mov	r1,r7			! MT
	add	#-4,r7			! EX: the vertex's address
	add	r11,r1			! EX: the next vertex
	mov	r2,r0			! MT
	add	#-16,r0			! EX: the record
	movca.l	r0,@r0			! LS: its line, not fetched
	pref	@r1			! LS: the next vertex
	mov.l	r7,@(8,r2)		! LS: +24, the GEOM vertex
	mov	#0,r7			! MT: the outcode
	.if \near
	fcmp/gt	fr2,fr6			! FE: T = 0 > z, behind the near plane
	rotcl	r7			! EX
	.endif
	.if \fog
	fmov	fr3,fr4			! LS
	fmul	fr12,fr4		! FE: w scale
	fadd	fr13,fr4		! FE: + offset
	ftrc	fr4,fpul		! FE
	.endif
	fmov	fr3,fr5			! LS
	fmul	fr5,fr5			! FE: w w
	fsrra	fr5			! FE: 1/w
	.if \fog
	sts	fpul,r5			! LS: the density
	mov	r5,r6			! MT
	shll	r6			! EX: T = negative
	subc	r6,r6			! EX: -T
	not	r6,r6			! EX
	and	r6,r5			! EX: at least 0
	mov	r13,r6			! MT
	sub	r5,r6			! EX: the maximum less it
	mov	r6,r0			! MT
	shll	r0			! EX: T = over the maximum
	subc	r0,r0			! EX
	and	r0,r6			! EX
	add	r6,r5			! EX: at most the maximum
	or	r5,r12			! EX: the densest
	shll8	r5			! EX
	or	r10,r5			! EX: the key
	.else
	mov	r10,r5			! MT: the key
	.endif
	fmul	fr5,fr0			! FE: x
	fmul	fr5,fr1			! FE: y
	fcmp/gt	fr0,fr8			! FE: x0 > x
	rotcl	r7			! EX
	fcmp/gt	fr9,fr0			! x > x1
	rotcl	r7
	fcmp/gt	fr1,fr10		! y0 > y
	rotcl	r7
	fcmp/gt	fr11,fr1		! y > y1
	rotcl	r7
	mov.l	r7,@r2			! LS: +16, the outcode
	mov.l	r5,@(4,r2)		! LS: +20, the key
	fmov.s	fr5,@-r2		! LS: +12, 1/w
	fmov.s	fr1,@-r2		! LS: +8
	fmov.s	fr0,@-r2		! LS: +4
	mov.l	r14,@-r2		! LS: +0, the command word
	or	r7,r8			! EX
	and	r7,r9			! EX
	add	#1,r10			! EX
	dt	r3			! EX
	bf/s	\name\()_vertex
	add	#48,r2			! EX: the next record's +16
\name\()_out:
	mov.l	r8,@(48,r4)
	mov.l	r9,@(52,r4)
	mov.l	r12,@(56,r4)
	fmov.s	@r15+,fr13
	fmov.s	@r15+,fr12
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
	.align 2
\name\()_flags:
	.long	0xe0000000
	.endm

	TRANSFORM _dc_fk_transform_plain, 0, 0
	TRANSFORM _dc_fk_transform_fog, 1, 0
	TRANSFORM _dc_fk_transform_near, 0, 1
	TRANSFORM _dc_fk_transform_near_fog, 1, 1

#if defined(HALO_DC_FK_TWO_IN_FLIGHT) || defined(HALO_DC_FK_TWO_IN_FLIGHT_AB)
/* ---------- the transform, two vertices in flight (phase N51, build.py
--fk-two-in-flight; N46's find: the loop above holds one vertex, whose chain
is longer than its instructions, 50 cycles a vertex against a pairing bound
of 23)

dc_fk_transform_plain_two(t), _near_two(t): dc_fk_transform_plain's and
_near's, the same bits (near: 0 > z against fr12, the outcode's first bit): each
vertex's arithmetic and stores are the loop above's, reordered. A slot is a
vertex's back (x, y scaled, the outcode, its record) beside the next one's
front (its loads, floats, ftrv, w w, 1/w); the vertices take fv0 and fv4 in
turn, so a pair is two slots, and the loop leaves after the first slot of a
pair on an odd count. The front past the last vertex runs: it reads the one
vertex after the group's (its GEOM data or the next group's) and writes no
memory. The GEOM vertices are prefetched 32 bytes past the next one (one
vertex ahead, as the loop above, left the line's fill waiting: under the
cache model 30% of the loop's cycles). The record's command word is the movca.l's (r0 holds it), not a
store of its own; the outcode's first bit by movt, not mov #0 and rotcl.

The order is the cache model's issue rules' best (N51's scheduler): a pair
45 cycles (22.5 a vertex), 82 instructions; near 47 (23.5), 86. After each
instruction its cycle, its vertex (A the pair's first, B its second; its
back b or front f) and group.
r0 the command word, r1 the next GEOM vertex, r2 a record's +16, r3 the
count left, r8 the OR, r9 the AND, r10 the key, r11 the stride less 4, r12
and r13 the GEOM vertices of fv0's and fv4's, r14 the record. */

	.macro	TRANSFORM_TWO name, near, range=0, ahead=32
	.align 5
	.global \name
\name:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	.if \near
	fmov.s	fr12,@-r15		! (callee-saved)
	fldi0	fr12			! (0 > z: behind the near plane)
	.endif
	.if \range
	fmov.s	fr13,@-r15		! (callee-saved)
	.endif
	mov.l	@(12,r4),r3		! the count
	mov	#0,r8			! the outcodes' OR
	mov.l	@r4,r1			! the GEOM vertices
	mov	#-1,r9			! their AND
	tst	r3,r3
	bt	\name\()_out
	/* the first vertex's front into fv0 */
	mov.l	@(4,r4),r11		! the stride
	mov	r1,r12			! its address
	mov.w	@r1+,r5			! qx
	mov	r4,r0
	mov.w	@r1+,r6			! qy
	add	#16,r0
	lds	r5,fpul
	mov.w	@r1,r5			! qz
	float	fpul,fr0
	lds	r6,fpul
	float	fpul,fr1
	lds	r5,fpul
	float	fpul,fr2
	fldi1	fr3
	ftrv	xmtrx,fv0
	add	#-4,r11			! (two of the three mov.w move r1)
	fmov.s	@r0+,fr8		! x0
	add	r11,r1			! the next vertex
	fmov.s	@r0+,fr9		! x1
	fmov.s	@r0+,fr10		! y0
	fmov.s	@r0+,fr11		! y1
	.if \range
	add	#32,r0
	fmov.s	@r0,fr13		! the detail map's far (1 / its range)
	.endif
	pref	@r1
	mov.l	@(8,r4),r14		! the staging records
	mov.l	@(60,r4),r10		! the first index (first_key)
	fmul	fr3,fr3			! w w
	mov	r14,r2
	mov.l	\name\()_flags,r0	! the command word
	fsrra	fr3			! 1/w
	add	#16,r2			! the record's +16
	.align 5
\name\()_pair:
	.if \near
	.if \range
	fcmp/gt	fr13,fr3	!    Ab FE: 1/w > far, within the range
	movt	r7		!    Ab EX: the outcode
	.endif
	fcmp/gt	fr2,fr12	!  0 Ab FE: 0 > z
	mov	r1,r13		!  0 Af MT: the next's address
	fmul	fr3,fr0		!  1 Ab FE: x
	mov.w	@r1+,r5		!  1 Af LS: qx
	movca.l	r0,@r14		!  2 Ab LS: its line, the command word
	.if \range
	rotcl	r7		!  2 Ab EX
	.else
	movt	r7		!  2 Ab EX: the outcode
	.endif
	fmul	fr3,fr1		!  3 Ab FE: y
	mov.w	@r1+,r6		!  3 Af LS: qy
	fcmp/gt	fr0,fr8		!  4 Ab FE: x0 > x
	lds	r5,fpul		!  4 Af LS
	mov.l	r12,@(24,r14)	!  5 Ab LS: +24, the GEOM vertex
	float	fpul,fr4	!  5 Af FE
	rotcl	r7		!  6 Ab EX
	mov.w	@r1,r5		!  6 Af LS: qz
	lds	r6,fpul		!  7 Af LS
	fcmp/gt	fr9,fr0		!  7 Ab FE: x > x1
	float	fpul,fr5	!  8 Af FE
	rotcl	r7		!  9 Ab EX
	lds	r5,fpul		!  9 Af LS
	fcmp/gt	fr1,fr10	! 10 Ab FE: y0 > y
	add	r11,r1		! 10 Af EX: the next vertex
	fldi1	fr7		! 11 Af LS
	float	fpul,fr6	! 11 Af FE
	fmov.s	fr3,@-r2	! 12 Ab LS: +12, 1/w
	rotcl	r7		! 12 Ab EX
	fmov.s	fr1,@-r2	! 13 Ab LS: +8
	fcmp/gt	fr11,fr1	! 13 Ab FE: y > y1
	mov	r1,r12		! 14 Bf MT: the next's address
	ftrv	xmtrx,fv4	! 14 Af FE
	mov.l	r10,@(20,r14)	! 15 Ab LS: +20, the key
	mov	r1,r6		! 15 Af MT
	rotcl	r7		! 16 Ab EX
	mov.w	@r1+,r5		! 16 Bf LS: qx
	mov.l	r7,@(16,r14)	! 17 Ab LS: +16, the outcode
	or	r7,r8		! 17 Ab EX
	add	#1,r10		! 18 Ab EX: the next key
	fmov.s	fr0,@-r2	! 18 Ab LS: +4
	add	#\ahead,r6		! 19 Af EX: (32 bytes on)
	fmul	fr7,fr7		! 19 Af FE: w w
	add	#44,r2		! 20 Ab EX: the next record's +16
	pref	@r6		! 20 Af LS: two lines on
	and	r7,r9		! 21 Ab EX
	mov.w	@r1+,r6		! 21 Bf LS: qy
	lds	r5,fpul		! 22 Bf LS
	fsrra	fr7		! 22 Af FE: 1/w
	add	#32,r14		! 23 Ab EX: the next record
	mov.w	@r1,r5		! 23 Bf LS: qz
	dt	r3		! 24 EX
	float	fpul,fr0	! 24 Bf FE
	lds	r6,fpul		! 25 Bf LS
	bt	\name\()_out	! 25 BR: an odd count's last
	movca.l	r0,@r14		! 26 Bb LS: its line, the command word
	fmul	fr7,fr4		! 26 Bb FE: x
	add	r11,r1		! 27 Bf EX: the next vertex
	.if \range
	fcmp/gt	fr13,fr7	!    Bb FE: 1/w > far, within the range
	movt	r7		!    Bb EX: the outcode
	.endif
	fcmp/gt	fr6,fr12	! 27 Bb FE: 0 > z
	float	fpul,fr1	! 28 Bf FE
	lds	r5,fpul		! 28 Bf LS
	.if \range
	rotcl	r7		! 29 Bb EX
	.else
	movt	r7		! 29 Bb EX: the outcode
	.endif
	fcmp/gt	fr4,fr8		! 29 Bb FE: x0 > x
	fmul	fr7,fr5		! 30 Bb FE: y
	rotcl	r7		! 31 Bb EX
	mov.l	r10,@(20,r14)	! 31 Bb LS: +20, the key
	fldi1	fr3		! 32 Bf LS
	fcmp/gt	fr9,fr4		! 32 Bb FE: x > x1
	float	fpul,fr2	! 33 Bf FE
	mov.l	r13,@(24,r14)	! 33 Bb LS: +24, the GEOM vertex
	mov	r1,r6		! 34 Bf MT
	rotcl	r7		! 34 Bb EX
	fcmp/gt	fr5,fr10	! 35 Bb FE: y0 > y
	fmov.s	fr7,@-r2	! 35 Bb LS: +12, 1/w
	ftrv	xmtrx,fv0	! 36 Bf FE
	fmov.s	fr5,@-r2	! 36 Bb LS: +8
	rotcl	r7		! 37 Bb EX
	fmov.s	fr4,@-r2	! 37 Bb LS: +4
	add	#\ahead,r6		! 38 Bf EX: (32 bytes on)
	fcmp/gt	fr11,fr5	! 40 Bb FE: y > y1
	add	#1,r10		! 40 Bb EX: the next key
	add	#44,r2		! 41 Bb EX: the next record's +16
	fmul	fr3,fr3		! 41 Bf FE: w w
	pref	@r6		! 42 Bf LS: two lines on
	rotcl	r7		! 42 Bb EX
	mov.l	r7,@(16,r14)	! 43 Bb LS: +16, the outcode
	add	#32,r14		! 43 Bb EX: the next record
	fsrra	fr3		! 44 Bf FE: 1/w
	or	r7,r8		! 44 Bb EX
	dt	r3		! 45 EX
	bf/s	\name\()_pair	! 46 BR
	and	r7,r9		! 46 Bb EX
	.else
	mov	r1,r13		!  0 Af MT: the next's address
	fldi1	fr7		!  0 Af LS
	fmul	fr3,fr0		!  1 Ab FE: x
	mov.w	@r1+,r5		!  1 Af LS: qx
	movca.l	r0,@r14		!  2 Ab LS: its line, the command word
	mov.w	@r1+,r6		!  3 Af LS: qy
	fmul	fr3,fr1		!  3 Ab FE: y
	lds	r5,fpul		!  4 Af LS
	.if \range
	fcmp/gt	fr13,fr3	!    Ab FE: 1/w > far, within the range
	movt	r7		!    Ab EX: the outcode
	shll	r7		!    Ab EX: (no near bit)
	.endif
	fcmp/gt	fr0,fr8		!  4 Ab FE: x0 > x
	float	fpul,fr4	!  5 Af FE
	mov.w	@r1,r5		!  5 Af LS: qz
	.if \range
	rotcl	r7		!  6 Ab EX
	.else
	movt	r7		!  6 Ab EX: the outcode
	.endif
	fcmp/gt	fr9,fr0		!  6 Ab FE: x > x1
	add	r11,r1		!  7 Af EX: the next vertex
	lds	r6,fpul		!  7 Af LS
	float	fpul,fr5	!  8 Af FE
	rotcl	r7		!  8 Ab EX
	lds	r5,fpul		!  9 Af LS
	fcmp/gt	fr1,fr10	!  9 Ab FE: y0 > y
	float	fpul,fr6	! 10 Af FE
	mov.l	r10,@(20,r14)	! 10 Ab LS: +20, the key
	rotcl	r7		! 11 Ab EX
	mov.l	r12,@(24,r14)	! 11 Ab LS: +24, the GEOM vertex
	fcmp/gt	fr11,fr1	! 12 Ab FE: y > y1
	add	#1,r10		! 12 Ab EX: the next key
	ftrv	xmtrx,fv4	! 13 Af FE
	fmov.s	fr3,@-r2	! 13 Ab LS: +12, 1/w
	fldi1	fr3		! 14 Bf LS
	mov	r1,r6		! 14 Af MT
	add	#\ahead,r6		! 15 Af EX: (32 bytes on)
	fmov.s	fr1,@-r2	! 15 Ab LS: +8
	mov	r1,r12		! 16 Bf MT: the next's address
	rotcl	r7		! 16 Ab EX
	mov.l	r7,@(16,r14)	! 17 Ab LS: +16, the outcode
	or	r7,r8		! 17 Ab EX
	fmov.s	fr0,@-r2	! 18 Ab LS: +4
	fmul	fr7,fr7		! 18 Af FE: w w
	pref	@r6		! 19 Af LS: two lines on
	and	r7,r9		! 19 Ab EX
	add	#32,r14		! 20 Ab EX: the next record
	mov.w	@r1+,r5		! 20 Bf LS: qx
	add	#44,r2		! 21 Ab EX: the next record's +16
	fsrra	fr7		! 21 Af FE: 1/w
	dt	r3		! 22 EX
	lds	r5,fpul		! 22 Bf LS
	mov.w	@r1+,r6		! 23 Bf LS: qy
	float	fpul,fr0	! 23 Bf FE
	bt	\name\()_out	! 24 BR: an odd count's last
	lds	r6,fpul		! 25 Bf LS
	fmul	fr7,fr4		! 25 Bb FE: x
	movca.l	r0,@r14		! 26 Bb LS: its line, the command word
	float	fpul,fr1	! 26 Bf FE
	mov.w	@r1,r5		! 27 Bf LS: qz
	add	r11,r1		! 27 Bf EX: the next vertex
	.if \range
	fcmp/gt	fr13,fr7	!    Bb FE: 1/w > far, within the range
	movt	r7		!    Bb EX: the outcode
	shll	r7		!    Bb EX: (no near bit)
	.endif
	fcmp/gt	fr4,fr8		! 28 Bb FE: x0 > x
	lds	r5,fpul		! 29 Bf LS
	fmul	fr7,fr5		! 29 Bb FE: y
	.if \range
	rotcl	r7		! 30 Bb EX
	.else
	movt	r7		! 30 Bb EX: the outcode
	.endif
	fcmp/gt	fr9,fr4		! 30 Bb FE: x > x1
	float	fpul,fr2	! 31 Bf FE
	fmov.s	fr7,@-r2	! 31 Bb LS: +12, 1/w
	rotcl	r7		! 32 Bb EX
	fmov.s	fr5,@-r2	! 32 Bb LS: +8
	fcmp/gt	fr5,fr10	! 33 Bb FE: y0 > y
	mov.l	r13,@(24,r14)	! 33 Bb LS: +24, the GEOM vertex
	mov	r1,r6		! 34 Bf MT
	ftrv	xmtrx,fv0	! 34 Bf FE
	rotcl	r7		! 35 Bb EX
	add	#\ahead,r6		! 36 Bf EX: (32 bytes on)
	mov.l	r10,@(20,r14)	! 36 Bb LS: +20, the key
	fmov.s	fr4,@-r2	! 37 Bb LS: +4
	fcmp/gt	fr11,fr5	! 38 Bb FE: y > y1
	add	#44,r2		! 38 Bb EX: the next record's +16
	fmul	fr3,fr3		! 39 Bf FE: w w
	add	#1,r10		! 39 Bb EX: the next key
	rotcl	r7		! 40 Bb EX
	pref	@r6		! 40 Bf LS: two lines on
	or	r7,r8		! 41 Bb EX
	mov.l	r7,@(16,r14)	! 41 Bb LS: +16, the outcode
	add	#32,r14		! 42 Bb EX: the next record
	fsrra	fr3		! 42 Bf FE: 1/w
	dt	r3		! 43 EX
	bf/s	\name\()_pair	! 44 BR
	and	r7,r9		! 44 Bb EX
	.endif
\name\()_out:
	mov.l	r8,@(48,r4)
	mov	#0,r0
	mov.l	r9,@(52,r4)
	mov.l	r0,@(56,r4)		! no density
	.if \range
	fmov.s	@r15+,fr13
	.endif
	.if \near
	fmov.s	@r15+,fr12
	.endif
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
	.align 2
\name\()_flags:
	.long	0xe0000000
	.endm

#ifdef HALO_DC_PROBE_N134_PREF
/* PROBE (phase N134, --probe-define HALO_DC_PROBE_N134_PREF): the console reads the structure's transform stage with 2.6
times the model's data-cache stall (disc 285, the 4-view fight's PMCR). Each two-in-flight transform is built three times,
its GEOM vertex prefetched 32 (as today), 64 or 96 bytes past the next one, and its name is a jump to the one the A/B
window asks for (DC_AB5 bit 14: 64, bit 30: 96; every window takes the jump). The same bits: only pref moves */
	.macro	N134_PREF name, near, range, fog
	.align 5
	.global \name
\name:
	mov.l	\name\()_abp,r0
	mov.l	@r0,r0
	mov.l	\name\()_m96,r2
	mov.l	\name\()_k96,r1
	tst	r2,r0
	bf	9f
	mov.l	\name\()_m64,r2
	mov.l	\name\()_k64,r1
	tst	r2,r0
	bf	9f
	mov.l	\name\()_k32,r1
9:	jmp	@r1
	nop
	.align 2
\name\()_abp:	.long	_dc_ab_flags5
\name\()_m64:	.long	0x00004000
\name\()_m96:	.long	0x40000000
\name\()_k32:	.long	\name\()_p32
\name\()_k64:	.long	\name\()_p64
\name\()_k96:	.long	\name\()_p96
	.if \fog
	TRANSFORM_TWO_FOG \name\()_p32, \range, \near, 32
	TRANSFORM_TWO_FOG \name\()_p64, \range, \near, 64
	TRANSFORM_TWO_FOG \name\()_p96, \range, \near, 96
	.else
	TRANSFORM_TWO \name\()_p32, \near, \range, 32
	TRANSFORM_TWO \name\()_p64, \near, \range, 64
	TRANSFORM_TWO \name\()_p96, \near, \range, 96
	.endif
	.endm
#endif
#ifdef HALO_DC_PROBE_N134_PREF
	N134_PREF _dc_fk_transform_plain_two, 0, 0, 0
#else
	TRANSFORM_TWO _dc_fk_transform_plain_two, 0
#endif
#ifdef HALO_DC_PROBE_N134_PREF
	N134_PREF _dc_fk_transform_near_two, 1, 0, 0
#else
	TRANSFORM_TWO _dc_fk_transform_near_two, 1
#endif

/* dc_fk_transform_fog_two(t), _range_fog_two(t) (the structure's, without
the near plane): dc_fk_transform_fog's and _range_fog's bits. As the pair
above, with each vertex's 1/w in its vector's z (dead without the near
plane: fsrra(w w) there) and its w kept for the density, w scale + offset in
the back; the density in r4 and its clamp by r7 and r6, the maximum at
@r15; each density << 8 OR'd into r8 above the outcodes (bits 0-5), so that
the outcodes' OR is r8's low byte and the densest r8 >> 8. A pair: fog 81
cycles (40.5 a vertex, the loop above's model cycles 73.3), range 86 (43,
74.4): the clamp's shll and subc take T between the outcode's compares.
fr12 the scale, fr13 the offset, fr14 the detail map's far (RANGE).

_near_fog_two(t), _range_near_fog_two(t) (the structure's across the near
plane): z is the near plane's test, so the back takes it first, then makes
1/w in z (fsrra(w w)) and the density from w; 0 in fr14 (fr15 with RANGE).
With RANGE the near bit waits in r6 (movt) for the range bit, which needs
1/w: movt r7, shll r7, or r6,r7 (the loop above's range and near rotcl). A
pair: near 84 cycles (42 a vertex, the loop above's model cycles 76), range
near 85 (42.5, 76.1). */

	.macro	TRANSFORM_TWO_FOG name, range, near=0, ahead=32
	.align 5
	.global \name
\name:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15		! (callee-saved)
	fmov.s	fr13,@-r15
	.if \range | \near
	fmov.s	fr14,@-r15
	.endif
	.if \range & \near
	fmov.s	fr15,@-r15
	fldi0	fr15			! (0 > z: behind the near plane)
	.elseif \near
	fldi0	fr14
	.endif
	mov.l	r4,@-r15		! the transform (r4 the density)
	mov.l	@(40,r4),r0		! the fog's maximum
	mov.l	r0,@-r15		! at @r15
	mov.l	@(12,r4),r3		! the count
	mov	#0,r8			! the outcodes' OR, the densities'
	mov.l	@r4,r1			! the GEOM vertices
	mov	#-1,r9			! the outcodes' AND
	tst	r3,r3
	bt	\name\()_out
	/* the first vertex's front into fv0 */
	mov.l	@(4,r4),r11		! the stride
	mov	r1,r12			! its address
	mov.w	@r1+,r5			! qx
	mov	r4,r0
	mov.w	@r1+,r6			! qy
	add	#16,r0
	lds	r5,fpul
	mov.w	@r1,r5			! qz
	float	fpul,fr0
	lds	r6,fpul
	float	fpul,fr1
	lds	r5,fpul
	float	fpul,fr2
	fldi1	fr3
	ftrv	xmtrx,fv0
	add	#-4,r11			! (two of the three mov.w move r1)
	fmov.s	@r0+,fr8		! x0
	add	r11,r1			! the next vertex
	fmov.s	@r0+,fr9		! x1
	fmov.s	@r0+,fr10		! y0
	fmov.s	@r0+,fr11		! y1
	fmov.s	@r0+,fr12		! the fog's scale
	fmov.s	@r0+,fr13		! and offset
	pref	@r1
	.if \range
	mov	r4,r0
	add	#64,r0
	fmov.s	@r0,fr14		! the detail map's far (1 / its range)
	.endif
	mov.l	@(8,r4),r14		! the staging records
	.if \near == 0
	fmov	fr3,fr2
	.endif
	mov.l	@(60,r4),r10		! the first index (first_key)
	.if \near == 0
	fmul	fr2,fr2			! w w
	.endif
	mov	r14,r2
	mov.l	\name\()_flags,r0	! the command word
	.if \near == 0
	fsrra	fr2			! 1/w
	.endif
	add	#16,r2			! the record's +16
	.align 5
\name\()_pair:
	.if \near
	.if \range
	fcmp/gt	fr2,fr15	!  0 Ab FE: 0 > z
	fmov	fr3,fr2		!  0 Ab LS: w
	fmul	fr12,fr3	!  1 Ab FE: w scale
	fmul	fr2,fr2		!  2 Ab FE: w w
	mov	r1,r13		!  2 Af MT: the next's address
	fadd	fr13,fr3	!  4 Ab FE: + offset
	movt	r6		!  4 Ab EX: the near bit
	fsrra	fr2		!  5 Ab FE: 1/w
	ftrc	fr3,fpul	!  7 Ab FE
	fcmp/gt	fr14,fr2	!  9 Ab FE: 1/w > far
	sts	fpul,r4		! 10 Ab LS: the density
	movt	r7		! 11 Ab EX: the outcode
	mov	r4,r5		! 13 Ab MT
	shll	r7		! 13 Ab EX
	shll	r5		! 14 Ab EX
	subc	r5,r5		! 15 Ab EX
	fmul	fr2,fr1		! 15 Ab FE: y
	not	r5,r5		! 16 Ab EX
	and	r5,r4		! 17 Ab EX
	mov.l	@r15,r5		! 17 Ab LS
	or	r6,r7		! 18 Ab EX: the near bit below the range bit
	fmul	fr2,fr0		! 18 Ab FE: x
	movca.l	r0,@r14		! 19 Ab LS: its line, the command word
	sub	r4,r5		! 19 Ab EX
	mov	r5,r6		! 20 Ab MT
	fmov.s	fr2,@-r2	! 20 Ab LS: +12, 1/w
	shll	r6		! 21 Ab EX
	subc	r6,r6		! 22 Ab EX
	fcmp/gt	fr0,fr8		! 23 Ab FE: x0 > x
	and	r6,r5		! 23 Ab EX
	add	r5,r4		! 24 Ab EX
	mov.w	@r1+,r5		! 24 Af LS: qx
	fmov.s	fr1,@-r2	! 25 Ab LS: +8
	shll8	r4		! 25 Ab EX
	fmov.s	fr0,@-r2	! 26 Ab LS: +4
	rotcl	r7		! 26 Ab EX
	lds	r5,fpul		! 27 Af LS
	fcmp/gt	fr9,fr0		! 27 Ab FE: x > x1
	float	fpul,fr4	! 28 Af FE
	mov.w	@r1+,r6		! 28 Af LS: qy
	mov.l	r12,@(24,r14)	! 29 Ab LS: +24, the GEOM vertex
	rotcl	r7		! 29 Ab EX
	fcmp/gt	fr1,fr10	! 30 Ab FE: y0 > y
	lds	r6,fpul		! 30 Af LS
	mov.w	@r1,r5		! 31 Af LS: qz
	or	r4,r8		! 31 Ab EX: the densities, << 8
	fldi1	fr7		! 32 Af LS
	rotcl	r7		! 32 Ab EX
	float	fpul,fr5	! 33 Af FE
	lds	r5,fpul		! 33 Af LS
	or	r10,r4		! 34 Ab EX: the key
	fcmp/gt	fr11,fr1	! 34 Ab FE: y > y1
	add	#1,r10		! 35 Ab EX: the next key
	float	fpul,fr6	! 35 Af FE
	rotcl	r7		! 36 Ab EX
	mov.l	r4,@(20,r14)	! 36 Ab LS: +20, the key
	mov.l	r7,@(16,r14)	! 37 Ab LS: +16, the outcode
	or	r7,r8		! 37 Ab EX
	ftrv	xmtrx,fv4	! 38 Af FE
	add	#44,r2		! 38 Ab EX: the next record's +16
	add	#32,r14		! 39 Ab EX: the next record
	and	r7,r9		! 40 Ab EX
	dt	r3		! 41 EX
	add	r11,r1		! 42 Af EX: the next vertex
	bt	\name\()_out	! 42 BR: an odd count's last
	fcmp/gt	fr6,fr15	! 43 Bb FE: 0 > z
	fmov	fr7,fr6		! 43 Bb LS: w
	fmul	fr12,fr7	! 44 Bb FE: w scale
	fmul	fr6,fr6		! 45 Bb FE: w w
	mov	r1,r6		! 45 Af MT
	movca.l	r0,@r14		! 46 Bb LS: its line, the command word
	add	#\ahead,r6		! 46 Af EX: (32 bytes on)
	pref	@r6		! 47 Af LS: two lines on
	fadd	fr13,fr7	! 47 Bb FE: + offset
	movt	r6		! 48 Bb EX: the near bit
	fsrra	fr6		! 48 Bb FE: 1/w
	ftrc	fr7,fpul	! 50 Bb FE
	mov	r1,r12		! 50 Bf MT: the next's address
	fcmp/gt	fr14,fr6	! 52 Bb FE: 1/w > far
	fmul	fr6,fr4		! 53 Bb FE: x
	sts	fpul,r4		! 53 Bb LS: the density
	movt	r7		! 54 Bb EX: the outcode
	fmul	fr6,fr5		! 54 Bb FE: y
	shll	r7		! 55 Bb EX
	fldi1	fr3		! 55 Bf LS
	mov	r4,r5		! 56 Bb MT
	or	r6,r7		! 56 Bb EX: the near bit below the range bit
	shll	r5		! 57 Bb EX
	subc	r5,r5		! 58 Bb EX
	not	r5,r5		! 59 Bb EX
	and	r5,r4		! 60 Bb EX
	mov.l	@r15,r5		! 60 Bb LS
	fmov.s	fr6,@-r2	! 61 Bb LS: +12, 1/w
	mov.l	r13,@(24,r14)	! 62 Bb LS: +24, the GEOM vertex
	sub	r4,r5		! 62 Bb EX
	mov	r5,r6		! 63 Bb MT
	fmov.s	fr5,@-r2	! 63 Bb LS: +8
	shll	r6		! 64 Bb EX
	fmov.s	fr4,@-r2	! 64 Bb LS: +4
	subc	r6,r6		! 65 Bb EX
	fcmp/gt	fr4,fr8		! 66 Bb FE: x0 > x
	and	r6,r5		! 66 Bb EX
	add	r5,r4		! 67 Bb EX
	mov.w	@r1+,r5		! 67 Bf LS: qx
	rotcl	r7		! 68 Bb EX
	fcmp/gt	fr9,fr4		! 69 Bb FE: x > x1
	mov.w	@r1+,r6		! 69 Bf LS: qy
	add	#44,r2		! 70 Bb EX: the next record's +16
	lds	r5,fpul		! 70 Bf LS
	rotcl	r7		! 71 Bb EX
	mov.w	@r1,r5		! 71 Bf LS: qz
	fcmp/gt	fr5,fr10	! 72 Bb FE: y0 > y
	shll8	r4		! 72 Bb EX
	float	fpul,fr0	! 73 Bf FE
	lds	r6,fpul		! 73 Bf LS
	or	r4,r8		! 74 Bb EX: the densities, << 8
	float	fpul,fr1	! 74 Bf FE
	or	r10,r4		! 75 Bb EX: the key
	lds	r5,fpul		! 75 Bf LS
	float	fpul,fr2	! 76 Bf FE
	rotcl	r7		! 76 Bb EX
	add	#1,r10		! 77 Bb EX: the next key
	fcmp/gt	fr11,fr5	! 77 Bb FE: y > y1
	add	r11,r1		! 78 Bf EX: the next vertex
	mov	r1,r6		! 79 Bf MT
	rotcl	r7		! 79 Bb EX
	ftrv	xmtrx,fv0	! 80 Bf FE
	or	r7,r8		! 80 Bb EX
	mov.l	r7,@(16,r14)	! 81 Bb LS: +16, the outcode
	add	#\ahead,r6		! 81 Bf EX: (32 bytes on)
	mov.l	r4,@(20,r14)	! 82 Bb LS: +20, the key
	add	#32,r14		! 82 Bb EX: the next record
	pref	@r6		! 83 Bf LS: two lines on
	dt	r3		! 83 EX
	bf/s	\name\()_pair	! 84 BR
	and	r7,r9		! 84 Bb EX
	.else
	fcmp/gt	fr2,fr14	!  0 Ab FE: 0 > z
	fmov	fr3,fr2		!  0 Ab LS: w
	fmul	fr12,fr3	!  1 Ab FE: w scale
	fadd	fr13,fr3	!  4 Ab FE: + offset
	ftrc	fr3,fpul	!  7 Ab FE
	fldi1	fr7		!  7 Af LS
	fmul	fr2,fr2		!  8 Ab FE: w w
	sts	fpul,r4		! 10 Ab LS: the density
	movt	r7		! 10 Ab EX: the outcode
	movca.l	r0,@r14		! 11 Ab LS: its line, the command word
	mov	r4,r5		! 13 Ab MT
	fsrra	fr2		! 13 Ab FE: 1/w
	mov.l	r12,@(24,r14)	! 14 Ab LS: +24, the GEOM vertex
	shll	r5		! 14 Ab EX
	subc	r5,r5		! 15 Ab EX
	not	r5,r5		! 16 Ab EX
	and	r5,r4		! 17 Ab EX
	mov.l	@r15,r5		! 17 Ab LS
	fmul	fr2,fr0		! 18 Ab FE: x
	sub	r4,r5		! 19 Ab EX
	fmul	fr2,fr1		! 19 Ab FE: y
	mov	r5,r6		! 20 Ab MT
	shll	r6		! 21 Ab EX
	mov	r1,r13		! 21 Af MT: the next's address
	subc	r6,r6		! 22 Ab EX
	fmov.s	fr2,@-r2	! 22 Ab LS: +12, 1/w
	and	r6,r5		! 23 Ab EX
	fcmp/gt	fr0,fr8		! 23 Ab FE: x0 > x
	add	r5,r4		! 24 Ab EX
	mov.w	@r1+,r5		! 24 Af LS: qx
	fmov.s	fr1,@-r2	! 25 Ab LS: +8
	rotcl	r7		! 25 Ab EX
	fcmp/gt	fr9,fr0		! 26 Ab FE: x > x1
	shll8	r4		! 26 Ab EX
	lds	r5,fpul		! 27 Af LS
	or	r4,r8		! 27 Ab EX: the densities, << 8
	rotcl	r7		! 28 Ab EX
	mov.w	@r1+,r6		! 28 Af LS: qy
	fcmp/gt	fr1,fr10	! 29 Ab FE: y0 > y
	or	r10,r4		! 29 Ab EX: the key
	mov.w	@r1,r5		! 30 Af LS: qz
	float	fpul,fr4	! 30 Af FE
	add	r11,r1		! 31 Af EX: the next vertex
	lds	r6,fpul		! 31 Af LS
	rotcl	r7		! 32 Ab EX
	float	fpul,fr5	! 32 Af FE
	lds	r5,fpul		! 33 Af LS
	fcmp/gt	fr11,fr1	! 33 Ab FE: y > y1
	float	fpul,fr6	! 34 Af FE
	add	#1,r10		! 34 Ab EX: the next key
	rotcl	r7		! 35 Ab EX
	fmov.s	fr0,@-r2	! 35 Ab LS: +4
	mov.l	r7,@(16,r14)	! 36 Ab LS: +16, the outcode
	and	r7,r9		! 36 Ab EX
	or	r7,r8		! 37 Ab EX
	ftrv	xmtrx,fv4	! 37 Af FE
	add	#44,r2		! 38 Ab EX: the next record's +16
	mov.l	r4,@(20,r14)	! 38 Ab LS: +20, the key
	add	#32,r14		! 39 Ab EX: the next record
	mov	r1,r6		! 39 Af MT
	dt	r3		! 40 EX
	bt	\name\()_out	! 41 BR: an odd count's last
	fcmp/gt	fr6,fr14	! 42 Bb FE: 0 > z
	fmov	fr7,fr6		! 42 Bb LS: w
	fmul	fr12,fr7	! 43 Bb FE: w scale
	fadd	fr13,fr7	! 46 Bb FE: + offset
	movca.l	r0,@r14		! 46 Bb LS: its line, the command word
	fmul	fr6,fr6		! 47 Bb FE: w w
	ftrc	fr7,fpul	! 49 Bb FE
	add	#\ahead,r6		! 49 Af EX: (32 bytes on)
	pref	@r6		! 50 Af LS: two lines on
	fsrra	fr6		! 50 Bb FE: 1/w
	sts	fpul,r4		! 52 Bb LS: the density
	movt	r7		! 52 Bb EX: the outcode
	mov	r4,r5		! 55 Bb MT
	mov	r1,r12		! 55 Bf MT: the next's address
	shll	r5		! 56 Bb EX
	fldi1	fr3		! 56 Bf LS
	fmul	fr6,fr4		! 57 Bb FE: x
	subc	r5,r5		! 57 Bb EX
	not	r5,r5		! 58 Bb EX
	and	r5,r4		! 59 Bb EX
	mov.l	@r15,r5		! 59 Bb LS
	fmul	fr6,fr5		! 60 Bb FE: y
	sub	r4,r5		! 61 Bb EX
	fmov.s	fr6,@-r2	! 61 Bb LS: +12, 1/w
	mov.l	r13,@(24,r14)	! 62 Bb LS: +24, the GEOM vertex
	mov	r5,r6		! 62 Bb MT
	shll	r6		! 63 Bb EX
	fmov.s	fr5,@-r2	! 63 Bb LS: +8
	fmov.s	fr4,@-r2	! 64 Bb LS: +4
	subc	r6,r6		! 64 Bb EX
	fcmp/gt	fr4,fr8		! 65 Bb FE: x0 > x
	and	r6,r5		! 65 Bb EX
	add	r5,r4		! 66 Bb EX
	rotcl	r7		! 67 Bb EX
	mov.w	@r1+,r5		! 67 Bf LS: qx
	shll8	r4		! 68 Bb EX
	fcmp/gt	fr9,fr4		! 68 Bb FE: x > x1
	add	#44,r2		! 69 Bb EX: the next record's +16
	lds	r5,fpul		! 69 Bf LS
	mov.w	@r1+,r6		! 70 Bf LS: qy
	rotcl	r7		! 70 Bb EX
	float	fpul,fr0	! 71 Bf FE
	or	r4,r8		! 71 Bb EX: the densities, << 8
	fcmp/gt	fr5,fr10	! 72 Bb FE: y0 > y
	or	r10,r4		! 72 Bb EX: the key
	mov.w	@r1,r5		! 73 Bf LS: qz
	add	r11,r1		! 73 Bf EX: the next vertex
	rotcl	r7		! 74 Bb EX
	lds	r6,fpul		! 74 Bf LS
	float	fpul,fr1	! 75 Bf FE
	lds	r5,fpul		! 75 Bf LS
	float	fpul,fr2	! 76 Bf FE
	mov	r1,r6		! 76 Bf MT
	add	#\ahead,r6		! 77 Bf EX: (32 bytes on)
	fcmp/gt	fr11,fr5	! 77 Bb FE: y > y1
	add	#1,r10		! 78 Bb EX: the next key
	rotcl	r7		! 79 Bb EX
	ftrv	xmtrx,fv0	! 79 Bf FE
	or	r7,r8		! 80 Bb EX
	mov.l	r7,@(16,r14)	! 80 Bb LS: +16, the outcode
	mov.l	r4,@(20,r14)	! 81 Bb LS: +20, the key
	add	#32,r14		! 81 Bb EX: the next record
	pref	@r6		! 82 Bf LS: two lines on
	dt	r3		! 82 EX
	bf/s	\name\()_pair	! 83 BR
	and	r7,r9		! 83 Bb EX
	.endif
	.elseif \range
	mov	r1,r13		!  0 Af MT: the next's address
	fmul	fr12,fr3	!  0 Ab FE: w scale
	fadd	fr13,fr3	!  3 Ab FE: + offset
	ftrc	fr3,fpul	!  6 Ab FE
	sts	fpul,r4		!  9 Ab LS: the density
	fmul	fr2,fr0		!  9 Ab FE: x
	movca.l	r0,@r14		! 10 Ab LS: its line, the command word
	mov.w	@r1+,r5		! 11 Af LS: qx
	mov	r4,r7		! 12 Ab MT
	shll	r7		! 13 Ab EX
	subc	r7,r7		! 14 Ab EX
	not	r7,r7		! 15 Ab EX
	fmov.s	fr2,@-r2	! 15 Ab LS: +12, 1/w
	and	r7,r4		! 16 Ab EX
	mov.l	@r15,r7		! 16 Ab LS: the maximum
	lds	r5,fpul		! 17 Af LS
	sub	r4,r7		! 18 Ab EX
	fmul	fr2,fr1		! 18 Ab FE: y
	fldi1	fr7		! 19 Af LS
	mov	r7,r6		! 19 Ab MT
	shll	r6		! 20 Ab EX
	subc	r6,r6		! 21 Ab EX
	fcmp/gt	fr14,fr2	! 22 Ab FE: 1/w > far
	and	r6,r7		! 22 Ab EX
	add	r7,r4		! 23 Ab EX
	mov.w	@r1+,r6		! 23 Af LS: qy
	float	fpul,fr4	! 24 Af FE
	movt	r7		! 24 Ab EX: the outcode
	shll	r7		! 25 Ab EX
	mov.w	@r1,r5		! 25 Af LS: qz
	fcmp/gt	fr0,fr8		! 26 Ab FE: x0 > x
	shll8	r4		! 26 Ab EX
	or	r4,r8		! 27 Ab EX: the densities, << 8
	lds	r6,fpul		! 27 Af LS
	float	fpul,fr5	! 28 Af FE
	rotcl	r7		! 28 Ab EX
	fcmp/gt	fr9,fr0		! 29 Ab FE: x > x1
	fmov.s	fr1,@-r2	! 29 Ab LS: +8
	add	r11,r1		! 30 Af EX: the next vertex
	lds	r5,fpul		! 30 Af LS
	mov	r1,r6		! 31 Af MT
	rotcl	r7		! 31 Ab EX
	fmov.s	fr0,@-r2	! 32 Ab LS: +4
	fcmp/gt	fr1,fr10	! 32 Ab FE: y0 > y
	add	#44,r2		! 33 Ab EX: the next record's +16
	float	fpul,fr6	! 33 Af FE
	rotcl	r7		! 34 Ab EX
	mov.l	r12,@(24,r14)	! 34 Ab LS: +24, the GEOM vertex
	or	r10,r4		! 35 Ab EX: the key
	fcmp/gt	fr11,fr1	! 35 Ab FE: y > y1
	ftrv	xmtrx,fv4	! 36 Af FE
	add	#1,r10		! 36 Ab EX: the next key
	mov.l	r4,@(20,r14)	! 37 Ab LS: +20, the key
	rotcl	r7		! 37 Ab EX
	and	r7,r9		! 38 Ab EX
	mov	r1,r12		! 38 Bf MT: the next's address
	mov.l	r7,@(16,r14)	! 39 Ab LS: +16, the outcode
	or	r7,r8		! 39 Ab EX
	fldi1	fr3		! 40 Bf LS
	add	#32,r14		! 40 Ab EX: the next record
	fmov	fr7,fr6		! 41 Af LS
	dt	r3		! 41 EX
	bt	\name\()_out	! 42 BR: an odd count's last
	fmul	fr12,fr7	! 42 Bb FE: w scale
	fmul	fr6,fr6		! 43 Af FE: w w
	fadd	fr13,fr7	! 45 Bb FE: + offset
	movca.l	r0,@r14		! 45 Bb LS: its line, the command word
	add	#\ahead,r6		! 46 Af EX: (32 bytes on)
	ftrc	fr7,fpul	! 48 Bb FE
	sts	fpul,r4		! 51 Bb LS: the density
	fsrra	fr6		! 51 Af FE: 1/w
	mov.l	r13,@(24,r14)	! 52 Bb LS: +24, the GEOM vertex
	mov	r4,r7		! 54 Bb MT
	shll	r7		! 55 Bb EX
	mov.w	@r1+,r5		! 55 Bf LS: qx
	subc	r7,r7		! 56 Bb EX
	fmul	fr6,fr5		! 56 Bb FE: y
	not	r7,r7		! 57 Bb EX
	and	r7,r4		! 58 Bb EX
	mov.l	@r15,r7		! 58 Bb LS: the maximum
	fmov.s	fr6,@-r2	! 59 Bb LS: +12, 1/w
	pref	@r6		! 60 Af LS: two lines on
	sub	r4,r7		! 60 Bb EX
	mov	r7,r6		! 61 Bb MT
	lds	r5,fpul		! 61 Bf LS
	shll	r6		! 62 Bb EX
	float	fpul,fr0	! 62 Bf FE
	fmul	fr6,fr4		! 63 Bb FE: x
	subc	r6,r6		! 63 Bb EX
	and	r6,r7		! 64 Bb EX
	fcmp/gt	fr14,fr6	! 64 Bb FE: 1/w > far
	mov.w	@r1+,r6		! 65 Bf LS: qy
	add	r7,r4		! 65 Bb EX
	movt	r7		! 66 Bb EX: the outcode
	lds	r6,fpul		! 67 Bf LS
	shll	r7		! 67 Bb EX
	mov.w	@r1,r5		! 68 Bf LS: qz
	fcmp/gt	fr4,fr8		! 68 Bb FE: x0 > x
	float	fpul,fr1	! 69 Bf FE
	add	r11,r1		! 69 Bf EX: the next vertex
	rotcl	r7		! 70 Bb EX
	lds	r5,fpul		! 70 Bf LS
	fmov.s	fr5,@-r2	! 71 Bb LS: +8
	fcmp/gt	fr9,fr4		! 71 Bb FE: x > x1
	shll8	r4		! 72 Bb EX
	float	fpul,fr2	! 72 Bf FE
	mov	r1,r6		! 73 Bf MT
	rotcl	r7		! 73 Bb EX
	or	r4,r8		! 74 Bb EX: the densities, << 8
	fcmp/gt	fr5,fr10	! 74 Bb FE: y0 > y
	ftrv	xmtrx,fv0	! 75 Bf FE
	or	r10,r4		! 75 Bb EX: the key
	add	#\ahead,r6		! 76 Bf EX: (32 bytes on)
	pref	@r6		! 77 Bf LS: two lines on
	add	#1,r10		! 77 Bb EX: the next key
	rotcl	r7		! 78 Bb EX
	fmov.s	fr4,@-r2	! 78 Bb LS: +4
	mov.l	r4,@(20,r14)	! 79 Bb LS: +20, the key
	fcmp/gt	fr11,fr5	! 79 Bb FE: y > y1
	add	#44,r2		! 80 Bb EX: the next record's +16
	fmov	fr3,fr2		! 80 Bf LS
	fmul	fr2,fr2		! 81 Bf FE: w w
	rotcl	r7		! 81 Bb EX
	mov.l	r7,@(16,r14)	! 82 Bb LS: +16, the outcode
	or	r7,r8		! 82 Bb EX
	add	#32,r14		! 83 Bb EX: the next record
	fsrra	fr2		! 84 Bf FE: 1/w
	dt	r3		! 84 EX
	bf/s	\name\()_pair	! 85 BR
	and	r7,r9		! 85 Bb EX
	.else
	fmul	fr12,fr3	!  0 Ab FE: w scale
	mov	r1,r13		!  0 Af MT: the next's address
	fldi1	fr7		!  1 Af LS
	movca.l	r0,@r14		!  2 Ab LS: its line, the command word
	fadd	fr13,fr3	!  3 Ab FE: + offset
	mov.w	@r1+,r5		!  3 Af LS: qx
	ftrc	fr3,fpul	!  6 Ab FE
	sts	fpul,r4		!  9 Ab LS: the density
	mov	r4,r7		! 12 Ab MT
	lds	r5,fpul		! 12 Af LS
	shll	r7		! 13 Ab EX
	fmov.s	fr2,@-r2	! 13 Ab LS: +12, 1/w
	fmul	fr2,fr0		! 14 Ab FE: x
	subc	r7,r7		! 14 Ab EX
	not	r7,r7		! 15 Ab EX
	fmul	fr2,fr1		! 15 Ab FE: y
	and	r7,r4		! 16 Ab EX
	mov.l	@r15,r7		! 16 Ab LS: the maximum
	sub	r4,r7		! 18 Ab EX
	fmov.s	fr1,@-r2	! 18 Ab LS: +8
	mov	r7,r6		! 19 Ab MT
	float	fpul,fr4	! 19 Af FE
	shll	r6		! 20 Ab EX
	subc	r6,r6		! 21 Ab EX
	and	r6,r7		! 22 Ab EX
	fcmp/gt	fr0,fr8		! 22 Ab FE: x0 > x
	add	r7,r4		! 23 Ab EX
	mov.w	@r1+,r6		! 23 Af LS: qy
	movt	r7		! 24 Ab EX: the outcode
	fcmp/gt	fr9,fr0		! 24 Ab FE: x > x1
	mov.w	@r1,r5		! 25 Af LS: qz
	add	r11,r1		! 25 Af EX: the next vertex
	rotcl	r7		! 26 Ab EX
	lds	r6,fpul		! 26 Af LS
	float	fpul,fr5	! 27 Af FE
	shll8	r4		! 27 Ab EX
	fcmp/gt	fr1,fr10	! 28 Ab FE: y0 > y
	fmov.s	fr0,@-r2	! 28 Ab LS: +4
	or	r4,r8		! 29 Ab EX: the densities, << 8
	lds	r5,fpul		! 29 Af LS
	float	fpul,fr6	! 30 Af FE
	rotcl	r7		! 30 Ab EX
	or	r10,r4		! 31 Ab EX: the key
	fcmp/gt	fr11,fr1	! 31 Ab FE: y > y1
	mov.l	r12,@(24,r14)	! 32 Ab LS: +24, the GEOM vertex
	add	#1,r10		! 32 Ab EX: the next key
	rotcl	r7		! 33 Ab EX
	ftrv	xmtrx,fv4	! 33 Af FE
	mov	r1,r6		! 34 Af MT
	and	r7,r9		! 34 Ab EX
	mov.l	r4,@(20,r14)	! 35 Ab LS: +20, the key
	add	#44,r2		! 35 Ab EX: the next record's +16
	mov.l	r7,@(16,r14)	! 36 Ab LS: +16, the outcode
	or	r7,r8		! 36 Ab EX
	add	#32,r14		! 37 Ab EX: the next record
	fmov	fr7,fr6		! 38 Af LS
	dt	r3		! 38 EX
	bt	\name\()_out	! 39 BR: an odd count's last
	fmul	fr12,fr7	! 39 Bb FE: w scale
	fmul	fr6,fr6		! 40 Af FE: w w
	fadd	fr13,fr7	! 42 Bb FE: + offset
	mov	r1,r12		! 42 Bf MT: the next's address
	mov.w	@r1+,r5		! 43 Bf LS: qx
	add	#\ahead,r6		! 43 Af EX: (32 bytes on)
	ftrc	fr7,fpul	! 45 Bb FE
	sts	fpul,r4		! 48 Bb LS: the density
	fsrra	fr6		! 48 Af FE: 1/w
	movca.l	r0,@r14		! 49 Bb LS: its line, the command word
	lds	r5,fpul		! 50 Bf LS
	float	fpul,fr0	! 51 Bf FE
	mov	r4,r7		! 51 Bb MT
	mov.l	r13,@(24,r14)	! 52 Bb LS: +24, the GEOM vertex
	shll	r7		! 52 Bb EX
	subc	r7,r7		! 53 Bb EX
	fldi1	fr3		! 53 Bf LS
	not	r7,r7		! 54 Bb EX
	and	r7,r4		! 55 Bb EX
	mov.l	@r15,r7		! 55 Bb LS: the maximum
	pref	@r6		! 56 Af LS: two lines on
	fmul	fr6,fr5		! 56 Bb FE: y
	sub	r4,r7		! 57 Bb EX
	fmul	fr6,fr4		! 57 Bb FE: x
	fmov.s	fr6,@-r2	! 58 Bb LS: +12, 1/w
	mov	r7,r6		! 58 Bb MT
	shll	r6		! 59 Bb EX
	subc	r6,r6		! 60 Bb EX
	and	r6,r7		! 61 Bb EX
	mov.w	@r1+,r6		! 61 Bf LS: qy
	fcmp/gt	fr4,fr8		! 62 Bb FE: x0 > x
	fmov.s	fr5,@-r2	! 62 Bb LS: +8
	add	r7,r4		! 63 Bb EX
	mov.w	@r1,r5		! 63 Bf LS: qz
	shll8	r4		! 64 Bb EX
	lds	r6,fpul		! 64 Bf LS
	float	fpul,fr1	! 65 Bf FE
	movt	r7		! 65 Bb EX: the outcode
	fcmp/gt	fr9,fr4		! 66 Bb FE: x > x1
	lds	r5,fpul		! 66 Bf LS
	add	r11,r1		! 67 Bf EX: the next vertex
	float	fpul,fr2	! 67 Bf FE
	rotcl	r7		! 68 Bb EX
	fmov.s	fr4,@-r2	! 68 Bb LS: +4
	or	r4,r8		! 69 Bb EX: the densities, << 8
	fcmp/gt	fr5,fr10	! 69 Bb FE: y0 > y
	ftrv	xmtrx,fv0	! 70 Bf FE
	or	r10,r4		! 70 Bb EX: the key
	add	#1,r10		! 71 Bb EX: the next key
	rotcl	r7		! 72 Bb EX
	mov.l	r4,@(20,r14)	! 72 Bb LS: +20, the key
	add	#44,r2		! 73 Bb EX: the next record's +16
	fcmp/gt	fr11,fr5	! 74 Bb FE: y > y1
	mov	r1,r6		! 74 Bf MT
	add	#\ahead,r6		! 75 Bf EX: (32 bytes on)
	fmov	fr3,fr2		! 75 Bf LS
	fmul	fr2,fr2		! 76 Bf FE: w w
	rotcl	r7		! 76 Bb EX
	or	r7,r8		! 77 Bb EX
	mov.l	r7,@(16,r14)	! 77 Bb LS: +16, the outcode
	add	#32,r14		! 78 Bb EX: the next record
	pref	@r6		! 78 Bf LS: two lines on
	fsrra	fr2		! 79 Bf FE: 1/w
	dt	r3		! 79 EX
	bf/s	\name\()_pair	! 80 BR
	and	r7,r9		! 80 Bb EX
	.endif
\name\()_out:
	mov.l	@(4,r15),r4		! the transform
	extu.b	r8,r0
	mov.l	r0,@(48,r4)		! the outcodes' OR
	mov	r8,r0
	shlr8	r0
	mov.l	r0,@(56,r4)		! the densest
	mov.l	r9,@(52,r4)
	add	#8,r15
	.if \range & \near
	fmov.s	@r15+,fr15
	.endif
	.if \range | \near
	fmov.s	@r15+,fr14
	.endif
	fmov.s	@r15+,fr13
	fmov.s	@r15+,fr12
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
	.align 2
\name\()_flags:
	.long	0xe0000000
	.endm

#ifdef HALO_DC_PROBE_N134_PREF
	N134_PREF _dc_fk_transform_fog_two, 0, 0, 1
#else
	TRANSFORM_TWO_FOG _dc_fk_transform_fog_two, 0
#endif
#ifdef HALO_DC_PROBE_N134_PREF
	N134_PREF _dc_fk_transform_near_fog_two, 1, 0, 1
#else
	TRANSFORM_TWO_FOG _dc_fk_transform_near_fog_two, 0, 1
#endif
#endif

#if defined(HALO_DC_GROUPS_PIPELINED) || defined(HALO_DC_N76_AB)
/* ---------- N76 item 1: the model groups pipelined (build.py
--groups-pipelined; the A/B disc's window --n76-ab)

dc_fk_groups_transform2, dc_fk_groups_outside2, dc_fk_group_matrix2 and
dc_fk_node_screen2: the same bits as the four above, every sum and product
in the same order, with the matrices made two rows (or, a node's, one
column) at a time by pairs (FPSCR.SZ 1, fmov.d), scheduled so that each
fmac's operands are made a few instructions before it:
- a group's matrix goes straight into XMTRX (fmov drN,xdM), not through 64
  bytes on the stack: its four columns of two rows in dr2 dr4 dr6 dr8; fr0
  the fmacs' multiplicand (w, then each origin), fr1 1 - w then the step,
  set from the bits in r4-r7 through FPUL;
- a node's screen matrix by columns: the to_screen's columns by pairs, its
  rows' element in fr0 for four fmacs at a time;
- before the kernel's call, the next group's nodes' screen matrices
  prefetched (the kernel's records and staging between). */

	/* the blend of two rows (h 0: rows 0 1, 1: rows 2 3) of the matrices at
	r2 (a) and r3 (b) into dr2 dr4 dr6 dr8 (column 0..3, each its two rows):
	fr0 w, fr1 1 - w; dr10 (and dr8 at first) the a pairs */
	.macro	BLEND2_HALF h
	mov	#(\h*8),r0
	fmov.d	@(r0,r3),dr2		! b, column 0
	fmov.d	@(r0,r2),dr10		! a
	mov	#(16+\h*8),r0
	fmov.d	@(r0,r3),dr4		! b, column 1
	fmul	fr1,fr2			! b (1 - w)
	fmov.d	@(r0,r2),dr8		! a, column 1 (in column 3's place)
	fmul	fr1,fr3
	mov	#(32+\h*8),r0
	fmov.d	@(r0,r3),dr6		! b, column 2
	fmul	fr1,fr4
	fmul	fr1,fr5
	fmac	fr0,fr10,fr2		! + a w
	fmac	fr0,fr11,fr3
	fmov.d	@(r0,r2),dr10		! a, column 2
	fmac	fr0,fr8,fr4
	fmac	fr0,fr9,fr5
	mov	#(48+\h*8),r0
	fmov.d	@(r0,r3),dr8		! b, column 3
	fmul	fr1,fr6
	fmul	fr1,fr7
	fmac	fr0,fr10,fr6
	fmac	fr0,fr11,fr7
	fmov.d	@(r0,r2),dr10		! a, column 3
	fmul	fr1,fr8
	fmul	fr1,fr9
	fmac	fr0,fr10,fr8
	fmac	fr0,fr11,fr9
	.endm

	/* the dequantisation of the two rows in dr2 dr4 dr6 dr8 (each row
	m3 + o0 m0, + o1 m1, + o2 m2; m0..m2 times the step), into XMTRX's
	pairs x0..x3: fr0 each origin (r5 r6 r7), fr1 the step (r4) */
	.macro	DEQUANT2_HALF x0, x1, x2, x3
	lds	r5,fpul
	fsts	fpul,fr0		! o0
	lds	r4,fpul
	fsts	fpul,fr1		! the step
	fmac	fr0,fr2,fr8		! m3 + o0 m0
	fmac	fr0,fr3,fr9
	lds	r6,fpul
	fsts	fpul,fr0		! o1
	fmul	fr1,fr2			! m0 step
	fmul	fr1,fr3
	fmac	fr0,fr4,fr8		! + o1 m1
	fmac	fr0,fr5,fr9
	lds	r7,fpul
	fsts	fpul,fr0		! o2
	fmul	fr1,fr4
	fmul	fr1,fr5
	fmac	fr0,fr6,fr8		! + o2 m2
	fmac	fr0,fr7,fr9
	fmul	fr1,fr6
	fmul	fr1,fr7
	fmov	dr2,\x0
	fmov	dr4,\x1
	fmov	dr6,\x2
	fmov	dr8,\x3
	.endm

	/* XMTRX = the group at r9's matrix, g at r8 (GROUP_MATRIX's bits);
	r0-r7, fr0-fr11; FPSCR.SZ 0 again at the end */
	.macro	GROUP_MATRIX2 label
	mov.l	@(12,r8),r2		! the screens
	mov.b	@(4,r9),r0		! a
	extu.b	r0,r0
	shll8	r0
	shlr2	r0			! a 64
	add	r0,r2			! a's screen matrix
	mov.l	@(32,r8),r4		! the step's bits
	mov.l	@(36,r8),r5		! the origin's
	mov.l	@(40,r8),r6
	mov.l	@(44,r8),r7
	mov.b	@(7,r9),r0		! single
	tst	r0,r0
	bf	\label\()_single
	mov.l	@(12,r8),r3
	mov.b	@(5,r9),r0		! b
	extu.b	r0,r0
	shll8	r0
	shlr2	r0
	add	r0,r3			! b's screen matrix
	mov.b	@(6,r9),r0		! the weight
	extu.b	r0,r0
	lds	r0,fpul
	mov	#48,r0
	fmov.s	@(r0,r8),fr1		! 1/255
	float	fpul,fr0
	fmul	fr1,fr0			! w
	fldi1	fr1
	fsub	fr0,fr1			! 1 - w
	fschg
	BLEND2_HALF 0
	fmov	dr0,dr10		! w and 1 - w kept
	DEQUANT2_HALF xd0, xd4, xd8, xd12
	fmov	dr10,dr0
	BLEND2_HALF 1
	DEQUANT2_HALF xd2, xd6, xd10, xd14
	fschg
	bra	\label\()_done
	nop
\label\()_single:
	fschg
	fmov.d	@r2,dr2			! a, rows 0 1
	mov	#16,r0
	fmov.d	@(r0,r2),dr4
	mov	#32,r0
	fmov.d	@(r0,r2),dr6
	mov	#48,r0
	fmov.d	@(r0,r2),dr8
	DEQUANT2_HALF xd0, xd4, xd8, xd12
	mov	#8,r0
	fmov.d	@(r0,r2),dr2		! rows 2 3
	mov	#24,r0
	fmov.d	@(r0,r2),dr4
	mov	#40,r0
	fmov.d	@(r0,r2),dr6
	mov	#56,r0
	fmov.d	@(r0,r2),dr8
	DEQUANT2_HALF xd2, xd6, xd10, xd14
	fschg
\label\()_done:
	.endm

	/* column c of a node's screen matrix (NODE_SCREEN's bits): its four
	rows in dr6 dr8 (a1 r1, + a0 r0, + a2 r2, + a3 r3 each), r4 to_screen
	(its columns by pairs), r5 the rows (their element through r2 r3 and
	FPUL into fr0), r6 the screen matrix; FPSCR.SZ 1 */
	.macro	NODE2_COLUMN c
	mov.l	@(16+\c*4,r5),r2	! r1's bits
	mov	#16,r0
	fmov.d	@(r0,r4),dr6		! a1, rows 0 1
	mov	#24,r0
	fmov.d	@(r0,r4),dr8		! rows 2 3
	lds	r2,fpul
	fsts	fpul,fr0		! r1
	mov.l	@(\c*4,r5),r3		! r0's bits
	fmov.d	@r4,dr2			! a0, rows 0 1
	fmul	fr0,fr6			! a1 r1
	mov	#8,r0
	fmul	fr0,fr7
	fmov.d	@(r0,r4),dr4		! rows 2 3
	fmul	fr0,fr8
	lds	r3,fpul
	fmul	fr0,fr9
	fsts	fpul,fr0		! r0
	mov.l	@(32+\c*4,r5),r2	! r2's bits
	mov	#32,r0
	fmac	fr0,fr2,fr6		! + a0 r0
	fmov.d	@(r0,r4),dr10		! a2, rows 0 1
	fmac	fr0,fr3,fr7
	mov	#40,r0
	fmac	fr0,fr4,fr8
	fmac	fr0,fr5,fr9
	fmov.d	@(r0,r4),dr2		! rows 2 3
	lds	r2,fpul
	fsts	fpul,fr0		! r2
	mov	#48,r0
	fmac	fr0,fr10,fr6		! + a2 r2
	fmac	fr0,fr11,fr7
	fmov.d	@(r0,r4),dr4		! a3, rows 0 1
	mov	#56,r0
	fmac	fr0,fr2,fr8
	fmac	fr0,fr3,fr9
	fmov.d	@(r0,r4),dr10		! rows 2 3
	.if \c == 3
	fldi1	fr0			! r3
	.else
	fldi0	fr0
	.endif
	fmac	fr0,fr4,fr6		! + a3 r3
	fmac	fr0,fr5,fr7
	mov	#(\c*16),r0
	fmac	fr0,fr10,fr8
	fmac	fr0,fr11,fr9
	fmov.d	dr6,@(r0,r6)
	mov	#(\c*16+8),r0
	fmov.d	dr8,@(r0,r6)
	.endm

	/* a node's screen matrix and scale: r4 to_screen, r5 its rows, r6 its
	screen matrix, r7 its scale (r0, r2, r3, fr0-fr11; r1 kept) */
	.macro	NODE_SCREEN2
	mov.l	@(16,r5),r2		! r10
	lds	r2,fpul
	fsts	fpul,fr1
	mov.l	@r5,r3			! r00
	fmul	fr1,fr1
	lds	r3,fpul
	fsts	fpul,fr0
	mov.l	@(32,r5),r2		! r20
	fmac	fr0,fr0,fr1
	lds	r2,fpul
	fsts	fpul,fr0
	fmac	fr0,fr0,fr1
	fsqrt	fr1			! the scale (fr1 is not the columns')
	fschg
	NODE2_COLUMN 0
	NODE2_COLUMN 1
	NODE2_COLUMN 2
	NODE2_COLUMN 3
	fschg
	fmov.s	fr1,@r7
	.endm

	/* node r1's screen matrix and scale made, its stamp the serial (g at
	r8; r0, r2-r7, fr0-fr11; r1 kept) */
	.align 5
.Lgroups_node2:
	mov.l	@(28,r8),r4		! to_screen
	mov	r1,r0
	shll2	r0
	mov.l	@(16,r8),r7
	add	r0,r7			! its scale
	mov.l	@(20,r8),r2
	add	r0,r2			! its stamp
	mov.l	@(24,r8),r3
	mov.l	r3,@r2
	shll2	r0
	mov.l	@(8,r8),r5
	add	r0,r5
	add	r0,r5
	add	r0,r5			! its rows (48 a node)
	shll2	r0
	mov.l	@(12,r8),r6
	add	r0,r6			! its screen matrix
	NODE_SCREEN2
	rts
	nop

	.align 5
	.global _dc_fk_groups_transform2
_dc_fk_groups_transform2:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	sts.l	pr,@-r15
	mov	r4,r8
	mov.l	@r8,r9			! the groups
	mov.l	@(4,r8),r10		! their count
	mov.l	@(52,r8),r11		! the transform
	mov	#0,r12			! the OR
	mov	#-1,r13			! the AND
	tst	r10,r10
	bt	.Lgroups2_out
.Lgroups2_group:
	/* its nodes made */
	mov.l	@(20,r8),r2		! the stamps
	mov.l	@(24,r8),r3		! the serial
	mov.b	@(4,r9),r0		! a
	extu.b	r0,r0
	mov	r0,r1
	shll2	r0
	mov.l	@(r0,r2),r0
	cmp/eq	r3,r0
	bt	.Lgroups2_a_made
	bsr	.Lgroups_node2
	nop
.Lgroups2_a_made:
	mov.b	@(7,r9),r0		! single
	tst	r0,r0
	bf	.Lgroups2_made
	mov.l	@(20,r8),r2
	mov.l	@(24,r8),r3
	mov.b	@(5,r9),r0		! b
	extu.b	r0,r0
	mov	r0,r1
	shll2	r0
	mov.l	@(r0,r2),r0
	cmp/eq	r3,r0
	bt	.Lgroups2_made
	bsr	.Lgroups_node2
	nop
.Lgroups2_made:
	GROUP_MATRIX2 .Lgroups2_m
	/* the next group's screen matrices asked for, ahead of the kernel's
	records and staging */
	mov	r10,r0
	cmp/eq	#1,r0
	bt	.Lgroups2_asked
	mov.l	@(12,r8),r4		! the screens
	mov.b	@(12,r9),r0		! the next group's a
	extu.b	r0,r0
	shll8	r0
	shlr2	r0
	add	r4,r0
	pref	@r0
	add	#32,r0
	pref	@r0
	mov.b	@(15,r9),r0		! its single
	tst	r0,r0
	bf	.Lgroups2_asked
	mov.b	@(13,r9),r0		! its b
	extu.b	r0,r0
	shll8	r0
	shlr2	r0
	add	r4,r0
	pref	@r0
	add	#32,r0
	pref	@r0
.Lgroups2_asked:
	/* the kernel over its vertices */
	mov.w	@r9,r1			! first
	extu.w	r1,r1
	mov.w	@(2,r9),r0		! count
	extu.w	r0,r0
	mov.l	r0,@(12,r11)
	mov.l	r1,@(60,r11)		! the first key
	mov	r1,r0
	shll2	r0
	shll2	r0			! first 16
	mov.l	@(60,r8),r2
	add	r0,r2
	mov.l	r2,@r11			! the records
	add	r0,r0			! first 32
	mov	r0,r3
	mov	#64,r0
	mov.l	@(r0,r8),r2
	mov	r3,r0
	add	r0,r2
	mov.l	r2,@(8,r11)		! the staging
	mov.l	@(56,r8),r0
	jsr	@r0
	mov	r11,r4
	mov.l	@(48,r11),r0
	or	r0,r12
	mov.l	@(52,r11),r0
	and	r0,r13
	dt	r10
	bf/s	.Lgroups2_group
	add	#8,r9
.Lgroups2_out:
	mov.l	r12,@(48,r11)
	mov.l	r13,@(52,r11)
	lds.l	@r15+,pr
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8


/* (placed after the two-in-flight transforms on purpose: the groups' loop calls them once a group, so
the two together are one block of about 4 KB and cannot share the instruction cache's lines, wherever the
linker puts them; at the end of the file the loop and the kernels it calls took the same lines, and its
I-cache stall was 54% of its cycles under the model) */
/* dc_fk_group_matrix2(g, group): dc_fk_group_matrix's */
	.align 5
	.global _dc_fk_group_matrix2
_dc_fk_group_matrix2:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov	r4,r8
	mov	r5,r9
	GROUP_MATRIX2 .Lgm2
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8

/* dc_fk_node_screen2(to_screen, rows, screen, scale): dc_fk_node_screen's */
	.align 5
	.global _dc_fk_node_screen2
_dc_fk_node_screen2:
	NODE_SCREEN2
	rts
	nop

	/* (the outside test's macros, as SPHERE_PLANE's, SPHERE's and
	OUTSIDE_SEEN's below, which this part of the file comes before) */
	.macro	SPHERE_PLANE2 p
	mov	#(\p*16+12),r0
	fmov.s	@(r0,r11),fr4		! a3
	mov	#(\p*16),r0
	fmov.s	@(r0,r11),fr0		! a0
	fmac	fr0,fr8,fr4		! + a0 x
	mov	#(\p*16+4),r0
	fmov.s	@(r0,r11),fr0
	fmac	fr0,fr9,fr4		! + a1 y
	mov	#(\p*16+8),r0
	fmov.s	@(r0,r11),fr0
	fmac	fr0,fr10,fr4		! + a2 z
	fcmp/gt	fr4,fr7			! -radius > d
	movt	r0
	.if \p
	shll	r2
	.endif
	or	r0,r2
	.if \p == 0
	fcmp/gt	fr4,fr11		! radius > d: near
	movt	r0
	or	r0,r14
	.endif
	.endm

	.macro	SPHERE2
	mov	#0,r2
	fmov	fr11,fr7
	fneg	fr7
	SPHERE_PLANE2 0
	SPHERE_PLANE2 1
	SPHERE_PLANE2 2
	SPHERE_PLANE2 3
	SPHERE_PLANE2 4
	.endm

	.macro	OUTSIDE_SEEN2 label
	extu.b	r0,r1
	mov	r1,r0
	shlr2	r0
	shlr2	r0
	shlr	r0			! node / 32
	cmp/eq	#0,r0
	bt	\label\()_low
	cmp/eq	#1,r0
	bf	\label\()_test
	mov	r1,r0
	and	#31,r0
	mov	#1,r2
	shld	r0,r2			! its bit
	mov.l	@r15,r0
	tst	r2,r0
	bf	\label\()_skip
	or	r2,r0
	bra	\label\()_test
	mov.l	r0,@r15
\label\()_low:
	mov	#1,r2
	shld	r1,r2
	tst	r2,r12
	bf	\label\()_skip
	or	r2,r12
\label\()_test:
	.endm

	/* dc_fk_groups_outside's OUTSIDE_NODE with the node made by
	.Lgroups_node2 */
	.macro	OUTSIDE_NODE2 label
	mov	r1,r0
	shll2	r0
	mov.l	@(20,r8),r2
	mov.l	@(r0,r2),r0
	mov.l	@(24,r8),r2
	cmp/eq	r2,r0
	bt	\label\()_made
	bsr	.Lgroups_node2
	nop
\label\()_made:
	mov	r1,r0
	shll2	r0
	mov.l	@(16,r8),r2
	add	r0,r2
	fmov.s	@r2,fr11		! its scale
	fmul	fr12,fr11		! times the radius
	shll2	r0
	mov.l	@(8,r8),r2
	add	r0,r2
	add	r0,r2
	add	r0,r2			! its rows
	mov	#12,r0
	fmov.s	@(r0,r2),fr8		! r03
	fmov.s	@r2,fr0			! r00
	fmac	fr0,fr13,fr8		! + r00 c0
	mov	#4,r0
	fmov.s	@(r0,r2),fr0
	fmac	fr0,fr14,fr8		! + r01 c1
	mov	#8,r0
	fmov.s	@(r0,r2),fr0
	fmac	fr0,fr15,fr8		! + r02 c2
	mov	#28,r0
	fmov.s	@(r0,r2),fr9		! r13
	mov	#16,r0
	fmov.s	@(r0,r2),fr0
	fmac	fr0,fr13,fr9
	mov	#20,r0
	fmov.s	@(r0,r2),fr0
	fmac	fr0,fr14,fr9
	mov	#24,r0
	fmov.s	@(r0,r2),fr0
	fmac	fr0,fr15,fr9
	mov	#44,r0
	fmov.s	@(r0,r2),fr10		! r23
	mov	#32,r0
	fmov.s	@(r0,r2),fr0
	fmac	fr0,fr13,fr10
	mov	#36,r0
	fmov.s	@(r0,r2),fr0
	fmac	fr0,fr14,fr10
	mov	#40,r0
	fmov.s	@(r0,r2),fr0
	fmac	fr0,fr15,fr10
	SPHERE2
	and	r2,r13
	.endm

	.align 5
	.global _dc_fk_groups_outside2
_dc_fk_groups_outside2:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	sts.l	pr,@-r15
	fmov.s	fr12,@-r15
	fmov.s	fr13,@-r15
	fmov.s	fr14,@-r15
	fmov.s	fr15,@-r15
	mov	#0,r0
	mov.l	r0,@-r15		! the nodes 32-63 seen
	mov	r4,r8
	mov	r5,r11			! the planes
	fmov.s	@r6+,fr13		! the centre
	fmov.s	@r6+,fr14
	fmov.s	@r6+,fr15
	fmov.s	@r6,fr0			! the radius
	mov	r8,r0
	add	#32,r0
	fmov.s	@r0,fr12		! the step
	fadd	fr0,fr12		! the radius a step wider
	mov	#31,r13
	mov	#0,r14
	mov	#0,r12
	mov.l	@(8,r8),r0		! rows: NULL, a draw of one node
	tst	r0,r0
	bf	.Lout2_nodes
	fmov	fr13,fr8
	fmov	fr14,fr9
	fmov	fr15,fr10
	fmov	fr12,fr11
	SPHERE2
	bra	.Lout2_done
	and	r2,r13
.Lout2_nodes:
	mov.l	@r8,r9			! the groups
	mov.l	@(4,r8),r10
	tst	r10,r10
	bt	.Lout2_done
.Lout2_group:
	tst	r13,r13			! (outside nowhere and near: settled)
	bf	.Lout2_go
	tst	r14,r14
	bf	.Lout2_done
.Lout2_go:
	mov.b	@(4,r9),r0		! a
	OUTSIDE_SEEN2 .Lout2_a
	OUTSIDE_NODE2 .Lout2_a
.Lout2_a_skip:
	mov.b	@(7,r9),r0		! single
	tst	r0,r0
	bf	.Lout2_next
	mov.b	@(5,r9),r0		! b
	OUTSIDE_SEEN2 .Lout2_b
	OUTSIDE_NODE2 .Lout2_b
.Lout2_b_skip:
.Lout2_next:
	dt	r10
	bf/s	.Lout2_group
	add	#8,r9
.Lout2_done:
	tst	r13,r13
	movt	r0
	xor	#1,r0			! outside somewhere
	shll	r14
	or	r14,r0			! near
	add	#4,r15
	fmov.s	@r15+,fr15
	fmov.s	@r15+,fr14
	fmov.s	@r15+,fr13
	fmov.s	@r15+,fr12
	lds.l	@r15+,pr
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
#endif

#if defined(HALO_DC_INT16_TWO) || defined(HALO_DC_N76_AB)
/* dc_fk_int16_two(positions, skip, count, out, first_key): N76 item 4,
dc_native_transform_int16's movca loop with two vertices in flight, the
same bits: A in fv0, B in fv4, each one's loads, floats, ftrv, fsrra and
stores the one-vertex loop's (dc_native.c), in the order N51's annealer
found under the cache model's issue rules (47 cycles a pair against 68 for
two turns of the one-vertex loop); A's and B's stores by pointers of their
own; each line allocated by movca.l (r0 0); the line after the next pair
prefetched. Here, beside the groups' code and the transforms, because the
clipper's path calls it once a group after dc_fk_group_matrix2: in C's
text the two took each other's I-cache lines. Returns how many are behind
the near plane. An odd last vertex by the one-vertex loop's instructions.

r4 the GEOM vertex, r8 the stride less 4, r6 the pairs left (the odd bit on the stack), r5 A's record
end, r11 B's, r9 the line, r3 A's key, r10 B's, r7 the count behind; r2
r12 r13 r1 r14 temporaries. */
	.align 5
	.global _dc_fk_int16_two
_dc_fk_int16_two:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	mov.l	@(28,r15),r3		! the first key
	mov	r5,r8			! the stride less 4
	mov	r7,r9			! the line
	mov	r7,r5
	add	#32,r5			! A's record end
	mov	r7,r11
	add	#64,r11			! B's
	mov	r3,r10
	add	#1,r10
	mov	#0,r7			! behind
	mov	#0,r0			! (movca.l's word)
	fldi0	fr10
	shlr	r6			! the pairs (T: an odd last vertex)
	movt	r12
	mov.l	r12,@-r15
	tst	r6,r6
	bt	.Li2_odd
.Li2_pair:
	mov.w	@r4+,r2
	fldi1	fr3
	lds	r2,fpul
	mov.w	@r4+,r2
	float	fpul,fr0
	lds	r2,fpul
	mov.w	@r4,r2
	add	r8,r4
	mov.w	@r4+,r12
	float	fpul,fr1
	lds	r2,fpul
	movca.l	r0,@r9
	float	fpul,fr2
	lds	r12,fpul
	mov.w	@r4+,r12
	float	fpul,fr4
	ftrv	xmtrx,fv0
	fldi1	fr7
	lds	r12,fpul
	mov.w	@r4,r12
	float	fpul,fr5
	lds	r12,fpul
	fmov	fr3,fr8
	add	r8,r4
	fmul	fr8,fr8
	mov	r4,r13
	fmov.s	fr3,@-r5
	float	fpul,fr6
	fcmp/gt	fr2,fr10
	add	#32,r13
	fsrra	fr8
	fmov.s	fr2,@-r5
	ftrv	xmtrx,fv4
	fmov.s	fr1,@-r5
	movt	r1
	fmov.s	fr0,@-r5
	pref	@r13
	mov	r9,r13
	mov.l	r3,@-r5
	fmov.s	fr8,@-r5
	fmul	fr8,fr0
	fmul	fr8,fr1
	fmov	fr7,fr9
	fmul	fr9,fr9
	add	#32,r13
	fcmp/gt	fr6,fr10
	movca.l	r0,@r13
	fmov.s	fr1,@-r5
	fsrra	fr9
	fmov.s	fr7,@-r11
	fmov.s	fr6,@-r11
	fmov.s	fr5,@-r11
	fmov.s	fr4,@-r11
	fmul	fr9,fr4
	movt	r14
	mov.l	r10,@-r11
	fmul	fr9,fr5
	fmov.s	fr0,@-r5
	add	r1,r7
	fmov.s	fr9,@-r11
	fmov.s	fr5,@-r11
	add	#96,r5
	fmov.s	fr4,@-r11
	add	r14,r7
	add	#96,r11
	add	#2,r3
	add	#2,r10
	dt	r6
	bf/s	.Li2_pair
	add	#64,r9
.Li2_odd:
	mov.l	@r15+,r12
	tst	r12,r12
	bt	.Li2_done
	/* the odd last vertex: the one-vertex loop's (dc_native.c) */
	mov.w	@r4+,r2
	lds	r2,fpul
	float	fpul,fr0
	mov.w	@r4+,r2
	lds	r2,fpul
	float	fpul,fr1
	mov.w	@r4,r2
	lds	r2,fpul
	float	fpul,fr2
	fldi1	fr3
	ftrv	xmtrx,fv0
	fmov	fr3,fr4
	fmul	fr4,fr4
	fcmp/gt	fr2,fr10
	movt	r1
	fsrra	fr4
	add	r1,r7
	movca.l	r0,@r9
	fmov.s	fr3,@-r5
	fmov.s	fr2,@-r5
	fmov.s	fr1,@-r5
	fmov.s	fr0,@-r5
	fmul	fr4,fr0
	fmul	fr4,fr1
	mov.l	r3,@-r5
	fmov.s	fr4,@-r5
	fmov.s	fr1,@-r5
	fmov.s	fr0,@-r5
.Li2_done:
	mov	r7,r0
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
#endif


#if defined(HALO_DC_STRUCTURE_DRIVER) || defined(HALO_DC_STRUCTURE_DRIVER_AB)
/* ---------- the transform with the detail map's range (phase N26, K4)

dc_fk_transform_range_*(t): the transform's, and in each outcode bit 5
(DC_FK_OUTCODE_DETAIL) where z > t +64 detail_far (1 / the detail map's
range), so that a meshlet's nearest depth is within the range where its
outcodes' OR has the bit (or a corner behind the near plane): no loop over
its vertices for it. The near plane's test made after 1/w (its clip z is
kept), so that the bit is above it. A vertex: the transform's, FE 1 and EX
1 more (the plain and fog loops EX 1 more again). */

	.macro	TRANSFORM_RANGE name, fog, near
	.align 5
	.global \name
\name:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15
	fmov.s	fr13,@-r15
	mov.l	@r4,r1			! the GEOM vertices
	mov.l	@(4,r4),r11		! the stride
	mov.l	@(8,r4),r2		! the staging records
	mov.l	@(12,r4),r3		! the count
	add	#-4,r11			! (two of the three mov.w move r1)
	add	#16,r2
	mov	r4,r0
	add	#16,r0
	fmov.s	@r0+,fr8		! x0
	fmov.s	@r0+,fr9		! x1
	fmov.s	@r0+,fr10		! y0
	fmov.s	@r0+,fr11		! y1
	fmov.s	@r0+,fr12		! the fog's scale
	fmov.s	@r0+,fr13		! and offset
	mov.l	@r0,r13			! its maximum
	mov	r4,r0
	add	#64,r0
	fmov.s	@r0,fr7			! the detail map's far (1 / its range)
	mov	#0,r8			! the outcodes' OR
	mov	#-1,r9			! their AND
	mov.l	@(60,r4),r10		! the first index (first_key)
	mov	#0,r12			! the densities' OR
	fldi0	fr6
	mov.l	\name\()_flags,r14
	tst	r3,r3
	bt	\name\()_out
	.align 5
\name\()_vertex:
	mov.w	@r1+,r5			! LS qx
	mov.w	@r1+,r6			! LS qy
	lds	r5,fpul			! LS
	mov.w	@r1,r5			! LS qz
	float	fpul,fr0		! FE
	lds	r6,fpul			! LS
	float	fpul,fr1		! FE
	lds	r5,fpul			! LS
	float	fpul,fr2		! FE
	fldi1	fr3			! LS
	ftrv	xmtrx,fv0		! FE
	mov	r1,r7			! MT
	add	#-4,r7			! EX: the vertex's address
	add	r11,r1			! EX: the next vertex
	mov	r2,r0			! MT
	add	#-16,r0			! EX: the record
	movca.l	r0,@r0			! LS: its line, not fetched
	pref	@r1			! LS: the next vertex
	mov.l	r7,@(8,r2)		! LS: +24, the GEOM vertex
	.if \fog
	fmov	fr3,fr4			! LS
	fmul	fr12,fr4		! FE: w scale
	fadd	fr13,fr4		! FE: + offset
	ftrc	fr4,fpul		! FE
	.endif
	fmov	fr3,fr5			! LS
	fmul	fr5,fr5			! FE: w w
	fsrra	fr5			! FE: 1/w, the z
	.if \fog
	sts	fpul,r5			! LS: the density
	mov	r5,r6			! MT
	shll	r6			! EX: T = negative
	subc	r6,r6			! EX: -T
	not	r6,r6			! EX
	and	r6,r5			! EX: at least 0
	mov	r13,r6			! MT
	sub	r5,r6			! EX: the maximum less it
	mov	r6,r0			! MT
	shll	r0			! EX: T = over the maximum
	subc	r0,r0			! EX
	and	r0,r6			! EX
	add	r6,r5			! EX: at most the maximum
	or	r5,r12			! EX: the densest
	shll8	r5			! EX
	or	r10,r5			! EX: the key
	.else
	mov	r10,r5			! MT: the key
	.endif
	mov	#0,r7			! MT: the outcode
	fcmp/gt	fr7,fr5			! FE: T = z > far, within the range
	rotcl	r7			! EX
	.if \near
	fcmp/gt	fr2,fr6			! FE: T = 0 > z, behind the near plane
	rotcl	r7			! EX
	.else
	shll	r7			! EX
	.endif
	fmul	fr5,fr0			! FE: x
	fmul	fr5,fr1			! FE: y
	fcmp/gt	fr0,fr8			! FE: x0 > x
	rotcl	r7			! EX
	fcmp/gt	fr9,fr0			! x > x1
	rotcl	r7
	fcmp/gt	fr1,fr10		! y0 > y
	rotcl	r7
	fcmp/gt	fr11,fr1		! y > y1
	rotcl	r7
	mov.l	r7,@r2			! LS: +16, the outcode
	mov.l	r5,@(4,r2)		! LS: +20, the key
	fmov.s	fr5,@-r2		! LS: +12, 1/w
	fmov.s	fr1,@-r2		! LS: +8
	fmov.s	fr0,@-r2		! LS: +4
	mov.l	r14,@-r2		! LS: +0, the command word
	or	r7,r8			! EX
	and	r7,r9			! EX
	add	#1,r10			! EX
	dt	r3			! EX
	bf/s	\name\()_vertex
	add	#48,r2			! EX: the next record's +16
\name\()_out:
	mov.l	r8,@(48,r4)
	mov.l	r9,@(52,r4)
	mov.l	r12,@(56,r4)
	fmov.s	@r15+,fr13
	fmov.s	@r15+,fr12
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
	.align 2
\name\()_flags:
	.long	0xe0000000
	.endm

	TRANSFORM_RANGE _dc_fk_transform_range_plain, 0, 0
	TRANSFORM_RANGE _dc_fk_transform_range_fog, 1, 0
	TRANSFORM_RANGE _dc_fk_transform_range_near, 0, 1
	TRANSFORM_RANGE _dc_fk_transform_range_near_fog, 1, 1
#if defined(HALO_DC_FK_TWO_IN_FLIGHT) || defined(HALO_DC_FK_TWO_IN_FLIGHT_AB)
#ifdef HALO_DC_PROBE_N134_PREF
	N134_PREF _dc_fk_transform_range_fog_two, 0, 1, 1
#else
	TRANSFORM_TWO_FOG _dc_fk_transform_range_fog_two, 1
#endif
#ifdef HALO_DC_PROBE_N134_PREF
	N134_PREF _dc_fk_transform_range_near_fog_two, 1, 1, 1
#else
	TRANSFORM_TWO_FOG _dc_fk_transform_range_near_fog_two, 1, 1
#endif
#endif
#if defined(HALO_DC_FK_RANGE_TWO) || defined(HALO_DC_FK_RANGE_TWO_AB)
/* dc_fk_transform_range_plain_two(t), _range_near_two(t) (phase N111's R,
build.py --fk-range-two): dc_fk_transform_range_plain's and _range_near's
bits, two vertices in flight: the plain pair's loop with the range bit
(1/w > the detail map's far, in fr13) made first, FE 1 and EX 1 or 2 more a
vertex. With the structure's fog in the PVR's table (--pvr-table-fog) the
detail meshlets carry no density, and the one-vertex loop was their cost */
#ifdef HALO_DC_PROBE_N134_PREF
	N134_PREF _dc_fk_transform_range_plain_two, 0, 1, 0
#else
	TRANSFORM_TWO _dc_fk_transform_range_plain_two, 0, 1
#endif
#ifdef HALO_DC_PROBE_N134_PREF
	N134_PREF _dc_fk_transform_range_near_two, 1, 1, 0
#else
	TRANSFORM_TWO _dc_fk_transform_range_near_two, 1, 1
#endif
#endif

/* ---------- the detail map's keeps (phase N26, K4)

dc_fk_detail_keys_*(k): k = struct dc_fk_detail (dc_floor_kernel.h): +0
the staging records, +4 their count, +8 far, +12 span, +16 0.5, +20 255,
+24 the fog's keeps, +28 near. Each record's key's detail field (bits 17
up, 9 bits) replaced by floor_detail's keep (dc_xbox_native.c), in its
order: 255 behind the near plane or at z >= near, 0 at z <= far, else
(unsigned long)(fade 255 + 0.5) (one fmac, as the C's -ffp-contract), fade
= (z - far) / span by fdiv; with FOG times the fog's keep at the key's
density, (keeps[d] & 0xff), / 255 ((x + 1 + (x >> 8)) >> 8 for x <=
65025): 255's is the keep itself, 0's 0. A vertex: about 10 cycles by the
near or far branch, 40 in the fade. r1 at a record's z. */

	.macro	DETAIL_KEYS name, fog, list=0
	.align 5
	.global \name
\name:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	.if \list
	mov.l	@(32,r4),r8		! (D1) the records' indices
	.endif
	mov.l	@r4,r1			! the staging records
	mov.l	@(4,r4),r2		! their count
	mov.l	@(24,r4),r3		! the fog's keeps
	mov	r4,r0
	add	#8,r0
	fmov.s	@r0+,fr7		! far
	fmov.s	@r0+,fr6		! span
	fmov.s	@r0+,fr5		! 0.5
	fmov.s	@r0+,fr3		! 255
	add	#4,r0
	fmov.s	@r0,fr8			! near
	mov.l	\name\()_clear,r6	! the key less its detail field
	mov.w	\name\()_field,r10	! 0x1ff
	tst	r2,r2
	bt	\name\()_out
	.if \list
	mov	r1,r5
	add	#12,r5			! the first record's z
	.else
	add	#12,r1			! at the first z
	.endif
	.align 5
\name\()_vertex:
	.if \list
	mov.b	@r8+,r0			! LS: the next index (under 128)
	shll2	r0			! EX
	shll2	r0			! EX
	shll	r0			! EX: its record's offset
	mov	r5,r1			! MT
	add	r0,r1			! EX: at its z
	.endif
	fmov.s	@r1,fr4			! LS: z
	mov.l	@(4,r1),r0		! LS: the outcode
	mov.l	@(8,r1),r7		! LS: the key
	tst	#16,r0			! MT: T = not behind
	bf	\name\()_whole
	fcmp/gt	fr4,fr8			! FE: T = near > z
	bf	\name\()_whole
	fcmp/gt	fr7,fr4			! FE: T = z > far
	bf/s	\name\()_store
	mov	#0,r9			! MT: 0, beyond the range
	fmov	fr4,fr0			! LS
	fsub	fr7,fr0			! FE: z - far
	fdiv	fr6,fr0			! FE: the fade
	fmov	fr5,fr1			! LS: 0.5
	fmac	fr0,fr3,fr1		! FE: fade 255 + 0.5
	ftrc	fr1,fpul		! FE
	sts	fpul,r9			! LS: the keep
	.if \fog
	mov	r7,r0			! MT
	shlr8	r0			! EX
	and	r10,r0			! EX: its density
	shll2	r0			! EX
	mov.l	@(r0,r3),r0		! LS: its keep
	extu.b	r0,r0			! EX: in 255ths
	mulu.w	r0,r9			! EX
	sts	macl,r9			! LS: at most 65025
	mov	r9,r0			! MT
	shlr8	r0			! EX
	add	r0,r9			! EX
	add	#1,r9			! EX
	bra	\name\()_store
	shlr8	r9			! EX: / 255
	.else
	bra	\name\()_store
	nop
	.endif
\name\()_whole:
	.if \fog
	mov	r7,r0			! MT
	shlr8	r0			! EX
	and	r10,r0			! EX: its density
	shll2	r0			! EX
	mov.l	@(r0,r3),r9		! LS: its keep
	extu.b	r9,r9			! EX: 255 times it / 255
	.else
	mov	#-1,r9			! MT
	extu.b	r9,r9			! EX: 255
	.endif
\name\()_store:
	and	r6,r7			! EX
	shll16	r9			! EX
	shll	r9			! EX: << 17
	or	r9,r7			! EX
	mov.l	r7,@(8,r1)		! LS: the key
	dt	r2			! EX
	bf/s	\name\()_vertex
	add	#32,r1			! EX
\name\()_out:
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
	.align 2
\name\()_clear:
	.long	0xfc01ffff
\name\()_field:
	.word	0x1ff
	.endm

	DETAIL_KEYS _dc_fk_detail_keys_plain, 0
	DETAIL_KEYS _dc_fk_detail_keys_fog, 1
#if defined(HALO_DC_DETAIL_LAZY) || defined(HALO_DC_DETAIL_LAZY_AB)
	DETAIL_KEYS _dc_fk_detail_keys_list_plain, 0, 1
	DETAIL_KEYS _dc_fk_detail_keys_list_fog, 1, 1

/* ---------- the detail map's runs cut, the positions they take marked (phases D1 and D3)

dc_fk_detail_cut(c): c = struct dc_fk_detail_cut (dc_floor_kernel.h): +0
the runs, +4 their count, +8 the staging records, +12 the cut runs out, +16
the marks, +20 the list, +24 out: how many listed. driver_detail's cut
(dc_xbox_native.c) in its order: each run's triangles with a corner whose
outcode has DC_FK_OUTCODE_DETAIL (0x20) as runs of their own, a run's
first its first triangle's byte, its count its triangles plus 2, its odd
(the run's odd + its first triangle's place) & 1. The outcodes ride a
window of two; a cut run's positions marked as it grows (its first two at
its opening, each triangle's third after), each listed once by a mark
read, the list written and advanced by the mark's absence (no branch).
Returns the cut runs' count.

r4 the job, r5 the run, r6 the runs left, r7 the outcodes (staging + 16),
r8 the cut run out, r9 the marks, r10 the list's end, r11 the run's byte,
r12 its triangles left, r13 the first corner's outcode, r2 the second's,
r14 the open cut run's first byte (0: none), r0 r1 r3 temporaries. */
	.macro	CUT_MARK
	mov.b	@(r0,r9),r3		! LS: the mark
	mov.b	r0,@r10			! LS: listed, if it is new
	tst	r3,r3			! MT: T = not marked
	movt	r3			! EX
	add	r3,r10			! EX
	mov	#1,r3			! EX
	mov.b	r3,@(r0,r9)		! LS: marked
	.endm

	.macro	CUT_EMIT
	mov.l	r14,@r8			! LS: its first byte
	mov	r11,r0			! MT
	sub	r14,r0			! EX
	add	#2,r0			! EX: its count
	mov.w	r0,@(4,r8)		! LS
	mov.w	@(6,r5),r0		! LS: the run's odd
	mov.l	@r5,r3			! LS: the run's first byte
	add	r14,r0			! EX
	sub	r3,r0			! EX: + its first triangle's place
	and	#1,r0			! EX
	mov.w	r0,@(6,r8)		! LS
	add	#8,r8			! EX
	.endm

	.align 5
	.global _dc_fk_detail_cut
_dc_fk_detail_cut:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	mov.l	@r4,r5			! the runs
	mov.l	@(4,r4),r6		! their count
	mov.l	@(8,r4),r7
	add	#16,r7			! the outcodes
	mov.l	@(12,r4),r8		! out
	mov.l	@(16,r4),r9		! the marks
	tst	r6,r6
	bt/s	_dc_fk_detail_cut_out
	mov.l	@(20,r4),r10		! the list
_dc_fk_detail_cut_run:
	mov.l	@r5,r11			! LS: its first byte
	mov.w	@(4,r5),r0		! LS: its count
	mov	#0,r14			! MT: none open
	add	#-2,r0			! EX
	mov	r0,r12			! MT: its triangles
	mov.b	@r11,r0			! LS
	and	#0x7f,r0		! EX
	shll2	r0			! EX
	shll2	r0			! EX
	shll	r0			! EX
	mov.l	@(r0,r7),r13		! LS: the first corner's outcode
	mov.b	@(1,r11),r0		! LS
	and	#0x7f,r0		! EX
	shll2	r0			! EX
	shll2	r0			! EX
	shll	r0			! EX
	mov.l	@(r0,r7),r2		! LS: the second's
	.align 5
_dc_fk_detail_cut_triangle:
	mov.b	@(2,r11),r0		! LS: the third corner
	and	#0x7f,r0		! EX
	mov	r0,r1			! MT: its position
	shll2	r0			! EX
	shll2	r0			! EX
	shll	r0			! EX
	mov.l	@(r0,r7),r3		! LS: its outcode
	mov	r13,r0			! MT
	or	r2,r0			! EX
	mov	r2,r13			! MT
	or	r3,r0			! EX
	mov	r3,r2			! MT
	tst	#0x20,r0		! MT: T = no corner within the range
	bt	_dc_fk_detail_cut_far
	tst	r14,r14			! MT
	bf	_dc_fk_detail_cut_grow
	mov	r11,r14			! MT: opened here
	mov.b	@r11,r0			! LS
	and	#0x7f,r0		! EX
	CUT_MARK
	mov.b	@(1,r11),r0		! LS
	and	#0x7f,r0		! EX
	CUT_MARK
_dc_fk_detail_cut_grow:
	mov	r1,r0			! MT: the third corner
	CUT_MARK
	dt	r12			! EX
	bf/s	_dc_fk_detail_cut_triangle
	add	#1,r11			! EX
	bra	_dc_fk_detail_cut_ended
	nop
_dc_fk_detail_cut_far:
	tst	r14,r14			! MT
	bt	_dc_fk_detail_cut_next
	CUT_EMIT
	mov	#0,r14			! MT: closed
_dc_fk_detail_cut_next:
	dt	r12			! EX
	bf/s	_dc_fk_detail_cut_triangle
	add	#1,r11			! EX
_dc_fk_detail_cut_ended:
	tst	r14,r14			! MT: open at the run's last triangle: closed there
	bt	_dc_fk_detail_cut_closed
	CUT_EMIT
_dc_fk_detail_cut_closed:
	dt	r6			! EX
	bf/s	_dc_fk_detail_cut_run
	add	#8,r5			! EX: the next run
_dc_fk_detail_cut_out:
	mov.l	@(20,r4),r1
	sub	r1,r10
	mov.l	r10,@(24,r4)		! how many listed
	mov.l	@(12,r4),r1
	mov	r8,r0
	sub	r1,r0
	shlr2	r0
	shlr	r0			! the cut runs
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
#endif

/* ---------- the surfaces' visibility as a triangle mask (phase N26, K4)

dc_fk_mask(mask, offsets, shifts, count, visible): each triangle's bit,
in its order, from the game's visibility bit of its surface: the bit at
offsets[t] (the byte offset of its word in visible) shifted down by
-shifts[t] (shld's count: 0 or minus the bit), its mask word written for
each 32 triangles and the last; returns the words' OR (0: none visible).
The offsets read one past the last (the record's pad). A triangle: LS 3,
EX 4, BR: about 5 cycles, its loads a triangle ahead. */

	.align 5
	.global _dc_fk_mask
_dc_fk_mask:
	mov.l	@r15,r1			! the visibility bits
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov	#0,r2			! the words' OR
	tst	r7,r7
	bt	.Lmask_done
	mov.w	@r5+,r0			! the first triangle's word
.Lmask_word:
	mov	#32,r3
	cmp/hs	r3,r7
	bt	1f
	mov	r7,r3			! (the last word's)
1:
	sub	r3,r7
	mov	r3,r11
	add	#-32,r11		! (the last word's shift down: its count - 32)
	mov	#0,r8
	.align 4
.Lmask_triangle:
	mov.l	@(r0,r1),r10		! LS: its surface's word
	mov.b	@r6+,r9			! LS: minus its bit
	mov.w	@r5+,r0			! LS: the next's word
	shld	r9,r10			! EX
	shlr	r10			! EX: T = visible
	rotcr	r8			! EX: in at the top
	dt	r3			! EX
	bf	.Lmask_triangle
	shld	r11,r8			! (a word of fewer: down to bit 0)
	mov.l	r8,@r4
	add	#4,r4
	tst	r7,r7
	bf/s	.Lmask_word
	or	r8,r2
.Lmask_done:
	mov	r2,r0
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
#endif

/* ---------- the strip walk

dc_fk_walk_front(walk, runs): walk = struct dc_fk_walk (dc_floor_kernel.h):
+0 bytes, +4 index_count, +8 staging, +12 cull_sign, +16 cull_area, +40
mask (a bit a triangle, in the surfaces' order, set where its surface is
visible). A meshlet wholly in front of the near plane: each sub-strip's
triangles in order, each drawn unless its mask bit is clear, its three
corners share an edge's outcode bit, or its area on the screen times the
sign (the even triangles' cull_sign, the odd ones' the other) is over
cull_area (dc_fk_walk's arithmetic, in its order). The runs as
dc_fk_walk's, each written as it opens and its count as it closes; returns
how many.

A triangle: LS 9 (mov.b, 2 fmov.s, mov.l, 4 fmov copies, a run's stores
now and then), FE 10 (4 fsub, 3 fmul, fsub, fcmp, fneg), EX 10, MT 7, BR
3-4: about 14 cycles. SZ=0. r1 the next index's byte, r2 their end, r3
the staging records' x, r5 the next run, r6 the open run's first byte (0:
none), r8 the outcodes' AND of the triangle's first two corners, r11 the
second's, r12 the triangle's parity, r4 the mask's word, r14 its bits
left, r10 the next mask word; fr4, fr5 the first corner, fr6, fr7 the
second, fr8, fr9 the third, fr10 the sign, fr11 cull_area. */

	/* r0 = the index byte at r1 (r13 keeps it: bit 7 ends the sub-strip),
	r9 its record's x */
	.macro	WALK_INDEX
	mov.b	@r1+,r0			! LS
	mov	r0,r13			! MT
	and	#127,r0			! EX
	shll2	r0			! EX
	shll2	r0			! EX
	shll	r0			! EX
	mov	r3,r9			! MT
	add	r0,r9			! EX
	.endm

	.align 5
	.global _dc_fk_walk_front
_dc_fk_walk_front:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15		! (callee-saved)
	mov.l	r5,@-r15		! (the runs' start)
	mov.l	@r4,r1			! the index bytes
	mov.l	@(4,r4),r2
	add	r1,r2			! their end
	mov.l	@(8,r4),r3
	add	#4,r3			! the staging records' x
	mov.l	@(40,r4),r10		! the mask
	mov	r4,r0
	add	#12,r0
	fmov.s	@r0+,fr12		! cull_sign (the even triangles')
	fmov.s	@r0+,fr11		! cull_area
	mov.l	@r10+,r4		! the mask's first word
	mov	#32,r14
.Lwalk_strip:
	cmp/hs	r2,r1
	bt	.Lwalk_done
	WALK_INDEX			! its first corner
	fmov.s	@r9+,fr4
	fmov.s	@r9+,fr5
	mov.l	@(4,r9),r8		! (the outcode at +16: r9 is at +12)
	cmp/pz	r13
	bf	.Lwalk_strip		! (a sub-strip of one index)
	cmp/hs	r2,r1
	bt	.Lwalk_done
	WALK_INDEX			! its second
	fmov.s	@r9+,fr6
	fmov.s	@r9+,fr7
	mov.l	@(4,r9),r11
	and	r11,r8
	cmp/pz	r13
	bf	.Lwalk_strip		! (of two)
	mov	#0,r12
	mov	#0,r6
	fmov	fr12,fr10
	.align 5
.Lwalk_triangle:
	cmp/hs	r2,r1			! MT (a last sub-strip without its end bit)
	bt	.Lwalk_strip_end
	WALK_INDEX			! the triangle's third corner
	fmov.s	@r9+,fr8		! LS
	fmov.s	@r9+,fr9		! LS
	mov.l	@(4,r9),r7		! LS: its outcode
	fmov	fr6,fr0			! LS
	fsub	fr4,fr0			! FE: b.x - a.x
	fmov	fr9,fr1			! LS
	fsub	fr5,fr1			! FE: c.y - a.y
	fmul	fr1,fr0			! FE
	fmov	fr7,fr2			! LS
	fsub	fr5,fr2			! FE: b.y - a.y
	fmov	fr8,fr3			! LS
	fsub	fr4,fr3			! FE: c.x - a.x
	fmul	fr3,fr2			! FE
	fsub	fr2,fr0			! FE: the area
	fmul	fr10,fr0		! FE: times the sign
	shlr	r4			! EX: T = its surface visible
	bf	.Lwalk_not_drawn
	mov	r8,r0			! MT
	and	r7,r0			! EX
	tst	#15,r0			! MT: T = no edge shared
	bf	.Lwalk_not_drawn
	fcmp/gt	fr11,fr0		! FE: T = it faces away
	bt	.Lwalk_not_drawn
	tst	r6,r6
	bf	.Lwalk_next		! (a run open)
	mov	r1,r6
	add	#-3,r6			! the run opens at its first corner
	mov.l	r6,@r5
	mov	r12,r0
	bra	.Lwalk_next
	mov.w	r0,@(6,r5)		! odd
.Lwalk_not_drawn:
	tst	r6,r6
	bt	.Lwalk_next
	mov	r1,r0			! the run closes at the last one's last
	add	#-1,r0			! corner: r1 - 2 - first + 1
	sub	r6,r0
	mov.w	r0,@(4,r5)
	add	#8,r5
	mov	#0,r6
.Lwalk_next:
	dt	r14			! EX
	bf	1f
	mov.l	@r10+,r4		! the mask's next word
	mov	#32,r14
1:
	fmov	fr6,fr4			! LS
	fmov	fr7,fr5			! LS
	fmov	fr8,fr6			! LS
	fmov	fr9,fr7			! LS
	mov	r11,r8			! MT
	and	r7,r8			! EX
	mov	r7,r11			! MT
	fneg	fr10			! FE
	mov	#1,r0			! MT
	xor	r0,r12			! EX
	cmp/pz	r13			! MT: not its sub-strip's last
	bt	.Lwalk_triangle
.Lwalk_strip_end:
	tst	r6,r6
	bt	.Lwalk_strip
	mov	r1,r0
	sub	r6,r0
	mov.w	r0,@(4,r5)
	bra	.Lwalk_strip
	add	#8,r5
.Lwalk_done:
	mov.l	@r15+,r0		! (the runs' start)
	sub	r0,r5
	shlr2	r5
	shlr	r5
	mov	r5,r0
	fmov.s	@r15+,fr12
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8

#if defined(HALO_DC_FK_TWO_IN_FLIGHT) || defined(HALO_DC_FK_TWO_IN_FLIGHT_AB)
/* dc_fk_walk_front_two(walk, runs) (phase N51, build.py --fk-two-in-flight):
dc_fk_walk_front's runs. A triangle's three tests are values (movt), not
branches: drawn = its mask bit, no edge shared, not facing away; one branch,
out of the loop, where drawn differs from a run being open (the run opened
or closed as dc_fk_walk_front's, then back), one for the mask's next word,
and the sub-strip's end and the bytes' end at the loop's foot. In the cache
model's issue rules' best order: 39 cycles a triangle drawn into an open run
(dc_fk_walk_front's 47 and its two taken branches; its model cycles 70.9).
After each instruction its cycle and group. Registers as
dc_fk_walk_front's; r9 the drawn bit after the corner's record. */

	.align 5
	.global _dc_fk_walk_front_two
_dc_fk_walk_front_two:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15		! (callee-saved)
	mov.l	r5,@-r15		! (the runs' start)
	mov.l	@r4,r1			! the index bytes
	mov.l	@(4,r4),r2
	add	r1,r2			! their end
	mov.l	@(8,r4),r3
	add	#4,r3			! the staging records' x
	mov.l	@(40,r4),r10		! the mask
	mov	r4,r0
	add	#12,r0
	fmov.s	@r0+,fr12		! cull_sign (the even triangles')
	fmov.s	@r0+,fr11		! cull_area
	mov.l	@r10+,r4		! the mask's first word
	mov	#32,r14
.Lwt_strip:
	cmp/hs	r2,r1
	bt	.Lwt_done
	WALK_INDEX			! its first corner
	fmov.s	@r9+,fr4
	fmov.s	@r9+,fr5
	mov.l	@(4,r9),r8		! (the outcode at +16: r9 is at +12)
	cmp/pz	r13
	bf	.Lwt_strip		! (a sub-strip of one index)
	cmp/hs	r2,r1
	bt	.Lwt_done
	WALK_INDEX			! its second
	fmov.s	@r9+,fr6
	fmov.s	@r9+,fr7
	mov.l	@(4,r9),r11
	and	r11,r8
	cmp/pz	r13
	bf	.Lwt_strip		! (of two)
	mov	#0,r12
	mov	#0,r6
	fmov	fr12,fr10
	cmp/hs	r2,r1			! (a last sub-strip without its end bit)
	bt	.Lwt_strip_end
	.align 5
.Lwt_triangle:
	mov.b	@r1+,r0		!  0 LS: the third corner (bit 7 ends the sub-strip)
	fmov	fr6,fr0		!  1 LS
	mov	r3,r9		!  1 MT
	mov	r0,r13		!  2 MT
	and	#127,r0		!  2 EX
	shll2	r0		!  3 EX
	shll2	r0		!  4 EX
	shll	r0		!  5 EX
	fmov	fr7,fr2		!  5 LS
	add	r0,r9		!  6 EX: its record's x
	fsub	fr4,fr0		!  6 FE: b.x - a.x
	mov	r8,r0		!  7 MT
	fmov.s	@r9+,fr8	!  7 LS
	fmov.s	@r9+,fr9	!  9 LS
	shlr	r4		!  9 EX: T = its surface visible
	fsub	fr5,fr2		! 10 FE: b.y - a.y
	fmov	fr8,fr3		! 11 LS
	mov	r11,r8		! 11 MT
	fmov	fr9,fr1		! 12 LS
	fsub	fr4,fr3		! 12 FE: c.x - a.x
	fsub	fr5,fr1		! 13 FE: c.y - a.y
	mov.l	@(4,r9),r7	! 13 LS: its outcode
	fmul	fr3,fr2		! 15 FE
	mov	r7,r11		! 15 MT
	fmul	fr1,fr0		! 16 FE
	fmov	fr6,fr4		! 16 LS
	and	r7,r0		! 17 EX
	fsub	fr2,fr0		! 19 FE: the area
	fmov	fr7,fr5		! 19 LS
	movt	r9		! 20 EX: drawn: the surface visible
	tst	#15,r0		! 20 MT: T = no edge shared
	fmul	fr10,fr0	! 22 FE: times the sign
	movt	r0		! 22 EX
	and	r0,r9		! 23 EX: and no edge shared
	and	r7,r8		! 24 EX
	fmov	fr8,fr6		! 24 LS
	fneg	fr10		! 25 LS
	fcmp/gt	fr11,fr0	! 25 FE: T = it faces away
	movt	r0		! 27 EX
	tst	r6,r6		! 27 MT: T = no run open
	not	r0,r0		! 28 EX
	and	r0,r9		! 29 EX: and not facing away
	fmov	fr9,fr7		! 29 LS
	movt	r0		! 30 EX
	xor	r9,r0		! 31 EX: 1 where drawn is a run open
	tst	r0,r0		! 32 MT
	bt	.Lwt_change	! 33 BR: a run to open or close
.Lwt_changed:
	mov	#1,r0		! 33 MT
	xor	r0,r12		! 34 EX: the parity
	dt	r14		! 35 EX
	bt	.Lwt_refill	! 36 BR
.Lwt_refilled:
	cmp/pz	r13		! 36 MT: not its sub-strip's last
	bf	.Lwt_strip_end	! 37 BR
	cmp/hs	r2,r1		! 37 MT
	bf	.Lwt_triangle	! 38 BR
	bra	.Lwt_strip_end
	nop
.Lwt_change:
	tst	r6,r6
	bf	.Lwt_close
	mov	r1,r6
	add	#-3,r6			! the run opens at its first corner
	mov.l	r6,@r5
	mov	r12,r0
	bra	.Lwt_changed
	mov.w	r0,@(6,r5)		! odd
.Lwt_close:
	mov	r1,r0			! the run closes at the last one's last
	add	#-1,r0			! corner: r1 - 2 - first + 1
	sub	r6,r0
	mov.w	r0,@(4,r5)
	add	#8,r5
	bra	.Lwt_changed
	mov	#0,r6
.Lwt_refill:
	mov.l	@r10+,r4		! the mask's next word
	bra	.Lwt_refilled
	mov	#32,r14
.Lwt_strip_end:
	tst	r6,r6
	bt	.Lwt_strip
	mov	r1,r0
	sub	r6,r0
	mov.w	r0,@(4,r5)
	bra	.Lwt_strip
	add	#8,r5
.Lwt_done:
	mov.l	@r15+,r0		! (the runs' start)
	sub	r0,r5
	shlr2	r5
	shlr	r5
	mov	r5,r0
	fmov.s	@r15+,fr12
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
#endif

/* ---------- the strip walk across the near plane (N14b)

dc_fk_walk_near(walk, runs): as dc_fk_walk_front, for a meshlet across the
near plane with every surface visible (no mask: a model's), walk +32 the
crossings, out +36 their count. A triangle with a corner behind the near
plane (the outcodes' bit 4) is not drawn: with not all three behind, it is
listed for the clipper (its first index's byte and its parity), as
dc_fk_walk lists it. Its area is made before the test, as the front walk's
(its corners' screen are not used then).

A triangle: the front walk's, no mask, and the outcodes' OR (MT 1, EX 2):
about 14 cycles. r4 the outcodes' OR of the triangle's first two corners,
r10 the next crossing; r14 (the mask's) is not used. */

	.align 5
	.global _dc_fk_walk_near
_dc_fk_walk_near:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15		! (callee-saved)
	mov.l	r4,@-r15		! (the walk, for the crossings' count)
	mov.l	r5,@-r15		! (the runs' start)
	mov.l	@r4,r1			! the index bytes
	mov.l	@(4,r4),r2
	add	r1,r2			! their end
	mov.l	@(8,r4),r3
	add	#4,r3			! the staging records' x
	mov.l	@(32,r4),r10		! the crossings
	mov	r4,r0
	add	#12,r0
	fmov.s	@r0+,fr12		! cull_sign (the even triangles')
	fmov.s	@r0+,fr11		! cull_area
.Lnear_strip:
	cmp/hs	r2,r1
	bt	.Lnear_done
	WALK_INDEX			! its first corner
	fmov.s	@r9+,fr4
	fmov.s	@r9+,fr5
	mov.l	@(4,r9),r8		! (the outcode at +16: r9 is at +12)
	mov	r8,r4
	cmp/pz	r13
	bf	.Lnear_strip		! (a sub-strip of one index)
	cmp/hs	r2,r1
	bt	.Lnear_done
	WALK_INDEX			! its second
	fmov.s	@r9+,fr6
	fmov.s	@r9+,fr7
	mov.l	@(4,r9),r11
	and	r11,r8
	or	r11,r4
	cmp/pz	r13
	bf	.Lnear_strip		! (of two)
	mov	#0,r12
	mov	#0,r6
	fmov	fr12,fr10
	.align 5
.Lnear_triangle:
	cmp/hs	r2,r1			! MT (a last sub-strip without its end bit)
	bt	.Lnear_strip_end
	WALK_INDEX			! the triangle's third corner
	fmov.s	@r9+,fr8		! LS
	fmov.s	@r9+,fr9		! LS
	mov.l	@(4,r9),r7		! LS: its outcode
	fmov	fr6,fr0			! LS
	fsub	fr4,fr0			! FE: b.x - a.x
	fmov	fr9,fr1			! LS
	fsub	fr5,fr1			! FE: c.y - a.y
	fmul	fr1,fr0			! FE
	fmov	fr7,fr2			! LS
	fsub	fr5,fr2			! FE: b.y - a.y
	fmov	fr8,fr3			! LS
	fsub	fr4,fr3			! FE: c.x - a.x
	fmul	fr3,fr2			! FE
	fsub	fr2,fr0			! FE: the area
	fmul	fr10,fr0		! FE: times the sign
	mov	r4,r0			! MT
	or	r7,r0			! EX: the three outcodes' OR
	tst	#16,r0			! MT: T = no corner behind
	bf	.Lnear_behind
	mov	r8,r0			! MT
	and	r7,r0			! EX
	tst	#15,r0			! MT: T = no edge shared
	bf	.Lnear_not_drawn
	fcmp/gt	fr11,fr0		! FE: T = it faces away
	bt	.Lnear_not_drawn
	tst	r6,r6
	bf	.Lnear_next		! (a run open)
	mov	r1,r6
	add	#-3,r6			! the run opens at its first corner
	mov.l	r6,@r5
	mov	r12,r0
	bra	.Lnear_next
	mov.w	r0,@(6,r5)		! odd
.Lnear_behind:
	mov	r8,r0
	and	r7,r0
	tst	#16,r0			! T = not all three behind
	bf	.Lnear_not_drawn
	mov	r1,r0			! a crossing: its first corner's byte
	add	#-3,r0
	mov.l	r0,@r10
	mov.l	r12,@(4,r10)		! and its parity
	add	#8,r10
.Lnear_not_drawn:
	tst	r6,r6
	bt	.Lnear_next
	mov	r1,r0			! the run closes at the last one's last
	add	#-1,r0			! corner: r1 - 2 - first + 1
	sub	r6,r0
	mov.w	r0,@(4,r5)
	add	#8,r5
	mov	#0,r6
.Lnear_next:
	fmov	fr6,fr4			! LS
	fmov	fr7,fr5			! LS
	fmov	fr8,fr6			! LS
	fmov	fr9,fr7			! LS
	mov	r11,r4			! MT
	or	r7,r4			! EX: the next triangle's first two corners' OR
	mov	r11,r8			! MT
	and	r7,r8			! EX: and AND
	mov	r7,r11			! MT
	fneg	fr10			! FE
	mov	#1,r0			! MT
	xor	r0,r12			! EX
	cmp/pz	r13			! MT: not its sub-strip's last
	bt	.Lnear_triangle
.Lnear_strip_end:
	tst	r6,r6
	bt	.Lnear_strip
	mov	r1,r0
	sub	r6,r0
	mov.w	r0,@(4,r5)
	bra	.Lnear_strip
	add	#8,r5
.Lnear_done:
	mov.l	@r15+,r0		! (the runs' start)
	sub	r0,r5
	shlr2	r5
	shlr	r5
	mov.l	@r15+,r4		! (the walk)
	mov.l	@(32,r4),r0
	sub	r0,r10
	shlr2	r10
	shlr	r10
	mov.l	r10,@(36,r4)		! the crossings' count
	mov	r5,r0
	fmov.s	@r15+,fr12
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8

#if defined(HALO_DC_NEAR_WALK_TWO) || defined(HALO_DC_OPUS_SMALL_AB) || defined(HALO_DC_N76_AB)
/* dc_fk_walk_near_two(walk, runs) (N51's Deferred, build.py --near-walk-two):
dc_fk_walk_near's runs and crossings, its tests as values as
dc_fk_walk_front_two's: drawn = no corner behind, no edge shared, not facing
away; one branch, out of the loop, where drawn differs from a run being open
(the run opened or closed as dc_fk_walk_near's, then back), and one where a
corner is behind (the crossing listed unless all three are, then back): the
runs and the crossings are lists of their own, so each is written in
dc_fk_walk_near's order. The next pair's OR and AND made at the loop's foot,
after both. Registers as dc_fk_walk_near's; r14 the triangle's "no corner
behind", r9 its drawn bit after the corner's record. */

	.align 5
	.global _dc_fk_walk_near_two
_dc_fk_walk_near_two:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15		! (callee-saved)
	mov.l	r4,@-r15		! (the walk, for the crossings' count)
	mov.l	r5,@-r15		! (the runs' start)
	mov.l	@r4,r1			! the index bytes
	mov.l	@(4,r4),r2
	add	r1,r2			! their end
	mov.l	@(8,r4),r3
	add	#4,r3			! the staging records' x
	mov.l	@(32,r4),r10		! the crossings
	mov	r4,r0
	add	#12,r0
	fmov.s	@r0+,fr12		! cull_sign (the even triangles')
	fmov.s	@r0+,fr11		! cull_area
.Lnt_strip:
	cmp/hs	r2,r1
	bt	.Lnt_done
	WALK_INDEX			! its first corner
	fmov.s	@r9+,fr4
	fmov.s	@r9+,fr5
	mov.l	@(4,r9),r8		! (the outcode at +16: r9 is at +12)
	mov	r8,r4
	cmp/pz	r13
	bf	.Lnt_strip		! (a sub-strip of one index)
	cmp/hs	r2,r1
	bt	.Lnt_done
	WALK_INDEX			! its second
	fmov.s	@r9+,fr6
	fmov.s	@r9+,fr7
	mov.l	@(4,r9),r11
	and	r11,r8
	or	r11,r4
	cmp/pz	r13
	bf	.Lnt_strip		! (of two)
	mov	#0,r12
	mov	#0,r6
	fmov	fr12,fr10
	cmp/hs	r2,r1			! (a last sub-strip without its end bit)
	bt	.Lnt_strip_end
	.align 5
.Lnt_triangle:
	mov.b	@r1+,r0		! LS: the third corner (bit 7 ends the sub-strip)
	fmov	fr6,fr0		! LS
	mov	r3,r9		! MT
	mov	r0,r13		! MT
	and	#127,r0		! EX
	shll2	r0		! EX
	shll2	r0		! EX
	shll	r0		! EX
	fmov	fr7,fr2		! LS
	add	r0,r9		! EX: its record's x
	fsub	fr4,fr0		! FE: b.x - a.x
	fmov.s	@r9+,fr8	! LS
	fmov.s	@r9+,fr9	! LS
	fsub	fr5,fr2		! FE: b.y - a.y
	fmov	fr8,fr3		! LS
	fmov	fr9,fr1		! LS
	fsub	fr4,fr3		! FE: c.x - a.x
	mov.l	@(4,r9),r7	! LS: its outcode
	fsub	fr5,fr1		! FE: c.y - a.y
	fmul	fr3,fr2		! FE
	fmov	fr6,fr4		! LS
	fmul	fr1,fr0		! FE
	mov	r4,r0		! MT: the first two's OR
	or	r7,r0		! EX: the three's
	fmov	fr7,fr5		! LS
	tst	#16,r0		! MT: T = no corner behind
	movt	r14		! EX
	fsub	fr2,fr0		! FE: the area
	mov	r8,r0		! MT: the first two's AND
	and	r7,r0		! EX: the three's
	tst	#15,r0		! MT: T = no edge shared
	movt	r9		! EX
	fmul	fr10,fr0	! FE: times the sign
	and	r14,r9		! EX: drawn: no corner behind, no edge shared
	fmov	fr8,fr6		! LS
	fneg	fr10		! LS
	fmov	fr9,fr7		! LS
	fcmp/gt	fr11,fr0	! FE: T = it faces away
	movt	r0		! EX
	tst	r6,r6		! MT: T = no run open
	not	r0,r0		! EX
	and	r0,r9		! EX: and not facing away
	movt	r0		! EX
	xor	r9,r0		! EX: 1 where drawn is a run open
	tst	r0,r0		! MT
	bt	.Lnt_change	! BR: a run to open or close
.Lnt_changed:
	tst	r14,r14		! MT: T = a corner behind
	bt	.Lnt_behind	! BR
.Lnt_listed:
	mov	r11,r4		! MT
	or	r7,r4		! EX: the next triangle's first two corners' OR
	mov	r11,r8		! MT
	and	r7,r8		! EX: and AND
	mov	#1,r0		! MT
	xor	r0,r12		! EX: the parity
	mov	r7,r11		! MT
	cmp/pz	r13		! MT: not its sub-strip's last
	bf	.Lnt_strip_end	! BR
	cmp/hs	r2,r1		! MT
	bf	.Lnt_triangle	! BR
	bra	.Lnt_strip_end
	nop
.Lnt_change:
	tst	r6,r6
	bf	.Lnt_close
	mov	r1,r6
	add	#-3,r6			! the run opens at its first corner
	mov.l	r6,@r5
	mov	r12,r0
	bra	.Lnt_changed
	mov.w	r0,@(6,r5)		! odd
.Lnt_close:
	mov	r1,r0			! the run closes at the last one's last
	add	#-1,r0			! corner: r1 - 2 - first + 1
	sub	r6,r0
	mov.w	r0,@(4,r5)
	add	#8,r5
	bra	.Lnt_changed
	mov	#0,r6
.Lnt_behind:
	mov	r8,r0
	and	r7,r0
	tst	#16,r0			! T = not all three behind
	bf	.Lnt_listed
	mov	r1,r0			! a crossing: its first corner's byte
	add	#-3,r0
	mov.l	r0,@r10
	mov.l	r12,@(4,r10)		! and its parity
	bra	.Lnt_listed
	add	#8,r10
.Lnt_strip_end:
	tst	r6,r6
	bt	.Lnt_strip
	mov	r1,r0
	sub	r6,r0
	mov.w	r0,@(4,r5)
	bra	.Lnt_strip
	add	#8,r5
.Lnt_done:
	mov.l	@r15+,r0		! (the runs' start)
	sub	r0,r5
	shlr2	r5
	shlr	r5
	mov.l	@r15+,r4		! (the walk)
	mov.l	@(32,r4),r0
	sub	r0,r10
	shlr2	r10
	shlr	r10
	mov.l	r10,@(36,r4)		! the crossings' count
	mov	r5,r0
	fmov.s	@r15+,fr12
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
#endif

/* dc_fk_walk_near_mask(walk, runs): dc_fk_walk_near with the surfaces'
visibility from walk +40 (dc_fk_walk_front's mask: a bit a triangle in
their order, set where visible): a hidden triangle is neither drawn nor
listed, as dc_fk_walk has it. The triangle's bit by its index (12 more
instructions a triangle, EX-bound); the crossings' pointer kept on the
stack (r10 is the mask's). For the structure's meshlets across the near
plane (N14a's Deferred). */

	.align 5
	.global _dc_fk_walk_near_mask
_dc_fk_walk_near_mask:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15		! (callee-saved)
	mov.l	r4,@-r15		! (the walk, for the crossings' count)
	mov.l	r5,@-r15		! (the runs' start)
	mov.l	@r4,r1			! the index bytes
	mov.l	@(4,r4),r2
	add	r1,r2			! their end
	mov.l	@(8,r4),r3
	add	#4,r3			! the staging records' x
	mov.l	@(32,r4),r0		! the crossings, kept on the stack
	mov.l	r0,@-r15
	mov.l	@(40,r4),r10		! the mask
	mov	#0,r14			! the triangle's index (its mask bit's)
	mov	r4,r0
	add	#12,r0
	fmov.s	@r0+,fr12		! cull_sign (the even triangles')
	fmov.s	@r0+,fr11		! cull_area
.Lnearm_strip:
	cmp/hs	r2,r1
	bt	.Lnearm_done
	WALK_INDEX			! its first corner
	fmov.s	@r9+,fr4
	fmov.s	@r9+,fr5
	mov.l	@(4,r9),r8		! (the outcode at +16: r9 is at +12)
	mov	r8,r4
	cmp/pz	r13
	bf	.Lnearm_strip		! (a sub-strip of one index)
	cmp/hs	r2,r1
	bt	.Lnearm_done
	WALK_INDEX			! its second
	fmov.s	@r9+,fr6
	fmov.s	@r9+,fr7
	mov.l	@(4,r9),r11
	and	r11,r8
	or	r11,r4
	cmp/pz	r13
	bf	.Lnearm_strip		! (of two)
	mov	#0,r12
	mov	#0,r6
	fmov	fr12,fr10
	.align 5
.Lnearm_triangle:
	cmp/hs	r2,r1			! MT (a last sub-strip without its end bit)
	bt	.Lnearm_strip_end
	WALK_INDEX			! the triangle's third corner
	fmov.s	@r9+,fr8		! LS
	fmov.s	@r9+,fr9		! LS
	mov.l	@(4,r9),r7		! LS: its outcode
	fmov	fr6,fr0			! LS
	fsub	fr4,fr0			! FE: b.x - a.x
	fmov	fr9,fr1			! LS
	fsub	fr5,fr1			! FE: c.y - a.y
	fmul	fr1,fr0			! FE
	fmov	fr7,fr2			! LS
	fsub	fr5,fr2			! FE: b.y - a.y
	fmov	fr8,fr3			! LS
	fsub	fr4,fr3			! FE: c.x - a.x
	fmul	fr3,fr2			! FE
	fsub	fr2,fr0			! FE: the area
	fmul	fr10,fr0		! FE: times the sign
	mov	r14,r9			! MT: its mask's word: mask[index >> 5]
	shlr2	r9			! EX
	shlr2	r9			! EX
	shlr	r9			! EX
	shll2	r9			! EX
	add	r10,r9			! EX
	mov.l	@r9,r9			! LS
	mov	r14,r0			! MT
	and	#31,r0			! EX
	neg	r0,r0			! EX
	shld	r0,r9			! EX: its bit at bit 0
	add	#1,r14			! EX: the next triangle's
	shlr	r9			! EX: T = its surface visible
	bf	.Lnearm_hidden
	mov	r4,r0			! MT
	or	r7,r0			! EX: the three outcodes' OR
	tst	#16,r0			! MT: T = no corner behind
	bf	.Lnearm_behind
	mov	r8,r0			! MT
	and	r7,r0			! EX
	tst	#15,r0			! MT: T = no edge shared
	bf	.Lnearm_not_drawn
	fcmp/gt	fr11,fr0		! FE: T = it faces away
	bt	.Lnearm_not_drawn
	tst	r6,r6
	bf	.Lnearm_next		! (a run open)
	mov	r1,r6
	add	#-3,r6			! the run opens at its first corner
	mov.l	r6,@r5
	mov	r12,r0
	bra	.Lnearm_next
	mov.w	r0,@(6,r5)		! odd
.Lnearm_behind:
	mov	r8,r0
	and	r7,r0
	tst	#16,r0			! T = not all three behind
	bf	.Lnearm_not_drawn
	mov.l	@r15,r9		! a crossing: its first corner's byte
	mov	r1,r0
	add	#-3,r0
	mov.l	r0,@r9
	mov.l	r12,@(4,r9)		! and its parity
	add	#8,r9
	mov.l	r9,@r15
.Lnearm_hidden:
.Lnearm_not_drawn:
	tst	r6,r6
	bt	.Lnearm_next
	mov	r1,r0			! the run closes at the last one's last
	add	#-1,r0			! corner: r1 - 2 - first + 1
	sub	r6,r0
	mov.w	r0,@(4,r5)
	add	#8,r5
	mov	#0,r6
.Lnearm_next:
	fmov	fr6,fr4			! LS
	fmov	fr7,fr5			! LS
	fmov	fr8,fr6			! LS
	fmov	fr9,fr7			! LS
	mov	r11,r4			! MT
	or	r7,r4			! EX: the next triangle's first two corners' OR
	mov	r11,r8			! MT
	and	r7,r8			! EX: and AND
	mov	r7,r11			! MT
	fneg	fr10			! FE
	mov	#1,r0			! MT
	xor	r0,r12			! EX
	cmp/pz	r13			! MT: not its sub-strip's last
	bt	.Lnearm_triangle
.Lnearm_strip_end:
	tst	r6,r6
	bt	.Lnearm_strip
	mov	r1,r0
	sub	r6,r0
	mov.w	r0,@(4,r5)
	bra	.Lnearm_strip
	add	#8,r5
.Lnearm_done:
	mov.l	@r15+,r10		! (the next crossing)
	mov.l	@r15+,r0		! (the runs' start)
	sub	r0,r5
	shlr2	r5
	shlr	r5
	mov.l	@r15+,r4		! (the walk)
	mov.l	@(32,r4),r0
	sub	r0,r10
	shlr2	r10
	shlr	r10
	mov.l	r10,@(36,r4)		! the crossings' count
	mov	r5,r0
	fmov.s	@r15+,fr12
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8

/* ---------- emission

dc_fk_emit_*(e): e = struct dc_fk_emit (dc_floor_kernel.h): +0 runs, +4
run_count, +8 sq, +12 staging, +16 uv_offset (the variant's: UV), +20 su,
sv, bu, bv, +36 argbs, +40 argb_shift, +44 argb_mask, +48 offsets, +52
offset_shift, +56 offset_mask. Each run as a TA strip (an odd run's first
vertex twice), the last vertex's command word ending it; returns the next
block's start.

Each TA vertex is one 32-byte burst of a store queue, the two queues
alternating (as vf_emit's): its staging record's (flags, x) and (y, 1/w)
pairs, its GEOM vertex's (u, v) pair at UV through the pass's scale and
bias, and its colours: KEYED, argbs[(key shld argb_shift) & argb_mask]
and the offset's the same; else the two constants. SZ=1: fmov.d moves
pairs.

A TA vertex: LS 15 (mov.b, 2 fmov.d, mov.l, 2 mov.w, 2 lds, 2 mov.l
stores, 3 fmov.d stores, pref; keyed 3 more), FE 6 (2 float, 2 fmul, 2
fadd), EX 7 (keyed 4 more), MT 1 (keyed 2 more): LS-bound, about 15 cycles
(18 keyed). r3 is a block's end while a vertex is written. */

	.macro	EMIT_VERTEX uv, keyed, last, label, affine=0
	mov.b	@r1+,r0			! LS: the index (bit 7 ends a sub-strip)
	and	#127,r0			! EX
	shll2	r0			! EX
	shll2	r0			! EX
	shll	r0			! EX: its record
	mov	r5,r6			! MT
	add	r0,r6			! EX
	fmov.d	@r6+,dr0		! LS: flags, x
	fmov.d	@r6+,dr2		! LS: y, 1/w
	mov.l	@(8,r6),r8		! LS: the GEOM vertex
	.if \keyed
	mov.l	@(4,r6),r7		! LS: the key
	.endif
	mov.w	@(\uv,r8),r0		! LS: qu
	lds	r0,fpul			! LS
	mov.w	@(\uv+2,r8),r0		! LS: qv
	float	fpul,fr4		! FE
	lds	r0,fpul			! LS
	float	fpul,fr5		! FE
	.if \affine
	fmov	dr4,dr6			! LS: qu, qv (a pair: SZ=1)
	fmul	fr12,fr7		! FE: cu qv
	fmul	fr13,fr6		! FE: cv qu
	.endif
	fmul	fr8,fr4			! FE
	fmul	fr9,fr5			! FE
	fadd	fr10,fr4		! FE: u
	fadd	fr11,fr5		! FE: v
	.if \affine
	fadd	fr7,fr4			! FE: u + cu qv
	fadd	fr6,fr5			! FE: v + cv qu
	.endif
	.if \keyed
	mov	r7,r0			! MT
	shld	r11,r0			! EX
	and	r12,r0			! EX
	mov.l	@(r0,r10),r8		! LS: the colour
	mov	r7,r0			! MT
	shld	r14,r0			! EX
	and	r4,r0			! EX
	mov.l	@(r0,r13),r7		! LS: the offset colour
	mov.l	r7,@-r3			! LS: +28
	mov.l	r8,@-r3			! LS: +24
	.else
	mov.l	r13,@-r3		! LS: +28
	mov.l	r10,@-r3		! LS: +24
	.endif
	fmov.d	dr4,@-r3		! LS: +16, u v
	fmov.d	dr2,@-r3		! LS: +8, y 1/w
	fmov.d	dr0,@-r3		! LS: +0, flags x
	.if \last
	mov.l	\label,r0
	mov.l	r0,@r3			! the strip's end
	.endif
	pref	@r3			! LS: the burst
	add	#64,r3			! EX: the next block's end
	.endm

	.macro	EMIT name, uv, keyed, affine=0
	.align 5
	.global \name
\name:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	.if \affine
	fmov.s	fr12,@-r15		! (callee-saved)
	fmov.s	fr13,@-r15
	mov	r4,r0
	add	#60,r0
	fmov.s	@r0+,fr12		! cu
	fmov.s	@r0,fr13		! cv
	.endif
	mov.l	@r4,r9			! the runs
	mov.l	@(8,r4),r3		! the first block
	mov.l	@(12,r4),r5		! the staging records
	mov	r4,r0
	add	#20,r0
	fmov.s	@r0+,fr8		! su
	fmov.s	@r0+,fr9		! sv
	fmov.s	@r0+,fr10		! bu
	fmov.s	@r0+,fr11		! bv
	mov.l	@r0+,r10		! argbs
	mov.l	@r0+,r11		! argb_shift
	mov.l	@r0+,r12		! argb_mask
	mov.l	@r0+,r13		! offsets
	mov.l	@r0+,r14		! offset_shift
	.if \keyed == 0
	mov.l	@r10,r10		! (the constants)
	mov.l	@r13,r13
	.endif
	add	#32,r3
	mov.l	@(4,r4),r1		! the run count
	mov.l	@r0,r4			! offset_mask
	tst	r1,r1
	bt	\name\()_none
	mov.l	r1,@-r15
	fschg				! SZ=1
\name\()_run:
	mov.l	@r9+,r1			! its first index's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	extu.w	r2,r2
	tst	r0,r0
	bt/s	\name\()_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	EMIT_VERTEX \uv, \keyed, 0, \name\()_eos, \affine
	add	#-1,r1
\name\()_even:
	.align 5
\name\()_vertex:
	EMIT_VERTEX \uv, \keyed, 0, \name\()_eos, \affine
	dt	r2
	bf	\name\()_vertex
	EMIT_VERTEX \uv, \keyed, 1, \name\()_eos, \affine
	mov.l	@r15,r0
	dt	r0
	bf/s	\name\()_run
	mov.l	r0,@r15
	fschg
	add	#4,r15
\name\()_none:
	mov	r3,r0
	add	#-32,r0
	.if \affine
	fmov.s	@r15+,fr13
	fmov.s	@r15+,fr12
	.endif
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
	.align 2
\name\()_eos:
	.long	0xf0000000
	.endm

	/* (the base map's pair at +6, the lightmap's at +10: FORMAT.md's
	structure vertex) */
	EMIT	_dc_fk_emit_base, 6, 0
	EMIT	_dc_fk_emit_base_keyed, 6, 1
	EMIT	_dc_fk_emit_lightmap, 10, 0
	EMIT	_dc_fk_emit_lightmap_keyed, 10, 1
	/* (N14b: a model's pair at +6 through its affine) */
	EMIT	_dc_fk_emit_affine, 6, 0, 1
	EMIT	_dc_fk_emit_affine_keyed, 6, 1, 1

/* ---------- emission from GEOM version 2 (phase N33)

dc_fk_emit_shared_*(e): e as the emission's, with +68 wedges, +72 records,
+76 stride (16, or 20 with the suffix _20). The runs' bytes are the
meshlet's position bytes: each TA vertex's staging record is its
position's (flags, x, y, 1/w and the key, as the emission's), and its (u,
v) pair at UV in its own GEOM vertex, records + n * stride, n the byte
wedges bytes on (the meshlet's index bytes, bit 7 there as here). The
staging record's GEOM vertex is not read.

A TA vertex: the emission's, the GEOM vertex's address from the second
byte (mov, mov.b, and, two or four shifts and an add) in place of its load
from the staging record: LS 15 as the emission's (KEYED 19: the records'
address from the stack), EX 4-6 more; LS-bound as the emission. r9 holds
wedges - 1 within a run (r1 has moved past the position byte), the runs'
pointer on the stack between runs; r11 the records when not KEYED. */

	.macro	EMIT_SHARED_VERTEX uv, keyed, last, label, stride
	mov.b	@r1+,r0			! LS: the position (bit 7 ends a sub-strip)
	and	#127,r0			! EX
	shll2	r0			! EX
	shll2	r0			! EX
	shll	r0			! EX: its staging record
	mov	r5,r6			! MT
	add	r0,r6			! EX
	fmov.d	@r6+,dr0		! LS: flags, x
	fmov.d	@r6+,dr2		! LS: y, 1/w
	.if \keyed
	mov.l	@(4,r6),r7		! LS: the key
	mov.l	@(12,r15),r8		! LS: the records
	.else
	mov	r11,r8			! MT: the records
	.endif
	mov	r9,r0			! MT
	mov.b	@(r0,r1),r0		! LS: the GEOM vertex's number (bit 7 too)
	and	#127,r0			! EX
	.if \stride == 20
	mov	r0,r6			! MT
	shll2	r0			! EX
	add	r6,r0			! EX: 5 n
	shll2	r0			! EX: 20 n
	.else
	shll2	r0			! EX
	shll2	r0			! EX: 16 n
	.endif
	add	r0,r8			! EX: the GEOM vertex
	mov.w	@(\uv,r8),r0		! LS: qu
	lds	r0,fpul			! LS
	mov.w	@(\uv+2,r8),r0		! LS: qv
	float	fpul,fr4		! FE
	lds	r0,fpul			! LS
	float	fpul,fr5		! FE
	fmul	fr8,fr4			! FE
	fmul	fr9,fr5			! FE
	fadd	fr10,fr4		! FE: u
	fadd	fr11,fr5		! FE: v
	.if \keyed
	mov	r7,r0			! MT
	shld	r11,r0			! EX
	and	r12,r0			! EX
	mov.l	@(r0,r10),r8		! LS: the colour
	mov	r7,r0			! MT
	shld	r14,r0			! EX
	and	r4,r0			! EX
	mov.l	@(r0,r13),r7		! LS: the offset colour
	mov.l	r7,@-r3			! LS: +28
	mov.l	r8,@-r3			! LS: +24
	.else
	mov.l	r13,@-r3		! LS: +28
	mov.l	r10,@-r3		! LS: +24
	.endif
	fmov.d	dr4,@-r3		! LS: +16, u v
	fmov.d	dr2,@-r3		! LS: +8, y 1/w
	fmov.d	dr0,@-r3		! LS: +0, flags x
	.if \last
	mov.l	\label,r0
	mov.l	r0,@r3			! the strip's end
	.endif
	pref	@r3			! LS: the burst
	add	#64,r3			! EX: the next block's end
	.endm

	.macro	EMIT_SHARED name, uv, keyed, stride
	.align 5
	.global \name
\name:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	mov.l	@r4,r9			! the runs
	mov.l	@(8,r4),r3		! the first block
	mov.l	@(12,r4),r5		! the staging records
	mov	r4,r0
	add	#20,r0
	fmov.s	@r0+,fr8		! su
	fmov.s	@r0+,fr9		! sv
	fmov.s	@r0+,fr10		! bu
	fmov.s	@r0+,fr11		! bv
	mov.l	@r0+,r10		! argbs
	mov.l	@r0+,r11		! argb_shift
	mov.l	@r0+,r12		! argb_mask
	mov.l	@r0+,r13		! offsets
	mov.l	@r0+,r14		! offset_shift
	.if \keyed == 0
	mov.l	@r10,r10		! (the constants)
	mov.l	@r13,r13
	.endif
	add	#32,r3
	mov.l	@(4,r4),r1		! the run count
	mov	r4,r6
	add	#68,r6
	mov.l	@r6+,r7			! wedges
	mov.l	@r6,r6			! the records
	mov.l	r6,@-r15		! @(12,r15)
	.if \keyed == 0
	mov	r6,r11
	.endif
	add	#-1,r7
	mov.l	r7,@-r15		! @(8,r15): wedges - 1
	mov.l	r9,@-r15		! @(4,r15): the next run
	mov.l	@r0,r4			! offset_mask
	tst	r1,r1
	bt	\name\()_none
	mov.l	r1,@-r15		! @(0,r15): the runs left
	fschg				! SZ=1
\name\()_run:
	mov.l	@(4,r15),r9
	mov.l	@r9+,r1			! its first position's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	mov.l	r9,@(4,r15)
	mov.l	@(8,r15),r9		! wedges - 1
	extu.w	r2,r2
	tst	r0,r0
	bt/s	\name\()_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	EMIT_SHARED_VERTEX \uv, \keyed, 0, \name\()_eos, \stride
	add	#-1,r1
\name\()_even:
	.align 5
\name\()_vertex:
	EMIT_SHARED_VERTEX \uv, \keyed, 0, \name\()_eos, \stride
	dt	r2
	bf	\name\()_vertex
	EMIT_SHARED_VERTEX \uv, \keyed, 1, \name\()_eos, \stride
	mov.l	@r15,r0
	dt	r0
	bf/s	\name\()_run
	mov.l	r0,@r15
	fschg
	add	#4,r15
\name\()_none:
	add	#12,r15
	mov	r3,r0
	add	#-32,r0
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
	.align 2
\name\()_eos:
	.long	0xf0000000
	.endm

	EMIT_SHARED	_dc_fk_emit_shared_base, 6, 0, 16
	EMIT_SHARED	_dc_fk_emit_shared_base_keyed, 6, 1, 16
	EMIT_SHARED	_dc_fk_emit_shared_lightmap, 10, 0, 16
	EMIT_SHARED	_dc_fk_emit_shared_lightmap_keyed, 10, 1, 16
	EMIT_SHARED	_dc_fk_emit_shared_base_20, 6, 0, 20
	EMIT_SHARED	_dc_fk_emit_shared_base_keyed_20, 6, 1, 20
	EMIT_SHARED	_dc_fk_emit_shared_lightmap_20, 10, 0, 20
	EMIT_SHARED	_dc_fk_emit_shared_lightmap_keyed_20, 10, 1, 20

#ifdef HALO_DC_FAR_VERTEX_LIGHT
/* ---------- the far structure lit at its vertices (phase P1K, build.py
--far-vertex-light; an internal note)

dc_fk_emit_lit(e), _20: e as dc_fk_emit_shared_*'s base pass (the (u, v)
pair at +6, version 2's wedges, records and stride), its colours not read:
each TA vertex's colour is its own GEOM vertex's pad word at +14 (the
converter's --trim-vertex-light: the lightmap there times the material
colour, 1RRRRRGGGGGBBBBB) expanded to ARGB, and its offset colour's alpha
the fog's density at its 1/w for the PVR's vertex fog (e->offsets: a byte
table by the float's bits >> 16, already biased, dc_fk_lit_fog; its RGB 0).

The expansion: mov.w sign-extends bit 15 (set) into the alpha byte; R
(with the alpha's ones), G and B are masked apart and joined by three
shifts of 3 into y = R << 16 | G << 8 | B (each channel's five bits at
the byte's bottom), the replication (y >> 2) & 0x070707 their top three
bits at the byte's bottom, the colour y << 3 | that: a byte's bits are the
five's then their top three (channel_byte's 255/31 to within 1, exactly
the 565 expansion's for 5 bits).

A TA vertex: LS 17 (the shared emission's 15, the pad word, the 1/w's bits
and the density: 18), EX 24 (its 10, the expansion's 11, the density's 3),
FE 6, MT 7: about 27 cycles against the shared base's 17-18; a far
meshlet's lightmap pass (all of its TA vertices) left out pays for it.

Registers: as EMIT_SHARED's unkeyed loop, but r4 3 (the shifts), r10
0xfffffc00 (R and the alpha), r12 0x3e0 (G), r14 0x070707 (the
replication), r13 the fog's table; r7 and r8 working. */

	.macro	EMIT_LIT_VERTEX last, label, stride
	mov.b	@r1+,r0			! LS: the position (bit 7 ends a sub-strip)
	and	#127,r0			! EX
	shll2	r0			! EX
	shll2	r0			! EX
	shll	r0			! EX: its staging record
	mov	r5,r6			! MT
	add	r0,r6			! EX
	mov.l	@(12,r6),r7		! LS: 1/w's bits
	fmov.d	@r6+,dr0		! LS: flags, x
	fmov.d	@r6+,dr2		! LS: y, 1/w
	mov	r11,r8			! MT: the records
	mov	r9,r0			! MT
	mov.b	@(r0,r1),r0		! LS: the GEOM vertex's number (bit 7 too)
	and	#127,r0			! EX
	.if \stride == 20
	mov	r0,r6			! MT
	shll2	r0			! EX
	add	r6,r0			! EX: 5 n
	shll2	r0			! EX: 20 n
	.else
	shll2	r0			! EX
	shll2	r0			! EX: 16 n
	.endif
	add	r0,r8			! EX: the GEOM vertex
	mov.w	@(6,r8),r0		! LS: qu
	lds	r0,fpul			! LS
	mov.w	@(8,r8),r0		! LS: qv
	float	fpul,fr4		! FE
	lds	r0,fpul			! LS
	float	fpul,fr5		! FE
	mov.w	@(14,r8),r0		! LS: the light, 1RRRRRGGGGGBBBBB, sign-extended
	fmul	fr8,fr4			! FE
	mov	r0,r6			! MT
	and	r10,r6			! EX: R and the alpha's ones
	fmul	fr9,fr5			! FE
	mov	r0,r8			! MT
	and	r12,r8			! EX: G
	and	#31,r0			! EX: B
	fadd	fr10,fr4		! FE: u
	shld	r4,r6			! EX
	or	r8,r6			! EX
	fadd	fr11,fr5		! FE: v
	shld	r4,r6			! EX
	or	r0,r6			! EX: y
	mov	r6,r0			! MT
	shlr2	r0			! EX
	and	r14,r0			! EX: the replication
	shld	r4,r6			! EX
	or	r0,r6			! EX: the colour
	mov	r7,r0			! MT
	shlr16	r0			! EX: the table's index
	mov.b	@(r0,r13),r7		! LS: the density
	shll16	r7			! EX
	shll8	r7			! EX: the offset colour, its alpha
	mov.l	r7,@-r3			! LS: +28
	mov.l	r6,@-r3			! LS: +24
	fmov.d	dr4,@-r3		! LS: +16, u v
	fmov.d	dr2,@-r3		! LS: +8, y 1/w
	fmov.d	dr0,@-r3		! LS: +0, flags x
	.if \last
	mov.l	\label,r0
	mov.l	r0,@r3			! the strip's end
	.endif
	pref	@r3			! LS: the burst
	add	#64,r3			! EX: the next block's end
	.endm

	.macro	EMIT_LIT name, stride
	.align 5
	.global \name
\name:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	mov.l	@r4,r9			! the runs
	mov.l	@(8,r4),r3		! the first block
	mov.l	@(12,r4),r5		! the staging records
	mov	r4,r0
	add	#20,r0
	fmov.s	@r0+,fr8		! su
	fmov.s	@r0+,fr9		! sv
	fmov.s	@r0+,fr10		! bu
	fmov.s	@r0+,fr11		! bv
	mov.l	@(12,r0),r13		! offsets (+48): the fog's table
	add	#32,r3
	mov.l	@(4,r4),r1		! the run count
	mov	r4,r6
	add	#68,r6
	mov.l	@r6+,r7			! wedges
	mov.l	@r6,r11			! the records
	add	#-1,r7
	mov.l	r7,@-r15		! @(8,r15): wedges - 1
	mov.l	r9,@-r15		! @(4,r15): the next run
	mov	#3,r4			! the shifts
	mov	#-4,r10
	shll8	r10			! 0xfffffc00: R and the alpha
	mov	#62,r12
	shll2	r12
	shll2	r12			! 0x3e0: G
	mov.l	\name\()_replication,r14
	tst	r1,r1
	bt	\name\()_none
	mov.l	r1,@-r15		! @(0,r15): the runs left
	fschg				! SZ=1
\name\()_run:
	mov.l	@(4,r15),r9
	mov.l	@r9+,r1			! its first position's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	mov.l	r9,@(4,r15)
	mov.l	@(8,r15),r9		! wedges - 1
	extu.w	r2,r2
	tst	r0,r0
	bt/s	\name\()_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	EMIT_LIT_VERTEX 0, \name\()_eos, \stride
	add	#-1,r1
\name\()_even:
	.align 5
\name\()_vertex:
	EMIT_LIT_VERTEX 0, \name\()_eos, \stride
	dt	r2
	bf	\name\()_vertex
	EMIT_LIT_VERTEX 1, \name\()_eos, \stride
	mov.l	@r15,r0
	dt	r0
	bf/s	\name\()_run
	mov.l	r0,@r15
	fschg
	add	#4,r15
\name\()_none:
	add	#8,r15
	mov	r3,r0
	add	#-32,r0
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
	.align 2
\name\()_eos:
	.long	0xf0000000
\name\()_replication:
	.long	0x00070707
	.endm

	EMIT_LIT	_dc_fk_emit_lit, 16
	EMIT_LIT	_dc_fk_emit_lit_20, 20

/* dc_fk_emit_lit_v1(e): the same for GEOM version 1 (Sidewinder's, D26): the
runs' bytes index the staging records, each record's GEOM vertex at +24 (as
EMIT's). A TA vertex: LS 16, EX 21, FE 6, MT 4: about 24 cycles against
EMIT's 15. r11 is free; the constants as EMIT_LIT's */

	.macro	EMIT_LIT1_VERTEX last, label
	mov.b	@r1+,r0			! LS: the index (bit 7 ends a sub-strip)
	and	#127,r0			! EX
	shll2	r0			! EX
	shll2	r0			! EX
	shll	r0			! EX: its record
	mov	r5,r6			! MT
	add	r0,r6			! EX
	mov.l	@(12,r6),r7		! LS: 1/w's bits
	fmov.d	@r6+,dr0		! LS: flags, x
	fmov.d	@r6+,dr2		! LS: y, 1/w
	mov.l	@(8,r6),r8		! LS: the GEOM vertex
	mov.w	@(6,r8),r0		! LS: qu
	lds	r0,fpul			! LS
	mov.w	@(8,r8),r0		! LS: qv
	float	fpul,fr4		! FE
	lds	r0,fpul			! LS
	float	fpul,fr5		! FE
	mov.w	@(14,r8),r0		! LS: the light, 1RRRRRGGGGGBBBBB, sign-extended
	fmul	fr8,fr4			! FE
	mov	r0,r6			! MT
	and	r10,r6			! EX: R and the alpha's ones
	fmul	fr9,fr5			! FE
	mov	r0,r8			! MT
	and	r12,r8			! EX: G
	and	#31,r0			! EX: B
	fadd	fr10,fr4		! FE: u
	shld	r4,r6			! EX
	or	r8,r6			! EX
	fadd	fr11,fr5		! FE: v
	shld	r4,r6			! EX
	or	r0,r6			! EX: y
	mov	r6,r0			! MT
	shlr2	r0			! EX
	and	r14,r0			! EX: the replication
	shld	r4,r6			! EX
	or	r0,r6			! EX: the colour
	mov	r7,r0			! MT
	shlr16	r0			! EX: the table's index
	mov.b	@(r0,r13),r7		! LS: the density
	shll16	r7			! EX
	shll8	r7			! EX: the offset colour, its alpha
	mov.l	r7,@-r3			! LS: +28
	mov.l	r6,@-r3			! LS: +24
	fmov.d	dr4,@-r3		! LS: +16, u v
	fmov.d	dr2,@-r3		! LS: +8, y 1/w
	fmov.d	dr0,@-r3		! LS: +0, flags x
	.if \last
	mov.l	\label,r0
	mov.l	r0,@r3			! the strip's end
	.endif
	pref	@r3			! LS: the burst
	add	#64,r3			! EX: the next block's end
	.endm

	.align 5
	.global _dc_fk_emit_lit_v1
_dc_fk_emit_lit_v1:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	mov.l	@r4,r9			! the runs
	mov.l	@(8,r4),r3		! the first block
	mov.l	@(12,r4),r5		! the staging records
	mov.l	@(48,r4),r13		! offsets: the fog's table
	add	#32,r3
	mov	r4,r0
	add	#20,r0
	fmov.s	@r0+,fr8		! su
	fmov.s	@r0+,fr9		! sv
	fmov.s	@r0+,fr10		! bu
	fmov.s	@r0+,fr11		! bv
	mov.l	@(4,r4),r1		! the run count
	mov	#3,r4			! the shifts
	mov	#-4,r10
	shll8	r10			! 0xfffffc00: R and the alpha
	mov	#62,r12
	shll2	r12
	shll2	r12			! 0x3e0: G
	mov.l	.Llit1_replication,r14
	tst	r1,r1
	bt	.Llit1_none
	mov.l	r1,@-r15
	fschg				! SZ=1
.Llit1_run:
	mov.l	@r9+,r1			! its first index's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	extu.w	r2,r2
	tst	r0,r0
	bt/s	.Llit1_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	EMIT_LIT1_VERTEX 0, .Llit1_eos
	add	#-1,r1
.Llit1_even:
	.align 5
.Llit1_vertex:
	EMIT_LIT1_VERTEX 0, .Llit1_eos
	dt	r2
	bf	.Llit1_vertex
	EMIT_LIT1_VERTEX 1, .Llit1_eos
	mov.l	@r15,r0
	dt	r0
	bf/s	.Llit1_run
	mov.l	r0,@r15
	fschg
	add	#4,r15
.Llit1_none:
	mov	r3,r0
	add	#-32,r0
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
	.align 2
.Llit1_eos:
	.long	0xf0000000
.Llit1_replication:
	.long	0x00070707
#endif

#if defined(HALO_DC_PAIR_EMIT) || defined(HALO_DC_PAIR_EMIT_AB)
/* ---------- a meshlet's base and lightmap passes in one loop (N59's find,
build.py --pair-emit)

dc_fk_emit_pair_shared(p), _20: p = struct dc_fk_emit_pair (dc_floor_kernel.h):
+0 the base pass's emission (to the TA, by the store queues from its sq, as
dc_fk_emit_shared_*), +80 the lightmap pass's (to its list's memory from its
sq, a 32-byte aligned address, through the operand cache: each vertex's line
taken by movca.l, written, and purged to memory by ocbp). The two share the
runs, the staging records, the wedges, the records and the stride, and the
key's shifts and masks (a pass not keyed: a mask of 0, its table's first
word the constant); each has its own (u, v) pair, scale and bias, and its
own colour tables. Each TA vertex and each memory vertex is the one
dc_fk_emit_shared_*'s loop would write for its pass, in the same order: the
staging record, the index bytes and the GEOM vertex are read once for both.

Registers: the base pass's as EMIT_SHARED's keyed loop (r10-r14, r4,
fr8-fr11); the lightmap pass's scale and bias in fr12-fr15; on the stack
+0 the runs left, +4 the next run, +8 wedges - 1, +12 the records, +16 the
lightmap's colours, +20 its offset colours, +24 its next line. */

	.macro	EMIT_PAIR_VERTEX last, label, stride
	mov.b	@r1+,r0			! LS: the position (bit 7 ends a sub-strip)
	and	#127,r0			! EX
	shll2	r0			! EX
	shll2	r0			! EX
	shll	r0			! EX: its staging record
	mov	r5,r6			! MT
	add	r0,r6			! EX
	fmov.d	@r6+,dr0		! LS: flags, x
	fmov.d	@r6+,dr2		! LS: y, 1/w
	mov.l	@(4,r6),r7		! LS: the key
	mov.l	@(12,r15),r8		! LS: the records
	mov	r9,r0			! MT
	mov.b	@(r0,r1),r0		! LS: the GEOM vertex's number (bit 7 too)
	and	#127,r0			! EX
	.if \stride == 20
	mov	r0,r6			! MT
	shll2	r0			! EX
	add	r6,r0			! EX: 5 n
	shll2	r0			! EX: 20 n
	.else
	shll2	r0			! EX
	shll2	r0			! EX: 16 n
	.endif
	add	r0,r8			! EX: the GEOM vertex
	mov.w	@(6,r8),r0		! LS: the base map's qu
	lds	r0,fpul			! LS
	mov.w	@(8,r8),r0		! LS: qv
	float	fpul,fr4		! FE
	lds	r0,fpul			! LS
	float	fpul,fr5		! FE
	mov.w	@(10,r8),r0		! LS: the lightmap's qu
	lds	r0,fpul			! LS
	mov.w	@(12,r8),r0		! LS: qv
	float	fpul,fr6		! FE
	lds	r0,fpul			! LS
	float	fpul,fr7		! FE
	fmul	fr8,fr4			! FE
	fmul	fr9,fr5			! FE
	fmul	fr12,fr6		! FE
	fmul	fr13,fr7		! FE
	fadd	fr10,fr4		! FE: the base's u
	fadd	fr11,fr5		! FE: v
	fadd	fr14,fr6		! FE: the lightmap's u
	fadd	fr15,fr7		! FE: v
	mov	r7,r0			! MT
	shld	r11,r0			! EX
	and	r12,r0			! EX: the colours' index
	mov.l	@(r0,r10),r8		! LS: the base's colour
	mov.l	@(16,r15),r6		! LS
	mov.l	@(r0,r6),r6		! LS: the lightmap's colour
	mov	r7,r0			! MT
	shld	r14,r0			! EX
	and	r4,r0			! EX: the offset colours' index
	mov.l	@(r0,r13),r7		! LS: the base's offset colour
	mov.l	r7,@-r3			! LS: +28
	mov.l	r8,@-r3			! LS: +24
	fmov.d	dr4,@-r3		! LS: +16, u v
	fmov.d	dr2,@-r3		! LS: +8, y 1/w
	fmov.d	dr0,@-r3		! LS: +0, flags x
	.if \last
	mov.l	\label,r8
	mov.l	r8,@r3			! the strip's end
	.endif
	pref	@r3			! LS: the burst
	add	#64,r3			! EX: the next block's end
	mov.l	@(20,r15),r8		! LS
	mov.l	@(r0,r8),r7		! LS: the lightmap's offset colour
	mov.l	@(24,r15),r8		! LS: its line
	movca.l	r0,@r8			! LS: the line taken, not read
	add	#32,r8			! EX
	mov.l	r7,@-r8			! LS: +28
	mov.l	r6,@-r8			! LS: +24
	fmov.d	dr6,@-r8		! LS: +16, u v
	fmov.d	dr2,@-r8		! LS: +8, y 1/w
	fmov.d	dr0,@-r8		! LS: +0, flags x
	.if \last
	mov.l	\label,r7
	mov.l	r7,@r8			! the strip's end
	.endif
	ocbp	@r8			! LS: written to memory
	add	#32,r8			! EX
	mov.l	r8,@(24,r15)		! LS
	.endm

	.macro	EMIT_PAIR name, stride
	.align 5
	.global \name
\name:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15		! (callee-saved)
	fmov.s	fr13,@-r15
	fmov.s	fr14,@-r15
	fmov.s	fr15,@-r15
	mov	r4,r0
	add	#100,r0
	fmov.s	@r0+,fr12		! the lightmap's su
	fmov.s	@r0+,fr13		! sv
	fmov.s	@r0+,fr14		! bu
	fmov.s	@r0+,fr15		! bv
	mov.l	@r0,r6			! its colours (+116)
	add	#12,r0
	mov.l	@r0,r7			! its offset colours (+128)
	mov	r4,r0
	add	#88,r0
	mov.l	@r0,r8			! its first line (+88)
	mov.l	r8,@-r15		! @(24,r15)
	mov.l	r7,@-r15		! @(20,r15)
	mov.l	r6,@-r15		! @(16,r15)
	mov.l	@r4,r9			! the runs
	mov.l	@(8,r4),r3		! the first block
	mov.l	@(12,r4),r5		! the staging records
	mov	r4,r0
	add	#20,r0
	fmov.s	@r0+,fr8		! su
	fmov.s	@r0+,fr9		! sv
	fmov.s	@r0+,fr10		! bu
	fmov.s	@r0+,fr11		! bv
	mov.l	@r0+,r10		! argbs
	mov.l	@r0+,r11		! argb_shift
	mov.l	@r0+,r12		! argb_mask
	mov.l	@r0+,r13		! offsets
	mov.l	@r0+,r14		! offset_shift
	add	#32,r3
	mov.l	@(4,r4),r1		! the run count
	mov	r4,r6
	add	#68,r6
	mov.l	@r6+,r7			! wedges
	mov.l	@r6,r6			! the records
	mov.l	r6,@-r15		! @(12,r15)
	add	#-1,r7
	mov.l	r7,@-r15		! @(8,r15): wedges - 1
	mov.l	r9,@-r15		! @(4,r15): the next run
	mov.l	@r0,r4			! offset_mask
	tst	r1,r1
	bt	\name\()_none
	mov.l	r1,@-r15		! @(0,r15): the runs left
	fschg				! SZ=1
\name\()_run:
	mov.l	@(4,r15),r9
	mov.l	@r9+,r1			! its first position's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	mov.l	r9,@(4,r15)
	mov.l	@(8,r15),r9		! wedges - 1
	extu.w	r2,r2
	tst	r0,r0
	bt/s	\name\()_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	EMIT_PAIR_VERTEX 0, \name\()_eos, \stride
	add	#-1,r1
\name\()_even:
	.align 5
\name\()_vertex:
	EMIT_PAIR_VERTEX 0, \name\()_eos, \stride
	dt	r2
	bf	\name\()_vertex
	EMIT_PAIR_VERTEX 1, \name\()_eos, \stride
	mov.l	@r15,r0
	dt	r0
	bf/s	\name\()_run
	mov.l	r0,@r15
	fschg
	add	#4,r15
\name\()_none:
	add	#24,r15
	mov	r3,r0
	add	#-32,r0
	fmov.s	@r15+,fr15
	fmov.s	@r15+,fr14
	fmov.s	@r15+,fr13
	fmov.s	@r15+,fr12
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
	.align 2
\name\()_eos:
	.long	0xf0000000
	.endm

	EMIT_PAIR	_dc_fk_emit_pair_shared, 16
	EMIT_PAIR	_dc_fk_emit_pair_shared_20, 20
#endif

/* ---------- lighting (N14b)

dc_fk_light(l): l = struct dc_fk_light (dc_floor_kernel.h): +0 records,
+4 stride, +8 colours, +12 groups, +16 group_count, +20 cap, +24 alpha,
+28 scale, 255, 0.5. XMTRX holds the colour matrix (each light's colour
halved, the ambient, the alpha: dc_native_lights_prepare's). A group: +0
first, +4 count, +8 its three directions (w 0).

Each vertex's int8 normal (+10) against the group's directions by three
fipr (fv4, fv8, fv12: each writes its direction's w, which the next
normal's w = 0 multiplies), each n.l clamped as d + |d|, summed with the
ambient by one ftrv, as dc_native_light_directional; then each channel
times scale, times 255, plus 0.5, truncated (ftrc, as C's cast) and kept
within 0..cap without a branch (shad by -31), as colors_pack_scaled's
channel_byte of min(c, 1) times scale; the alpha's byte above them.

A vertex: LS 15 (3 mov.b, 3 lds, fldi0, fldi1, 3 fmov.s, 3 sts, mov.l,
pref; 6 fmov), FE 22 (3 float, 3 fipr, 3 fabs, 3 fadd, ftrv, 6 fmul, 3
fadd, 3 ftrc), EX 27 (each channel's clamps 7, the shifts and ors, dt), MT
11: EX-bound, about 27 cycles. r1 the vertex, r3 the count left, r8 cap,
r9 the alpha, r10 -31, r11 the colour, r12 the stride, r13 the constants,
r14 the next group. */

	.macro	LIGHT_CLAMP reg
	mov	\reg,r0			! MT
	shad	r10,r0			! EX: -1 if under 0
	not	r0,r0			! EX
	and	r0,\reg			! EX: at least 0
	mov	r8,r0			! MT
	sub	\reg,r0			! EX: cap less it
	mov	r0,r2			! MT
	shad	r10,r0			! EX: -1 if over cap
	and	r2,r0			! EX
	add	r0,\reg			! EX: at most cap
	.endm

	.align 5
	.global _dc_fk_light
_dc_fk_light:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15		! (callee-saved)
	fmov.s	fr13,@-r15
	fmov.s	fr14,@-r15
	fmov.s	fr15,@-r15
	mov.l	@(4,r4),r12		! the stride
	mov.l	@(12,r4),r14		! the groups
	mov.l	@(16,r4),r0		! their count
	mov.l	@(20,r4),r8		! cap
	mov.l	@(24,r4),r9		! the alpha
	mov	r4,r13
	add	#28,r13			! scale, 255, 0.5
	mov	#-31,r10
	tst	r0,r0
	bt	.Llight_out
	mov.l	r0,@-r15
.Llight_group:
	mov.l	@r14+,r0		! first
	mov.l	@r14+,r3		! count
	mov.l	@r4,r1			! the records
	mul.l	r12,r0
	sts	macl,r2
	add	r2,r1			! its first vertex
	mov.l	@(8,r4),r11
	shll2	r0
	add	r0,r11			! its first colour
	fmov.s	@r14+,fr4		! the directions
	fmov.s	@r14+,fr5
	fmov.s	@r14+,fr6
	fmov.s	@r14+,fr7
	fmov.s	@r14+,fr8
	fmov.s	@r14+,fr9
	fmov.s	@r14+,fr10
	fmov.s	@r14+,fr11
	fmov.s	@r14+,fr12
	fmov.s	@r14+,fr13
	fmov.s	@r14+,fr14
	fmov.s	@r14+,fr15
	tst	r3,r3
	bt	.Llight_group_next
	.align 5
.Llight_vertex:
	mov.b	@(10,r1),r0		! LS: the normal
	lds	r0,fpul			! LS
	mov.b	@(11,r1),r0		! LS
	float	fpul,fr0		! FE
	lds	r0,fpul			! LS
	mov.b	@(12,r1),r0		! LS
	float	fpul,fr1		! FE
	lds	r0,fpul			! LS
	float	fpul,fr2		! FE
	fldi0	fr3			! LS
	add	r12,r1			! EX
	fipr	fv0,fv4			! FE
	fipr	fv0,fv8			! FE
	fipr	fv0,fv12		! FE
	pref	@r1			! LS: the next vertex
	fmov	fr7,fr0			! LS
	fabs	fr0			! FE
	fmov	fr11,fr1		! LS
	fabs	fr1			! FE
	fmov	fr15,fr2		! LS
	fabs	fr2			! FE
	fadd	fr7,fr0			! FE
	fadd	fr11,fr1		! FE
	fadd	fr15,fr2		! FE
	fldi1	fr3			! LS
	ftrv	xmtrx,fv0		! FE
	mov	r13,r2			! MT
	fmov.s	@r2+,fr7		! LS: scale
	fmov.s	@r2+,fr11		! LS: 255
	fmov.s	@r2,fr15		! LS: 0.5
	fmul	fr7,fr0			! FE
	fmul	fr7,fr1			! FE
	fmul	fr7,fr2			! FE
	fmul	fr11,fr0		! FE
	fmul	fr11,fr1		! FE
	fmul	fr11,fr2		! FE
	fadd	fr15,fr0		! FE
	fadd	fr15,fr1		! FE
	fadd	fr15,fr2		! FE
	ftrc	fr0,fpul		! FE
	sts	fpul,r5			! LS: red
	ftrc	fr1,fpul		! FE
	sts	fpul,r6			! LS: green
	ftrc	fr2,fpul		! FE
	sts	fpul,r7			! LS: blue
	LIGHT_CLAMP r5
	LIGHT_CLAMP r6
	LIGHT_CLAMP r7
	shll16	r5			! EX
	shll8	r6			! EX
	or	r6,r5			! EX
	or	r7,r5			! EX
	or	r9,r5			! EX: the alpha
	mov.l	r5,@r11			! LS
	dt	r3			! EX
	bf/s	.Llight_vertex
	add	#4,r11			! EX
.Llight_group_next:
	mov.l	@r15,r0
	dt	r0
	bf/s	.Llight_group
	mov.l	r0,@r15
	add	#4,r15
.Llight_out:
	fmov.s	@r15+,fr15
	fmov.s	@r15+,fr14
	fmov.s	@r15+,fr13
	fmov.s	@r15+,fr12
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8

#if defined(HALO_DC_FK_TWO_IN_FLIGHT) || defined(HALO_DC_FK_TWO_IN_FLIGHT_AB)
/* dc_fk_light_two(l) (phase N51, build.py --fk-two-in-flight): dc_fk_light's
bits, a vertex's channels clamped and packed (its back, b) beside the next
one's normal, n.l, colour matrix and scaling (its front, f), in the cache
model's issue rules' best order: 50 cycles a vertex (84 instructions; the
loop above's model cycles 103.6). The clamps' temporaries r4 and r2 (the
light's address on the stack, read at each group), the constants through
r13 itself. The front past the group's last vertex reads its normal and
writes no memory. */

	.align 5
	.global _dc_fk_light_two
_dc_fk_light_two:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15		! (callee-saved)
	fmov.s	fr13,@-r15
	fmov.s	fr14,@-r15
	fmov.s	fr15,@-r15
	mov.l	r4,@-r15		! @(4,r15) in the groups: the light
	mov.l	@(4,r4),r12		! the stride
	mov.l	@(12,r4),r14		! the groups
	mov.l	@(16,r4),r0		! their count
	mov.l	@(20,r4),r8		! cap
	mov.l	@(24,r4),r9		! the alpha
	mov	r4,r13
	add	#28,r13			! scale, 255, 0.5
	mov	#-31,r10
	tst	r0,r0
	bt	.Llight_two_out
	mov.l	r0,@-r15
.Llight_two_group:
	mov.l	@(4,r15),r4		! the light
	mov.l	@r14+,r0		! first
	mov.l	@r14+,r3		! count
	mov.l	@r4,r1			! the records
	mul.l	r12,r0
	sts	macl,r2
	add	r2,r1			! its first vertex
	mov.l	@(8,r4),r11
	shll2	r0
	add	r0,r11			! its first colour
	fmov.s	@r14+,fr4		! the directions
	fmov.s	@r14+,fr5
	fmov.s	@r14+,fr6
	fmov.s	@r14+,fr7
	fmov.s	@r14+,fr8
	fmov.s	@r14+,fr9
	fmov.s	@r14+,fr10
	fmov.s	@r14+,fr11
	fmov.s	@r14+,fr12
	fmov.s	@r14+,fr13
	fmov.s	@r14+,fr14
	fmov.s	@r14+,fr15
	tst	r3,r3
	bt	.Llight_two_group_next
	/* the first vertex's front */
	mov.b	@(10,r1),r0		! the normal
	lds	r0,fpul
	mov.b	@(11,r1),r0
	float	fpul,fr0
	lds	r0,fpul
	mov.b	@(12,r1),r0
	float	fpul,fr1
	lds	r0,fpul
	float	fpul,fr2
	fldi0	fr3
	add	r12,r1
	fipr	fv0,fv4
	fipr	fv0,fv8
	fipr	fv0,fv12
	pref	@r1			! the next vertex
	fmov	fr7,fr0
	fabs	fr0
	fmov	fr11,fr1
	fabs	fr1
	fmov	fr15,fr2
	fabs	fr2
	fadd	fr7,fr0
	fadd	fr11,fr1
	fadd	fr15,fr2
	fldi1	fr3
	ftrv	xmtrx,fv0
	fmov.s	@r13+,fr7		! scale
	fmov.s	@r13+,fr11		! 255
	fmov.s	@r13,fr15		! 0.5
	add	#-8,r13
	fmul	fr7,fr0
	fmul	fr7,fr1
	fmul	fr7,fr2
	fmul	fr11,fr0
	fmul	fr11,fr1
	fmul	fr11,fr2
	fadd	fr15,fr0
	fadd	fr15,fr1
	fadd	fr15,fr2
	ftrc	fr0,fpul
	sts	fpul,r5			! red
	ftrc	fr1,fpul
	sts	fpul,r6			! green
	ftrc	fr2,fpul
	sts	fpul,r7			! blue
	.align 5
.Llight_two_vertex:
	mov	r5,r4		!  0 b MT
	mov.b	@(10,r1),r0	!  0 f LS: the next's normal
	lds	r0,fpul		!  2 f LS
	shad	r10,r4		!  2 b EX
	not	r4,r4		!  3 b EX
	mov.b	@(11,r1),r0	!  3 f LS
	and	r4,r5		!  4 b EX
	fldi0	fr3		!  4 f LS
	float	fpul,fr0	!  5 f FE
	lds	r0,fpul		!  5 f LS
	mov.b	@(12,r1),r0	!  6 f LS
	float	fpul,fr1	!  6 f FE
	mov	r8,r4		!  7 b MT
	lds	r0,fpul		!  8 f LS
	sub	r5,r4		!  8 b EX
	mov	r4,r2		!  9 b MT
	float	fpul,fr2	!  9 f FE
	add	r12,r1		! 10 f EX: the one after
	shad	r10,r4		! 11 b EX
	fipr	fv0,fv4		! 12 f FE
	and	r2,r4		! 12 b EX
	add	r4,r5		! 13 b EX
	mov	r6,r4		! 13 b MT
	shad	r10,r4		! 14 b EX
	fipr	fv0,fv8		! 14 f FE
	fipr	fv0,fv12	! 15 f FE
	fmov	fr7,fr0		! 16 f LS
	not	r4,r4		! 16 b EX
	fabs	fr0		! 17 f LS
	and	r4,r6		! 17 b EX
	fmov	fr11,fr1	! 18 f LS
	shll16	r5		! 18 b EX
	fmov	fr15,fr2	! 19 f LS
	mov	r8,r4		! 19 b MT
	fadd	fr7,fr0		! 20 f FE
	fabs	fr2		! 20 f LS
	fadd	fr15,fr2	! 21 f FE
	fabs	fr1		! 21 f LS
	fadd	fr11,fr1	! 22 f FE
	fmov.s	@r13+,fr7	! 22 f LS: scale
	fldi1	fr3		! 23 f LS
	sub	r6,r4		! 23 b EX
	mov	r4,r2		! 24 b MT
	shad	r10,r4		! 24 b EX
	pref	@r1		! 25 f LS: the one after that
	ftrv	xmtrx,fv0	! 25 f FE: the colour matrix
	and	r2,r4		! 26 b EX
	fmov.s	@r13+,fr11	! 26 f LS: 255
	add	r4,r6		! 27 b EX
	fmov.s	@r13,fr15	! 28 f LS: 0.5
	mov	r7,r4		! 28 b MT
	shad	r10,r4		! 29 b EX
	not	r4,r4		! 30 b EX
	fmul	fr7,fr0		! 30 f FE
	and	r4,r7		! 31 b EX
	mov	r8,r4		! 31 b MT
	shll8	r6		! 32 b EX
	fmul	fr7,fr1		! 32 f FE
	fmul	fr11,fr0	! 33 f FE
	sub	r7,r4		! 33 b EX
	or	r6,r5		! 34 b EX
	fmul	fr7,fr2		! 34 f FE
	fmul	fr11,fr1	! 35 f FE
	mov	r4,r2		! 35 b MT
	shad	r10,r4		! 36 b EX
	fadd	fr15,fr0	! 36 f FE
	and	r2,r4		! 37 b EX
	fmul	fr11,fr2	! 37 f FE
	fadd	fr15,fr1	! 38 f FE
	add	r4,r7		! 38 b EX
	or	r7,r5		! 39 b EX
	ftrc	fr0,fpul	! 39 f FE
	or	r9,r5		! 40 b EX: the alpha
	fadd	fr15,fr2	! 40 f FE
	mov.l	r5,@r11		! 41 b LS: the colour
	add	#-8,r13		! 41 f EX
	sts	fpul,r5		! 42 f LS: red
	ftrc	fr1,fpul	! 42 f FE
	sts	fpul,r6		! 45 f LS: green
	ftrc	fr2,fpul	! 45 f FE
	sts	fpul,r7		! 48 f LS: blue
	dt	r3		! 48 EX
	bf/s	.Llight_two_vertex	! 49 BR
	add	#4,r11		! 49 b EX
.Llight_two_group_next:
	mov.l	@r15,r0
	dt	r0
	bf/s	.Llight_two_group
	mov.l	r0,@r15
	add	#4,r15
.Llight_two_out:
	add	#4,r15			! (the light)
	fmov.s	@r15+,fr15
	fmov.s	@r15+,fr14
	fmov.s	@r15+,fr13
	fmov.s	@r15+,fr12
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
#endif

/* ---------- a model meshlet's groups (phase N25, build.py --floor-driver)

dc_fk_groups_transform(g): g = struct dc_fk_groups (dc_floor_kernel.h): +0
groups, +4 group_count, +8 rows, +12 screens, +16 scales, +20 made, +24
serial, +28 to_screen, +32 step, +36 origin, +48 1/255, +52 transform, +56
kernel, +60 records, +64 staging. A group: +0 first, +2 count, +4 a, +5 b,
+6 weight, +7 single.

Each group's nodes' screen matrices made where their stamps are not the
serial; XMTRX its matrix; the kernel over its vertices; their outcodes'
OR and AND into the transform's. Every sum and product is dc_xbox_native.c's
and dc_native.c's as GCC orders them (-ffast-math, fmac), so the matrices
are the same bits:
- a node's screen matrix (model_floor_screen: dc_native_matrix_multiply of
  to_screen and the rows' matrix): each element a1 r1 (fmul), then + a0 r0,
  + a2 r2, + a3 r3 (fmac), r3 the rows' fourth (0, 0, 0, 1); its scale
  sqrt(r10 r10 + r00 r00 + r20 r20);
- a group's blend (model_floor_matrix): w = weight times 1/255, each
  element b (1 - w) (fmul), then + a w (fmac);
- the dequantisation (matrix_dequantized_load): the first three columns
  times step; the fourth m3 + o0 m0, + o1 m1, + o2 m2 (fmac).
The matrix goes through 64 bytes on the stack into XMTRX (fmov.d). A
group: about 70 cycles blended, 50 single, the kernel's call 30; a node's
screen matrix about 110.

r8 g, r9 the group, r10 the groups left, r11 the transform, r12 the OR, r13
the AND, r14 the matrix's 64 bytes. */

	/* a node's screen matrix: r4 to_screen, r5 its rows, r6 its screen
	matrix, r7 its scale (r0, fr0-fr5) */
	.macro	NODE_SCREEN_ELEMENT c, r
	mov	#(16+\r*4),r0		! MT
	fmov.s	@(r0,r4),fr5		! LS: a1
	fmul	fr2,fr5			! FE: a1 r1
	mov	#(\r*4),r0
	fmov.s	@(r0,r4),fr0		! a0
	fmac	fr0,fr1,fr5		! + a0 r0
	mov	#(32+\r*4),r0
	fmov.s	@(r0,r4),fr0		! a2
	fmac	fr0,fr3,fr5		! + a2 r2
	mov	#(48+\r*4),r0
	fmov.s	@(r0,r4),fr0		! a3
	fmac	fr0,fr4,fr5		! + a3 r3
	mov	#(\c*16+\r*4),r0
	fmov.s	fr5,@(r0,r6)
	.endm

	.macro	NODE_SCREEN_COLUMN c
	mov	#(\c*4),r0
	fmov.s	@(r0,r5),fr1		! the rows' column: r0
	mov	#(16+\c*4),r0
	fmov.s	@(r0,r5),fr2		! r1
	mov	#(32+\c*4),r0
	fmov.s	@(r0,r5),fr3		! r2
	.if \c == 3
	fldi1	fr4			! r3
	.else
	fldi0	fr4
	.endif
	NODE_SCREEN_ELEMENT \c, 0
	NODE_SCREEN_ELEMENT \c, 1
	NODE_SCREEN_ELEMENT \c, 2
	NODE_SCREEN_ELEMENT \c, 3
	.endm

	.macro	NODE_SCREEN
	NODE_SCREEN_COLUMN 0
	NODE_SCREEN_COLUMN 1
	NODE_SCREEN_COLUMN 2
	NODE_SCREEN_COLUMN 3
	mov	#16,r0
	fmov.s	@(r0,r5),fr1		! r10
	fmul	fr1,fr1
	fmov.s	@r5,fr0			! r00
	fmac	fr0,fr0,fr1
	mov	#32,r0
	fmov.s	@(r0,r5),fr0		! r20
	fmac	fr0,fr0,fr1
	fsqrt	fr1
	fmov.s	fr1,@r7
	.endm

	/* the dequantisation of a row of the matrix in fr1-fr4 (its four
	columns), into the 64 bytes at r14: fr7 step, fr8-fr10 the origin */
	.macro	DEQUANTISE_ROW r
	fmov	fr1,fr0			! LS
	fmac	fr0,fr8,fr4		! FE: m3 + o0 m0
	fmov	fr2,fr0
	fmac	fr0,fr9,fr4		! + o1 m1
	fmov	fr3,fr0
	fmac	fr0,fr10,fr4		! + o2 m2
	fmul	fr7,fr1			! FE: m0 step
	fmul	fr7,fr2
	fmul	fr7,fr3
	mov	#(\r*4),r0		! MT
	fmov.s	fr1,@(r0,r14)		! LS
	mov	#(16+\r*4),r0
	fmov.s	fr2,@(r0,r14)
	mov	#(32+\r*4),r0
	fmov.s	fr3,@(r0,r14)
	mov	#(48+\r*4),r0
	fmov.s	fr4,@(r0,r14)
	.endm

	/* a row of the blend of the matrices at r2 (a) and r3 (b) into
	fr1-fr4: fr5 w, fr6 1 - w */
	.macro	BLEND_ELEMENT c, r, f
	mov	#(\c*16+\r*4),r0	! MT
	fmov.s	@(r0,r2),fr0		! LS: a
	fmov.s	@(r0,r3),\f		! LS: b
	fmul	fr6,\f			! FE: b (1 - w)
	fmac	fr0,fr5,\f		! FE: + a w
	.endm

	.macro	BLEND_ROW r
	BLEND_ELEMENT 0, \r, fr1
	BLEND_ELEMENT 1, \r, fr2
	BLEND_ELEMENT 2, \r, fr3
	BLEND_ELEMENT 3, \r, fr4
	DEQUANTISE_ROW \r
	.endm

	.macro	SINGLE_ROW r
	mov	#(\r*4),r0
	fmov.s	@(r0,r2),fr1
	mov	#(16+\r*4),r0
	fmov.s	@(r0,r2),fr2
	mov	#(32+\r*4),r0
	fmov.s	@(r0,r2),fr3
	mov	#(48+\r*4),r0
	fmov.s	@(r0,r2),fr4
	DEQUANTISE_ROW \r
	.endm

	/* XMTRX = the group at r9's matrix, g at r8, the 64 bytes at r14
	(8-aligned); r0-r3, fr0-fr10 */
	.macro	GROUP_MATRIX label
	mov.l	@(12,r8),r2		! the screens
	mov.b	@(4,r9),r0		! a
	extu.b	r0,r0
	shll8	r0
	shlr2	r0			! a 64
	add	r0,r2			! a's screen matrix
	mov	r8,r1
	add	#32,r1
	fmov.s	@r1+,fr7		! step
	fmov.s	@r1+,fr8		! the origin
	fmov.s	@r1+,fr9
	fmov.s	@r1+,fr10
	mov.b	@(7,r9),r0		! single
	tst	r0,r0
	bf	\label\()_single
	mov.l	@(12,r8),r3
	mov.b	@(5,r9),r0		! b
	extu.b	r0,r0
	shll8	r0
	shlr2	r0
	add	r0,r3			! b's screen matrix
	mov.b	@(6,r9),r0		! the weight
	extu.b	r0,r0
	lds	r0,fpul
	float	fpul,fr5
	fmov.s	@r1,fr0			! 1/255
	fmul	fr0,fr5			! w
	fldi1	fr6
	fsub	fr5,fr6			! 1 - w
	BLEND_ROW 0
	BLEND_ROW 1
	BLEND_ROW 2
	BLEND_ROW 3
	bra	\label\()_load
	nop
\label\()_single:
	SINGLE_ROW 0
	SINGLE_ROW 1
	SINGLE_ROW 2
	SINGLE_ROW 3
\label\()_load:
	mov	r14,r1
	fschg
	fmov.d	@r1+,xd0
	fmov.d	@r1+,xd2
	fmov.d	@r1+,xd4
	fmov.d	@r1+,xd6
	fmov.d	@r1+,xd8
	fmov.d	@r1+,xd10
	fmov.d	@r1+,xd12
	fmov.d	@r1+,xd14
	fschg
	.endm

	/* the stack's 64 bytes, 8-aligned, at r14 (r15 76 lower until the
	end) */
	.macro	MATRIX_SPACE
	add	#-76,r15
	mov	r15,r14
	add	#7,r14
	mov	#-8,r0
	and	r0,r14
	.endm

	/* node r1's screen matrix and scale made, its stamp the serial (g
	at r8; r0-r7, fr0-fr5) */
	.align 5
.Lgroups_node:
	mov.l	@(28,r8),r4		! to_screen
	mov	r1,r0
	shll2	r0
	mov.l	@(16,r8),r7
	add	r0,r7			! its scale
	mov.l	@(20,r8),r2
	add	r0,r2			! its stamp
	mov.l	@(24,r8),r3
	mov.l	r3,@r2
	shll2	r0
	mov.l	@(8,r8),r5
	add	r0,r5
	add	r0,r5
	add	r0,r5			! its rows (48 a node)
	shll2	r0
	mov.l	@(12,r8),r6
	add	r0,r6			! its screen matrix
	NODE_SCREEN
	rts
	nop

	.align 5
	.global _dc_fk_groups_transform
_dc_fk_groups_transform:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	sts.l	pr,@-r15
	MATRIX_SPACE
	mov	r4,r8
	mov.l	@r8,r9			! the groups
	mov.l	@(4,r8),r10		! their count
	mov.l	@(52,r8),r11		! the transform
	mov	#0,r12			! the OR
	mov	#-1,r13			! the AND
	tst	r10,r10
	bt	.Lgroups_out
.Lgroups_group:
	/* its nodes made */
	mov.l	@(20,r8),r2		! the stamps
	mov.l	@(24,r8),r3		! the serial
	mov.b	@(4,r9),r0		! a
	extu.b	r0,r0
	mov	r0,r1
	shll2	r0
	mov.l	@(r0,r2),r0
	cmp/eq	r3,r0
	bt	.Lgroups_a_made
	bsr	.Lgroups_node
	nop
.Lgroups_a_made:
	mov.b	@(7,r9),r0		! single
	tst	r0,r0
	bf	.Lgroups_made
	mov.l	@(20,r8),r2
	mov.l	@(24,r8),r3
	mov.b	@(5,r9),r0		! b
	extu.b	r0,r0
	mov	r0,r1
	shll2	r0
	mov.l	@(r0,r2),r0
	cmp/eq	r3,r0
	bt	.Lgroups_made
	bsr	.Lgroups_node
	nop
.Lgroups_made:
	GROUP_MATRIX .Lgroups_m
	/* the kernel over its vertices */
	mov.w	@r9,r1			! first
	extu.w	r1,r1
	mov.w	@(2,r9),r0		! count
	extu.w	r0,r0
	mov.l	r0,@(12,r11)
	mov.l	r1,@(60,r11)		! the first key
	mov	r1,r0
	shll2	r0
	shll2	r0			! first 16
	mov.l	@(60,r8),r2
	add	r0,r2
	mov.l	r2,@r11			! the records
	add	r0,r0			! first 32
	mov	r0,r3
	mov	#64,r0
	mov.l	@(r0,r8),r2
	mov	r3,r0
	add	r0,r2
	mov.l	r2,@(8,r11)		! the staging
	mov.l	@(56,r8),r0
	jsr	@r0
	mov	r11,r4
	mov.l	@(48,r11),r0
	or	r0,r12
	mov.l	@(52,r11),r0
	and	r0,r13
	dt	r10
	bf/s	.Lgroups_group
	add	#8,r9
.Lgroups_out:
	mov.l	r12,@(48,r11)
	mov.l	r13,@(52,r11)
	add	#76,r15
	lds.l	@r15+,pr
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8

/* dc_fk_groups_outside(g, planes, meshlet): g as
dc_fk_groups_transform's; planes the view's five (near, left, right, top,
bottom) in to_screen's space; the meshlet's sphere its centre (+0) and its
radius (+12) a step wider (g's step plus it). Returns bit 0 where the meshlet is wholly outside one
plane, bit 1 where it reaches behind the near plane (dc_xbox_native.c's
model_floor_outside and model_floor_sphere, the same arithmetic in their
order): a draw of one node its sphere as it is; of many, the sphere
through each node of its groups (each node once, those over 63 each time),
its nodes made, the radius times the node's scale, outside where it is
outside one plane through every node. Each axis of the centre through a
node's rows r3 + r0 c0, + r1 c1, + r2 c2 (fmac); each plane's distance a3
+ a0 x, + a1 y, + a2 z; outside where under -radius, near where the near
plane's is under radius. A node about 40 cycles.

r8 g, r9 the group, r10 the groups left, r11 the planes, r12 the nodes
seen (0-31), r13 the outside bits, r14 near; fr12 the radius, fr13-fr15
the centre; the node seen 32-63 on the stack. */

	/* the planes' bits for the sphere fr8-fr10, radius fr11 (fr7 its
	negative) into r13 (ANDed), near into r14 (ORed); r0-r2, fr0, fr4 */
	.macro	SPHERE_PLANE p
	mov	#(\p*16+12),r0
	fmov.s	@(r0,r11),fr4		! a3
	mov	#(\p*16),r0
	fmov.s	@(r0,r11),fr0		! a0
	fmac	fr0,fr8,fr4		! + a0 x
	mov	#(\p*16+4),r0
	fmov.s	@(r0,r11),fr0
	fmac	fr0,fr9,fr4		! + a1 y
	mov	#(\p*16+8),r0
	fmov.s	@(r0,r11),fr0
	fmac	fr0,fr10,fr4		! + a2 z
	fcmp/gt	fr4,fr7			! -radius > d
	movt	r0
	.if \p
	shll	r2
	.endif
	or	r0,r2
	.if \p == 0
	fcmp/gt	fr4,fr11		! radius > d: near
	movt	r0
	or	r0,r14
	.endif
	.endm

	.macro	SPHERE
	mov	#0,r2
	fmov	fr11,fr7
	fneg	fr7
	SPHERE_PLANE 0
	SPHERE_PLANE 1
	SPHERE_PLANE 2
	SPHERE_PLANE 3
	SPHERE_PLANE 4
	.endm

	/* the planes' bits r2 come out in the order 4..0 reversed: bit 0 the
	near plane's at the top. A plane outside is all the AND keeps, so
	the order does not matter as long as each node's is the same */

	/* node r1's sphere: made, its centre and radius, its planes */
	.macro	OUTSIDE_NODE label
	mov	r1,r0
	shll2	r0
	mov.l	@(20,r8),r2
	mov.l	@(r0,r2),r0
	mov.l	@(24,r8),r2
	cmp/eq	r2,r0
	bt	\label\()_made
	bsr	.Lgroups_node
	nop
\label\()_made:
	mov	r1,r0
	shll2	r0
	mov.l	@(16,r8),r2
	add	r0,r2
	fmov.s	@r2,fr11		! its scale
	fmul	fr12,fr11		! times the radius
	shll2	r0
	mov.l	@(8,r8),r2
	add	r0,r2
	add	r0,r2
	add	r0,r2			! its rows
	mov	#12,r0
	fmov.s	@(r0,r2),fr8		! r03
	fmov.s	@r2,fr0			! r00
	fmac	fr0,fr13,fr8		! + r00 c0
	mov	#4,r0
	fmov.s	@(r0,r2),fr0
	fmac	fr0,fr14,fr8		! + r01 c1
	mov	#8,r0
	fmov.s	@(r0,r2),fr0
	fmac	fr0,fr15,fr8		! + r02 c2
	mov	#28,r0
	fmov.s	@(r0,r2),fr9		! r13
	mov	#16,r0
	fmov.s	@(r0,r2),fr0
	fmac	fr0,fr13,fr9
	mov	#20,r0
	fmov.s	@(r0,r2),fr0
	fmac	fr0,fr14,fr9
	mov	#24,r0
	fmov.s	@(r0,r2),fr0
	fmac	fr0,fr15,fr9
	mov	#44,r0
	fmov.s	@(r0,r2),fr10		! r23
	mov	#32,r0
	fmov.s	@(r0,r2),fr0
	fmac	fr0,fr13,fr10
	mov	#36,r0
	fmov.s	@(r0,r2),fr0
	fmac	fr0,fr14,fr10
	mov	#40,r0
	fmov.s	@(r0,r2),fr0
	fmac	fr0,fr15,fr10
	SPHERE
	and	r2,r13
	.endm

	/* r1 = node r0 (the byte); to \label\()_skip where it was seen (r12
	nodes 0-31, the stack's word 32-63; one over 63 is tested each time) */
	.macro	OUTSIDE_SEEN label
	extu.b	r0,r1
	mov	r1,r0
	shlr2	r0
	shlr2	r0
	shlr	r0			! node / 32
	cmp/eq	#0,r0
	bt	\label\()_low
	cmp/eq	#1,r0
	bf	\label\()_test
	mov	r1,r0
	and	#31,r0
	mov	#1,r2
	shld	r0,r2			! its bit
	mov.l	@r15,r0
	tst	r2,r0
	bf	\label\()_skip
	or	r2,r0
	bra	\label\()_test
	mov.l	r0,@r15
\label\()_low:
	mov	#1,r2
	shld	r1,r2
	tst	r2,r12
	bf	\label\()_skip
	or	r2,r12
\label\()_test:
	.endm

	.align 5
	.global _dc_fk_groups_outside
_dc_fk_groups_outside:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	sts.l	pr,@-r15
	fmov.s	fr12,@-r15
	fmov.s	fr13,@-r15
	fmov.s	fr14,@-r15
	fmov.s	fr15,@-r15
	mov	#0,r0
	mov.l	r0,@-r15		! the nodes 32-63 seen
	mov	r4,r8
	mov	r5,r11			! the planes
	fmov.s	@r6+,fr13		! the centre
	fmov.s	@r6+,fr14
	fmov.s	@r6+,fr15
	fmov.s	@r6,fr0			! the radius
	mov	r8,r0
	add	#32,r0
	fmov.s	@r0,fr12		! the step
	fadd	fr0,fr12		! the radius a step wider
	mov	#31,r13
	mov	#0,r14
	mov	#0,r12
	mov.l	@(8,r8),r0		! rows: NULL, a draw of one node
	tst	r0,r0
	bf	.Lout_nodes
	fmov	fr13,fr8
	fmov	fr14,fr9
	fmov	fr15,fr10
	fmov	fr12,fr11
	SPHERE
	bra	.Lout_done
	and	r2,r13
.Lout_nodes:
	mov.l	@r8,r9			! the groups
	mov.l	@(4,r8),r10
	tst	r10,r10
	bt	.Lout_done
.Lout_group:
	tst	r13,r13			! (outside nowhere and near: settled)
	bf	.Lout_go
	tst	r14,r14
	bf	.Lout_done
.Lout_go:
	mov.b	@(4,r9),r0		! a
	OUTSIDE_SEEN .Lout_a
	OUTSIDE_NODE .Lout_a
.Lout_a_skip:
	mov.b	@(7,r9),r0		! single
	tst	r0,r0
	bf	.Lout_next
	mov.b	@(5,r9),r0		! b
	OUTSIDE_SEEN .Lout_b
	OUTSIDE_NODE .Lout_b
.Lout_b_skip:
.Lout_next:
	dt	r10
	bf/s	.Lout_group
	add	#8,r9
.Lout_done:
	tst	r13,r13
	movt	r0
	xor	#1,r0			! outside somewhere
	shll	r14
	or	r14,r0			! near
	add	#4,r15
	fmov.s	@r15+,fr15
	fmov.s	@r15+,fr14
	fmov.s	@r15+,fr13
	fmov.s	@r15+,fr12
	lds.l	@r15+,pr
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8

/* dc_fk_group_matrix(g, group): XMTRX = the group's matrix, its screens
made (dc_fk_groups_transform's) */
	.align 5
	.global _dc_fk_group_matrix
_dc_fk_group_matrix:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r14,@-r15
	MATRIX_SPACE
	mov	r4,r8
	mov	r5,r9
	GROUP_MATRIX .Lgm
	add	#76,r15
	mov.l	@r15+,r14
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8

/* dc_fk_node_screen(to_screen, rows, screen, scale) */
	.align 5
	.global _dc_fk_node_screen
_dc_fk_node_screen:
	NODE_SCREEN
	rts
	nop

/* dc_fk_light_groups(g): g as dc_fk_groups_transform's, with +68 the
draw's light directions (three of three floats), +72 its nodes' directions
(three of four floats each), +76 their stamps, +80 the light groups, +84
the stamp wanted, +88 the side's 1/127. A draw of many nodes. A node's
directions (model_floor_directions): each axis l1 r1 (fmul), + l0 r0, + l2
r2 (fmac), times the scale, w 0; a group's (model_floor_light): its node's,
or b (1 - w) (fmul), + a w (fmac) for each of the twelve. A group: about
20 cycles single, 45 blended; a node's directions about 40.

r8 g, r9 the group, r10 the groups left, r11 the light group, r12 the
directions, r13 the stamps, r14 the stamp wanted. */

	/* node r1's directions made, its stamp r14 (r0, r2-r7, fr0-fr4) */
	.macro	LIGHT_AXIS light, axis
	mov	#(\light*12+4),r0
	fmov.s	@(r0,r4),fr1		! l1
	mov	#(16+\axis*4),r0
	fmov.s	@(r0,r5),fr2		! r1
	fmul	fr2,fr1
	mov	#(\light*12),r0
	fmov.s	@(r0,r4),fr0		! l0
	mov	#(\axis*4),r0
	fmov.s	@(r0,r5),fr2		! r0
	fmac	fr0,fr2,fr1
	mov	#(\light*12+8),r0
	fmov.s	@(r0,r4),fr0		! l2
	mov	#(32+\axis*4),r0
	fmov.s	@(r0,r5),fr2		! r2
	fmac	fr0,fr2,fr1
	fmul	fr3,fr1			! times the scale
	mov	#(\light*16+\axis*4),r0
	fmov.s	fr1,@(r0,r6)
	.endm

	.macro	LIGHT_DIRECTION light
	LIGHT_AXIS \light, 0
	LIGHT_AXIS \light, 1
	LIGHT_AXIS \light, 2
	mov	#(\light*16+12),r0
	fmov.s	fr4,@(r0,r6)		! w 0
	.endm

	.align 5
.Llight_groups_node:
	mov	#68,r0
	mov.l	@(r0,r8),r4		! the draw's directions
	mov	r1,r0
	shll2	r0
	mov.l	r14,@(r0,r13)		! its stamp
	shll2	r0			! 16
	mov.l	@(8,r8),r5
	add	r0,r5
	add	r0,r5
	add	r0,r5			! its rows (48)
	mov	r12,r6
	add	r0,r6
	add	r0,r6
	add	r0,r6			! its directions (48)
	mov.l	r1,@-r15
	mov	r8,r0
	add	#88,r0
	fmov.s	@r0,fr3			! the scale
	fldi0	fr4
	LIGHT_DIRECTION 0
	LIGHT_DIRECTION 1
	LIGHT_DIRECTION 2
	rts
	mov.l	@r15+,r1

	/* r2 = node r0's directions, made (r1 the node) */
	.macro	LIGHT_NODE label
	extu.b	r0,r1
	mov	r1,r0
	shll2	r0
	mov.l	@(r0,r13),r0
	cmp/eq	r14,r0
	bt	\label
	bsr	.Llight_groups_node
	nop
\label:
	mov	r1,r2
	shll2	r2
	shll2	r2
	mov	r2,r0
	add	r2,r2
	add	r0,r2			! 48
	add	r12,r2
	.endm

	.align 5
	.global _dc_fk_light_groups
_dc_fk_light_groups:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	sts.l	pr,@-r15
	mov	r4,r8
	mov.l	@r8,r9			! the groups
	mov.l	@(4,r8),r10		! their count
	mov	#72,r0
	mov.l	@(r0,r8),r12		! the directions
	mov	#76,r0
	mov.l	@(r0,r8),r13		! their stamps
	mov	#80,r0
	mov.l	@(r0,r8),r11		! the light groups
	mov	#84,r0
	mov.l	@(r0,r8),r14		! the stamp wanted
	tst	r10,r10
	bt	.Llight_groups_out
.Llight_groups_group:
	mov.w	@r9,r0			! first
	extu.w	r0,r0
	mov.l	r0,@r11
	mov.w	@(2,r9),r0		! count
	extu.w	r0,r0
	mov.l	r0,@(4,r11)
	mov.b	@(4,r9),r0		! a
	LIGHT_NODE .Llight_groups_a
	mov	r2,r3			! a's directions
	mov.b	@(7,r9),r0		! single
	tst	r0,r0
	bt	.Llight_groups_blend
	/* its node's twelve */
	add	#8,r11
	mov.l	@r3+,r0
	mov.l	@r3+,r1
	mov.l	@r3+,r2
	mov.l	@r3+,r4
	mov.l	r0,@r11
	mov.l	r1,@(4,r11)
	mov.l	r2,@(8,r11)
	mov.l	r4,@(12,r11)
	mov.l	@r3+,r0
	mov.l	@r3+,r1
	mov.l	@r3+,r2
	mov.l	@r3+,r4
	mov.l	r0,@(16,r11)
	mov.l	r1,@(20,r11)
	mov.l	r2,@(24,r11)
	mov.l	r4,@(28,r11)
	mov.l	@r3+,r0
	mov.l	@r3+,r1
	mov.l	@r3+,r2
	mov.l	@r3+,r4
	mov.l	r0,@(32,r11)
	mov.l	r1,@(36,r11)
	mov.l	r2,@(40,r11)
	mov.l	r4,@(44,r11)
	bra	.Llight_groups_next
	add	#48,r11
.Llight_groups_blend:
	mov.l	r3,@-r15
	mov.b	@(5,r9),r0		! b
	LIGHT_NODE .Llight_groups_b
	mov.l	@r15+,r3		! a's; r2 b's
	mov.b	@(6,r9),r0		! the weight
	extu.b	r0,r0
	lds	r0,fpul
	float	fpul,fr5
	mov	r8,r0
	add	#48,r0
	fmov.s	@r0,fr0			! 1/255
	fmul	fr0,fr5			! w
	fldi1	fr6
	fsub	fr5,fr6			! 1 - w
	add	#8,r11
	mov	#12,r1
.Llight_groups_element:
	fmov.s	@r3+,fr0		! a
	fmov.s	@r2+,fr1		! b
	fmul	fr6,fr1			! b (1 - w)
	fmac	fr0,fr5,fr1		! + a w
	dt	r1
	fmov.s	fr1,@r11
	bf/s	.Llight_groups_element
	add	#4,r11
.Llight_groups_next:
	dt	r10
	bf/s	.Llight_groups_group
	add	#8,r9
.Llight_groups_out:
	lds.l	@r15+,pr
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8

#if defined(HALO_DC_CROSSINGS_KERNEL) || defined(HALO_DC_CROSSINGS_KERNEL_AB)
/* ---------- the structure's kept crossings (phase NC2)

dc_fk_crossings_emit(c): c = struct dc_fk_crossings (dc_floor_kernel.h): +0
the records (struct dc_native_crossing, 96 bytes each, dc_native.h: +0
written, +1 count, +4 from[4], +8 to[4], +12 corners[3], +18 t256[4], +28
t[4], +44 screen[4][3]), +4 count, +8 sq, +12 vertices (struct
dc_native_vertex: the key at +12), +16 uv16 (the pass's int16 pairs), +20
stride, +24 the affine t00 t01 t02 t10 t11 t12, +48 argbs, +52 argb_shift,
+56 argb_mask, +60 offsets, +64 offset_shift, +68 offset_mask (as
dc_fk_colours makes them). Each crossing a pass, as dc_native_strip_triangles
writes it for dc_pvr_triangles: its three corners' (u, v) (attribute_uv's
sums: fmac qu t00 + t02, then fmac qv t01, as the compiler makes them) and
colours by key; each polygon vertex's line (its screen from the record, a
corner's attributes, or two corners' lerped by t: fmac t (b - a) + a, and
lerp_argb's integer form by t256); then its fan (polygon 0, k, k + 1) to the
TA by the store queues, each triangle's third vertex ending its strip.
Returns the next block's start.

Small, not unrolled: a pass's call is a few crossings, and its code comes
from memory each pass (the cache model: 35 instruction misses a call for
1.6 KB unrolled). The frame (r15, 32-aligned): +0 the caller's r15, +4..+36
vertices, uv16, stride, argbs, argb_shift, argb_mask, offsets,
offset_shift, offset_mask (r7-r14 and one more for the corners), +40 +44
r7 r8 while a vertex's colours are lerped, +48 0x00ff00ff, +52 a vertex's
command word, +56 the strip's end's, +60 the crossings left, +64 the
corners (u, v, argb, offset: 16 bytes each), +112 sq, +128 the polygon's
lines (x at +4, y, z, u, v, argb, offset; the command word is the fan's).
A crossing a pass: about 3 x 40 cycles of corners, 25 a vertex kept, 70 a
lerped one, 12 a TA vertex. */

	/* lerp_argb(ra, rb, t): t in r12, 256 - t in r13, 0x00ff00ff in r10;
	the result in ra (rt, ru, rb spoilt) */
	.macro	CK_LERP_ARGB ra, rb, rt, ru, label
	cmp/eq	\ra,\rb
	bt	\label
	mov	\ra,\rt
	and	r10,\rt
	mul.l	r13,\rt
	sts	macl,\rt		! (a & m) keep
	mov	\rb,\ru
	and	r10,\ru
	mul.l	r12,\ru
	sts	macl,\ru		! (b & m) t
	add	\ru,\rt
	shlr8	\rt
	and	r10,\rt
	shlr8	\ra
	and	r10,\ra
	mul.l	r13,\ra
	sts	macl,\ra		! (a >> 8 & m) keep
	shlr8	\rb
	and	r10,\rb
	mul.l	r12,\rb
	sts	macl,\rb		! (b >> 8 & m) t
	add	\rb,\ra
	not	r10,\ru
	and	\ru,\ra
	or	\rt,\ra
\label:
	.endm

	.align 5
	.global _dc_fk_crossings_emit
_dc_fk_crossings_emit:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15
	fmov.s	fr13,@-r15
	mov	r15,r1
	mov	#-128,r0
	add	r0,r15
	add	r0,r15
	add	#-32,r15
	mov	#-32,r0
	and	r0,r15
	mov.l	r1,@r15			! the caller's r15
	mov.l	@r4,r5			! the records
	mov.l	@(4,r4),r0		! the count
	mov.l	r0,@(60,r15)
	mov.l	@(8,r4),r3		! the first block
	mov	r4,r1
	add	#12,r1
	mov	r15,r2
	add	#4,r2
	mov	#3,r6
.Lck_parameters:
	mov.l	@r1+,r0			! vertices, uv16, stride
	mov.l	r0,@r2
	dt	r6
	bf/s	.Lck_parameters
	add	#4,r2
	fmov.s	@r1+,fr8		! t00
	fmov.s	@r1+,fr9		! t01
	fmov.s	@r1+,fr10		! t02
	fmov.s	@r1+,fr11		! t10
	fmov.s	@r1+,fr12		! t11
	fmov.s	@r1+,fr13		! t12
	mov	#6,r6
.Lck_colours:
	mov.l	@r1+,r0			! argbs ... offset_mask
	mov.l	r0,@r2
	dt	r6
	bf/s	.Lck_colours
	add	#4,r2
	mov	#-1,r0
	extu.b	r0,r0
	mov	r0,r1
	shll16	r1
	or	r0,r1
	mov.l	r1,@(48,r15)		! 0x00ff00ff
	mov	#-32,r1
	shll16	r1
	shll8	r1
	mov.l	r1,@(52,r15)		! PVR_CMD_VERTEX
	mov	#-16,r1
	shll16	r1
	shll8	r1
	mov.l	r1,@(56,r15)		! PVR_CMD_VERTEX_EOL
	add	#32,r3			! the first block's end
	mov.l	@(60,r15),r0
	tst	r0,r0
	bf	.Lck_crossing
	bra	.Lck_out
	nop
.Lck_crossing:
	mov.b	@r5,r0			! the vertices it writes
	tst	r0,r0
	bf	.Lck_made
	bra	.Lck_next
	nop
.Lck_made:
	mov	#112,r0
	mov.l	r3,@(r0,r15)
	mov.l	@(4,r15),r7		! vertices
	mov.l	@(8,r15),r8		! uv16
	mov.l	@(12,r15),r9		! stride
	mov.l	@(16,r15),r10		! argbs
	mov.l	@(20,r15),r11		! argb_shift
	mov.l	@(24,r15),r12		! argb_mask
	mov.l	@(28,r15),r13		! offsets
	mov.l	@(32,r15),r14		! offset_shift
	mov	r5,r1
	add	#12,r1			! its corners
	mov	r15,r2
	add	#64,r2
	mov	#3,r6
.Lck_corner:
	mov.w	@r1+,r0			! the corner's vertex
	extu.w	r0,r0
	mov	r0,r3
	mul.l	r9,r3			! its int16 pair's offset
	shll2	r0
	shll2	r0
	shll	r0			! its dc_native_vertex
	add	r7,r0
	mov.l	@(12,r0),r4		! its key
	sts	macl,r3
	add	r8,r3
	mov.w	@r3+,r0			! qu
	lds	r0,fpul
	mov.w	@r3,r0			! qv
	float	fpul,fr2
	lds	r0,fpul
	float	fpul,fr3
	fmov	fr10,fr4		! t02
	fmov	fr13,fr5		! t12
	fmov	fr2,fr0
	fmac	fr0,fr8,fr4		! qu t00 + t02
	fmac	fr0,fr11,fr5		! qu t10 + t12
	fmov	fr3,fr0
	fmac	fr0,fr9,fr4		! + qv t01: u
	fmac	fr0,fr12,fr5		! + qv t11: v
	mov	r4,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r3		! the colour
	mov	r4,r0
	shld	r14,r0
	mov.l	@(36,r15),r4
	and	r4,r0
	mov.l	@(r0,r13),r4		! the offset colour
	add	#16,r2
	mov.l	r4,@-r2
	mov.l	r3,@-r2
	fmov.s	fr5,@-r2
	fmov.s	fr4,@-r2
	dt	r6
	bf/s	.Lck_corner
	add	#16,r2
	mov.l	@(48,r15),r10		! 0x00ff00ff
	mov	r5,r1
	add	#4,r1			! from[], to[] at +4
	mov	r5,r2
	add	#28,r2			! t[]
	mov	r5,r7
	add	#18,r7			! t256[]
	mov	r5,r8
	add	#44,r8			! screen[]
	mov	r15,r9
	add	#64,r9
	mov	r9,r14			! the corners
	add	#64,r9			! the lines
	mov.b	@(1,r5),r0		! the polygon's vertices
	shll2	r0
	shll2	r0
	shll	r0
	mov	r9,r6
	add	r0,r6			! the lines' end
.Lck_line:
	mov.b	@r1,r0			! from: the corner
	shll2	r0
	shll2	r0
	add	r14,r0
	mov	r0,r3
	mov.b	@(4,r1),r0		! to: the edge's other corner, 3 none
	cmp/eq	#3,r0
	bf	.Lck_lerp
	fmov.s	@r3+,fr4		! u
	fmov.s	@r3+,fr5		! v
	mov.l	@r3+,r4			! the colour
	bra	.Lck_store
	mov.l	@r3,r3			! the offset colour
.Lck_lerp:
	shll2	r0
	shll2	r0
	add	r14,r0
	mov	r0,r11
	fmov.s	@r2,fr0			! t
	fmov.s	@r3+,fr4		! ua
	fmov.s	@r11+,fr6		! ub
	fsub	fr4,fr6
	fmac	fr0,fr6,fr4		! t (ub - ua) + ua
	fmov.s	@r3+,fr5
	fmov.s	@r11+,fr7
	fsub	fr5,fr7
	fmac	fr0,fr7,fr5		! v
	mov.w	@r7,r0			! t256
	extu.w	r0,r12
	mov	#1,r13
	shll8	r13
	sub	r12,r13			! 256 - t
	mov.l	r7,@(40,r15)
	mov.l	r8,@(44,r15)
	mov.l	@r3+,r4
	mov.l	@r11+,r0
	CK_LERP_ARGB r4, r0, r7, r8, .Lck_argb
	mov.l	@r3,r3
	mov.l	@r11,r0
	CK_LERP_ARGB r3, r0, r7, r8, .Lck_offset
	mov.l	@(40,r15),r7
	mov.l	@(44,r15),r8
.Lck_store:
	mov	r9,r0
	add	#32,r0			! the line's end
	mov.l	r3,@-r0			! +28 the offset colour
	mov.l	r4,@-r0			! +24 the colour
	fmov.s	fr5,@-r0		! +20 v
	fmov.s	fr4,@-r0		! +16 u
	fmov.s	@r8+,fr1		! x
	fmov.s	@r8+,fr2		! y
	fmov.s	@r8+,fr3		! z
	fmov.s	fr3,@-r0
	fmov.s	fr2,@-r0
	fmov.s	fr1,@-r0
	add	#1,r1
	add	#4,r2
	add	#2,r7
	add	#32,r9
	cmp/eq	r6,r9
	bf	.Lck_line
	/* the fan: each entry its line's offset, bit 0 the strip's end */
	mov	#112,r0
	mov.l	@(r0,r15),r3
	mov.b	@r5,r6			! its vertices
	mov.l	@(52,r15),r2
	mov.l	@(56,r15),r4
	mov	r15,r9
	add	#127,r9
	add	#1,r9			! the lines
	mova	.Lck_fan,r0
	mov	r0,r1
	fschg				! SZ=1
.Lck_fan_vertex:
	mov.b	@r1+,r0
	tst	#1,r0
	and	#254,r0
	add	r9,r0
	fmov.d	@r0+,dr0
	fmov.d	@r0+,dr2
	fmov.d	@r0+,dr4
	fmov.d	@r0,dr6
	fmov.d	dr6,@-r3
	fmov.d	dr4,@-r3
	fmov.d	dr2,@-r3
	fmov.d	dr0,@-r3
	bt/s	.Lck_fan_word
	mov	r2,r0			! a vertex
	mov	r4,r0			! the strip's end
.Lck_fan_word:
	mov.l	r0,@r3
	pref	@r3
	dt	r6
	bf/s	.Lck_fan_vertex
	add	#64,r3
	fschg
.Lck_next:
	mov.l	@(60,r15),r0
	dt	r0
	mov.l	r0,@(60,r15)
	bt	.Lck_out
	bra	.Lck_crossing
	add	#96,r5
.Lck_out:
	mov	r3,r0
	add	#-32,r0
	mov.l	@r15,r15
	fmov.s	@r15+,fr13
	fmov.s	@r15+,fr12
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
	.align 2
.Lck_fan:
	.byte	0, 32, 65, 0, 64, 97
#endif
