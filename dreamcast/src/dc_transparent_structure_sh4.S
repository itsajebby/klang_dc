/*
DC_TRANSPARENT_STRUCTURE_SH4.S

The structure's transparent pieces by K1's fused body (phase N44,
dc_transparent_structure.h; build.py --native-transparent-structure): a
piece's vertices, each from the Xbox's environment vertex at its index, to
each pass's staged TA vertex in one loop. K1's loop
(dc_transparent_kernel_sh4.S) with the structure's input:
- the world: the vertex's position as it is (stage1_generic_structure_
  vertices: program 25 has no skinning);
- the fade: distance_fade itself, called (_fade), or its operations
  inline as GCC compiles them (_fade_inline: the draw's fade rows at
  +256); times c[-82].z, clamped to 0..1 (dc_material_linear_vertices'
  clamp01), as K1;
- the screen: (world, 1) through XMTRX, 1/w as fsrra(w w), x and y times
  it, and the whole native vertex written as dc_native_transform writes it
  (x', y', 1/w, 0, then the clip coordinates), for today's triangle walk
  and clipper;
- a map: u = ((r2 + u r0) + v r1) s0, v the same with r3..r5 and s1, u and
  v the vertex's own floats;
- each pass's colours and staged vertex: K1's, word for word.
Registers across the vertex loop (kept over the fade's call): r8 the
piece's next index, r9 the vertex's staged offset (index x 32, the native
vertex's too), r10 behind, r11 the vertices, r12 this vertex, r13 the
vertices left, r14 the dc_tks; fr12-fr14 the screen's x, y and z.

And the piece's gather (dc_tks_gather): gather_vertex's slots, in its
order, by a table of one word an entry.
*/
	.text
	.macro	VERTICES name, fade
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
	sts.l	pr,@-r15
	fmov.s	fr12,@-r15
	fmov.s	fr13,@-r15
	fmov.s	fr14,@-r15
	fmov.s	fr15,@-r15
	mov	r4,r14			! the dc_tks
	mov.l	@r14,r11		! the vertices
	mov.l	@(4,r14),r8		! the piece's indices
	mov.l	@(8,r14),r13		! their count
	mov	#0,r9
	mov	#0,r10
	tst	r13,r13
	bf	\name\()_vertex
	bra	\name\()_out
	nop
	.align 5
\name\()_vertex:
	/* the vertex at its index (32 bytes each); the world its position */
	mov.w	@r8+,r0
	extu.w	r0,r12
	shll2	r12
	shll2	r12
	shll	r12
	add	r11,r12
	mov	r12,r1
	fmov.s	@r1+,fr4		! world x
	fmov.s	@r1+,fr5		! world y
	fmov.s	@r1,fr6			! world z
	.if \fade == 1
	/* the fade's channel: distance_fade(constants, world) (1 without
	one) times c[-82].z, clamped to 0..1, into values[1] */
	mov	r14,r1
	add	#76,r1
	fmov.s	fr6,@-r1
	fmov.s	fr5,@-r1
	fmov.s	fr4,@-r1		! world, at +64
	mov.l	@(28,r14),r0		! the fade
	mov.l	@(32,r14),r4		! its constants
	tst	r0,r0
	bt/s	\name\()_unfaded
	fldi1	fr1
	jsr	@r0
	mov	r1,r5
	fmov	fr0,fr1
\name\()_unfaded:
	mov	r14,r1
	add	#48,r1
	fmov.s	@r1,fr2			! c[-82].z
	fmul	fr2,fr1
	fldi0	fr2
	fcmp/gt	fr1,fr2			! below 0
	bf	1f
	fmov	fr2,fr1
1:
	fldi1	fr2
	fcmp/gt	fr2,fr1			! over 1
	bf	2f
	fmov	fr2,fr1
2:
	mov	r14,r1
	add	#64,r1
	fmov.s	@r1+,fr4		! the world again (the call's registers)
	fmov.s	@r1+,fr5
	fmov.s	@r1+,fr6
	add	#8,r1
	fmov.s	fr1,@r1			! values[1], at +84
	.elseif \fade == 2
	/* the fade's channel inline: distance_fade's operations as GCC made
	them (-ffast-math's fmac where it made one, its order of each sum), the
	draw's fade rows at +256 (c[-88..-85]: the planar plane, the u and v
	planes, the scales); NULL fade: 1 (no fade, or both scales 0) */
	mov.l	@(28,r14),r0		! the fade
	tst	r0,r0
	bt/s	\name\()_unfaded
	fldi1	fr1
	mov	#64,r0
	shll2	r0
	mov	r14,r1
	add	r0,r1
	add	#16,r1			! the u plane, at +272
	fmov	fr4,fr10
	fneg	fr10			! -x
	fmov	fr5,fr9
	fneg	fr9			! -y
	fmov	fr6,fr8
	fneg	fr8			! -z
	fmov.s	@r1+,fr0		! u0
	fldi1	fr1
	fmac	fr0,fr10,fr1
	fmov.s	@r1+,fr2		! u1
	fmov.s	@r1+,fr3		! u2
	fmov.s	@r1+,fr0		! u3
	fsub	fr0,fr1
	fmov	fr2,fr0
	fmac	fr0,fr9,fr1
	fmov	fr3,fr0
	fmac	fr0,fr8,fr1		! r3[0]: ((1 - u0 x) - u3) - u1 y - u2 z
	fmov.s	@r1+,fr0		! v0
	fldi1	fr2
	fmac	fr0,fr10,fr2
	fmov.s	@r1+,fr3		! v1
	fmov.s	@r1+,fr7		! v2
	fmov.s	@r1+,fr0		! v3
	fsub	fr0,fr2
	fmov	fr3,fr0
	fmac	fr0,fr9,fr2
	fmov	fr7,fr0
	fmac	fr0,fr8,fr2		! r3[1]
	fldi0	fr0
	fcmp/gt	fr1,fr0			! below 0
	bf	1f
	fmov	fr0,fr1
1:
	fcmp/gt	fr2,fr0
	bf	2f
	fmov	fr0,fr2
2:
	fmul	fr1,fr1
	fmul	fr2,fr2			! r5[0], r5[1]
	fldi1	fr0
	fcmp/gt	fr0,fr1			! over 1
	bf	3f
	fmov	fr0,fr1
3:
	fcmp/gt	fr0,fr2
	bf	4f
	fmov	fr0,fr2
4:
	fmov	fr1,fr10
	fadd	fr2,fr10		! r6[0] + r6[1]
	fcmp/gt	fr0,fr10
	bf	5f
	fmov	fr0,fr10
5:
	fldi1	fr1
	fsub	fr2,fr1			! r8[1]
	fldi1	fr0
	fsub	fr10,fr0		! r8[0]
	fmul	fr1,fr1			! r9[1]
	fmov	fr0,fr10
	fneg	fr10
	fmac	fr0,fr10,fr1		! r9[1] - r8[0] r8[0]
	fmov.s	@r1+,fr2		! s0
	fmov.s	@r1+,fr3		! s1
	fmov.s	@r1,fr7			! s2
	fmul	fr3,fr1
	fmov	fr1,fr11
	fmac	fr0,fr0,fr11		! r11w: s1 (r9[1] - r9[0]) + r9[0]
	add	#-56,r1			! the planar plane, at +256
	fmov.s	@r1+,fr8		! p0
	fmov.s	@r1+,fr9		! p1
	fmov.s	@r1+,fr10		! p2
	fmov.s	@r1,fr1			! p3
	fmov	fr4,fr0
	fmac	fr0,fr8,fr1
	fmov	fr5,fr0
	fmac	fr0,fr9,fr1
	fmov	fr6,fr0
	fmac	fr0,fr10,fr1		! r5[2]: ((p3 + x p0) + y p1) + z p2
	fldi0	fr0
	fcmp/gt	fr1,fr0
	bf	6f
	fmov	fr0,fr1
6:
	fldi1	fr0
	fcmp/gt	fr0,fr1
	bf	7f
	fmov	fr0,fr1
7:
	fneg	fr2
	fldi1	fr3
	fmov	fr1,fr0
	fmac	fr0,fr2,fr3		! 1 - r6[2] s0
	fneg	fr11
	fldi1	fr1
	fmov	fr11,fr0
	fmac	fr0,fr7,fr1		! 1 - r11w s2
	fmul	fr3,fr1			! the fade
\name\()_unfaded:
	mov	r14,r1
	add	#48,r1
	fmov.s	@r1,fr2			! c[-82].z
	fmul	fr2,fr1
	fldi0	fr2
	fcmp/gt	fr1,fr2			! below 0
	bf	8f
	fmov	fr2,fr1
8:
	fldi1	fr2
	fcmp/gt	fr2,fr1			! over 1
	bf	9f
	fmov	fr2,fr1
9:
	mov	r14,r1
	add	#84,r1
	fmov.s	fr1,@r1			! values[1], at +84
	.endif
	/* the screen: (world, 1) through XMTRX; 1/w as fsrra(w w); z below
	0 is behind the near plane */
	fmov	fr4,fr0
	fmov	fr5,fr1
	fmov	fr6,fr2
	fldi1	fr3
	ftrv	xmtrx,fv0
	fldi0	fr7
	fmov	fr3,fr4
	fmul	fr4,fr4
	fcmp/gt	fr2,fr7
	movt	r0
	fsrra	fr4
	add	r0,r10
	fmov	fr0,fr12
	fmul	fr4,fr12		! x
	fmov	fr1,fr13
	fmul	fr4,fr13		! y
	fmov	fr4,fr14		! z: 1/w
	/* the native vertex, as dc_native_transform writes it, back to front */
	mov.l	@(36,r14),r1
	add	r9,r1
	add	#32,r1
	fmov.s	fr3,@-r1		! w
	fmov.s	fr2,@-r1		! z
	fmov.s	fr1,@-r1		! y w
	fmov.s	fr0,@-r1		! x w
	fmov.s	fr7,@-r1		! 0
	fmov.s	fr14,@-r1		! 1/w
	fmov.s	fr13,@-r1		! y
	fmov.s	fr12,@-r1		! x
	/* the vertex's coordinates */
	mov	r12,r1
	add	#24,r1
	fmov.s	@r1+,fr8		! u
	fmov.s	@r1,fr9			! v
	/* each map's coordinates: ((r2 + u r0) + v r1) s0, ((r5 + u r3) +
	v r4) s1 */
	mov.l	@(20,r14),r2		! the maps
	mov	r14,r1
	add	#64,r1
	add	#64,r1			! their rows, at +128
	mov	r14,r3
	add	#88,r3			! their coordinates
	tst	r2,r2
	bt	4f
3:
	fmov.s	@r1+,fr10		! r0
	fmov.s	@r1+,fr11		! r1
	fmov.s	@r1+,fr4		! r2
	fmov	fr8,fr0
	fmac	fr0,fr10,fr4
	fmov	fr9,fr0
	fmac	fr0,fr11,fr4
	fmov.s	@r1+,fr10		! r3
	fmov.s	@r1+,fr11		! r4
	fmov.s	@r1+,fr5		! r5
	fmov	fr8,fr0
	fmac	fr0,fr10,fr5
	fmov	fr9,fr0
	fmac	fr0,fr11,fr5
	fmov.s	@r1+,fr10		! s0
	fmov.s	@r1+,fr11		! s1
	fmul	fr10,fr4
	fmul	fr11,fr5
	fmov.s	fr4,@r3
	add	#4,r3
	fmov.s	fr5,@r3
	dt	r2
	bf/s	3b
	add	#4,r3
4:

	/* each pass: its colours, then its staged vertex */
	mov.l	@(12,r14),r5		! the passes
	mov.l	@(16,r14),r6		! their count
	.if \fade
	mova	\name\()_bytes,r0
	fmov.s	@r0+,fr6		! 255
	fmov.s	@r0,fr7			! 0.5
	.endif
5:
	mov.l	@(8,r5),r2		! the colour's fixed bytes
	mov.l	@(12,r5),r3		! the offset colour's
	.if \fade
	mov.l	@(20,r5),r7		! the varying channels
	tst	r7,r7
	bt	7f
	mov.l	@(16,r5),r4
6:
	fmov.s	@r4+,fr1		! c0
	fmov.s	@r4+,fr2		! c1
	mov.b	@r4+,r0
	fmov.s	@(r0,r14),fr3
	fmul	fr3,fr1
	mov.b	@r4+,r0
	fmov.s	@(r0,r14),fr3
	fmul	fr3,fr1			! c0 v00 v01
	mov.b	@r4+,r0
	fmov.s	@(r0,r14),fr3
	fmul	fr3,fr2
	mov.b	@r4+,r0
	fmov.s	@(r0,r14),fr3
	fmul	fr3,fr2			! c1 v10 v11
	fadd	fr2,fr1
	fldi0	fr3
	fcmp/gt	fr1,fr3
	bf	8f
	fmov	fr3,fr1
8:
	fldi1	fr3
	fcmp/gt	fr3,fr1
	bf	9f
	fmov	fr3,fr1
9:
	fmul	fr6,fr1
	fadd	fr7,fr1
	ftrc	fr1,fpul
	mov.l	@r4+,r0			! the shift, bit 7 the offset colour's
	sts	fpul,r1
	shld	r0,r1
	tst	#128,r0
	bt/s	10f
	add	#16,r4			! (the next channel)
	bra	11f
	or	r1,r3
10:
	or	r1,r2
11:
	dt	r7
	bf	6b
7:
	.endif
	mov.l	@(24,r5),r0
	or	r2,r0
	or	r3,r0
	mov.l	r0,@(24,r5)		! the colours' OR
	mov.l	@(4,r5),r0		! its map's place
	mov	r14,r1
	add	#88,r1
	fmov.s	@(r0,r1),fr4		! u
	add	#4,r0
	fmov.s	@(r0,r1),fr5		! v
	/* its line allocated (movca.l: no fetch), written back to front */
	mov.l	@r5,r1
	add	r9,r1
	add	#12,r1
	mov	#0,r0
	movca.l	r0,@r1
	add	#20,r1
	mov.l	r3,@-r1
	mov.l	r2,@-r1
	fmov.s	fr5,@-r1
	fmov.s	fr4,@-r1
	add	#-4,r1
	fmov.s	fr14,@-r1
	fmov.s	fr13,@-r1
	fmov.s	fr12,@-r1
	dt	r6
	bf/s	5b
	add	#32,r5
	add	#32,r9
	dt	r13
	bt	\name\()_out
	bra	\name\()_vertex
	nop

\name\()_out:
	mov.l	r10,@(24,r14)		! behind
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

	.align 2
\name\()_bytes:
	.long	0x437f0000		! 255.0
	.long	0x3f000000		! 0.5
	.endm

	VERTICES _dc_tks_vertices, 0
	VERTICES _dc_tks_vertices_fade, 1
	VERTICES _dc_tks_vertices_fade_inline, 2

/* a piece's indices gathered (dc_tks_gather): each index's slot among the
piece's distinct vertices, in the order met (gather_vertex's, by a table of
words, mark << 16 | vertex, and the slots beside them: one load tells a
hit, another vertex or a free entry). An index past the vertices is 0, as
the C. Returns the distinct count. r4 the dc_tks_gather. */
	.align 5
	.global _dc_tks_gather
_dc_tks_gather:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	mov.l	@(20,r4),r8		! the entries
	mov.l	@(24,r4),r7		! the slots
	mov.l	@(28,r4),r9		! the mark << 16
	mov.l	@(16,r4),r3		! the vertices' count
	mov.l	@(12,r4),r1		! global
	mov.l	@(8,r4),r6		! local
	mov.l	@(4,r4),r5		! the indices' count
	mov.l	@r4,r4			! the indices
	mov.l	_dc_tks_golden,r2	! 2654435761
	mov.w	_dc_tks_mask,r11	! (512 - 1) x 4
	mov	#-5,r12
	mov	#0,r10
	tst	r5,r5
	bt	_dc_tks_gather_out
_dc_tks_gather_index:
	mov.w	@r4+,r13
	extu.w	r13,r13
	cmp/hs	r3,r13			! past the vertices: 0
	bf	1f
	mov	#0,r13
1:
	mul.l	r13,r2
	mov	r13,r14
	or	r9,r14			! the entry: mark << 16 | vertex
	sts	macl,r0
	shld	r12,r0
	and	r11,r0			! ((vertex x golden) >> 7) & 511, x 4
_dc_tks_gather_probe:
	mov.l	@(r0,r8),r13
	cmp/eq	r13,r14
	bt	_dc_tks_gather_hit
	shlr16	r13
	shll16	r13
	cmp/eq	r9,r13			! this piece's: another vertex
	bf	_dc_tks_gather_new
	add	#4,r0
	bra	_dc_tks_gather_probe
	and	r11,r0
_dc_tks_gather_hit:
	shlr	r0
	mov.w	@(r0,r7),r13
	mov.w	r13,@r6
	dt	r5
	bf/s	_dc_tks_gather_index
	add	#2,r6
	bra	_dc_tks_gather_out
	nop
_dc_tks_gather_new:
	mov.l	r14,@(r0,r8)
	shlr	r0
	mov	r10,r13
	mov.w	r13,@(r0,r7)
	mov.w	r14,@r1			! global: the vertex (the entry's low half)
	add	#2,r1
	mov.w	r13,@r6
	add	#1,r10
	dt	r5
	bf/s	_dc_tks_gather_index
	add	#2,r6
_dc_tks_gather_out:
	mov	r10,r0
	mov.l	@r15+,r14
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8
	.align 2
_dc_tks_golden:
	.long	2654435761
_dc_tks_mask:
	.word	2044
