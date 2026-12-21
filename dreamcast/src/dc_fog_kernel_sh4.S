/*
DC_FOG_KERNEL_SH4.S

The planar fog's per-vertex colour (phase N28, build.py --fog-kernel;
dc_fog_kernel.h): meshlet_planar_fog's loop and fog_pass_color_at
(dc_xbox_native.c) as one loop, the same bits. Each float operation is
the one GCC makes of the C (-O3 -ffast-math -ffp-contract=fast, read
from its code), with the same operands, so each result is the same:

- each map coordinate: k3 + x k0, + y k1, + z k2 (three fmac);
- s = u 64 for the C's PIN(u, 0, 1) 64 (a power of two: exact), clamped
  to [0, 64]; then s + 0.5 (the C's fmac(u, 64, 0.5)), its truncation i1,
  low = i1 - 1, x = s - 0.5, the fraction x - low, its complement
  (1.5 - s) + low, and t0 = atmospheric[low] (1 - fraction) + fraction
  atmospheric[high] as one fmac;
- the planar map's column and row truncated from pu 32 and pv 32 and
  clamped as integers (the C's float clamp to [0, 1] then times 32 then
  its clamp to 31: the same integers);
- d_a = PIN(d_a t0), d_p = PIN(d_p_a t1a + d_p_b t1b), v0 = PIN(v0 t0);
  keep = 1 - e_keep d_p, alpha = (1 - d_a)(d_p - 1) + 1 (GCC's form), each
  channel keep a + p (1 - v0) with a = colour d_a, p = colour d_p, and
  each byte (long)(value 255 + 0.5).

The clamps left out cannot change a value: products of two numbers in
[0, 1] (the colours, e_keep and the clamped densities: the constants are
bytes / 255) are in [0, 1]; d_p is not negative (the tables are bilinear
blends of bytes / 255, dc_xbox_pvr_stage_fetch); alpha is in [0, 1], so
its byte is too; a channel is not negative, so its byte only needs the
clamp to 255. d_a and v0 keep both (t0 can be a hair under 0: the
fraction is s - 0.5 - low while low is from the rounded s + 0.5). The C's
early return when d_a and d_p are both 0 is left out: the arithmetic
gives 0 there too. The clamps kept branch out of line (taken only when a
value is out of range).

Groups (dc_vertex_floor_sh4.S has the pairing rules). A vertex: LS 64
(3 mov.w, 4 lds, 7 sts, 31 fmov.s loads, 4 table loads, fldi, register
fmovs, 2 stores), FE 60 (3 float, 9 fmac, 3 fmul, 7 ftrc, 6 fcmp, the
densities, channels and bytes), EX and MT about 50, which pair: LS-bound,
about 64 cycles and the latencies. GCC's: about 300 instructions. */

	.text

/* uint32_t dc_fog_kernel_colors(struct dc_fog_kernel const *kernel) */
	.align 5
	.global _dc_fog_kernel_colors
_dc_fog_kernel_colors:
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
	mov	r4,r2			! the block, read from its start each vertex
	mov	r4,r0
	add	#120,r0
	mov.l	@r0+,r8			! atmospheric
	mov.l	@r0+,r9			! planar
	mov.l	@r0+,r1			! the vertices
	mov.l	@r0+,r10		! their stride
	mov.l	@r0+,r3			! the count
	mov.l	@r0+,r5			! colors
	mov.l	@r0+,r6			! offsets
	mov	#0,r7			! the densest alpha
	mov	#-1,r12
	extu.b	r12,r12			! 255
	mov	#31,r13
	fldi0	fr11			! 0, all the loop
	bra	.Lvertex
	nop
/* (the clamps of s, out of line and within a branch's reach) */
.Ls_high:
	bra	.Ls_high_back
	fmov	fr9,fr4
.Ls_low:
	bra	.Ls_low_back
	fmov	fr11,fr4
	.align 5
.Lvertex:
	mov.w	@r1,r0			! LS qx
	fmov.s	@r2+,fr4		! LS u's k3
	lds	r0,fpul			! LS
	mov.w	@(2,r1),r0		! LS qy
	float	fpul,fr0		! FE x
	fmov.s	@r2+,fr5		! LS pu's k3
	lds	r0,fpul			! LS
	mov.w	@(4,r1),r0		! LS qz
	float	fpul,fr7		! FE y
	lds	r0,fpul			! LS
	fmov.s	@r2+,fr6		! LS pv's k3
	float	fpul,fr8		! FE z
	fmov.s	@r2+,fr1		! LS k0s
	fmov.s	@r2+,fr2
	fmac	fr0,fr1,fr4		! FE u = k3 + x k0
	fmov.s	@r2+,fr3
	fmac	fr0,fr2,fr5
	fmov.s	@r2+,fr1		! LS k1s
	fmac	fr0,fr3,fr6
	fmov.s	@r2+,fr2
	fmov	fr7,fr0
	fmov.s	@r2+,fr3
	fmac	fr0,fr1,fr4		! FE + y k1
	fmov.s	@r2+,fr1		! LS k2s
	fmac	fr0,fr2,fr5
	fmov.s	@r2+,fr2
	fmac	fr0,fr3,fr6
	fmov.s	@r2+,fr3
	fmov	fr8,fr0
	fmac	fr0,fr1,fr4		! FE u + z k2
	fmov.s	@r2+,fr9		! LS 64
	fmac	fr0,fr2,fr5		! FE pu
	fmov.s	@r2+,fr10		! LS 32
	fmac	fr0,fr3,fr6		! FE pv
	add	r10,r1			! EX the next vertex
	fmov.s	@r2+,fr12		! LS 1.5
	fmov.s	@r2+,fr13		! LS 0.5
	fmul	fr9,fr4			! FE s = u 64
	fmov.s	@r2+,fr14		! LS -0.5
	fmul	fr10,fr5		! FE pu 32
	fmul	fr10,fr6		! FE pv 32
	fcmp/gt	fr9,fr4			! FE s > 64
	bt	.Ls_high
.Ls_high_back:
	fcmp/gt	fr4,fr11		! FE 0 > s
	bt	.Ls_low
.Ls_low_back:
	ftrc	fr5,fpul		! FE the column
	fadd	fr4,fr13		! FE s + 0.5
	fsub	fr4,fr12		! FE 1.5 - s
	sts	fpul,r14		! LS
	ftrc	fr6,fpul		! FE the row
	fadd	fr4,fr14		! FE x = s - 0.5
	cmp/pz	r14			! MT the column, clamped to 0..31
	subc	r11,r11			! EX
	and	r11,r14			! EX
	sts	fpul,r4			! LS
	ftrc	fr13,fpul		! FE i1 = (long)(s + 0.5)
	cmp/gt	r13,r14			! MT
	subc	r11,r11			! EX
	or	r11,r14			! EX
	and	r13,r14			! EX
	cmp/pz	r4			! MT the row, clamped to 0..31
	subc	r11,r11			! EX
	and	r11,r4			! EX
	cmp/gt	r13,r4			! MT
	subc	r11,r11			! EX
	or	r11,r4			! EX
	and	r13,r4			! EX
	shll8	r4			! EX the row's 32 entries of 8 bytes
	shll2	r14			! EX
	shll	r14			! EX
	add	r14,r4			! EX the entry's offset
	sts	fpul,r14		! LS i1
	mov	r4,r0			! MT
	fmov.s	@(r0,r9),fr15		! LS t1a
	add	#4,r0			! EX
	fmov.s	@(r0,r9),fr1		! LS t1b
	mov	r14,r4			! MT
	add	#-1,r4			! EX low
	lds	r4,fpul			! LS
	cmp/pz	r4			! MT
	subc	r11,r11			! EX
	float	fpul,fr2		! FE (float)low
	and	r11,r4			! EX low, at least 0
	mov	r14,r0			! MT
	cmp/eq	#64,r0			! MT
	movt	r11			! EX
	sub	r11,r0			! EX high = i1, at most 63
	shll2	r0			! EX
	fmov.s	@(r0,r8),fr3		! LS atmospheric[high]
	mov	r4,r0			! MT
	shll2	r0			! EX
	fmov.s	@(r0,r8),fr0		! LS atmospheric[low]
	fsub	fr2,fr14		! FE the fraction, x - low
	fadd	fr2,fr12		! FE its complement, (1.5 - s) + low
	fmov.s	@r2+,fr4		! LS d_a
	fmul	fr3,fr14		! FE fraction atmospheric[high]
	fmov.s	@r2+,fr5		! LS d_p_a
	fmov.s	@r2+,fr2		! LS d_p_b
	fmac	fr0,fr12,fr14		! FE t0 = atmospheric[low] (1 - fraction) + that
	fmul	fr1,fr2			! FE d_p_b t1b
	fmov	fr5,fr0			! LS
	fmov.s	@r2+,fr1		! LS v0
	fmac	fr0,fr15,fr2		! FE d_p = d_p_a t1a + d_p_b t1b
	fmul	fr14,fr4		! FE d_a t0
	fmul	fr14,fr1		! FE v0 t0
	fldi1	fr9			! LS 1
	fcmp/gt	fr9,fr2			! FE d_p > 1
	bt	.Ldp_high
.Ldp_high_back:
	fcmp/gt	fr9,fr4			! FE d_a > 1
	bt	.Lda_high
.Lda_high_back:
	fcmp/gt	fr4,fr11		! FE 0 > d_a
	bt	.Lda_low
.Lda_low_back:
	fcmp/gt	fr9,fr1			! FE v0 > 1
	bt	.Lv0_high
.Lv0_high_back:
	fcmp/gt	fr1,fr11		! FE 0 > v0
	bt	.Lv0_low
.Lv0_low_back:
	fmov.s	@r2+,fr10		! LS e_keep
	fmov	fr9,fr0			! LS
	fmul	fr2,fr10		! FE e_keep d_p
	fsub	fr4,fr0			! FE 1 - d_a
	fmov	fr2,fr5			! LS
	fsub	fr9,fr5			! FE d_p - 1
	fmov	fr9,fr6			! LS
	fmac	fr0,fr5,fr6		! FE alpha = (1 - d_a)(d_p - 1) + 1
	fmov	fr9,fr5			! LS
	fsub	fr10,fr5		! FE keep = 1 - e_keep d_p
	fmov	fr9,fr7			! LS
	fsub	fr1,fr7			! FE 1 - v0
	fmov.s	@r2+,fr8		! LS the atmospheric colour
	fmov.s	@r2+,fr10
	fmul	fr4,fr8			! FE its red d_a
	fmov.s	@r2+,fr12
	fmul	fr4,fr10		! FE green
	fmov.s	@r2+,fr1		! LS the planar colour
	fmul	fr4,fr12		! FE blue
	fmov.s	@r2+,fr3
	fmul	fr2,fr1			! FE its red d_p
	fmov.s	@r2+,fr13
	fmul	fr2,fr3			! FE green
	fmov	fr5,fr0			! LS keep
	fmul	fr2,fr13		! FE blue
	fmul	fr7,fr1			! FE times 1 - v0
	fmul	fr7,fr3
	fmul	fr7,fr13
	fmac	fr0,fr8,fr1		! FE red = keep a + that
	fmac	fr0,fr10,fr3		! FE green
	fmac	fr0,fr12,fr13		! FE blue
	fmov.s	@r2+,fr0		! LS 255
	fmov.s	@r2,fr2			! LS 0.5, four times
	fmov.s	@r2,fr4
	fmov.s	@r2,fr5
	fmov.s	@r2,fr7
	fmac	fr0,fr6,fr2		! FE alpha 255 + 0.5
	fmac	fr0,fr1,fr4		! FE red
	fmac	fr0,fr3,fr5		! FE green
	fmac	fr0,fr13,fr7		! FE blue
	ftrc	fr2,fpul		! FE
	add	#-116,r2		! EX the block's start again
	sts	fpul,r4			! LS the alpha byte (0..255: alpha is in [0, 1])
	ftrc	fr4,fpul		! FE
	cmp/hi	r7,r4			! MT the densest
	bf	1f
	mov	r4,r7
1:	sts	fpul,r14		! LS the red byte, at most 255
	ftrc	fr5,fpul		! FE
	cmp/gt	r12,r14			! MT
	subc	r11,r11			! EX
	or	r11,r14			! EX
	extu.b	r14,r14			! EX
	sts	fpul,r0			! LS green
	ftrc	fr7,fpul		! FE
	shll16	r14			! EX
	cmp/gt	r12,r0			! MT
	subc	r11,r11			! EX
	or	r11,r0			! EX
	extu.b	r0,r0			! EX
	shll8	r0			! EX
	or	r0,r14			! EX
	sts	fpul,r0			! LS blue
	cmp/gt	r12,r0			! MT
	subc	r11,r11			! EX
	or	r11,r0			! EX
	extu.b	r0,r0			! EX
	or	r0,r14			! EX the colour alone
	mov.l	r14,@r6			! LS offsets
	shll16	r4			! EX
	shll8	r4			! EX
	or	r4,r14			! EX
	mov.l	r14,@r5			! LS colors
	add	#4,r6			! EX
	dt	r3			! EX
	bt	.Ldone			! (the loop is past a bf's reach)
	bra	.Lvertex
	add	#4,r5			! EX
.Ldone:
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

/* (the densities' clamps, out of line) */
.Ldp_high:
	bra	.Ldp_high_back
	fmov	fr9,fr2
.Lda_high:
	bra	.Lda_high_back
	fmov	fr9,fr4
.Lda_low:
	bra	.Lda_low_back
	fmov	fr11,fr4
.Lv0_high:
	bra	.Lv0_high_back
	fmov	fr9,fr1
.Lv0_low:
	bra	.Lv0_low_back
	fmov	fr11,fr1
