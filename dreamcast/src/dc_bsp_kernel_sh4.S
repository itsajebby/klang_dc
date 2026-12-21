/*
DC_BSP_KERNEL_SH4.S

PROBE (phase N146's CK, build.py --probe-define HALO_DC_PROBE_N146_CK; never
a play build): the descent of collision_bsp_test_vector's walk through the
collision bsp's nodes (collision_bsp.c collision_bsp_test_vector_loop, which
is collision_bsp_test_vector_recursive as a loop). Each node as the C does
it: collision_bsp3d_enter_node's three tests, the plane's distance to the
point and its dot with the vector with every sum in the C's order (the game
is built -ffp-contract=off: fmul then fadd, no fmac, no fipr), the two ends'
distances, the near child taken and the far one pushed with its t. It stops
at a leaf, at a node it may not enter, or at a plane index outside the block,
and the C goes on from there.

dc_bsp_vector_descend(struct ck_state *state) -> r0: 0 a leaf (state's node
the leaf's index), 1 a node collision_bsp3d_enter_node refuses (nothing
changed: the C calls it, which warns and counts as it does), 2 a node
entered (nodes_left counted) whose plane the C must look up.

SH-4 notes: fmul/fadd/fsub/fdiv FRm,FRn is FRn op= FRm; fcmp/gt FRm,FRn is
T = FRn > FRm. The callee keeps r8-r14 and fr12-fr15; FPSCR is the game's
(PR 0, SZ 0).
*/

#if defined(HALO_DC_PROBE_N146_CK) || defined(HALO_DC_COLLISION_DESCENT) || defined(HALO_DC_PROBE_SW1)

/* struct ck_state (collision_bsp.c) */
#define S_NODES		0
#define S_PLANES	4
#define S_NODE_COUNT	8
#define S_PLANE_COUNT	12
#define S_NODES_LEFT	16
#define S_STACK_TOP	20
#define S_NODE		24
#define S_DEPTH		28
#define S_T0		32
#define S_POINT		40
/* (t1 at 36; the vector after the point, at 52) */

	.text
	.align	5
	.global	_dc_bsp_vector_descend
_dc_bsp_vector_descend:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	fmov	fr12,@-r15
	fmov	fr13,@-r15
	fmov	fr14,@-r15

	mov.l	@(S_NODES,r4),r1
	mov.l	@(S_PLANES,r4),r2
	mov.l	@(S_NODE_COUNT,r4),r3
	mov.l	@(S_PLANE_COUNT,r4),r5
	mov.l	@(S_NODES_LEFT,r4),r6
	mov.l	@(S_STACK_TOP,r4),r7
	mov.l	@(S_NODE,r4),r0
	mov.l	@(S_DEPTH,r4),r8
	mov	r4,r10
	add	#S_T0,r10
	fmov.s	@r10+,fr10		! t0
	fmov.s	@r10+,fr11		! t1
	fmov.s	@r10+,fr4		! the point
	fmov.s	@r10+,fr5
	fmov.s	@r10+,fr6
	fmov.s	@r10+,fr7		! the vector
	fmov.s	@r10+,fr8
	fmov.s	@r10,fr9
	fldi0	fr12

.L_node:
	cmp/pz	r0
	bf	.L_leaf			! a leaf (the index's top bit)
	cmp/ge	r3,r0
	bt	.L_refuse		! node_index >= the nodes' count
	mov	#127,r10
	cmp/gt	r10,r8
	bt	.L_refuse		! depth >= MAXIMUM_BSP3D_TRAVERSAL_DEPTH
	mov.l	@r6,r10
	add	#-1,r10
	cmp/pz	r10
	bf	.L_refuse		! no nodes left (the C counts it)
	mov.l	r10,@r6
	mov	r0,r9			! the node: nodes + 12 node_index
	shll2	r9
	mov	r9,r10
	add	r9,r9
	add	r10,r9
	add	r1,r9
	mov.l	@r9,r11			! its plane designator
	cmp/hs	r5,r11
	bt	.L_slow			! outside the planes' block
	mov	r11,r10
	shll2	r10
	shll2	r10
	add	r2,r10
	fmov.s	@r10+,fr0		! n.i
	fmov.s	@r10+,fr1		! n.j
	fmov.s	@r10+,fr2		! n.k
	fmov.s	@r10,fr3		! d
	/* distance = ((p.x n.i + p.y n.j) + p.z n.k) - d; dot = (v.i n.i + v.j n.j) + v.k n.k */
	fmov	fr4,fr13
	fmul	fr0,fr13		! p.x n.i
	fmov	fr5,fr14
	fmul	fr1,fr14		! p.y n.j
	fmul	fr7,fr0			! v.i n.i
	fmul	fr8,fr1			! v.j n.j
	fadd	fr14,fr13
	fmov	fr6,fr14
	fmul	fr2,fr14		! p.z n.k
	fmul	fr9,fr2			! v.k n.k
	fadd	fr1,fr0
	fadd	fr14,fr13
	fadd	fr2,fr0			! dot
	fsub	fr3,fr13		! distance
	/* distance0 = dot t0 + distance, distance1 = dot t1 + distance */
	fmov	fr0,fr1
	fmul	fr10,fr1
	fmov	fr0,fr2
	fmul	fr11,fr2
	add	#1,r8			! the children's depth
	fadd	fr13,fr1
	fadd	fr13,fr2
	/* reaches_back = distance0 < 0 || distance1 < 0 (r12); reaches_front = distance0 >= 0 || distance1 >= 0 (r10) */
	fcmp/gt	fr1,fr12
	movt	r12
	fcmp/gt	fr2,fr12
	movt	r10
	or	r10,r12
	fcmp/gt	fr12,fr1
	movt	r10
	fcmp/eq	fr12,fr1
	movt	r3
	or	r3,r10
	fcmp/gt	fr12,fr2
	movt	r3
	or	r3,r10
	fcmp/eq	fr12,fr2
	movt	r3
	or	r3,r10
	mov.l	@(S_NODE_COUNT,r4),r3
	tst	r12,r12
	bt	.L_one
	tst	r10,r10
	bf	.L_split
.L_one:
	shll2	r10			! node->children[reaches_front]
	add	r9,r10
	bra	.L_node
	mov.l	@(4,r10),r0

.L_split:
	/* front = dot > 0; t = -(distance / dot); the far child pushed with (t, t1); the near one walked with (t0, t) */
	fcmp/gt	fr12,fr0
	movt	r10
	fmov	fr13,fr3
	fdiv	fr0,fr3
	mov	r10,r12
	shll2	r12
	add	r9,r12
	mov.l	@(4,r12),r12		! node->children[front]
	mov.l	r12,@r7			! frame: node_index
	mov.l	r11,@(12,r7)		! plane_designator
	mov.l	r8,@(16,r7)		! depth
	fneg	fr3			! t
	mov	r7,r12
	add	#4,r12
	fmov.s	fr3,@r12		! t0 = t
	add	#4,r12
	fmov.s	fr11,@r12		! t1
	add	#20,r7
	mov	#1,r12
	xor	r12,r10			! !front
	shll2	r10
	add	r9,r10
	fmov	fr3,fr11		! t1 = t
	bra	.L_node
	mov.l	@(4,r10),r0		! node->children[!front]

.L_leaf:
	bra	.L_out
	mov	#0,r1
.L_refuse:
	bra	.L_out
	mov	#1,r1
.L_slow:
	mov	#2,r1			! (the node's own depth: the C makes the node)
.L_out:
	mov.l	r0,@(S_NODE,r4)
	mov.l	r8,@(S_DEPTH,r4)
	mov.l	r7,@(S_STACK_TOP,r4)
	mov	r4,r10
	add	#S_T0+8,r10
	fmov.s	fr11,@-r10		! t1
	fmov.s	fr10,@-r10		! t0
	mov	r1,r0
	fmov	@r15+,fr14
	fmov	@r15+,fr13
	fmov	@r15+,fr12
	mov.l	@r15+,r12
	mov.l	@r15+,r11
	mov.l	@r15+,r10
	mov.l	@r15+,r9
	rts
	mov.l	@r15+,r8

#endif
