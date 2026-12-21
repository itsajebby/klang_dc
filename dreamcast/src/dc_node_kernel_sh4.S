/*
DC_NODE_KERNEL_SH4.S

The tick's node kernels (phase N23 T1, dc_node_kernel.h; build.py
--tick-kernels): an object's node matrices and the overlays' blends, each
the game's C (matrix_math.c, real_math.c, model_animations.c) with every
sum in the C's own order. The game is built -ffp-contract=off, so its sums
are fmul then fadd: fmac rounds once where the C rounds twice, and ftrv's
sums are not the C's either, so neither is used. Every result is the C's
to the bit (the self-check, --tick-kernels-check, compares them).

What the kernels save is the C's calls and copies around the arithmetic:
matrix4x3_from_orientation's matrix stored and read back for
matrix4x3_multiply, its product built in a temporary and copied, the
decompress, interpolate, normalize and multiply calls a node of each
overlay, each through memory.

SH-4 notes: fmul/fadd/fsub FRm,FRn is FRn op= FRm; fcmp/gt FRm,FRn is
T = FRn > FRm; fmov.s has no displacement, so records walk by @Rm+. The
callee keeps r8-r14 and fr12-fr15; FPSCR is the game's (PR 0, SZ 0).
*/

	.text

/* ---------- interpolate and normalize

INTERP_NORM: quaternions_interpolate_and_normalize(q0 fr0-fr3, q1 fr4-fr7,
t fr12) with v = 1 - t in fr13, the result in fr0-fr3 (quaternions_interpolate
then quaternion_normalize): the dot's sign turns t, each component q0 v +
q1 t, then 1/sqrt of the sum of squares (fsqrt, fdiv: square_root's
fsqrt) times each, or (0, 0, 0, 1) when the sum is not above 0. Uses fr8,
fr9, fr15. */
	.macro	INTERP_NORM label
	fmov	fr0,fr8
	fmul	fr4,fr8			! q0.i q1.i
	fmov	fr1,fr9
	fmul	fr5,fr9			! q0.j q1.j
	fmov	fr2,fr15
	fmul	fr6,fr15		! q0.k q1.k
	fadd	fr9,fr8
	fmov	fr3,fr9
	fmul	fr7,fr9			! q0.w q1.w
	fadd	fr15,fr8
	fmov	fr12,fr15		! t
	fadd	fr9,fr8			! the dot
	fldi0	fr9
	fcmp/gt	fr8,fr9			! 0 > dot
	bf	\label\()_signed
	fneg	fr15			! t = -t
\label\()_signed:
	fmul	fr13,fr0		! q0 v
	fmul	fr13,fr1
	fmul	fr13,fr2
	fmul	fr13,fr3
	fmul	fr15,fr4		! q1 t
	fmul	fr15,fr5
	fmul	fr15,fr6
	fmul	fr15,fr7
	fadd	fr4,fr0
	fadd	fr5,fr1
	fadd	fr6,fr2
	fadd	fr7,fr3
	fmov	fr0,fr8
	fmul	fr0,fr8			! i i
	fmov	fr1,fr15
	fmul	fr1,fr15		! j j
	fmov	fr2,fr9
	fmul	fr2,fr9			! k k
	fadd	fr15,fr8
	fmov	fr3,fr15
	fmul	fr3,fr15		! w w
	fadd	fr9,fr8
	fadd	fr15,fr8		! the magnitude squared
	fldi0	fr9
	fcmp/gt	fr9,fr8			! > 0
	bf	\label\()_zero
	fsqrt	fr8
	fldi1	fr9
	fdiv	fr8,fr9			! 1 / sqrt
	fmul	fr9,fr0
	fmul	fr9,fr1
	fmul	fr9,fr2
	bra	\label\()_done
	 fmul	fr9,fr3
\label\()_zero:
	fldi0	fr0
	fldi0	fr1
	fldi0	fr2
	fldi1	fr3
\label\()_done:
	.endm

/* QUAT_MULTIPLY: quaternions_multiply(q0 fr0-fr3, q1 fr4-fr7) into fr8-fr11,
each sum the C's: i = ((q0.j q1.k + q0.i q1.w) + q0.w q1.i) - q0.k q1.j,
j = ((q0.w q1.j + q0.j q1.w) + q0.k q1.i) - q0.i q1.k, k = ((q0.k q1.w +
q0.i q1.j) + q0.w q1.k) - q0.j q1.i, w = ((q0.w q1.w - q0.i q1.i) - q0.j
q1.j) - q0.k q1.k. Uses fr15. */
	.macro	QUAT_MULTIPLY
	fmov	fr1,fr8
	fmul	fr6,fr8			! i: q0.j q1.k
	fmov	fr3,fr9
	fmul	fr5,fr9			! j: q0.w q1.j
	fmov	fr2,fr10
	fmul	fr7,fr10		! k: q0.k q1.w
	fmov	fr3,fr11
	fmul	fr7,fr11		! w: q0.w q1.w
	fmov	fr0,fr15
	fmul	fr7,fr15
	fadd	fr15,fr8		! + q0.i q1.w
	fmov	fr1,fr15
	fmul	fr7,fr15
	fadd	fr15,fr9		! + q0.j q1.w
	fmov	fr0,fr15
	fmul	fr5,fr15
	fadd	fr15,fr10		! + q0.i q1.j
	fmov	fr0,fr15
	fmul	fr4,fr15
	fsub	fr15,fr11		! - q0.i q1.i
	fmov	fr3,fr15
	fmul	fr4,fr15
	fadd	fr15,fr8		! + q0.w q1.i
	fmov	fr2,fr15
	fmul	fr4,fr15
	fadd	fr15,fr9		! + q0.k q1.i
	fmov	fr3,fr15
	fmul	fr6,fr15
	fadd	fr15,fr10		! + q0.w q1.k
	fmov	fr1,fr15
	fmul	fr5,fr15
	fsub	fr15,fr11		! - q0.j q1.j
	fmov	fr2,fr15
	fmul	fr5,fr15
	fsub	fr15,fr8		! - q0.k q1.j
	fmov	fr0,fr15
	fmul	fr6,fr15
	fsub	fr15,fr9		! - q0.i q1.k
	fmov	fr1,fr15
	fmul	fr4,fr15
	fsub	fr15,fr10		! - q0.j q1.i
	fmov	fr2,fr15
	fmul	fr6,fr15
	fsub	fr15,fr11		! - q0.k q1.k
	.endm

/* DECOMPRESS: quaternion_decompress_8byte from @Rd (advanced 8) into
four registers: each short to float (exact) times fr14, the C's 1/32767 */
	.macro	DECOMPRESS rd, f0, f1, f2, f3
	mov.w	@\rd+,r0
	lds	r0,fpul
	mov.w	@\rd+,r0
	float	fpul,\f0
	lds	r0,fpul
	mov.w	@\rd+,r0
	float	fpul,\f1
	lds	r0,fpul
	mov.w	@\rd+,r0
	float	fpul,\f2
	lds	r0,fpul
	fmul	fr14,\f0
	float	fpul,\f3
	fmul	fr14,\f1
	fmul	fr14,\f2
	fmul	fr14,\f3
	.endm

/* ---------- dc_node_child(parent, orientation, result)

result = parent x the orientation's matrix: object_compute_node_matrices'
matrix4x3_from_orientation (matrix4x3_rotation_from_quaternion) then
matrix4x3_multiply(parent, it, result). result is not parent (the caller's
test). The rotation: s = 2 / (((i i + j j) + k k) + w w), 0 for 0; x = s i,
y = s j, z = s k; its rows (1 - (yy + zz), xy - wz, xz + wy), (xy + wz, 1 -
(xx + zz), yz - wx), (xz - wy, yz + wx, 1 - (xx + yy)), kept on the stack.
The product's element (row, column) is (b0 a[column] + b1 a[3 + column]) +
b2 a[6 + column] of b's row; the translation's row times a's scale plus
a[9 + column]; its scale a's times the orientation's. */
	.align 5
	.global _dc_node_child
_dc_node_child:
	fmov.s	fr12,@-r15
	fmov.s	fr13,@-r15
	fmov.s	fr14,@-r15
	fmov.s	fr15,@-r15
	add	#-36,r15
	fmov.s	@r5+,fr0		! i
	fmov.s	@r5+,fr1		! j
	fmov.s	@r5+,fr2		! k
	fmov.s	@r5+,fr3		! w (r5: the translation)
	fmov	fr0,fr4
	fmul	fr0,fr4			! i i
	fmov	fr1,fr5
	fmul	fr1,fr5			! j j
	fmov	fr2,fr6
	fmul	fr2,fr6			! k k
	fmov	fr3,fr7
	fmul	fr3,fr7			! w w
	fadd	fr5,fr4
	fldi0	fr8
	fadd	fr6,fr4
	fldi1	fr9
	fadd	fr7,fr4			! the sum
	fadd	fr9,fr9			! 2
	fcmp/eq	fr8,fr4
	bt	1f			! s = 0
	fdiv	fr4,fr9
	fmov	fr9,fr8			! s = 2 / the sum
1:
	fmov	fr0,fr5
	fmul	fr8,fr5			! x
	fmov	fr1,fr6
	fmul	fr8,fr6			! y
	fmov	fr2,fr7
	fmul	fr8,fr7			! z
	fmov	fr3,fr9
	fmul	fr5,fr9			! wx
	fmov	fr3,fr10
	fmul	fr6,fr10		! wy
	fmov	fr3,fr11
	fmul	fr7,fr11		! wz
	fmov	fr0,fr12
	fmul	fr5,fr12		! xx
	fmov	fr0,fr13
	fmul	fr6,fr13		! xy
	fmov	fr0,fr14
	fmul	fr7,fr14		! xz
	fmov	fr1,fr15
	fmul	fr6,fr15		! yy
	fmov	fr1,fr5
	fmul	fr7,fr5			! yz
	fmul	fr2,fr7			! zz
	fldi1	fr8
	mov	r15,r1
	add	#36,r1
	fmov	fr15,fr4
	fadd	fr7,fr4			! yy + zz
	fmov	fr13,fr1
	fsub	fr11,fr1		! r01 = xy - wz
	fmov	fr14,fr2
	fadd	fr10,fr2		! r02 = xz + wy
	fmov	fr8,fr0
	fsub	fr4,fr0			! r00 = 1 - (yy + zz)
	fadd	fr11,fr13		! r10 = xy + wz
	fmov	fr12,fr3
	fadd	fr7,fr3			! xx + zz
	fmov	fr5,fr6
	fsub	fr9,fr6			! r12 = yz - wx
	fsub	fr10,fr14		! r20 = xz - wy
	fadd	fr9,fr5			! r21 = yz + wx
	fadd	fr15,fr12		! xx + yy
	fmov	fr8,fr4
	fsub	fr3,fr4			! r11 = 1 - (xx + zz)
	fsub	fr12,fr8		! r22 = 1 - (xx + yy)
	fmov.s	fr8,@-r1		! the rows, from the end
	fmov.s	fr5,@-r1
	fmov.s	fr14,@-r1
	fmov.s	fr6,@-r1
	fmov.s	fr4,@-r1
	fmov.s	fr13,@-r1
	fmov.s	fr2,@-r1
	fmov.s	fr1,@-r1
	fmov.s	fr0,@-r1		! (r1 = r15)
	mov	r4,r2
	fmov.s	@r2+,fr0		! the parent's scale, for later
	fmov.s	fr0,@-r15		! (pushed: r1 still points at the rows)
	fmov.s	@r2+,fr0		! a[0..8]
	fmov.s	@r2+,fr1
	fmov.s	@r2+,fr2
	fmov.s	@r2+,fr3
	fmov.s	@r2+,fr4
	fmov.s	@r2+,fr5
	fmov.s	@r2+,fr6
	fmov.s	@r2+,fr7
	fmov.s	@r2+,fr8		! (r2: a[9])
	mov	r6,r3
	add	#4,r3			! the result's elements
	mov	#3,r7
2:
	fmov.s	@r1+,fr9		! b's row
	fmov.s	@r1+,fr10
	fmov.s	@r1+,fr11
	fmov	fr9,fr12
	fmul	fr0,fr12		! b0 a0
	fmov	fr10,fr13
	fmul	fr3,fr13		! b1 a3
	fmov	fr9,fr14
	fmul	fr1,fr14		! b0 a1
	fmov	fr10,fr15
	fmul	fr4,fr15		! b1 a4
	fadd	fr13,fr12
	fmov	fr11,fr13
	fmul	fr6,fr13		! b2 a6
	fadd	fr15,fr14
	fmov	fr11,fr15
	fmul	fr7,fr15		! b2 a7
	fadd	fr13,fr12		! column 0
	fmov	fr9,fr13
	fmul	fr2,fr13		! b0 a2
	fadd	fr15,fr14		! column 1
	fmov	fr10,fr15
	fmul	fr5,fr15		! b1 a5
	fmov.s	fr12,@r3
	add	#4,r3
	fadd	fr15,fr13
	fmov	fr11,fr15
	fmul	fr8,fr15		! b2 a8
	fmov.s	fr14,@r3
	add	#4,r3
	fadd	fr15,fr13		! column 2
	dt	r7
	fmov.s	fr13,@r3
	bf/s	2b
	 add	#4,r3
	fmov.s	@r5+,fr9		! the translation's row
	fmov.s	@r5+,fr10
	fmov.s	@r5+,fr11
	fmov	fr9,fr12
	fmul	fr0,fr12
	fmov	fr10,fr13
	fmul	fr3,fr13
	fmov	fr9,fr14
	fmul	fr1,fr14
	fmov	fr10,fr15
	fmul	fr4,fr15
	fadd	fr13,fr12
	fmov	fr11,fr13
	fmul	fr6,fr13
	fadd	fr15,fr14
	fmov	fr11,fr15
	fmul	fr7,fr15
	fadd	fr13,fr12
	fmov	fr9,fr13
	fmul	fr2,fr13
	fadd	fr15,fr14
	fmov	fr10,fr15
	fmul	fr5,fr15
	fadd	fr15,fr13
	fmov	fr11,fr15
	fmul	fr8,fr15
	fmov.s	@r15+,fr0		! the parent's scale
	fadd	fr15,fr13		! the three sums
	fmov.s	@r2+,fr1		! a[9..11]
	fmov.s	@r2+,fr2
	fmov.s	@r2+,fr3
	fmul	fr0,fr12
	fmul	fr0,fr14
	fmul	fr0,fr13
	fmov.s	@r5,fr4			! the orientation's scale
	fadd	fr1,fr12
	fadd	fr2,fr14
	fadd	fr3,fr13
	fmul	fr0,fr4			! the result's scale
	fmov.s	fr12,@r3
	add	#4,r3
	fmov.s	fr14,@r3
	add	#4,r3
	fmov.s	fr13,@r3
	fmov.s	fr4,@r6
	add	#36,r15
	fmov.s	@r15+,fr15
	fmov.s	@r15+,fr14
	fmov.s	@r15+,fr13
	rts
	 fmov.s	@r15+,fr12

/* ---------- dc_matrix4x3_multiply_exact(a, b, result)

matrix4x3_multiply (matrix_math.c) for every caller (N100 K1, build.py
--matrix-unrolled): each element (row, column) (b0 a[column] + b1 a[3 +
column]) + b2 a[6 + column] of b's row, fmul then fadd in the C's order, the
translation's row times a's scale plus a[9 + column], the scale a's times
b's: the same bits (--matrix-unrolled-check). Unlike dc_node_child's loop
the three columns of a row run interleaved: b's elements are loaded into
each column's registers (fr9-fr11 the sums, fr12-fr14 the products), so no
fmul waits on the column before it. result may be a or b, as the callers
have it: a's rotation is read before anything is written, each row of the
result is written after its row of b is read, a's translation and scale
(+0, never an element) before the last row, and b's scale before the
result's. r1 b's row, r3 the end of the result's row (stored backwards),
r4 a, r5 b, r7 the rows left. A row: LS 13, FE 15, EX/MT 4. */
	.macro	MULTIPLY_ROW
	fmov.s	@r1,fr9			! b0, for each column
	mov	#4,r0
	fmov.s	@r1,fr10
	fmul	fr0,fr9			! b0 a0
	fmov.s	@r1,fr11
	fmul	fr1,fr10		! b0 a1
	fmov.s	@(r0,r1),fr12		! b1
	fmul	fr2,fr11		! b0 a2
	fmov.s	@(r0,r1),fr13
	fmul	fr3,fr12		! b1 a3
	fmov.s	@(r0,r1),fr14
	fmul	fr4,fr13		! b1 a4
	mov	#8,r0
	fmul	fr5,fr14		! b1 a5
	fadd	fr12,fr9		! b0 a0 + b1 a3
	fmov.s	@(r0,r1),fr12		! b2
	fadd	fr13,fr10
	fmov.s	@(r0,r1),fr13
	fadd	fr14,fr11
	fmov.s	@(r0,r1),fr14
	fmul	fr6,fr12		! b2 a6
	fmul	fr7,fr13		! b2 a7
	fmul	fr8,fr14		! b2 a8
	add	#12,r1
	fadd	fr12,fr9		! column 0
	fadd	fr13,fr10		! column 1
	fadd	fr14,fr11		! column 2
	.endm

	.align 5
	.global _dc_matrix4x3_multiply_exact
_dc_matrix4x3_multiply_exact:
	fmov.s	fr12,@-r15
	mov	r4,r2
	fmov.s	fr13,@-r15
	add	#4,r2
	fmov.s	fr14,@-r15
	mov	r5,r1
	fmov.s	fr15,@-r15
	add	#4,r1			! b's rows
	fmov.s	@r2+,fr0		! a[0..8]
	mov	r6,r3
	fmov.s	@r2+,fr1
	add	#16,r3			! the end of the result's first row
	fmov.s	@r2+,fr2
	mov	#3,r7
	fmov.s	@r2+,fr3
	fmov.s	@r2+,fr4
	fmov.s	@r2+,fr5
	fmov.s	@r2+,fr6
	fmov.s	@r2+,fr7
	fmov.s	@r2+,fr8		! (r2: a[9])
2:
	MULTIPLY_ROW
	fmov.s	fr11,@-r3
	dt	r7
	fmov.s	fr10,@-r3
	fmov.s	fr9,@-r3
	bf/s	2b
	 add	#24,r3			! the next row's end
	MULTIPLY_ROW			! the translation's row
	fmov.s	@r4,fr15		! a's scale
	fmov.s	@r2+,fr12		! a[9..11]
	fmul	fr15,fr9
	fmov.s	@r2+,fr13
	fmul	fr15,fr10
	fmov.s	@r2,fr14
	fmul	fr15,fr11
	fadd	fr12,fr9
	fmov.s	@r5,fr12		! b's scale
	fadd	fr13,fr10
	fadd	fr14,fr11
	fmul	fr15,fr12		! the result's scale
	fmov.s	fr11,@-r3
	fmov.s	fr10,@-r3
	fmov.s	fr9,@-r3
	fmov.s	fr12,@r6
	fmov.s	@r15+,fr15
	fmov.s	@r15+,fr14
	fmov.s	@r15+,fr13
	rts
	 fmov.s	@r15+,fr12

/* ---------- dc_node_overlay_continuous(overlay)

overlay_animation_apply_continuous's uncompressed frames: overlay =
struct dc_node_overlay (dc_node_kernel.h): +0 data, +4 next_data (each
advanced as the C's are, and written back), +8 the rotation flags' words,
+12 the translation's, +16 the scale's, +20 the orientations, +24 the
node count, +28 the fraction t, +32 1/32767. A node of each flag:
rotation: the two frames' quaternions decompressed, interpolated and
normalized, and multiplied onto the node's (the frame's first);
translation: (1 - t) a + t b added to it; scale: (1 - t) a + b t
multiplied onto it. r1 data, r2 next_data, r3 the orientation, r5 node
left, r6 the flags' index, r8-r10 the flags' words, r11-r13 the flag
words, r14 the node count. fr12 t, fr13 1 - t, fr14 1/32767. */
	.align 5
	.global _dc_node_overlay_continuous
_dc_node_overlay_continuous:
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
	mov	r4,r7
	mov.l	@r7+,r1			! data
	mov.l	@r7+,r2			! next_data
	mov.l	@r7+,r8			! the flags' words
	mov.l	@r7+,r9
	mov.l	@r7+,r10
	mov.l	@r7+,r3			! the orientations
	mov.l	@r7+,r14		! the node count
	fmov.s	@r7+,fr12		! t
	fmov.s	@r7+,fr14		! 1/32767
	fldi1	fr13
	fsub	fr12,fr13		! 1 - t
	mov	#0,r5			! the node
	cmp/pl	r14
	bf	9f
1:
	mov	r5,r0
	tst	#31,r0
	bf	2f
	mov.l	@r8+,r11		! the next 32 nodes' flags
	mov.l	@r9+,r12
	mov.l	@r10+,r13
2:
	shlr	r11
	bf	3f
	DECOMPRESS r1, fr0, fr1, fr2, fr3
	DECOMPRESS r2, fr4, fr5, fr6, fr7
	INTERP_NORM continuous
	fmov.s	@r3+,fr4		! the node's rotation
	fmov.s	@r3+,fr5
	fmov.s	@r3+,fr6
	fmov.s	@r3,fr7
	QUAT_MULTIPLY
	fmov.s	fr11,@r3
	fmov.s	fr10,@-r3
	fmov.s	fr9,@-r3
	fmov.s	fr8,@-r3
3:
	shlr	r12
	bf	4f
	mov	r3,r7
	add	#16,r7			! the translation
	fmov.s	@r1+,fr0		! a
	fmov.s	@r1+,fr1
	fmov.s	@r1+,fr2
	fmov.s	@r2+,fr4		! b
	fmov.s	@r2+,fr5
	fmov.s	@r2+,fr6
	fmul	fr13,fr0
	fmul	fr13,fr1
	fmul	fr13,fr2
	fmul	fr12,fr4
	fmul	fr12,fr5
	fmul	fr12,fr6
	fmov.s	@r7+,fr8
	fadd	fr4,fr0
	fmov.s	@r7+,fr9
	fadd	fr5,fr1
	fmov.s	@r7,fr10
	fadd	fr6,fr2
	fadd	fr0,fr8
	fadd	fr1,fr9
	fadd	fr2,fr10
	fmov.s	fr10,@r7
	fmov.s	fr9,@-r7
	fmov.s	fr8,@-r7
4:
	shlr	r13
	bf	5f
	mov	r3,r7
	add	#28,r7			! the scale
	fmov.s	@r1+,fr0		! a
	fmov.s	@r2+,fr4		! b
	fmul	fr13,fr0
	fmul	fr12,fr4
	fmov.s	@r7,fr8
	fadd	fr4,fr0
	fmul	fr0,fr8
	fmov.s	fr8,@r7
5:
	add	#1,r5
	cmp/ge	r14,r5
	bf/s	1b
	 add	#32,r3
9:
	mov.l	r1,@r4			! where the frames' data ended
	mov.l	r2,@(4,r4)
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

/* ---------- dc_node_aiming_screen(aiming)

aiming_screen_apply's uncompressed frames: aiming = struct dc_node_aiming
(dc_node_kernel.h): +0..+12 the four frames' data (00, 10, 01, 11; each
advanced and written back), +16 the rotation flags' words, +20 the
translation's, +24 the orientations, +28 the node count, +32 the yaw
fraction, +36 1 - it, +40 the pitch fraction, +44 1 - it, +48 1/32767.
A node with a rotation: 00 and 10 by the yaw fraction, 01 and 11 by it,
those two by the pitch fraction (each interpolated and normalized),
multiplied onto the node's; with a translation: ((01 (1 - yaw) + 11 yaw)
pitch + (00 (1 - yaw) + 10 yaw) (1 - pitch)) added (the C's z adds its
two halves the other way round: the same sum). r1, r2, r6, r7 the frames'
data, r3 the orientation, r4 the record, r5 the node, r8, r9 the flags'
words, r11, r12 their flags, r14 the node count; fr14 1/32767, fr12 and
fr13 a fraction and 1 - it. */
	.align 5
	.global _dc_node_aiming_screen
_dc_node_aiming_screen:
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
	add	#-16,r15		! the yaw's first quaternion
	mov	r4,r10
	mov.l	@r10+,r1		! 00
	mov.l	@r10+,r2		! 10
	mov.l	@r10+,r6		! 01
	mov.l	@r10+,r7		! 11
	mov.l	@r10+,r8		! the flags' words
	mov.l	@r10+,r9
	mov.l	@r10+,r3		! the orientations
	mov.l	@r10+,r14		! the node count
	mov	#48,r0
	fmov.s	@(r0,r4),fr14		! 1/32767
	mov	#0,r5
	cmp/pl	r14
	bf	9f
1:
	mov	r5,r0
	tst	#31,r0
	bf	2f
	mov.l	@r8+,r11
	mov.l	@r9+,r12
2:
	shlr	r11
	bf	3f
	mov	#32,r0
	fmov.s	@(r0,r4),fr12		! the yaw
	mov	#36,r0
	fmov.s	@(r0,r4),fr13
	DECOMPRESS r1, fr0, fr1, fr2, fr3
	DECOMPRESS r2, fr4, fr5, fr6, fr7
	INTERP_NORM aiming_yaw0
	mov	r15,r13
	add	#16,r13
	fmov.s	fr3,@-r13		! yaw 0
	fmov.s	fr2,@-r13
	fmov.s	fr1,@-r13
	fmov.s	fr0,@-r13
	DECOMPRESS r6, fr0, fr1, fr2, fr3
	DECOMPRESS r7, fr4, fr5, fr6, fr7
	INTERP_NORM aiming_yaw1
	fmov	fr0,fr4			! yaw 1
	fmov	fr1,fr5
	fmov	fr2,fr6
	fmov	fr3,fr7
	fmov.s	@r13+,fr0		! yaw 0
	fmov.s	@r13+,fr1
	fmov.s	@r13+,fr2
	fmov.s	@r13,fr3
	mov	#40,r0
	fmov.s	@(r0,r4),fr12		! the pitch
	mov	#44,r0
	fmov.s	@(r0,r4),fr13
	INTERP_NORM aiming_pitch
	fmov.s	@r3+,fr4		! the node's rotation
	fmov.s	@r3+,fr5
	fmov.s	@r3+,fr6
	fmov.s	@r3,fr7
	QUAT_MULTIPLY
	fmov.s	fr11,@r3
	fmov.s	fr10,@-r3
	fmov.s	fr9,@-r3
	fmov.s	fr8,@-r3
3:
	shlr	r12
	bf	4f
	mov	#32,r0
	fmov.s	@(r0,r4),fr12		! yaw
	mov	#36,r0
	fmov.s	@(r0,r4),fr13		! 1 - yaw
	mov	#40,r0
	fmov.s	@(r0,r4),fr10		! pitch
	mov	#44,r0
	fmov.s	@(r0,r4),fr11		! 1 - pitch
	mov	r3,r13
	add	#16,r13			! the translation
	mov	#3,r10
6:
	fmov.s	@r6+,fr0		! 01
	fmov.s	@r7+,fr1		! 11
	fmov.s	@r1+,fr2		! 00
	fmov.s	@r2+,fr3		! 10
	fmul	fr13,fr0
	fmul	fr12,fr1
	fmul	fr13,fr2
	fmul	fr12,fr3
	fadd	fr1,fr0
	fadd	fr3,fr2
	fmul	fr10,fr0		! (01 + 11) pitch
	fmul	fr11,fr2		! (00 + 10) (1 - pitch)
	fmov.s	@r13,fr4
	fadd	fr2,fr0
	dt	r10
	fadd	fr0,fr4
	fmov.s	fr4,@r13
	bf/s	6b
	 add	#4,r13
4:
	add	#1,r5
	cmp/ge	r14,r5
	bf/s	1b
	 add	#32,r3
9:
	mov.l	r1,@r4			! where the frames' data ended
	mov.l	r2,@(4,r4)
	mov.l	r6,@(8,r4)
	mov.l	r7,@(12,r4)
	add	#16,r15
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
