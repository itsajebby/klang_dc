/*
DC_VISIBILITY_SH4.S

Phase VH (an internal note, an internal note
section 5; build.py --portal-hulls-kernel): the loop over a cluster's portal
links in N24's walk (dc_visibility.c), and the portal hulls it makes, in
assembly. dc_vh_scan tests a frame's links from frame->link on, each with its
blocked word from registers, and makes a portal's hull the first time a view
reaches it: the facing test, each point through the view's matrix, -1/z,
projected and bounded; then the distance test against z_far, and the region's
intersection. It returns to the C at a link the walk enters (the next frame
filled), at the end of the links, or at a link whose hull is the C's (a point
behind the screen plane, a portal of the C's points): the C makes that state
and calls again.

Every number is the C's to the bit. The game is built -ffp-contract=off, so
each of its sums is fmul then fadd in the C's order: fmac rounds once where the
C rounds twice and ftrv's sums are not the C's, so neither is used. MIN and MAX
are cseries.h's (a > b ? b : a, a > b ? a : b), with their choice on a tie. A
hull's bounds start at +inf and -inf, which MIN and MAX turn into the first
point's (the C's first-point assignment). The screen plane's distance
(0 vx + 0 vy - vz) - 0.01 is -vz - 0.01 for finite points. A view's x * -1 is
fneg. --visibility-kernel-check compares the walk with the C's on every view.

SH-4 notes: fmul/fadd/fsub FRm,FRn is FRn op= FRm; fcmp/gt FRm,FRn is
T = FRn > FRm; fmov.s has no displacement. The callee keeps r8-r14 and
fr12-fr15; FPSCR is the game's (PR 0, SZ 0).

The context (struct dc_vh_context, dc_visibility.c; offsets asserted there):
	+0 blocked  +4 states  +8 bounds  +12 portals  +16 vertices  +20 sky_model
	+24 camera position (3)  +36 camera forward (3)  +48 z_far
	+52 the view's matrix in load order: up.k up.i up.j left.k left.i left.j
	    forward.k forward.i forward.j position.z position.x position.y
	+100 0.01 (the screen plane's d)  +104 -0.0001  +108 0.1  +112 0.0001  +116 +inf
	+120 phase BW's clip table (0 in the path walk)  +124 its queued flags  +128 its stack  +132 its depth's address
A frame (struct dc_visibility_frame, 44 bytes): +0 link +4 end +8 cluster_index
	+10 blocked +12 vertices (x0 x1 y0 y1) +28 bounds (x0 x1 y0 y1).
A link (8 bytes): +0 word (16) +2 portal_direction (16) +4 bit.
A portal (32 bytes): +0 plane (n.i n.j n.k d) +16 first_vertex +20 vertex_count
	+22 flags (bit 0 discarded, bit 1 the C's) +24 cluster_indices[2].
States: 0 unknown 1 degenerate 2 discarded 3 succeeded 4 within 5 beyond.
*/

	.text

/* long dc_vh_scan(struct dc_visibility_frame *frame (r4), struct dc_vh_context const *context (r5)):
0 the frame's links are done; 1 frame + 1 is filled (vertices, cluster_index) and the walk enters it; 2 the link at
frame->link needs the C's state (its hull, or its distance test for a hull of the C's points). frame->link is left
after the link entered (1), at the end (0), at the link (2).

Phase BW (step 4b), when the context's clip table is not 0: a region whose cluster is already rendered (its entry in
the table, a pointer to its clip rectangle, is set) is handled here and the scan goes on: a region inside the rectangle
adds nothing; otherwise the rectangle grows to hold it (cseries' MIN and MAX by fcmp/gt, as the C's grow), and the
cluster is pushed on the stack unless it is queued already. Only a region of a cluster not yet rendered returns 1, for
the C to add it.

r1 link, r2 end, r3 blocked, r4 frame, r5 context, r6 states, r8 portal_direction, r9 a count, r10 a point, r11 the
matrix, r12 the points' step, r13 the portal; fr12-fr15 a hull's bounds. */
	.align 5
	.global _dc_vh_scan
_dc_vh_scan:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	fmov.s	fr12,@-r15
	fmov.s	fr13,@-r15
	fmov.s	fr14,@-r15
	fmov.s	fr15,@-r15
	mov.l	@r4,r1			! frame->link
	mov.l	@(4,r4),r2		! frame->end
	mov.l	@r5,r3			! blocked
	mov.l	@(4,r5),r6		! states

/* ---------- the links */
.Lnext:
	cmp/hs	r2,r1			! link >= end
	bt	.Ldone
	mov.l	@r1+,r8			! word | portal_direction << 16
	mov.l	@r1+,r7			! bit
	extu.w	r8,r0
	shll2	r0
	mov.l	@(r0,r3),r0		! blocked[word]
	tst	r7,r0
	bf	.Lnext			! on the path, or not in the camera's pvs
	shlr16	r8			! portal_direction
	mov	r8,r0
	mov.b	@(r0,r6),r7		! its state this view

.Lstate:
	mov	r7,r0
	cmp/eq	#4,r0
	bt	.Lintersect		! within z_far
	cmp/eq	#2,r0
	bt	.Lnext			! discarded
	tst	r0,r0
	bt	.Lhull			! not made yet
	cmp/eq	#5,r0
	bt	.Lnext			! beyond z_far
	cmp/eq	#1,r0
	bt	.Ldegenerate
	/* succeeded: the distance test, unless the view draws the sky's model */
	mov.l	@(20,r5),r0
	tst	r0,r0
	bf	.Lintersect
	bra	.Lwithin
	nop

/* portal_region_intersect of the frame's bounds and the portal's; an empty region is not entered */
.Lintersect:
	mov.l	@(8,r5),r7
	mov	r8,r0
	shll2	r0
	shll2	r0
	add	r0,r7			! the portal's bounds
	mov	r4,r0
	add	#28,r0			! the frame's bounds
	fmov.s	@r0+,fr0
	fmov.s	@r7+,fr4
	fmov.s	@r0+,fr1
	fmov.s	@r7+,fr5
	fmov.s	@r0+,fr2
	fmov.s	@r7+,fr6
	fmov.s	@r0+,fr3
	fmov.s	@r7+,fr7
	mov	r5,r0
	add	#112,r0
	fmov.s	@r0,fr8			! 0.0001
	fcmp/gt	fr4,fr0			! x0 = MAX(frame x0, portal x0)
	bt	1f
	fmov	fr4,fr0
1:	fcmp/gt	fr5,fr1			! x1 = MIN(frame x1, portal x1)
	bf	1f
	fmov	fr5,fr1
1:	fcmp/gt	fr6,fr2			! y0 = MAX
	bt	1f
	fmov	fr6,fr2
1:	fcmp/gt	fr7,fr3			! y1 = MIN
	bf	1f
	fmov	fr7,fr3
1:	fmov	fr1,fr9
	fsub	fr0,fr9			! x1 - x0
	fcmp/gt	fr8,fr9
	bf	.Lnext			! !(x1 - x0 > 0.0001)
	fmov	fr3,fr9
	fsub	fr2,fr9			! y1 - y0
	fcmp/gt	fr8,fr9
	bf	.Lnext
	mov	r4,r0
	add	#72,r0			! the next frame's vertices' end (44 + 12 + 16)
	fmov.s	fr3,@-r0
	fmov.s	fr2,@-r0
	fmov.s	fr1,@-r0
	fmov.s	fr0,@-r0

/* the next frame's cluster: the portal's cluster on the direction's side; the walk enters it */
.Lenter:
	mov.l	@(12,r5),r7
	mov	r8,r0
	shlr	r0
	shll2	r0
	shll2	r0
	shll	r0			! (portal_direction >> 1) * 32
	add	r0,r7
	mov	r8,r0
	and	#1,r0
	add	r0,r0
	add	#24,r0
	mov.w	@(r0,r7),r0		! cluster_indices[portal_direction & 1]
	mov	r4,r7
	add	#52,r7			! the next frame's cluster_index (44 + 8)
	mov.w	r0,@r7
	mov.l	r1,@r4			! frame->link: after this one
	mov	r5,r12
	add	#120,r12		! phase BW's part of the context
	mov.l	@r12,r7			! its clip table
	tst	r7,r7
	bt	.Lentered		! (the path walk: the C enters it)
	mov	r0,r9			! the cluster
	shll2	r0
	mov.l	@(r0,r7),r10		! its clip rectangle, if rendered
	tst	r10,r10
	bt	.Lentered		! not yet: the C adds it
	fmov.s	@r10+,fr4		! x0
	fmov.s	@r10+,fr5		! x1
	fmov.s	@r10+,fr6		! y0
	fmov.s	@r10,fr7		! y1
	mov	#0,r11			! grown
	fcmp/gt	fr0,fr4			! x0 > region x0
	bf	1f
	fmov	fr0,fr4
	mov	#1,r11
1:	fcmp/gt	fr5,fr1			! region x1 > x1
	bf	1f
	fmov	fr1,fr5
	mov	#1,r11
1:	fcmp/gt	fr2,fr6			! y0 > region y0
	bf	1f
	fmov	fr2,fr6
	mov	#1,r11
1:	fcmp/gt	fr7,fr3			! region y1 > y1
	bf	1f
	fmov	fr3,fr7
	mov	#1,r11
1:	tst	r11,r11
	bt	.Lbw_next		! inside: nothing to add
	fmov.s	fr7,@r10
	add	#-4,r10
	fmov.s	fr6,@r10
	add	#-4,r10
	fmov.s	fr5,@r10
	add	#-4,r10
	fmov.s	fr4,@r10
	mov.l	@(4,r12),r7		! the queued flags
	mov	r9,r0
	mov.b	@(r0,r7),r0
	tst	r0,r0
	bf	.Lbw_next		! queued already
	mov	r9,r0
	mov.b	r11,@(r0,r7)		! (r11 is 1)
	mov.l	@(12,r12),r10		! the depth's address
	mov.l	@r10,r0
	mov.l	@(8,r12),r7		! the stack
	mov	r0,r11
	add	#1,r11
	mov.l	r11,@r10
	add	r0,r0
	mov.w	r9,@(r0,r7)		! stack[depth] = the cluster
.Lbw_next:
	bra	.Lnext
	nop
.Lentered:
	bra	.Lreturn
	mov	#1,r0

/* a degenerate hull: the region passes through as it is */
.Ldegenerate:
	mov	r4,r0
	add	#12,r0
	fmov.s	@r0+,fr0
	fmov.s	@r0+,fr1
	fmov.s	@r0+,fr2
	fmov.s	@r0+,fr3
	add	#44,r0			! the next frame's vertices' end
	fmov.s	fr3,@-r0
	fmov.s	fr2,@-r0
	fmov.s	fr1,@-r0
	bra	.Lenter
	fmov.s	fr0,@-r0

.Ldone:
	mov.l	r1,@r4
	mov	#0,r0
.Lreturn:
	fmov.s	@r15+,fr15
	fmov.s	@r15+,fr14
	fmov.s	@r15+,fr13
	fmov.s	@r15+,fr12
	mov.l	@r15+,r13
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8

/* the C's state for this link: frame->link back at it */
.Lneed_c:
	add	#-8,r1
	mov.l	r1,@r4
	bra	.Lreturn
	mov	#2,r0

.Lstore_degenerate:
	bra	.Lstore_state
	mov	#1,r7
.Lstore_discarded:
	mov	#2,r7
.Lstore_state:
	mov	r8,r0
	bra	.Lstate
	mov.b	r7,@(r0,r6)

/* ---------- a portal's hull (portal_hull_make) */
.Lhull:
	mov.l	@(12,r5),r13
	mov	r8,r0
	shlr	r0
	shll2	r0
	shll2	r0
	shll	r0
	add	r0,r13			! the portal
	mov.w	@(22,r13),r0		! its flags
	tst	#1,r0
	bf	.Lstore_discarded	! no plane
	tst	#2,r0
	bf	.Lneed_c		! the C's points
	/* facing = plane3d_distance_to_point(plane, camera) * winding: (x n.i + y n.j + z n.k) - d */
	mov	r5,r0
	add	#24,r0
	mov	r13,r7
	fmov.s	@r0+,fr0
	fmov.s	@r7+,fr4
	fmov.s	@r0+,fr1
	fmov.s	@r7+,fr5
	fmov.s	@r0+,fr2
	fmov.s	@r7+,fr6
	fmul	fr4,fr0
	fmov.s	@r7+,fr7		! d
	fmul	fr5,fr1
	fmul	fr6,fr2
	fadd	fr1,fr0
	fadd	fr2,fr0
	fsub	fr7,fr0
	mov	r8,r0
	tst	#1,r0
	bt	1f
	fneg	fr0			! the direction's winding -1
1:	mov	r5,r0
	add	#108,r0
	fmov.s	@r0,fr2			! 0.1
	fmov	fr0,fr1
	fabs	fr1
	fcmp/gt	fr1,fr2			! 0.1 > |facing|
	bt	.Lstore_degenerate
	fldi0	fr2
	fcmp/gt	fr2,fr0			! facing > 0
	bf	.Lstore_discarded
	mov.w	@(20,r13),r0		! the points
	mov	r0,r9
	mov	#3,r0
	cmp/ge	r0,r9
	bf	.Lstore_discarded	! fewer than a triangle's
	/* the first point: 0, or the last for the direction's winding -1 (the points then read backwards) */
	mov.l	@(16,r13),r0		! first_vertex
	mov	r0,r10
#ifndef HALO_DC_CAMPAIGN_PORTAL_INPLACE
	add	r10,r10
	add	r0,r10
	shll2	r10			! * 12
	mov.l	@(16,r5),r0
	add	r0,r10
#endif	/* (phase CM4-V's C4, the campaign program: first_vertex is the points' address, read in the tag) */
	mov	#0,r12
	mov	r8,r0
	tst	#1,r0
	bt	1f
	mov	r9,r7
	add	#-1,r7
	mov	r7,r0
	add	r0,r0
	add	r7,r0
	shll2	r0			! (count - 1) * 12
	add	r0,r10
	mov	#-24,r12
1:	mov	r5,r0
	add	#116,r0
	fmov.s	@r0,fr12		! x0 = +inf
	fmov	fr12,fr13
	fneg	fr13			! x1 = -inf
	fmov	fr12,fr14
	fmov	fr13,fr15

/* each point: viewer = (up z + left y + forward x) + position, component by component in the C's order
(matrix4x3_transform_point); then the screen plane's test, -1/z, and the bounds */
.Lpoint:
	mov	r5,r11
	add	#52,r11
	fmov.s	@r10+,fr0		! x
	fmov.s	@r10+,fr1		! y
	fmov.s	@r10+,fr2		! z
	add	r12,r10
	fmov.s	@r11+,fr3		! up.k
	fmov.s	@r11+,fr5		! up.i
	fmul	fr2,fr3
	fmov.s	@r11+,fr7		! up.j
	fmul	fr2,fr5
	fmov.s	@r11+,fr4		! left.k
	fmul	fr2,fr7
	fmov.s	@r11+,fr6		! left.i
	fmul	fr1,fr4
	fmov.s	@r11+,fr8		! left.j
	fmul	fr1,fr6
	fmul	fr1,fr8
	fadd	fr4,fr3
	fmov.s	@r11+,fr4		! forward.k
	fadd	fr6,fr5
	fmov.s	@r11+,fr6		! forward.i
	fadd	fr8,fr7
	fmov.s	@r11+,fr8		! forward.j
	fmul	fr0,fr4
	fmul	fr0,fr6
	fmul	fr0,fr8
	fadd	fr4,fr3
	fmov.s	@r11+,fr4		! position.z
	fadd	fr6,fr5
	fmov.s	@r11+,fr6		! position.x
	fadd	fr8,fr7
	fmov.s	@r11+,fr8		! position.y
	fadd	fr4,fr3			! viewer z
	fadd	fr6,fr5			! viewer x
	fadd	fr8,fr7			! viewer y
	/* behind the screen plane by more than the clip's epsilon: the C's hull */
	fmov	fr3,fr9
	fneg	fr9
	fmov.s	@r11+,fr10		! 0.01
	fsub	fr10,fr9
	fmov.s	@r11+,fr10		! -0.0001
	fcmp/gt	fr9,fr10		! -0.0001 > -z - 0.01
	bt	.Lneed_c
	fldi1	fr9
	fneg	fr9
	fdiv	fr3,fr9			! ooz = -1 / z
	fmul	fr9,fr5			! screen x
	fmul	fr9,fr7			! screen y
	fcmp/gt	fr5,fr12		! x0 > x: x0 = x
	bf/s	1f
	fcmp/gt	fr5,fr13		! (x1 > x)
	fmov	fr5,fr12
1:	bt/s	1f
	fcmp/gt	fr7,fr14		! (y0 > y)
	fmov	fr5,fr13		! !(x1 > x): x1 = x
1:	bf/s	1f
	fcmp/gt	fr7,fr15		! (y1 > y)
	fmov	fr7,fr14
1:	bt	1f
	fmov	fr7,fr15
1:	dt	r9
	bf	.Lpoint
	/* made: its bounds, and succeeded */
	mov.l	@(8,r5),r7
	mov	r8,r0
	shll2	r0
	shll2	r0
	add	r0,r7
	add	#16,r7
	fmov.s	fr15,@-r7
	fmov.s	fr14,@-r7
	fmov.s	fr13,@-r7
	fmov.s	fr12,@-r7
	bra	.Lstore_state
	mov	#3,r7

/* ---------- the distance test (points_within_distance: a point within z_far along the camera's forward) */
.Lwithin:
	mov.l	@(12,r5),r13
	mov	r8,r0
	shlr	r0
	shll2	r0
	shll2	r0
	shll	r0
	add	r0,r13
	mov.w	@(22,r13),r0
	tst	#2,r0
	bt	1f
	bra	.Lneed_c		! the C's points
	nop
1:	mov.w	@(20,r13),r0
	mov	r0,r9
	mov.l	@(16,r13),r0
	mov	r0,r10
	add	r10,r10
	add	r0,r10
	shll2	r10
	mov.l	@(16,r5),r0
	add	r0,r10			! its points
	mov	r5,r0
	add	#24,r0
	fmov.s	@r0+,fr0		! camera position
	fmov.s	@r0+,fr1
	fmov.s	@r0+,fr2
	fmov.s	@r0+,fr3		! camera forward
	fmov.s	@r0+,fr4
	fmov.s	@r0+,fr5
	fmov.s	@r0+,fr6		! z_far
.Lwithin_point:
	fmov.s	@r10+,fr7
	fmov.s	@r10+,fr8
	fsub	fr0,fr7			! point - camera
	fmov.s	@r10+,fr9
	fsub	fr1,fr8
	fsub	fr2,fr9
	fmul	fr3,fr7			! forward . it
	fmul	fr4,fr8
	fmul	fr5,fr9
	fadd	fr8,fr7
	fadd	fr9,fr7
	fcmp/gt	fr6,fr7			! > z_far
	bf	1f			! within
	dt	r9
	bf	.Lwithin_point
	bra	.Lstore_state
	mov	#5,r7			! beyond
1:	bra	.Lstore_state
	mov	#4,r7
