/*
DC_FOG_KERNEL_PIPELINED_SH4.S

The planar fog's per-vertex colour two vertices at a time (phase N47,
build.py --fog-kernel-pipelined; dc_fog_kernel.h,
an internal note): N28's kernel
(dc_fog_kernel_sh4.S) to the bit, in two loops of two vertices each, A and B.
N28's loop holds one vertex in the sixteen float registers and issues one
instruction a cycle (192 cycles a vertex under the cache model); here each
loop has the registers to itself and the two vertices' work pairs.

Loop 1, a pair: each vertex's map coordinates (the three planes: k in fr0,
shared by A and B), its atmospheric sample t0 and its planar density d_p,
stored as a pair (t0, d_p): A's over colors[i, i + 1], B's over offsets[i,
i + 1]. Loop 2, a pair: those read back, each vertex's colour and offset
written over them. FPSCR.SZ is set through both: every constant is a 64-bit
pair (the block's order is the loops' order, dc_fog_kernel.h), the arrays
are 8-aligned.

Each float operation is N28's, with the same operands, so the same bits:
- the planes are N28's times 64 (u) and 32 (pu, pv), so each fmac's sum is
  N28's times that power of two and s and pu 32, pv 32 come out of the
  planes with no fmul;
- the atmospheric sample's two taps and (float)(i1 - 1) are one entry of a
  table of 65 made from the samples (dc_xbox_native.c), indexed by i1: its
  clamps of low and high are in the table;
- a product's operands may be in either order, x - 1 is x + -1 and 1 - x is
  -x + 1 (the same IEEE operations).

The planar column and row are clamped to 0..31 in line, N28's seven
instructions each: on Damnation's views every vertex is outside the planar
map (5.27M of 5.27M), so a branch out of line is taken every time. The
other clamps branch out of line, as N28's: s to [0, 64] (fcmp; 4% out);
d_a and v0 when t0's bits are above 1.0's (t0 in [+0, 1] puts both products
of it in [0, 1]); d_p above 1; the bytes above 255 (the three together).

An odd count: the last pair's B reads the vertex after the last (its
clamped values only index the tables) and its (t0, d_p) is A's again before
loop 2, so the densest is A's.

Each loop's order is a dependence-preserving reorder of its plain order by
annealing on the cache model's issue rules (the order's tools: the design
note). Under the model, all hits: loop 1 104 cycles a pair, loop 2 89-91.
*/

	.text

/* uint32_t dc_fog_kernel_pipelined_colors(struct dc_fog_kernel_pipelined const *kernel) */
	.align 5
	.global _dc_fog_kernel_pipelined_colors
_dc_fog_kernel_pipelined_colors:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15
	fmov.s	fr13,@-r15
	fmov.s	fr14,@-r15
	fmov.s	fr15,@-r15
	mov	r4,r2			! loop 1's block
	mov	r4,r0
	add	#108,r0
	add	#108,r0			! +216: the tables and arrays
	mov.l	@r0+,r8			! the atmospheric pairs
	mov.l	@r0+,r9			! planar
	mov.l	@r0+,r1			! the vertices
	mov.l	@r0+,r10		! their stride
	mov.l	@r0+,r3			! the count
	mov.l	@r0+,r5			! colors
	mov.l	@r0+,r6			! offsets
	add	#-6,r10			! (x, y, z read with post-increment)
	add	#1,r3
	shlr	r3			! the pairs
	mov	#31,r13
	fschg				! SZ=1: fmov moves 64-bit pairs
	.align 5
.L1:
	mov.w	@r1+,r4
	fmov	@r2+,dr2
	mov.w	@r1+,r7
	fmov	@r2+,dr4
	mov.w	@r1+,r11
	fmov	@r2+,dr6
	add	r10,r1
	lds	r4,fpul
	mov.w	@r1+,r4
	float	fpul,fr8
	fmov	@r2+,dr0
	lds	r4,fpul
	float	fpul,fr11
	mov.w	@r1+,r14
	fmac	fr0,fr8,fr2
	lds	r7,fpul
	float	fpul,fr9
	lds	r14,fpul
	fmac	fr0,fr11,fr4
	fmov	@r2+,dr0
	float	fpul,fr12
	fmac	fr0,fr8,fr3
	fmac	fr0,fr11,fr5
	fmov	@r2+,dr0
	fmac	fr0,fr11,fr7
	lds	r11,fpul
	fmac	fr0,fr8,fr6
	fmov	@r2+,dr0
	fmac	fr0,fr12,fr4
	mov.w	@r1+,r0
	fmac	fr0,fr9,fr2
	fmov	@r2+,dr0
	float	fpul,fr10
	lds	r0,fpul
	fmac	fr0,fr9,fr3
	fmac	fr0,fr12,fr5
	fmov	@r2+,dr0
	float	fpul,fr13
	fmac	fr0,fr9,fr6
	fmac	fr0,fr12,fr7
	fmov	@r2+,dr0
	fmac	fr0,fr10,fr2
	fmac	fr0,fr13,fr4
	fmov	@r2+,dr0
	fmac	fr0,fr13,fr5
	fmac	fr0,fr10,fr3
	fmov	@r2+,dr0
	add	r10,r1
	fmac	fr0,fr10,fr6
	fmov	@r2+,dr14
	fmov	@r2+,dr8
	fcmp/gt	fr14,fr2
	bt	.L1sA_high
.L1sA_high_back:
	ftrc	fr3,fpul
	fcmp/gt	fr2,fr15
	fmac	fr0,fr13,fr7
	fmov	@r2+,dr10
	bt	.L1sA_low
.L1sA_low_back:
	fcmp/gt	fr14,fr4
	sts	fpul,r4
	ftrc	fr6,fpul
	fadd	fr2,fr8
	bt	.L1sB_high
.L1sB_high_back:
	fcmp/gt	fr4,fr15
	fadd	fr2,fr10
	sts	fpul,r7
	bt	.L1sB_low
.L1sB_low_back:
	ftrc	fr8,fpul
	fadd	fr4,fr9
	fmov	@r2+,dr12
	cmp/pz	r4
	fmov	@r2+,dr0
	sts	fpul,r12
	ftrc	fr9,fpul
	fmov	@r2+,dr14
	fsub	fr2,fr0
	fadd	fr4,fr12
	shll2	r12
	sts	fpul,r0
	shll2	r12
	fsub	fr4,fr15
	ftrc	fr5,fpul
	add	r8,r12
	shll2	r0
	fmov	@r12+,dr2
	shll2	r0
	sts	fpul,r11
	add	r8,r0
	ftrc	fr7,fpul
	fmov	@r0+,dr6
	fmov	@r0,dr4
	subc	r0,r0
	and	r0,r4
	cmp/gt	r13,r4
	fmov	@r12,dr8
	subc	r0,r0
	cmp/pz	r7
	or	r0,r4
	subc	r0,r0
	sts	fpul,r14
	and	r0,r7
	and	r13,r4
	cmp/gt	r13,r7
	fsub	fr8,fr10
	subc	r0,r0
	cmp/pz	r11
	or	r0,r7
	subc	r0,r0
	and	r0,r11
	fmul	fr3,fr10
	cmp/gt	r13,r11
	and	r13,r7
	subc	r0,r0
	fsub	fr4,fr12
	cmp/pz	r14
	shll8	r7
	or	r0,r11
	subc	r0,r0
	and	r0,r14
	shll2	r4
	fadd	fr8,fr0
	cmp/gt	r13,r14
	and	r13,r11
	subc	r0,r0
	shll	r4
	or	r0,r14
	shll2	r11
	fmac	fr0,fr2,fr10
	fmul	fr7,fr12
	shll	r11
	fmov	dr6,dr0
	and	r13,r14
	fadd	fr4,fr15
	add	r4,r7
	add	r9,r7
	shll8	r14
	fmov	@r7,dr6
	add	r11,r14
	fmac	fr0,fr15,fr12
	add	r9,r14
	fmov	@r14,dr2
	fmul	fr7,fr11
	fmov	@r2+,dr0
	fmul	fr3,fr13
	add	#-128,r2
	fmac	fr0,fr6,fr11
	add	#-24,r2
	fmac	fr0,fr2,fr13
	fmov	dr10,@r5
	add	#8,r5
	dt	r3
	fmov	dr12,@r6
	bt	.L1done
	bra	.L1
	add	#8,r6
.L1sA_high:
	fldi0	fr2
	bra	.L1sA_high_back
	fadd	fr14,fr2
.L1sA_low:
	bra	.L1sA_low_back
	fldi0	fr2
.L1sB_high:
	fldi0	fr4
	bra	.L1sB_high_back
	fadd	fr14,fr4
.L1sB_low:
	bra	.L1sB_low_back
	fldi0	fr4
.L1done:
	/* an odd count: the last pair's B is its A */
	mov	r2,r0
	add	#116,r0
	add	#116,r0			! +232: the count
	mov.l	@r0,r0
	tst	#1,r0
	bt	.Leven
	add	#-8,r5		! (r6's last add is the loop's delay slot, not run at the exit)
	fmov	@r5,dr2
	fmov	dr2,@r6
.Leven:
	mov	r0,r3
	add	#1,r3
	shlr	r3			! the pairs again
	mov	r2,r0
	add	#116,r0
	add	#120,r0			! +236: colors
	mov.l	@r0+,r5
	mov.l	@r0,r6
	add	#76,r2
	add	#76,r2			! +152: loop 2's block, A's pointer
	mov	r2,r12			! and B's
	mov	#0,r7			! the densest alpha
	mov.l	.Lone_bits,r13
	mov	#-1,r14
	extu.b	r14,r14			! 255
	fldi1	fr1			! 1, all loop 2 (the odd half of each pair loaded to dr0)
	bra	.L2
	nop
.L2pA:
	fcmp/gt	fr1,fr3
	bf	.L2pA_back
	bra	.L2pA_back
	fldi1	fr3
.L2tA:
	bra	.L2tA_far
	nop
	.align 5
.L2:
	mov.l	@(4,r5),r9
	fmov	@r2+,dr6
	fmov	@r5,dr2
	mov.l	@r5,r8
	cmp/hi	r13,r9
	fmov	@r2+,dr10
	bt	.L2pA
.L2pA_back:
	fmul	fr2,fr6
	fldi1	fr0
	fmov	@r2+,dr12
	fmul	fr2,fr7
	fneg	fr0
	cmp/hi	r13,r8
	mov.l	@(4,r6),r11
	fmul	fr3,fr13
	fadd	fr3,fr0
	fmov	@r6,dr4
	fmul	fr3,fr11
	bt	.L2tA
.L2tA_back:
	fmul	fr6,fr10
	fldi1	fr2
	fmov	@r2+,dr14
	fmul	fr6,fr12
	fmov	@r12+,dr8
	fsub	fr6,fr2
	fneg	fr7
	fmul	fr6,fr14
	fadd	fr1,fr7
	fldi1	fr6
	fmac	fr0,fr2,fr6
	fmov	@r2+,dr0
	mov.l	@r6,r10
	fmul	fr4,fr8
	cmp/hi	r13,r11
	fmul	fr3,fr0
	fmul	fr3,fr15
	fmul	fr7,fr11
	bt	.L2pB
.L2pB_back:
	fmul	fr4,fr9
	fneg	fr0
	fadd	fr1,fr0
	cmp/hi	r13,r10
	fmul	fr7,fr15
	fmul	fr7,fr13
	bt	.L2tB
.L2tB_back:
	fmac	fr0,fr10,fr11
	fmac	fr0,fr14,fr15
	fneg	fr9
	fmac	fr0,fr12,fr13
	fmov	@r2+,dr0
	fldi1	fr4
	fmov	@r2+,dr2
	fadd	fr1,fr9
	fsub	fr8,fr4
	fmac	fr0,fr6,fr2
	fmov	@r2+,dr6
	fmac	fr0,fr11,fr3
	fmac	fr0,fr15,fr7
	fmov	@r12+,dr10
	fmac	fr0,fr13,fr6
	fldi1	fr0
	ftrc	fr2,fpul
	fmov	@r12+,dr12
	fmul	fr8,fr10
	fmul	fr8,fr12
	fmov	@r12+,dr14
	sts	fpul,r8
	ftrc	fr3,fpul
	fmul	fr8,fr14
	fneg	fr0
	fadd	fr5,fr0
	fmul	fr5,fr13
	fldi1	fr8
	sts	fpul,r1
	ftrc	fr6,fpul
	fmac	fr0,fr4,fr8
	fmov	@r12+,dr0
	fmul	fr5,fr11
	fmul	fr5,fr0
	sts	fpul,r4
	mov	r1,r0
	ftrc	fr7,fpul
	fmul	fr9,fr13
	fneg	fr0
	fmul	fr5,fr15
	fadd	fr1,fr0
	sts	fpul,r9
	or	r4,r0
	fmul	fr9,fr11
	fmul	fr9,fr15
	fmac	fr0,fr12,fr13
	or	r9,r0
	cmp/hi	r14,r0
	fmac	fr0,fr10,fr11
	fmac	fr0,fr14,fr15
	fmov	@r12+,dr0
	bt	.L2bA
.L2bA_back:
	fmov	@r12+,dr2
	shll16	r1
	fmov	@r12+,dr6
	fmac	fr0,fr8,fr2
	shll8	r4
	fmac	fr0,fr11,fr3
	fmac	fr0,fr15,fr7
	ftrc	fr2,fpul
	or	r4,r1
	or	r9,r1
	mov	r8,r0
	cmp/hi	r7,r0
	fmac	fr0,fr13,fr6
	sts	fpul,r10
	ftrc	fr3,fpul
	add	#-64,r12
	add	#-64,r2
	bt	.L2mA
.L2mA_back:
	sts	fpul,r11
	ftrc	fr6,fpul
	mov.l	r1,@(0,r6)
	mov.l	r1,@(0,r5)
	sts	fpul,r1
	ftrc	fr7,fpul
	sts	fpul,r4
	mov.b	r0,@(3,r5)
	mov	r11,r0
	or	r1,r0
	or	r4,r0
	cmp/hi	r14,r0
	bt	.L2bB
.L2bB_back:
	mov	r10,r0
	cmp/hi	r7,r0
	shll8	r1
	shll16	r11
	or	r1,r11
	or	r4,r11
	mov.l	r11,@(4,r6)
	mov.l	r11,@(4,r5)
	bt	.L2mB
.L2mB_back:
	mov.b	r0,@(7,r5)
	add	#8,r5
	dt	r3
	bt	.L2done
	bra	.L2
	add	#8,r6
.L2pB:
	fcmp/gt	fr1,fr5
	bf	.L2pB_back
	bra	.L2pB_back
	fldi1	fr5
.L2tB:
	bra	.L2tB_far
	nop
.L2bA:
	bra	.L2bA_far
	nop
.L2bB:
	bra	.L2bB_far
	nop
.L2mA:
	bra	.L2mA_back
	mov	r0,r7
.L2mB:
	bra	.L2mB_back
	mov	r0,r7
.L2done:
	fschg				! SZ=0
	mov	r7,r0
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
.Lone_bits:
	.long	0x3f800000		! 1.0's bits

/* (d_a and v0 to [0, 1], N28's order: fr2 or fr4, t0's, is free) */
.L2tA_far:
	fcmp/gt	fr1,fr6
	bf	1f
	fldi1	fr6
1:	fldi0	fr2
	fcmp/gt	fr6,fr2
	bf	2f
	fldi0	fr6
2:	fcmp/gt	fr1,fr7
	bf	3f
	fldi1	fr7
3:	fcmp/gt	fr7,fr2
	bf	4f
	fldi0	fr7
4:	bra	.L2tA_back
	nop
.L2tB_far:
	fcmp/gt	fr1,fr8
	bf	1f
	fldi1	fr8
1:	fldi0	fr4
	fcmp/gt	fr8,fr4
	bf	2f
	fldi0	fr8
2:	fcmp/gt	fr1,fr9
	bf	3f
	fldi1	fr9
3:	fcmp/gt	fr9,fr4
	bf	4f
	fldi0	fr9
4:	bra	.L2tB_back
	nop
/* (the bytes to 255) */
.L2bA_far:
	cmp/gt	r14,r1
	bf	1f
	mov	r14,r1
1:	cmp/gt	r14,r4
	bf	2f
	mov	r14,r4
2:	cmp/gt	r14,r9
	bf	3f
	mov	r14,r9
3:	bra	.L2bA_back
	nop
.L2bB_far:
	cmp/gt	r14,r11
	bf	1f
	mov	r14,r11
1:	cmp/gt	r14,r1
	bf	2f
	mov	r14,r1
2:	cmp/gt	r14,r4
	bf	3f
	mov	r14,r4
3:	bra	.L2bB_back
	nop
