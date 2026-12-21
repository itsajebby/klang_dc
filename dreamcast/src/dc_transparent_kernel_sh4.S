/*
DC_TRANSPARENT_KERNEL_SH4.S

K1's fused body (phase N27, dc_transparent_kernel.h; build.py
--transparent-fused): a transparent generic item's model meshlet, each
GEOM vertex to each pass's staged TA vertex in one loop.

Each sum is the C stages' in their order, fmac where GCC's -O3 -ffast-math
build of dc_xbox_native.c made one (FMAC FR0,FRm,FRn is FRn + FR0 x FRm,
rounded once), so the bits are the same:
- the position: origin + q x step (stage1_generic_model_vertices);
- the world: each row's ((r3 + r0 px) + r1 py) + r2 pz (stage1_generic_
  vertex);
- the fade: distance_fade itself, called; times c[-82].z, clamped to 0..1
  (dc_material_linear_vertices' clamp01);
- the screen: (world, 1) through XMTRX, 1/w as fsrra(w w), x and y times
  it (dc_native_transform), z times the first person's scale
  (first_person_depth: 1 elsewhere, exact);
- a map: u = ((r2 + u r0) + v r1) s0, v the same with r3..r5 and s1, u
  and v the GEOM pair times 1/32767;
- a varying channel's byte: ftrc(clamp01(c0 v00 v01 + c1 v10 v11) x 255 +
  0.5), each product in turn and no fmac (dc_material_passes.c is built
  without contraction there), or'd into the fixed bytes.

Groups (dc_floor_kernel_sh4.S has the SH-4's pairing rules): LS loads,
stores, lds/sts, fldi, fmov, movca; FE float arithmetic; EX integer
arithmetic, shifts, dt; MT mov, cmp, tst; BR. A vertex, one map, two
passes, no fade: LS about 40 (the position's 3 mov.w and lds, 12 row
loads, 2 uv, the map's 8 loads and 2 stores, each pass's 9 loads and 8
stores), FE about 30: LS-bound, about 45 cycles; the fade adds its call
(distance_fade, about 60) and each varying channel about 20.

Registers across the vertex loop (kept over the fade's call): r8 the GEOM
vertex, r9 its staged offset (index x 32), r10 behind, r11 the group, r12
the group's vertices left, r13 the groups left, r14 the dc_tk, fr15 the
step; fr12-fr14 the position, then the screen's x, y and z. Each vertex's clip coordinates also go to
clips[index] (as dc_native_transform writes them), for the C to clip a
meshlet across the near plane.
*/

	.text

	.macro	VERTICES name, fade, view=0, prepared=0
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
	mov	r4,r14			! the dc_tk
	mov.l	@r14,r8			! the GEOM vertices
	mov.l	@(4,r14),r11		! the groups
	mov.l	@(8,r14),r13		! their count
	mov	#0,r9
	mov	#0,r10
	mov	r14,r0
	add	#36,r0
	fmov.s	@r0,fr15		! the step
	tst	r13,r13
	bf	\name\()_group
	bra	\name\()_out
	nop

	.align 2
\name\()_group:
	mov.l	@r11,r12		! the group's vertices

	.align 5
\name\()_vertex:
	.if \prepared == 2
	/* (phase LN's LN-C) the world, the normal by the rows and the length's fsrra, as the prepare (below) left them, 7
	floats a vertex from +292; the world kept for the fade's call at +280; r7 at +260, forward, as the body leaves it */
	mov	#73,r0
	shll2	r0			! +292
	mov.l	@(r0,r14),r1
	fmov.s	@r1+,fr4		! world x
	fmov.s	@r1+,fr5		! world y
	fmov.s	@r1+,fr6		! world z
	fmov.s	@r1+,fr1		! n0
	fmov.s	@r1+,fr2		! n1
	fmov.s	@r1+,fr3		! n2
	fmov.s	@r1+,fr7		! the length's fsrra
	mov.l	r1,@(r0,r14)
	mov	r14,r7
	add	r0,r7			! +292
	fmov.s	fr6,@-r7
	fmov.s	fr5,@-r7
	fmov.s	fr4,@-r7		! +280
	add	#-20,r7			! +260
	.else
	/* the position: origin + q x step */
	mov	r14,r1
	add	#52,r1
	fmov.s	@r1+,fr14		! LS origin x
	mov.w	@r8,r0			! LS qx
	lds	r0,fpul			! LS
	fmov.s	@r1+,fr13		! LS origin y
	float	fpul,fr0		! FE
	mov.w	@(2,r8),r0		! LS qy
	fmac	fr0,fr15,fr14		! FE px
	lds	r0,fpul
	fmov.s	@r1,fr12		! origin z
	float	fpul,fr0
	mov.w	@(4,r8),r0		! qz
	fmac	fr0,fr15,fr13		! py
	lds	r0,fpul
	float	fpul,fr0
	fmac	fr0,fr15,fr12		! pz

	/* the world: each row ((r3 + r0 px) + r1 py) + r2 pz */
	mov	r11,r1
	add	#4,r1
	fmov.s	@r1+,fr0		! row 0
	fmov.s	@r1+,fr8
	fmov.s	@r1+,fr9
	fmov.s	@r1+,fr4
	fmac	fr0,fr14,fr4
	fmov	fr8,fr0
	fmac	fr0,fr13,fr4
	fmov	fr9,fr0
	fmac	fr0,fr12,fr4		! world x
	fmov.s	@r1+,fr0		! row 1
	fmov.s	@r1+,fr8
	fmov.s	@r1+,fr9
	fmov.s	@r1+,fr5
	fmac	fr0,fr14,fr5
	fmov	fr8,fr0
	fmac	fr0,fr13,fr5
	fmov	fr9,fr0
	fmac	fr0,fr12,fr5		! world y
	fmov.s	@r1+,fr0		! row 2
	fmov.s	@r1+,fr8
	fmov.s	@r1+,fr9
	fmov.s	@r1+,fr6
	fmac	fr0,fr14,fr6
	fmov	fr8,fr0
	fmac	fr0,fr13,fr6
	fmov	fr9,fr0
	fmac	fr0,fr12,fr6		! world z

	.if \view
	/* (phase V) the world kept for the fade's call, at +280 */
	mov	#64,r0
	shll2	r0			! +256
	mov	r14,r7
	add	r0,r7
	add	#36,r7
	fmov.s	fr6,@-r7
	fmov.s	fr5,@-r7
	fmov.s	fr4,@-r7		! +280
	add	#-24,r7
	fmov.s	@r7+,fr11		! 1/127, at +256
	/* the normal: each byte times 1/127 */
	mov.b	@(10,r8),r0
	lds	r0,fpul
	float	fpul,fr8
	mov.b	@(11,r8),r0
	lds	r0,fpul
	fmul	fr11,fr8		! nx
	float	fpul,fr9
	mov.b	@(12,r8),r0
	lds	r0,fpul
	fmul	fr11,fr9		! ny
	float	fpul,fr10
	fmul	fr11,fr10		! nz
	/* by the run's rows: each (r1 ny + r0 nx) + r2 nz, as GCC's build
	of stage1_vertex and stage1_generic_vertex sums it */
	mov	r11,r1
	add	#4,r1
	fmov.s	@r1+,fr0		! row 0
	fmov.s	@r1+,fr1
	fmul	fr9,fr1
	fmac	fr0,fr8,fr1
	fmov.s	@r1+,fr0
	fmac	fr0,fr10,fr1		! n0
	add	#4,r1
	fmov.s	@r1+,fr0		! row 1
	fmov.s	@r1+,fr2
	fmul	fr9,fr2
	fmac	fr0,fr8,fr2
	fmov.s	@r1+,fr0
	fmac	fr0,fr10,fr2		! n1
	add	#4,r1
	fmov.s	@r1+,fr0		! row 2
	fmov.s	@r1+,fr3
	fmul	fr9,fr3
	fmac	fr0,fr8,fr3
	fmov.s	@r1+,fr0
	fmac	fr0,fr10,fr3		! n2
	/* the length's square (n1 n1 + n0 n0) + n2 n2; its fsrra, 0 where
	it is not above 0 */
	fmov	fr2,fr7
	fmul	fr2,fr7
	fmov	fr1,fr0
	fmac	fr0,fr1,fr7
	fmov	fr3,fr0
	fmac	fr0,fr3,fr7
	fldi0	fr6
	fcmp/gt	fr6,fr7
	bt	20f
	bra	21f
	fmov	fr6,fr7
20:
	fsrra	fr7
21:
	.endif
	.endif
	.if \prepared == 1
	/* (phase LN's LN-C, the prepare) the world, the normal and the length's fsrra written at +292's pointer, 7 floats a
	vertex: no colours, nothing staged */
	mov	#73,r0
	shll2	r0			! +292
	mov.l	@(r0,r14),r1
	add	#28,r1
	mov.l	r1,@(r0,r14)
	fmov.s	fr7,@-r1
	fmov.s	fr3,@-r1
	fmov.s	fr2,@-r1
	fmov.s	fr1,@-r1
	add	#20,r7			! +280, the world
	fmov.s	@r7+,fr8
	fmov.s	@r7+,fr9
	fmov.s	@r7,fr10
	fmov.s	fr10,@-r1
	fmov.s	fr9,@-r1
	fmov.s	fr8,@-r1
	bra	\name\()_next
	nop
	.endif
	.if \view
	/* the angle: |((n1 f1 + n0 f0) + n2 f2) / length| */
	fmov.s	@r7+,fr0		! f0, at +260
	fmov.s	@r7+,fr11		! f1
	fmul	fr2,fr11
	fmac	fr0,fr1,fr11
	fmov.s	@r7+,fr0		! f2
	fmac	fr0,fr3,fr11
	fmul	fr7,fr11
	fabs	fr11
	mov	r14,r1
	add	#64,r1
	fmov.s	fr11,@r1		! (kept over the call, at b's place)
	/* the fade: distance_fade(constants, world) (1 without one) */
	mov.l	@(28,r14),r0
	mov.l	@(32,r14),r4
	tst	r0,r0
	bt/s	22f
	fldi1	fr1
	mov	r7,r5
	jsr	@r0
	add	#8,r5			! the world, at +280
	fmov	fr0,fr1
22:
	/* a: the fade times fade_scale (1 for the shapes not generic); b
	the angle and c 1 less it, each times a where by_fade */
	mov	r14,r1
	add	#48,r1
	fmov.s	@r1,fr2
	fmul	fr2,fr1			! a
	mov	#68,r0
	shll2	r0			! +272
	mov.l	@(r0,r14),r2		! by_fade
	fldi1	fr3
	tst	r2,r2
	bt	23f
	fmov	fr1,fr3
23:
	mov	r14,r1
	add	#64,r1
	fmov.s	@r1,fr4			! the angle
	fmov	fr4,fr5
	fmul	fr3,fr5			! b
	fldi1	fr6
	fsub	fr4,fr6
	fmul	fr3,fr6			! c
	/* each clamped to 0..1 (dc_material_linear_vertices' clamp01) */
	fldi0	fr2
	fldi1	fr3
	fcmp/gt	fr1,fr2
	bf	24f
	fmov	fr2,fr1
24:
	fcmp/gt	fr3,fr1
	bf	25f
	fmov	fr3,fr1
25:
	fcmp/gt	fr5,fr2
	bf	26f
	fmov	fr2,fr5
26:
	fcmp/gt	fr3,fr5
	bf	27f
	fmov	fr3,fr5
27:
	fcmp/gt	fr6,fr2
	bf	28f
	fmov	fr2,fr6
28:
	fcmp/gt	fr3,fr6
	bf	29f
	fmov	fr3,fr6
29:
	fmov.s	fr5,@r1			! b, at +64
	add	#4,r1
	fmov.s	fr6,@r1			! c, at +68
	add	#16,r1
	fmov.s	fr1,@r1			! a, at +84
	/* the world again */
	mov	#70,r0
	shll2	r0			! +280
	fmov.s	@(r0,r14),fr4
	add	#4,r0
	fmov.s	@(r0,r14),fr5
	add	#4,r0
	fmov.s	@(r0,r14),fr6
	.endif

	.if \fade - \view
	.if \fade == 2
	/* (SW1, N155's FI, build.py --fade-inline: _dc_tk_vertices_fade_inline) the fade's channel
	inline: distance_fade's operations as GCC made them, the structure
	kernel's (dc_transparent_structure_sh4.S, N44) word for word, its rows
	read from the constants (c[-88..-85] at +128: the planar plane, the u
	and v planes, the scales); NULL fade: 1. The world stays in fr4-fr6 */
	mov.l	@(28,r14),r0		! the fade
	tst	r0,r0
	bt/s	\name\()_unfaded
	fldi1	fr1
	mov.l	@(32,r14),r1		! the constants
	add	#127,r1
	add	#17,r1			! the u plane, at +144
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
	bf	31f
	fmov	fr0,fr1
31:
	fcmp/gt	fr2,fr0
	bf	32f
	fmov	fr0,fr2
32:
	fmul	fr1,fr1
	fmul	fr2,fr2			! r5[0], r5[1]
	fldi1	fr0
	fcmp/gt	fr0,fr1			! over 1
	bf	33f
	fmov	fr0,fr1
33:
	fcmp/gt	fr0,fr2
	bf	34f
	fmov	fr0,fr2
34:
	fmov	fr1,fr10
	fadd	fr2,fr10		! r6[0] + r6[1]
	fcmp/gt	fr0,fr10
	bf	35f
	fmov	fr0,fr10
35:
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
	add	#-56,r1			! the planar plane, at +128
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
	bf	36f
	fmov	fr0,fr1
36:
	fldi1	fr0
	fcmp/gt	fr0,fr1
	bf	37f
	fmov	fr0,fr1
37:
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
	bf	1f
	fmov	fr2,fr1
1:
	fldi1	fr2
	fcmp/gt	fr2,fr1			! over 1
	bf	2f
	fmov	fr2,fr1
2:
	mov	r14,r1
	add	#84,r1
	fmov.s	fr1,@r1			! values[1], at +84
	.else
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
	.endif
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
	mov	r14,r1
	add	#44,r1
	fmov.s	@r1,fr14		! the depth's scale
	fmov	fr0,fr12
	fmul	fr4,fr12		! x
	fmov	fr1,fr13
	fmul	fr4,fr13		! y
	fmul	fr4,fr14		! z
	mov	#76,r0
	mov.l	@(r0,r14),r1		! the clip coordinates' vertices
	add	r9,r1
	add	#32,r1
	fmov.s	fr3,@-r1		! w
	fmov.s	fr2,@-r1		! z
	fmov.s	fr1,@-r1		! y w
	fmov.s	fr0,@-r1		! x w

	/* the GEOM pair's coordinates times 1/32767 */
	mov.w	@(6,r8),r0
	lds	r0,fpul
	mov	r14,r1
	add	#40,r1
	fmov.s	@r1,fr2			! 1/32767
	float	fpul,fr8
	mov.w	@(8,r8),r0
	lds	r0,fpul
	fmul	fr2,fr8			! u
	float	fpul,fr9
	fmul	fr2,fr9			! v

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
	.if \view
	/* (phase V) the first map direct: (u r0) s0, (v r4) s1 */
	mov	#69,r0
	shll2	r0			! +276
	mov.l	@(r0,r14),r0
	tst	r0,r0
	bt	3f
	fmov.s	@r1,fr10		! r0
	add	#16,r1
	fmov.s	@r1,fr11		! r4
	add	#8,r1
	fmov	fr8,fr4
	fmul	fr10,fr4
	fmov	fr9,fr5
	fmul	fr11,fr5
	fmov.s	@r1+,fr10		! s0
	fmov.s	@r1+,fr11		! s1
	fmul	fr10,fr4
	fmul	fr11,fr5
	fmov.s	fr4,@r3
	add	#4,r3
	fmov.s	fr5,@r3
	dt	r2
	bt/s	4f
	add	#4,r3
	.endif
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

\name\()_next:
	add	#16,r8
	add	#32,r9
	dt	r12
	bt	\name\()_group_end
	bra	\name\()_vertex
	nop
\name\()_group_end:
	dt	r13
	bt/s	\name\()_out
	add	#52,r11
	bra	\name\()_group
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

	VERTICES _dc_tk_vertices, 0
	VERTICES _dc_tk_vertices_fade, 1
	VERTICES _dc_tk_vertices_view, 1, 1
#if (defined(HALO_DC_LIGHT_FIXTURES_NATIVE) && !defined(HALO_DC_LN_NO_CONE)) || defined(HALO_DC_LN_AB)
	VERTICES _dc_tk_vertices_view_prepare, 1, 1, 1
	VERTICES _dc_tk_vertices_view_prepared, 1, 1, 2
#endif
#if defined(HALO_DC_FADE_INLINE) || defined(HALO_DC_PROBE_SW1)
	VERTICES _dc_tk_vertices_fade_inline, 2
#endif
