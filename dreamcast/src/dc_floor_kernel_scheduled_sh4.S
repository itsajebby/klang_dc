/*
DC_FLOOR_KERNEL_SCHEDULED_SH4.S

FKS (small-wins row 44; build.py --fk-scheduled; an internal note
section 3): dc_floor_kernel_sh4.S's emission software-pipelined by one
vertex, and the front walk by one corner. Generated (the notes folder's fks-tools: gen_fks.py from the
annealed bodies); edit the bodies, not this file.

Each dc_fks_emit_* is its dc_fk_emit_* (the same struct dc_fk_emit, the same
runs, the same TA words: each vertex's operations and operands are the
unscheduled kernel's, in a different order). Its vertex loop holds two
vertices: B, this vertex's (u, v) arithmetic, colours and its 32-byte burst,
and A, the next vertex's index byte, staging record and (u, v) pair loaded
(and, keyed or affine, converted). A runs alone before the loop and B alone
after it (the strip's last vertex); the loop's order is a dependence-
preserving reorder of A and B by annealing on the cache model's issue rules
(halo_sh4_model.h): under the model, every access a hit, 19-22 cycles a
vertex (the unscheduled loop's 39-42), keyed 30-34 (49).

What is carried from A to B: r6 the record; unkeyed the (u, v) pair's two
int16s in r7 and r12 (argb_mask not read), keyed or affine their floats in
fr12, fr13 (affine: fr14, fr15; saved and restored here, callee-saved). The
GEOM vertex's pair is read by mov.w @r8+ where the records' address carries
the pass's (u, v) offset: version 2's records + uv (r11 unkeyed, @(12,r15)
keyed), version 1's unkeyed r11 = uv (argb_shift not read). Version 2's
numbers are read through r9, a pointer wedges bytes after the run's first
position byte (the unscheduled kernel's mov.b @(r0,r1), r0 = wedges - 1).

An odd run's first vertex: A, B, both pointers back a byte, then A again.

dc_fks_walk_front_two (at the end): dc_fk_walk_front_two's runs, its
triangle loop pipelined by one corner (its own note).
*/

	.text

	.align 5
	.global _dc_fks_emit_base
_dc_fks_emit_base:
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
	mov.l	@r10,r10		! (the constants)
	mov.l	@r13,r13
	mov	#6,r11			! (the (u, v) pair's offset: argb_shift not read)
	add	#32,r3
	mov.l	@(4,r4),r1		! the run count
	mov.l	@r0,r4			! offset_mask
	tst	r1,r1
	bf	_dc_fks_emit_base_runs
	bra	_dc_fks_emit_base_none
	nop
_dc_fks_emit_base_runs:
	mov.l	r1,@-r15
	fschg				! SZ=1
_dc_fks_emit_base_run:
	mov.l	@r9+,r1			! its first index's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	extu.w	r2,r2
	tst	r0,r0
	bt/s	_dc_fks_emit_base_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.l	@(24,r6),r8
	add	r11,r8
	mov.w	@r8+,r7
	mov.w	@r8,r12
	lds	r7,fpul
	float	fpul,fr4
	lds	r12,fpul
	float	fpul,fr5
	fmul	fr8,fr4
	fmul	fr9,fr5
	fadd	fr10,fr4
	fadd	fr11,fr5
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	r13,@-r3
	mov.l	r10,@-r3
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	pref	@r3
	add	#64,r3
	add	#-1,r1
_dc_fks_emit_base_even:
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.l	@(24,r6),r8
	add	r11,r8
	mov.w	@r8+,r7
	mov.w	@r8,r12
	.align 5
_dc_fks_emit_base_vertex:
	lds	r7,fpul
	mov.b	@r1+,r0
	float	fpul,fr4
	lds	r12,fpul
	float	fpul,fr5
	and	#127,r0
	fmov	@r6+,dr0
	shll2	r0
	fmul	fr8,fr4
	shll2	r0
	fmov	@r6+,dr2
	fmul	fr9,fr5
	shll	r0
	mov	r5,r6
	mov.l	r13,@-r3
	fadd	fr10,fr4
	mov.l	r10,@-r3
	fadd	fr11,fr5
	add	r0,r6
	mov.l	@(24,r6),r8
	fmov	dr4,@-r3
	add	r11,r8
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	mov.w	@r8+,r7
	pref	@r3
	add	#64,r3
	mov.w	@r8,r12
	dt	r2
	bf	_dc_fks_emit_base_vertex
	lds	r7,fpul
	float	fpul,fr4
	lds	r12,fpul
	float	fpul,fr5
	fmul	fr8,fr4
	fmul	fr9,fr5
	fadd	fr10,fr4
	fadd	fr11,fr5
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	r13,@-r3
	mov.l	r10,@-r3
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	mov.l	_dc_fks_emit_base_eos,r0
	mov.l	r0,@r3
	pref	@r3
	add	#64,r3
	mov.l	@r15,r0
	dt	r0
	bt/s	_dc_fks_emit_base_done
	mov.l	r0,@r15
	bra	_dc_fks_emit_base_run
	nop
_dc_fks_emit_base_done:
	fschg
	add	#4,r15
_dc_fks_emit_base_none:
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
_dc_fks_emit_base_eos:
	.long	0xf0000000

	.align 5
	.global _dc_fks_emit_base_keyed
_dc_fks_emit_base_keyed:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15
	fmov.s	fr13,@-r15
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
	mov.l	@r0,r4			! offset_mask
	tst	r1,r1
	bf	_dc_fks_emit_base_keyed_runs
	bra	_dc_fks_emit_base_keyed_none
	nop
_dc_fks_emit_base_keyed_runs:
	mov.l	r1,@-r15
	fschg				! SZ=1
_dc_fks_emit_base_keyed_run:
	mov.l	@r9+,r1			! its first index's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	extu.w	r2,r2
	tst	r0,r0
	bt/s	_dc_fks_emit_base_keyed_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.l	@(24,r6),r8
	mov.w	@(6,r8),r0
	lds	r0,fpul
	float	fpul,fr12
	mov.w	@(8,r8),r0
	lds	r0,fpul
	float	fpul,fr13
	fmul	fr8,fr12
	fmul	fr9,fr13
	fadd	fr10,fr12
	fadd	fr11,fr13
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	@(4,r6),r7
	mov	r7,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	mov.l	@(r0,r13),r7
	mov.l	r7,@-r3
	mov.l	r8,@-r3
	fmov	dr12,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	pref	@r3
	add	#64,r3
	add	#-1,r1
_dc_fks_emit_base_keyed_even:
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.l	@(24,r6),r8
	mov.w	@(6,r8),r0
	lds	r0,fpul
	float	fpul,fr12
	mov.w	@(8,r8),r0
	lds	r0,fpul
	float	fpul,fr13
	.align 5
_dc_fks_emit_base_keyed_vertex:
	fmul	fr8,fr12
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	@(4,r6),r7
	fadd	fr10,fr12
	mov	r7,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	fmul	fr9,fr13
	mov.l	@(r0,r13),r7
	mov.b	@r1+,r0
	mov	r5,r6
	fadd	fr11,fr13
	and	#127,r0
	mov.l	r7,@-r3
	mov.l	r8,@-r3
	shll2	r0
	fmov	dr12,@-r3
	shll2	r0
	fmov	dr2,@-r3
	shll	r0
	add	r0,r6
	fmov	dr0,@-r3
	mov.l	@(24,r6),r8
	pref	@r3
	add	#64,r3
	mov.w	@(6,r8),r0
	lds	r0,fpul
	float	fpul,fr12
	mov.w	@(8,r8),r0
	lds	r0,fpul
	float	fpul,fr13
	dt	r2
	bf	_dc_fks_emit_base_keyed_vertex
	fmul	fr8,fr12
	fmul	fr9,fr13
	fadd	fr10,fr12
	fadd	fr11,fr13
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	@(4,r6),r7
	mov	r7,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	mov.l	@(r0,r13),r7
	mov.l	r7,@-r3
	mov.l	r8,@-r3
	fmov	dr12,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	mov.l	_dc_fks_emit_base_keyed_eos,r0
	mov.l	r0,@r3
	pref	@r3
	add	#64,r3
	mov.l	@r15,r0
	dt	r0
	bt/s	_dc_fks_emit_base_keyed_done
	mov.l	r0,@r15
	bra	_dc_fks_emit_base_keyed_run
	nop
_dc_fks_emit_base_keyed_done:
	fschg
	add	#4,r15
_dc_fks_emit_base_keyed_none:
	mov	r3,r0
	add	#-32,r0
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
_dc_fks_emit_base_keyed_eos:
	.long	0xf0000000

	.align 5
	.global _dc_fks_emit_lightmap
_dc_fks_emit_lightmap:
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
	mov.l	@r10,r10		! (the constants)
	mov.l	@r13,r13
	mov	#10,r11			! (the (u, v) pair's offset: argb_shift not read)
	add	#32,r3
	mov.l	@(4,r4),r1		! the run count
	mov.l	@r0,r4			! offset_mask
	tst	r1,r1
	bf	_dc_fks_emit_lightmap_runs
	bra	_dc_fks_emit_lightmap_none
	nop
_dc_fks_emit_lightmap_runs:
	mov.l	r1,@-r15
	fschg				! SZ=1
_dc_fks_emit_lightmap_run:
	mov.l	@r9+,r1			! its first index's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	extu.w	r2,r2
	tst	r0,r0
	bt/s	_dc_fks_emit_lightmap_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.l	@(24,r6),r8
	add	r11,r8
	mov.w	@r8+,r7
	mov.w	@r8,r12
	lds	r7,fpul
	float	fpul,fr4
	lds	r12,fpul
	float	fpul,fr5
	fmul	fr8,fr4
	fmul	fr9,fr5
	fadd	fr10,fr4
	fadd	fr11,fr5
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	r13,@-r3
	mov.l	r10,@-r3
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	pref	@r3
	add	#64,r3
	add	#-1,r1
_dc_fks_emit_lightmap_even:
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.l	@(24,r6),r8
	add	r11,r8
	mov.w	@r8+,r7
	mov.w	@r8,r12
	.align 5
_dc_fks_emit_lightmap_vertex:
	lds	r7,fpul
	mov.b	@r1+,r0
	float	fpul,fr4
	lds	r12,fpul
	float	fpul,fr5
	and	#127,r0
	fmov	@r6+,dr0
	shll2	r0
	fmul	fr8,fr4
	shll2	r0
	fmov	@r6+,dr2
	fmul	fr9,fr5
	shll	r0
	mov	r5,r6
	mov.l	r13,@-r3
	fadd	fr10,fr4
	mov.l	r10,@-r3
	fadd	fr11,fr5
	add	r0,r6
	mov.l	@(24,r6),r8
	fmov	dr4,@-r3
	add	r11,r8
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	mov.w	@r8+,r7
	pref	@r3
	add	#64,r3
	mov.w	@r8,r12
	dt	r2
	bf	_dc_fks_emit_lightmap_vertex
	lds	r7,fpul
	float	fpul,fr4
	lds	r12,fpul
	float	fpul,fr5
	fmul	fr8,fr4
	fmul	fr9,fr5
	fadd	fr10,fr4
	fadd	fr11,fr5
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	r13,@-r3
	mov.l	r10,@-r3
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	mov.l	_dc_fks_emit_lightmap_eos,r0
	mov.l	r0,@r3
	pref	@r3
	add	#64,r3
	mov.l	@r15,r0
	dt	r0
	bt/s	_dc_fks_emit_lightmap_done
	mov.l	r0,@r15
	bra	_dc_fks_emit_lightmap_run
	nop
_dc_fks_emit_lightmap_done:
	fschg
	add	#4,r15
_dc_fks_emit_lightmap_none:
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
_dc_fks_emit_lightmap_eos:
	.long	0xf0000000

	.align 5
	.global _dc_fks_emit_lightmap_keyed
_dc_fks_emit_lightmap_keyed:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15
	fmov.s	fr13,@-r15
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
	mov.l	@r0,r4			! offset_mask
	tst	r1,r1
	bf	_dc_fks_emit_lightmap_keyed_runs
	bra	_dc_fks_emit_lightmap_keyed_none
	nop
_dc_fks_emit_lightmap_keyed_runs:
	mov.l	r1,@-r15
	fschg				! SZ=1
_dc_fks_emit_lightmap_keyed_run:
	mov.l	@r9+,r1			! its first index's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	extu.w	r2,r2
	tst	r0,r0
	bt/s	_dc_fks_emit_lightmap_keyed_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.l	@(24,r6),r8
	mov.w	@(10,r8),r0
	lds	r0,fpul
	float	fpul,fr12
	mov.w	@(12,r8),r0
	lds	r0,fpul
	float	fpul,fr13
	fmul	fr8,fr12
	fmul	fr9,fr13
	fadd	fr10,fr12
	fadd	fr11,fr13
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	@(4,r6),r7
	mov	r7,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	mov.l	@(r0,r13),r7
	mov.l	r7,@-r3
	mov.l	r8,@-r3
	fmov	dr12,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	pref	@r3
	add	#64,r3
	add	#-1,r1
_dc_fks_emit_lightmap_keyed_even:
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.l	@(24,r6),r8
	mov.w	@(10,r8),r0
	lds	r0,fpul
	float	fpul,fr12
	mov.w	@(12,r8),r0
	lds	r0,fpul
	float	fpul,fr13
	.align 5
_dc_fks_emit_lightmap_keyed_vertex:
	fmul	fr8,fr12
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	@(4,r6),r7
	fadd	fr10,fr12
	mov	r7,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	fmul	fr9,fr13
	mov.l	@(r0,r13),r7
	mov.b	@r1+,r0
	mov	r5,r6
	fadd	fr11,fr13
	and	#127,r0
	mov.l	r7,@-r3
	mov.l	r8,@-r3
	shll2	r0
	fmov	dr12,@-r3
	shll2	r0
	fmov	dr2,@-r3
	shll	r0
	add	r0,r6
	fmov	dr0,@-r3
	mov.l	@(24,r6),r8
	pref	@r3
	add	#64,r3
	mov.w	@(10,r8),r0
	lds	r0,fpul
	float	fpul,fr12
	mov.w	@(12,r8),r0
	lds	r0,fpul
	float	fpul,fr13
	dt	r2
	bf	_dc_fks_emit_lightmap_keyed_vertex
	fmul	fr8,fr12
	fmul	fr9,fr13
	fadd	fr10,fr12
	fadd	fr11,fr13
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	@(4,r6),r7
	mov	r7,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	mov.l	@(r0,r13),r7
	mov.l	r7,@-r3
	mov.l	r8,@-r3
	fmov	dr12,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	mov.l	_dc_fks_emit_lightmap_keyed_eos,r0
	mov.l	r0,@r3
	pref	@r3
	add	#64,r3
	mov.l	@r15,r0
	dt	r0
	bt/s	_dc_fks_emit_lightmap_keyed_done
	mov.l	r0,@r15
	bra	_dc_fks_emit_lightmap_keyed_run
	nop
_dc_fks_emit_lightmap_keyed_done:
	fschg
	add	#4,r15
_dc_fks_emit_lightmap_keyed_none:
	mov	r3,r0
	add	#-32,r0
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
_dc_fks_emit_lightmap_keyed_eos:
	.long	0xf0000000

	.align 5
	.global _dc_fks_emit_affine
_dc_fks_emit_affine:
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
	mov	r4,r0
	add	#60,r0
	fmov.s	@r0+,fr12		! cu
	fmov.s	@r0,fr13		! cv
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
	mov.l	@r10,r10		! (the constants)
	mov.l	@r13,r13
	add	#32,r3
	mov.l	@(4,r4),r1		! the run count
	mov.l	@r0,r4			! offset_mask
	tst	r1,r1
	bf	_dc_fks_emit_affine_runs
	bra	_dc_fks_emit_affine_none
	nop
_dc_fks_emit_affine_runs:
	mov.l	r1,@-r15
	fschg				! SZ=1
_dc_fks_emit_affine_run:
	mov.l	@r9+,r1			! its first index's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	extu.w	r2,r2
	tst	r0,r0
	bt/s	_dc_fks_emit_affine_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.l	@(24,r6),r8
	mov.w	@(6,r8),r0
	lds	r0,fpul
	float	fpul,fr14
	mov.w	@(8,r8),r0
	lds	r0,fpul
	float	fpul,fr15
	fmov	dr14,dr4
	fmov	dr14,dr6
	fmul	fr12,fr7
	fmul	fr13,fr6
	fmul	fr8,fr4
	fmul	fr9,fr5
	fadd	fr10,fr4
	fadd	fr11,fr5
	fadd	fr7,fr4
	fadd	fr6,fr5
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	r13,@-r3
	mov.l	r10,@-r3
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	pref	@r3
	add	#64,r3
	add	#-1,r1
_dc_fks_emit_affine_even:
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.l	@(24,r6),r8
	mov.w	@(6,r8),r0
	lds	r0,fpul
	float	fpul,fr14
	mov.w	@(8,r8),r0
	lds	r0,fpul
	float	fpul,fr15
	.align 5
_dc_fks_emit_affine_vertex:
	mov.b	@r1+,r0
	fmov	dr14,dr4
	fmul	fr8,fr4
	and	#127,r0
	shll2	r0
	fmov	@r6+,dr0
	shll2	r0
	fmov	dr14,dr6
	fmul	fr9,fr5
	fmov	@r6+,dr2
	mov	r5,r6
	shll	r0
	fmul	fr13,fr6
	add	r0,r6
	mov.l	@(24,r6),r8
	fadd	fr10,fr4
	fadd	fr11,fr5
	fmul	fr12,fr7
	mov.w	@(6,r8),r0
	mov.l	r13,@-r3
	fadd	fr6,fr5
	lds	r0,fpul
	mov.w	@(8,r8),r0
	fadd	fr7,fr4
	mov.l	r10,@-r3
	float	fpul,fr14
	lds	r0,fpul
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	float	fpul,fr15
	pref	@r3
	add	#64,r3
	dt	r2
	bf	_dc_fks_emit_affine_vertex
	fmov	dr14,dr4
	fmov	dr14,dr6
	fmul	fr12,fr7
	fmul	fr13,fr6
	fmul	fr8,fr4
	fmul	fr9,fr5
	fadd	fr10,fr4
	fadd	fr11,fr5
	fadd	fr7,fr4
	fadd	fr6,fr5
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	r13,@-r3
	mov.l	r10,@-r3
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	mov.l	_dc_fks_emit_affine_eos,r0
	mov.l	r0,@r3
	pref	@r3
	add	#64,r3
	mov.l	@r15,r0
	dt	r0
	bt/s	_dc_fks_emit_affine_done
	mov.l	r0,@r15
	bra	_dc_fks_emit_affine_run
	nop
_dc_fks_emit_affine_done:
	fschg
	add	#4,r15
_dc_fks_emit_affine_none:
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
_dc_fks_emit_affine_eos:
	.long	0xf0000000

	.align 5
	.global _dc_fks_emit_affine_keyed
_dc_fks_emit_affine_keyed:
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
	mov	r4,r0
	add	#60,r0
	fmov.s	@r0+,fr12		! cu
	fmov.s	@r0,fr13		! cv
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
	mov.l	@r0,r4			! offset_mask
	tst	r1,r1
	bf	_dc_fks_emit_affine_keyed_runs
	bra	_dc_fks_emit_affine_keyed_none
	nop
_dc_fks_emit_affine_keyed_runs:
	mov.l	r1,@-r15
	fschg				! SZ=1
_dc_fks_emit_affine_keyed_run:
	mov.l	@r9+,r1			! its first index's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	extu.w	r2,r2
	tst	r0,r0
	bt/s	_dc_fks_emit_affine_keyed_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.l	@(24,r6),r8
	mov.w	@(6,r8),r0
	lds	r0,fpul
	float	fpul,fr14
	mov.w	@(8,r8),r0
	lds	r0,fpul
	float	fpul,fr15
	fmov	dr14,dr4
	fmov	dr14,dr6
	fmul	fr12,fr7
	fmul	fr13,fr6
	fmul	fr8,fr4
	fmul	fr9,fr5
	fadd	fr10,fr4
	fadd	fr11,fr5
	fadd	fr7,fr4
	fadd	fr6,fr5
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	@(4,r6),r7
	mov	r7,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	mov.l	@(r0,r13),r7
	mov.l	r7,@-r3
	mov.l	r8,@-r3
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	pref	@r3
	add	#64,r3
	add	#-1,r1
_dc_fks_emit_affine_keyed_even:
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.l	@(24,r6),r8
	mov.w	@(6,r8),r0
	lds	r0,fpul
	float	fpul,fr14
	mov.w	@(8,r8),r0
	lds	r0,fpul
	float	fpul,fr15
	.align 5
_dc_fks_emit_affine_keyed_vertex:
	fmov	@r6+,dr0
	fmov	dr14,dr4
	fmul	fr8,fr4
	fmov	@r6+,dr2
	fmul	fr9,fr5
	mov.l	@(4,r6),r7
	fmov	dr14,dr6
	mov	r7,r0
	fadd	fr10,fr4
	shld	r11,r0
	fadd	fr11,fr5
	fmul	fr13,fr6
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	mov	r5,r6
	and	r4,r0
	mov.l	@(r0,r13),r7
	fmul	fr12,fr7
	mov.b	@r1+,r0
	fadd	fr6,fr5
	and	#127,r0
	fadd	fr7,fr4
	mov.l	r7,@-r3
	shll2	r0
	mov.l	r8,@-r3
	shll2	r0
	fmov	dr4,@-r3
	shll	r0
	add	r0,r6
	mov.l	@(24,r6),r8
	fmov	dr2,@-r3
	mov.w	@(6,r8),r0
	fmov	dr0,@-r3
	lds	r0,fpul
	mov.w	@(8,r8),r0
	pref	@r3
	float	fpul,fr14
	lds	r0,fpul
	add	#64,r3
	float	fpul,fr15
	dt	r2
	bf	_dc_fks_emit_affine_keyed_vertex
	fmov	dr14,dr4
	fmov	dr14,dr6
	fmul	fr12,fr7
	fmul	fr13,fr6
	fmul	fr8,fr4
	fmul	fr9,fr5
	fadd	fr10,fr4
	fadd	fr11,fr5
	fadd	fr7,fr4
	fadd	fr6,fr5
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	@(4,r6),r7
	mov	r7,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	mov.l	@(r0,r13),r7
	mov.l	r7,@-r3
	mov.l	r8,@-r3
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	mov.l	_dc_fks_emit_affine_keyed_eos,r0
	mov.l	r0,@r3
	pref	@r3
	add	#64,r3
	mov.l	@r15,r0
	dt	r0
	bt/s	_dc_fks_emit_affine_keyed_done
	mov.l	r0,@r15
	bra	_dc_fks_emit_affine_keyed_run
	nop
_dc_fks_emit_affine_keyed_done:
	fschg
	add	#4,r15
_dc_fks_emit_affine_keyed_none:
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
_dc_fks_emit_affine_keyed_eos:
	.long	0xf0000000

	.align 5
	.global _dc_fks_emit_shared_base
_dc_fks_emit_shared_base:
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
	mov.l	@r10,r10		! (the constants)
	mov.l	@r13,r13
	add	#32,r3
	mov.l	@(4,r4),r1		! the run count
	mov	r4,r6
	add	#68,r6
	mov.l	@r6+,r7			! wedges
	mov.l	@r6,r6			! the records
	add	#6,r6			! (their (u, v) pairs)
	mov.l	r6,@-r15		! @(12,r15)
	mov	r6,r11
	mov.l	r7,@-r15		! @(8,r15): wedges
	mov.l	r9,@-r15		! @(4,r15): the next run
	mov.l	@r0,r4			! offset_mask
	tst	r1,r1
	bf	_dc_fks_emit_shared_base_runs
	bra	_dc_fks_emit_shared_base_none
	nop
_dc_fks_emit_shared_base_runs:
	mov.l	r1,@-r15		! @(0,r15): the runs left
	fschg				! SZ=1
_dc_fks_emit_shared_base_run:
	mov.l	@(4,r15),r9
	mov.l	@r9+,r1			! its first position's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	mov.l	r9,@(4,r15)
	mov.l	@(8,r15),r9
	add	r1,r9			! the GEOM vertices' numbers: wedges bytes on
	extu.w	r2,r2
	tst	r0,r0
	bt/s	_dc_fks_emit_shared_base_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.b	@r9+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	mov	r11,r8
	add	r0,r8
	mov.w	@r8+,r7
	mov.w	@r8,r12
	lds	r7,fpul
	float	fpul,fr4
	lds	r12,fpul
	float	fpul,fr5
	fmul	fr8,fr4
	fmul	fr9,fr5
	fadd	fr10,fr4
	fadd	fr11,fr5
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	r13,@-r3
	mov.l	r10,@-r3
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	pref	@r3
	add	#64,r3
	add	#-1,r1
	add	#-1,r9
_dc_fks_emit_shared_base_even:
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.b	@r9+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	mov	r11,r8
	add	r0,r8
	mov.w	@r8+,r7
	mov.w	@r8,r12
	.align 5
_dc_fks_emit_shared_base_vertex:
	mov	r11,r8
	mov.b	@r1+,r0
	lds	r7,fpul
	float	fpul,fr4
	lds	r12,fpul
	float	fpul,fr5
	and	#127,r0
	shll2	r0
	fmov	@r6+,dr0
	shll2	r0
	fmul	fr8,fr4
	fmov	@r6+,dr2
	fmul	fr9,fr5
	shll	r0
	mov	r5,r6
	fadd	fr10,fr4
	add	r0,r6
	fadd	fr11,fr5
	mov.b	@r9+,r0
	mov.l	r13,@-r3
	and	#127,r0
	mov.l	r10,@-r3
	shll2	r0
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	shll2	r0
	fmov	dr0,@-r3
	add	r0,r8
	mov.w	@r8+,r7
	pref	@r3
	add	#64,r3
	mov.w	@r8,r12
	dt	r2
	bf	_dc_fks_emit_shared_base_vertex
	lds	r7,fpul
	float	fpul,fr4
	lds	r12,fpul
	float	fpul,fr5
	fmul	fr8,fr4
	fmul	fr9,fr5
	fadd	fr10,fr4
	fadd	fr11,fr5
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	r13,@-r3
	mov.l	r10,@-r3
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	mov.l	_dc_fks_emit_shared_base_eos,r0
	mov.l	r0,@r3
	pref	@r3
	add	#64,r3
	mov.l	@r15,r0
	dt	r0
	bt/s	_dc_fks_emit_shared_base_done
	mov.l	r0,@r15
	bra	_dc_fks_emit_shared_base_run
	nop
_dc_fks_emit_shared_base_done:
	fschg
	add	#4,r15
_dc_fks_emit_shared_base_none:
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
_dc_fks_emit_shared_base_eos:
	.long	0xf0000000

	.align 5
	.global _dc_fks_emit_shared_base_keyed
_dc_fks_emit_shared_base_keyed:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15
	fmov.s	fr13,@-r15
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
	add	#6,r6			! (their (u, v) pairs)
	mov.l	r6,@-r15		! @(12,r15)
	mov.l	r7,@-r15		! @(8,r15): wedges
	mov.l	r9,@-r15		! @(4,r15): the next run
	mov.l	@r0,r4			! offset_mask
	tst	r1,r1
	bf	_dc_fks_emit_shared_base_keyed_runs
	bra	_dc_fks_emit_shared_base_keyed_none
	nop
_dc_fks_emit_shared_base_keyed_runs:
	mov.l	r1,@-r15		! @(0,r15): the runs left
	fschg				! SZ=1
_dc_fks_emit_shared_base_keyed_run:
	mov.l	@(4,r15),r9
	mov.l	@r9+,r1			! its first position's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	mov.l	r9,@(4,r15)
	mov.l	@(8,r15),r9
	add	r1,r9			! the GEOM vertices' numbers: wedges bytes on
	extu.w	r2,r2
	tst	r0,r0
	bt/s	_dc_fks_emit_shared_base_keyed_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.b	@r9+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	mov.l	@(12,r15),r8
	add	r0,r8
	mov.w	@r8+,r0
	lds	r0,fpul
	float	fpul,fr12
	mov.w	@r8,r0
	lds	r0,fpul
	float	fpul,fr13
	fmul	fr8,fr12
	fmul	fr9,fr13
	fadd	fr10,fr12
	fadd	fr11,fr13
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	@(4,r6),r7
	mov	r7,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	mov.l	@(r0,r13),r7
	mov.l	r7,@-r3
	mov.l	r8,@-r3
	fmov	dr12,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	pref	@r3
	add	#64,r3
	add	#-1,r1
	add	#-1,r9
_dc_fks_emit_shared_base_keyed_even:
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.b	@r9+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	mov.l	@(12,r15),r8
	add	r0,r8
	mov.w	@r8+,r0
	lds	r0,fpul
	float	fpul,fr12
	mov.w	@r8,r0
	lds	r0,fpul
	float	fpul,fr13
	.align 5
_dc_fks_emit_shared_base_keyed_vertex:
	fmov	@r6+,dr0
	fmul	fr8,fr12
	fmul	fr9,fr13
	fmov	@r6+,dr2
	fadd	fr11,fr13
	mov.l	@(4,r6),r7
	fadd	fr10,fr12
	mov	r7,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	mov.l	@(r0,r13),r7
	mov.b	@r1+,r0
	mov	r5,r6
	and	#127,r0
	mov.l	r7,@-r3
	shll2	r0
	mov.l	r8,@-r3
	fmov	dr12,@-r3
	shll2	r0
	shll	r0
	fmov	dr2,@-r3
	add	r0,r6
	mov.b	@r9+,r0
	fmov	dr0,@-r3
	and	#127,r0
	mov.l	@(12,r15),r8
	shll2	r0
	shll2	r0
	add	r0,r8
	mov.w	@r8+,r0
	lds	r0,fpul
	mov.w	@r8,r0
	float	fpul,fr12
	pref	@r3
	lds	r0,fpul
	add	#64,r3
	float	fpul,fr13
	dt	r2
	bf	_dc_fks_emit_shared_base_keyed_vertex
	fmul	fr8,fr12
	fmul	fr9,fr13
	fadd	fr10,fr12
	fadd	fr11,fr13
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	@(4,r6),r7
	mov	r7,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	mov.l	@(r0,r13),r7
	mov.l	r7,@-r3
	mov.l	r8,@-r3
	fmov	dr12,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	mov.l	_dc_fks_emit_shared_base_keyed_eos,r0
	mov.l	r0,@r3
	pref	@r3
	add	#64,r3
	mov.l	@r15,r0
	dt	r0
	bt/s	_dc_fks_emit_shared_base_keyed_done
	mov.l	r0,@r15
	bra	_dc_fks_emit_shared_base_keyed_run
	nop
_dc_fks_emit_shared_base_keyed_done:
	fschg
	add	#4,r15
_dc_fks_emit_shared_base_keyed_none:
	add	#12,r15
	mov	r3,r0
	add	#-32,r0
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
_dc_fks_emit_shared_base_keyed_eos:
	.long	0xf0000000

	.align 5
	.global _dc_fks_emit_shared_lightmap
_dc_fks_emit_shared_lightmap:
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
	mov.l	@r10,r10		! (the constants)
	mov.l	@r13,r13
	add	#32,r3
	mov.l	@(4,r4),r1		! the run count
	mov	r4,r6
	add	#68,r6
	mov.l	@r6+,r7			! wedges
	mov.l	@r6,r6			! the records
	add	#10,r6			! (their (u, v) pairs)
	mov.l	r6,@-r15		! @(12,r15)
	mov	r6,r11
	mov.l	r7,@-r15		! @(8,r15): wedges
	mov.l	r9,@-r15		! @(4,r15): the next run
	mov.l	@r0,r4			! offset_mask
	tst	r1,r1
	bf	_dc_fks_emit_shared_lightmap_runs
	bra	_dc_fks_emit_shared_lightmap_none
	nop
_dc_fks_emit_shared_lightmap_runs:
	mov.l	r1,@-r15		! @(0,r15): the runs left
	fschg				! SZ=1
_dc_fks_emit_shared_lightmap_run:
	mov.l	@(4,r15),r9
	mov.l	@r9+,r1			! its first position's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	mov.l	r9,@(4,r15)
	mov.l	@(8,r15),r9
	add	r1,r9			! the GEOM vertices' numbers: wedges bytes on
	extu.w	r2,r2
	tst	r0,r0
	bt/s	_dc_fks_emit_shared_lightmap_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.b	@r9+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	mov	r11,r8
	add	r0,r8
	mov.w	@r8+,r7
	mov.w	@r8,r12
	lds	r7,fpul
	float	fpul,fr4
	lds	r12,fpul
	float	fpul,fr5
	fmul	fr8,fr4
	fmul	fr9,fr5
	fadd	fr10,fr4
	fadd	fr11,fr5
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	r13,@-r3
	mov.l	r10,@-r3
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	pref	@r3
	add	#64,r3
	add	#-1,r1
	add	#-1,r9
_dc_fks_emit_shared_lightmap_even:
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.b	@r9+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	mov	r11,r8
	add	r0,r8
	mov.w	@r8+,r7
	mov.w	@r8,r12
	.align 5
_dc_fks_emit_shared_lightmap_vertex:
	mov	r11,r8
	mov.b	@r1+,r0
	lds	r7,fpul
	float	fpul,fr4
	lds	r12,fpul
	float	fpul,fr5
	and	#127,r0
	shll2	r0
	fmov	@r6+,dr0
	shll2	r0
	fmul	fr8,fr4
	fmov	@r6+,dr2
	fmul	fr9,fr5
	shll	r0
	mov	r5,r6
	fadd	fr10,fr4
	add	r0,r6
	fadd	fr11,fr5
	mov.b	@r9+,r0
	mov.l	r13,@-r3
	and	#127,r0
	mov.l	r10,@-r3
	shll2	r0
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	shll2	r0
	fmov	dr0,@-r3
	add	r0,r8
	mov.w	@r8+,r7
	pref	@r3
	add	#64,r3
	mov.w	@r8,r12
	dt	r2
	bf	_dc_fks_emit_shared_lightmap_vertex
	lds	r7,fpul
	float	fpul,fr4
	lds	r12,fpul
	float	fpul,fr5
	fmul	fr8,fr4
	fmul	fr9,fr5
	fadd	fr10,fr4
	fadd	fr11,fr5
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	r13,@-r3
	mov.l	r10,@-r3
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	mov.l	_dc_fks_emit_shared_lightmap_eos,r0
	mov.l	r0,@r3
	pref	@r3
	add	#64,r3
	mov.l	@r15,r0
	dt	r0
	bt/s	_dc_fks_emit_shared_lightmap_done
	mov.l	r0,@r15
	bra	_dc_fks_emit_shared_lightmap_run
	nop
_dc_fks_emit_shared_lightmap_done:
	fschg
	add	#4,r15
_dc_fks_emit_shared_lightmap_none:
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
_dc_fks_emit_shared_lightmap_eos:
	.long	0xf0000000

	.align 5
	.global _dc_fks_emit_shared_lightmap_keyed
_dc_fks_emit_shared_lightmap_keyed:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15
	fmov.s	fr13,@-r15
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
	add	#10,r6			! (their (u, v) pairs)
	mov.l	r6,@-r15		! @(12,r15)
	mov.l	r7,@-r15		! @(8,r15): wedges
	mov.l	r9,@-r15		! @(4,r15): the next run
	mov.l	@r0,r4			! offset_mask
	tst	r1,r1
	bf	_dc_fks_emit_shared_lightmap_keyed_runs
	bra	_dc_fks_emit_shared_lightmap_keyed_none
	nop
_dc_fks_emit_shared_lightmap_keyed_runs:
	mov.l	r1,@-r15		! @(0,r15): the runs left
	fschg				! SZ=1
_dc_fks_emit_shared_lightmap_keyed_run:
	mov.l	@(4,r15),r9
	mov.l	@r9+,r1			! its first position's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	mov.l	r9,@(4,r15)
	mov.l	@(8,r15),r9
	add	r1,r9			! the GEOM vertices' numbers: wedges bytes on
	extu.w	r2,r2
	tst	r0,r0
	bt/s	_dc_fks_emit_shared_lightmap_keyed_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.b	@r9+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	mov.l	@(12,r15),r8
	add	r0,r8
	mov.w	@r8+,r0
	lds	r0,fpul
	float	fpul,fr12
	mov.w	@r8,r0
	lds	r0,fpul
	float	fpul,fr13
	fmul	fr8,fr12
	fmul	fr9,fr13
	fadd	fr10,fr12
	fadd	fr11,fr13
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	@(4,r6),r7
	mov	r7,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	mov.l	@(r0,r13),r7
	mov.l	r7,@-r3
	mov.l	r8,@-r3
	fmov	dr12,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	pref	@r3
	add	#64,r3
	add	#-1,r1
	add	#-1,r9
_dc_fks_emit_shared_lightmap_keyed_even:
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.b	@r9+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	mov.l	@(12,r15),r8
	add	r0,r8
	mov.w	@r8+,r0
	lds	r0,fpul
	float	fpul,fr12
	mov.w	@r8,r0
	lds	r0,fpul
	float	fpul,fr13
	.align 5
_dc_fks_emit_shared_lightmap_keyed_vertex:
	fmov	@r6+,dr0
	fmul	fr8,fr12
	fmul	fr9,fr13
	fmov	@r6+,dr2
	fadd	fr11,fr13
	mov.l	@(4,r6),r7
	fadd	fr10,fr12
	mov	r7,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	mov.l	@(r0,r13),r7
	mov.b	@r1+,r0
	mov	r5,r6
	and	#127,r0
	mov.l	r7,@-r3
	shll2	r0
	mov.l	r8,@-r3
	fmov	dr12,@-r3
	shll2	r0
	shll	r0
	fmov	dr2,@-r3
	add	r0,r6
	mov.b	@r9+,r0
	fmov	dr0,@-r3
	and	#127,r0
	mov.l	@(12,r15),r8
	shll2	r0
	shll2	r0
	add	r0,r8
	mov.w	@r8+,r0
	lds	r0,fpul
	mov.w	@r8,r0
	float	fpul,fr12
	pref	@r3
	lds	r0,fpul
	add	#64,r3
	float	fpul,fr13
	dt	r2
	bf	_dc_fks_emit_shared_lightmap_keyed_vertex
	fmul	fr8,fr12
	fmul	fr9,fr13
	fadd	fr10,fr12
	fadd	fr11,fr13
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	@(4,r6),r7
	mov	r7,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	mov.l	@(r0,r13),r7
	mov.l	r7,@-r3
	mov.l	r8,@-r3
	fmov	dr12,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	mov.l	_dc_fks_emit_shared_lightmap_keyed_eos,r0
	mov.l	r0,@r3
	pref	@r3
	add	#64,r3
	mov.l	@r15,r0
	dt	r0
	bt/s	_dc_fks_emit_shared_lightmap_keyed_done
	mov.l	r0,@r15
	bra	_dc_fks_emit_shared_lightmap_keyed_run
	nop
_dc_fks_emit_shared_lightmap_keyed_done:
	fschg
	add	#4,r15
_dc_fks_emit_shared_lightmap_keyed_none:
	add	#12,r15
	mov	r3,r0
	add	#-32,r0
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
_dc_fks_emit_shared_lightmap_keyed_eos:
	.long	0xf0000000

	.align 5
	.global _dc_fks_emit_shared_base_20
_dc_fks_emit_shared_base_20:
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
	mov.l	@r10,r10		! (the constants)
	mov.l	@r13,r13
	add	#32,r3
	mov.l	@(4,r4),r1		! the run count
	mov	r4,r6
	add	#68,r6
	mov.l	@r6+,r7			! wedges
	mov.l	@r6,r6			! the records
	add	#6,r6			! (their (u, v) pairs)
	mov.l	r6,@-r15		! @(12,r15)
	mov	r6,r11
	mov.l	r7,@-r15		! @(8,r15): wedges
	mov.l	r9,@-r15		! @(4,r15): the next run
	mov.l	@r0,r4			! offset_mask
	tst	r1,r1
	bf	_dc_fks_emit_shared_base_20_runs
	bra	_dc_fks_emit_shared_base_20_none
	nop
_dc_fks_emit_shared_base_20_runs:
	mov.l	r1,@-r15		! @(0,r15): the runs left
	fschg				! SZ=1
_dc_fks_emit_shared_base_20_run:
	mov.l	@(4,r15),r9
	mov.l	@r9+,r1			! its first position's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	mov.l	r9,@(4,r15)
	mov.l	@(8,r15),r9
	add	r1,r9			! the GEOM vertices' numbers: wedges bytes on
	extu.w	r2,r2
	tst	r0,r0
	bt/s	_dc_fks_emit_shared_base_20_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.b	@r9+,r0
	and	#127,r0
	mov	r0,r14
	shll2	r0
	add	r14,r0
	shll2	r0
	mov	r11,r8
	add	r0,r8
	mov.w	@r8+,r7
	mov.w	@r8,r12
	lds	r7,fpul
	float	fpul,fr4
	lds	r12,fpul
	float	fpul,fr5
	fmul	fr8,fr4
	fmul	fr9,fr5
	fadd	fr10,fr4
	fadd	fr11,fr5
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	r13,@-r3
	mov.l	r10,@-r3
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	pref	@r3
	add	#64,r3
	add	#-1,r1
	add	#-1,r9
_dc_fks_emit_shared_base_20_even:
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.b	@r9+,r0
	and	#127,r0
	mov	r0,r14
	shll2	r0
	add	r14,r0
	shll2	r0
	mov	r11,r8
	add	r0,r8
	mov.w	@r8+,r7
	mov.w	@r8,r12
	.align 5
_dc_fks_emit_shared_base_20_vertex:
	lds	r7,fpul
	mov	r11,r8
	mov.b	@r1+,r0
	fmov	@r6+,dr0
	float	fpul,fr4
	lds	r12,fpul
	and	#127,r0
	fmov	@r6+,dr2
	float	fpul,fr5
	fmul	fr8,fr4
	shll2	r0
	shll2	r0
	mov.l	r13,@-r3
	shll	r0
	fmul	fr9,fr5
	mov	r5,r6
	fadd	fr10,fr4
	add	r0,r6
	mov.b	@r9+,r0
	mov.l	r10,@-r3
	fadd	fr11,fr5
	and	#127,r0
	mov	r0,r14
	shll2	r0
	fmov	dr4,@-r3
	add	r14,r0
	fmov	dr2,@-r3
	shll2	r0
	fmov	dr0,@-r3
	add	r0,r8
	mov.w	@r8+,r7
	pref	@r3
	add	#64,r3
	mov.w	@r8,r12
	dt	r2
	bf	_dc_fks_emit_shared_base_20_vertex
	lds	r7,fpul
	float	fpul,fr4
	lds	r12,fpul
	float	fpul,fr5
	fmul	fr8,fr4
	fmul	fr9,fr5
	fadd	fr10,fr4
	fadd	fr11,fr5
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	r13,@-r3
	mov.l	r10,@-r3
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	mov.l	_dc_fks_emit_shared_base_20_eos,r0
	mov.l	r0,@r3
	pref	@r3
	add	#64,r3
	mov.l	@r15,r0
	dt	r0
	bt/s	_dc_fks_emit_shared_base_20_done
	mov.l	r0,@r15
	bra	_dc_fks_emit_shared_base_20_run
	nop
_dc_fks_emit_shared_base_20_done:
	fschg
	add	#4,r15
_dc_fks_emit_shared_base_20_none:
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
_dc_fks_emit_shared_base_20_eos:
	.long	0xf0000000

	.align 5
	.global _dc_fks_emit_shared_base_keyed_20
_dc_fks_emit_shared_base_keyed_20:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15
	fmov.s	fr13,@-r15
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
	add	#6,r6			! (their (u, v) pairs)
	mov.l	r6,@-r15		! @(12,r15)
	mov.l	r7,@-r15		! @(8,r15): wedges
	mov.l	r9,@-r15		! @(4,r15): the next run
	mov.l	@r0,r4			! offset_mask
	tst	r1,r1
	bf	_dc_fks_emit_shared_base_keyed_20_runs
	bra	_dc_fks_emit_shared_base_keyed_20_none
	nop
_dc_fks_emit_shared_base_keyed_20_runs:
	mov.l	r1,@-r15		! @(0,r15): the runs left
	fschg				! SZ=1
_dc_fks_emit_shared_base_keyed_20_run:
	mov.l	@(4,r15),r9
	mov.l	@r9+,r1			! its first position's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	mov.l	r9,@(4,r15)
	mov.l	@(8,r15),r9
	add	r1,r9			! the GEOM vertices' numbers: wedges bytes on
	extu.w	r2,r2
	tst	r0,r0
	bt/s	_dc_fks_emit_shared_base_keyed_20_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.b	@r9+,r0
	and	#127,r0
	mov	r0,r7
	shll2	r0
	add	r7,r0
	shll2	r0
	mov.l	@(12,r15),r8
	add	r0,r8
	mov.w	@r8+,r0
	lds	r0,fpul
	float	fpul,fr12
	mov.w	@r8,r0
	lds	r0,fpul
	float	fpul,fr13
	fmul	fr8,fr12
	fmul	fr9,fr13
	fadd	fr10,fr12
	fadd	fr11,fr13
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	@(4,r6),r7
	mov	r7,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	mov.l	@(r0,r13),r7
	mov.l	r7,@-r3
	mov.l	r8,@-r3
	fmov	dr12,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	pref	@r3
	add	#64,r3
	add	#-1,r1
	add	#-1,r9
_dc_fks_emit_shared_base_keyed_20_even:
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.b	@r9+,r0
	and	#127,r0
	mov	r0,r7
	shll2	r0
	add	r7,r0
	shll2	r0
	mov.l	@(12,r15),r8
	add	r0,r8
	mov.w	@r8+,r0
	lds	r0,fpul
	float	fpul,fr12
	mov.w	@r8,r0
	lds	r0,fpul
	float	fpul,fr13
	.align 5
_dc_fks_emit_shared_base_keyed_20_vertex:
	fmov	@r6+,dr0
	fmul	fr9,fr13
	fmov	@r6+,dr2
	fadd	fr11,fr13
	mov.l	@(4,r6),r7
	mov	r7,r0
	shld	r11,r0
	fmul	fr8,fr12
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	fadd	fr10,fr12
	mov	r5,r6
	mov.l	@(r0,r13),r7
	mov.b	@r1+,r0
	mov.l	r7,@-r3
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov.l	r8,@-r3
	add	r0,r6
	mov.b	@r9+,r0
	fmov	dr12,@-r3
	and	#127,r0
	mov.l	@(12,r15),r8
	mov	r0,r7
	shll2	r0
	fmov	dr2,@-r3
	add	r7,r0
	shll2	r0
	add	r0,r8
	fmov	dr0,@-r3
	mov.w	@r8+,r0
	pref	@r3
	add	#64,r3
	lds	r0,fpul
	mov.w	@r8,r0
	float	fpul,fr12
	lds	r0,fpul
	float	fpul,fr13
	dt	r2
	bf	_dc_fks_emit_shared_base_keyed_20_vertex
	fmul	fr8,fr12
	fmul	fr9,fr13
	fadd	fr10,fr12
	fadd	fr11,fr13
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	@(4,r6),r7
	mov	r7,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	mov.l	@(r0,r13),r7
	mov.l	r7,@-r3
	mov.l	r8,@-r3
	fmov	dr12,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	mov.l	_dc_fks_emit_shared_base_keyed_20_eos,r0
	mov.l	r0,@r3
	pref	@r3
	add	#64,r3
	mov.l	@r15,r0
	dt	r0
	bt/s	_dc_fks_emit_shared_base_keyed_20_done
	mov.l	r0,@r15
	bra	_dc_fks_emit_shared_base_keyed_20_run
	nop
_dc_fks_emit_shared_base_keyed_20_done:
	fschg
	add	#4,r15
_dc_fks_emit_shared_base_keyed_20_none:
	add	#12,r15
	mov	r3,r0
	add	#-32,r0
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
_dc_fks_emit_shared_base_keyed_20_eos:
	.long	0xf0000000

	.align 5
	.global _dc_fks_emit_shared_lightmap_20
_dc_fks_emit_shared_lightmap_20:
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
	mov.l	@r10,r10		! (the constants)
	mov.l	@r13,r13
	add	#32,r3
	mov.l	@(4,r4),r1		! the run count
	mov	r4,r6
	add	#68,r6
	mov.l	@r6+,r7			! wedges
	mov.l	@r6,r6			! the records
	add	#10,r6			! (their (u, v) pairs)
	mov.l	r6,@-r15		! @(12,r15)
	mov	r6,r11
	mov.l	r7,@-r15		! @(8,r15): wedges
	mov.l	r9,@-r15		! @(4,r15): the next run
	mov.l	@r0,r4			! offset_mask
	tst	r1,r1
	bf	_dc_fks_emit_shared_lightmap_20_runs
	bra	_dc_fks_emit_shared_lightmap_20_none
	nop
_dc_fks_emit_shared_lightmap_20_runs:
	mov.l	r1,@-r15		! @(0,r15): the runs left
	fschg				! SZ=1
_dc_fks_emit_shared_lightmap_20_run:
	mov.l	@(4,r15),r9
	mov.l	@r9+,r1			! its first position's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	mov.l	r9,@(4,r15)
	mov.l	@(8,r15),r9
	add	r1,r9			! the GEOM vertices' numbers: wedges bytes on
	extu.w	r2,r2
	tst	r0,r0
	bt/s	_dc_fks_emit_shared_lightmap_20_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.b	@r9+,r0
	and	#127,r0
	mov	r0,r14
	shll2	r0
	add	r14,r0
	shll2	r0
	mov	r11,r8
	add	r0,r8
	mov.w	@r8+,r7
	mov.w	@r8,r12
	lds	r7,fpul
	float	fpul,fr4
	lds	r12,fpul
	float	fpul,fr5
	fmul	fr8,fr4
	fmul	fr9,fr5
	fadd	fr10,fr4
	fadd	fr11,fr5
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	r13,@-r3
	mov.l	r10,@-r3
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	pref	@r3
	add	#64,r3
	add	#-1,r1
	add	#-1,r9
_dc_fks_emit_shared_lightmap_20_even:
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.b	@r9+,r0
	and	#127,r0
	mov	r0,r14
	shll2	r0
	add	r14,r0
	shll2	r0
	mov	r11,r8
	add	r0,r8
	mov.w	@r8+,r7
	mov.w	@r8,r12
	.align 5
_dc_fks_emit_shared_lightmap_20_vertex:
	lds	r7,fpul
	mov	r11,r8
	mov.b	@r1+,r0
	fmov	@r6+,dr0
	float	fpul,fr4
	lds	r12,fpul
	and	#127,r0
	fmov	@r6+,dr2
	float	fpul,fr5
	fmul	fr8,fr4
	shll2	r0
	shll2	r0
	mov.l	r13,@-r3
	shll	r0
	fmul	fr9,fr5
	mov	r5,r6
	fadd	fr10,fr4
	add	r0,r6
	mov.b	@r9+,r0
	mov.l	r10,@-r3
	fadd	fr11,fr5
	and	#127,r0
	mov	r0,r14
	shll2	r0
	fmov	dr4,@-r3
	add	r14,r0
	fmov	dr2,@-r3
	shll2	r0
	fmov	dr0,@-r3
	add	r0,r8
	mov.w	@r8+,r7
	pref	@r3
	add	#64,r3
	mov.w	@r8,r12
	dt	r2
	bf	_dc_fks_emit_shared_lightmap_20_vertex
	lds	r7,fpul
	float	fpul,fr4
	lds	r12,fpul
	float	fpul,fr5
	fmul	fr8,fr4
	fmul	fr9,fr5
	fadd	fr10,fr4
	fadd	fr11,fr5
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	r13,@-r3
	mov.l	r10,@-r3
	fmov	dr4,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	mov.l	_dc_fks_emit_shared_lightmap_20_eos,r0
	mov.l	r0,@r3
	pref	@r3
	add	#64,r3
	mov.l	@r15,r0
	dt	r0
	bt/s	_dc_fks_emit_shared_lightmap_20_done
	mov.l	r0,@r15
	bra	_dc_fks_emit_shared_lightmap_20_run
	nop
_dc_fks_emit_shared_lightmap_20_done:
	fschg
	add	#4,r15
_dc_fks_emit_shared_lightmap_20_none:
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
_dc_fks_emit_shared_lightmap_20_eos:
	.long	0xf0000000

	.align 5
	.global _dc_fks_emit_shared_lightmap_keyed_20
_dc_fks_emit_shared_lightmap_keyed_20:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15
	fmov.s	fr13,@-r15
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
	add	#10,r6			! (their (u, v) pairs)
	mov.l	r6,@-r15		! @(12,r15)
	mov.l	r7,@-r15		! @(8,r15): wedges
	mov.l	r9,@-r15		! @(4,r15): the next run
	mov.l	@r0,r4			! offset_mask
	tst	r1,r1
	bf	_dc_fks_emit_shared_lightmap_keyed_20_runs
	bra	_dc_fks_emit_shared_lightmap_keyed_20_none
	nop
_dc_fks_emit_shared_lightmap_keyed_20_runs:
	mov.l	r1,@-r15		! @(0,r15): the runs left
	fschg				! SZ=1
_dc_fks_emit_shared_lightmap_keyed_20_run:
	mov.l	@(4,r15),r9
	mov.l	@r9+,r1			! its first position's byte
	mov.w	@r9+,r2			! its count
	mov.w	@r9+,r0			! odd
	mov.l	r9,@(4,r15)
	mov.l	@(8,r15),r9
	add	r1,r9			! the GEOM vertices' numbers: wedges bytes on
	extu.w	r2,r2
	tst	r0,r0
	bt/s	_dc_fks_emit_shared_lightmap_keyed_20_even
	add	#-1,r2			! (the last is written apart)
	/* an odd run: its first vertex once more, not ending the strip */
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.b	@r9+,r0
	and	#127,r0
	mov	r0,r7
	shll2	r0
	add	r7,r0
	shll2	r0
	mov.l	@(12,r15),r8
	add	r0,r8
	mov.w	@r8+,r0
	lds	r0,fpul
	float	fpul,fr12
	mov.w	@r8,r0
	lds	r0,fpul
	float	fpul,fr13
	fmul	fr8,fr12
	fmul	fr9,fr13
	fadd	fr10,fr12
	fadd	fr11,fr13
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	@(4,r6),r7
	mov	r7,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	mov.l	@(r0,r13),r7
	mov.l	r7,@-r3
	mov.l	r8,@-r3
	fmov	dr12,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	pref	@r3
	add	#64,r3
	add	#-1,r1
	add	#-1,r9
_dc_fks_emit_shared_lightmap_keyed_20_even:
	mov.b	@r1+,r0
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r5,r6
	add	r0,r6
	mov.b	@r9+,r0
	and	#127,r0
	mov	r0,r7
	shll2	r0
	add	r7,r0
	shll2	r0
	mov.l	@(12,r15),r8
	add	r0,r8
	mov.w	@r8+,r0
	lds	r0,fpul
	float	fpul,fr12
	mov.w	@r8,r0
	lds	r0,fpul
	float	fpul,fr13
	.align 5
_dc_fks_emit_shared_lightmap_keyed_20_vertex:
	fmov	@r6+,dr0
	fmul	fr9,fr13
	fmov	@r6+,dr2
	fadd	fr11,fr13
	mov.l	@(4,r6),r7
	mov	r7,r0
	shld	r11,r0
	fmul	fr8,fr12
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	fadd	fr10,fr12
	mov	r5,r6
	mov.l	@(r0,r13),r7
	mov.b	@r1+,r0
	mov.l	r7,@-r3
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov.l	r8,@-r3
	add	r0,r6
	mov.b	@r9+,r0
	fmov	dr12,@-r3
	and	#127,r0
	mov.l	@(12,r15),r8
	mov	r0,r7
	shll2	r0
	fmov	dr2,@-r3
	add	r7,r0
	shll2	r0
	add	r0,r8
	fmov	dr0,@-r3
	mov.w	@r8+,r0
	pref	@r3
	add	#64,r3
	lds	r0,fpul
	mov.w	@r8,r0
	float	fpul,fr12
	lds	r0,fpul
	float	fpul,fr13
	dt	r2
	bf	_dc_fks_emit_shared_lightmap_keyed_20_vertex
	fmul	fr8,fr12
	fmul	fr9,fr13
	fadd	fr10,fr12
	fadd	fr11,fr13
	fmov	@r6+,dr0
	fmov	@r6+,dr2
	mov.l	@(4,r6),r7
	mov	r7,r0
	shld	r11,r0
	and	r12,r0
	mov.l	@(r0,r10),r8
	mov	r7,r0
	shld	r14,r0
	and	r4,r0
	mov.l	@(r0,r13),r7
	mov.l	r7,@-r3
	mov.l	r8,@-r3
	fmov	dr12,@-r3
	fmov	dr2,@-r3
	fmov	dr0,@-r3
	mov.l	_dc_fks_emit_shared_lightmap_keyed_20_eos,r0
	mov.l	r0,@r3
	pref	@r3
	add	#64,r3
	mov.l	@r15,r0
	dt	r0
	bt/s	_dc_fks_emit_shared_lightmap_keyed_20_done
	mov.l	r0,@r15
	bra	_dc_fks_emit_shared_lightmap_keyed_20_run
	nop
_dc_fks_emit_shared_lightmap_keyed_20_done:
	fschg
	add	#4,r15
_dc_fks_emit_shared_lightmap_keyed_20_none:
	add	#12,r15
	mov	r3,r0
	add	#-32,r0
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
_dc_fks_emit_shared_lightmap_keyed_20_eos:
	.long	0xf0000000

/* ---------- the front walk (dc_fk_walk_front_two's runs)

dc_fks_walk_front_two(walk, runs): dc_fk_walk_front_two's runs, its
triangle loop software-pipelined by one corner: the next triangle's third
corner (its byte, its record's x, y and outcode) is read while this one is
tested, so r1 is a byte ahead in the loop (one back on leaving it). The
runs' pointer lives on the stack (r5 is the next record) and a run's parity
is its sign's: odd where fr10 is not cull_sign (fr12; the even triangles'),
so r12 holds the next byte and r13 this one's. In the loop's annealed
order: 31 cycles a triangle drawn into an open run under the cache model
(dc_fk_walk_front_two's 40). */

	.align 5
	.global _dc_fks_walk_front_two
_dc_fks_walk_front_two:
	mov.l	r8,@-r15
	mov.l	r9,@-r15
	mov.l	r10,@-r15
	mov.l	r11,@-r15
	mov.l	r12,@-r15
	mov.l	r13,@-r15
	mov.l	r14,@-r15
	fmov.s	fr12,@-r15		! (callee-saved)
	mov.l	r5,@-r15		! @(4,r15): the runs' start
	mov.l	r5,@-r15		! @(0,r15): the next run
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
.Lks_strip:
	cmp/hs	r2,r1
	bf	1f
	bra	.Lks_done
	nop
1:
	mov.b	@r1+,r0			! its first corner
	mov	r0,r13
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r3,r9
	add	r0,r9
	fmov.s	@r9+,fr4
	fmov.s	@r9+,fr5
	mov.l	@(4,r9),r8		! (the outcode at +16: r9 is at +12)
	cmp/pz	r13
	bf	.Lks_strip		! (a sub-strip of one index)
	cmp/hs	r2,r1
	bf	1f
	bra	.Lks_done
	nop
1:
	mov.b	@r1+,r0			! its second
	mov	r0,r13
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r3,r9
	add	r0,r9
	fmov.s	@r9+,fr6
	fmov.s	@r9+,fr7
	mov.l	@(4,r9),r11
	and	r11,r8
	cmp/pz	r13
	bf	.Lks_strip		! (of two)
	mov	#0,r6
	fmov	fr12,fr10
	cmp/hs	r2,r1			! (a last sub-strip without its end bit)
	bt	.Lks_strip
	mov.b	@r1+,r0			! the first triangle's third corner
	mov	r0,r13
	and	#127,r0
	shll2	r0
	shll2	r0
	shll	r0
	mov	r3,r5
	add	r0,r5
	fmov.s	@r5+,fr8
	fmov.s	@r5+,fr9
	mov.l	@(4,r5),r7
	.align 5
.Lks_triangle:
	fmov	fr6,fr0
	mov.b	@r1+,r0
	fsub	fr4,fr0
	fmov	fr7,fr2
	fmov	fr9,fr1
	fsub	fr5,fr2
	fmov	fr8,fr3
	fsub	fr5,fr1
	mov	r0,r12
	fsub	fr4,fr3
	and	#127,r0
	shll2	r0
	fmul	fr1,fr0
	fmul	fr3,fr2
	shll2	r0
	shll	r0
	mov	r3,r5
	add	r0,r5
	mov	r8,r0
	fsub	fr2,fr0
	and	r7,r0
	fmov	fr6,fr4
	mov	r11,r8
	shlr	r4
	fmov	fr7,fr5
	fmul	fr10,fr0
	movt	r9
	and	r7,r8
	tst	#15,r0
	fmov	fr8,fr6
	movt	r0
	and	r0,r9
	fcmp/gt	fr11,fr0
	fmov	fr9,fr7
	fmov.s	@r5+,fr8
	movt	r0
	tst	r6,r6
	not	r0,r0
	and	r0,r9
	movt	r0
	xor	r9,r0
	fmov.s	@r5+,fr9
	tst	r0,r0
	mov	r7,r11
	bt	.Lks_change
.Lks_changed:
	mov.l	@(4,r5),r7
	fneg	fr10
	dt	r14
	bt	.Lks_refill
.Lks_refilled:
	cmp/pz	r13
	mov	r12,r13
	bf	.Lks_last
	cmp/hi	r2,r1
	bf	.Lks_triangle
	/* (the bytes' end: as the sub-strip's) */
.Lks_last:
	add	#-1,r1			! (the next corner's byte, not read)
	tst	r6,r6
	bt	.Lks_strip
	mov.l	@r15,r5
	mov	r1,r0
	sub	r6,r0
	mov.w	r0,@(4,r5)
	add	#8,r5
	bra	.Lks_strip
	mov.l	r5,@r15
.Lks_change:
	mov.l	r5,@-r15		! (the next corner's record)
	mov.l	@(4,r15),r5		! the next run
	tst	r6,r6
	bf	.Lks_close
	mov	r1,r6
	add	#-4,r6			! the run opens at its first corner (r1 a byte ahead)
	mov.l	r6,@r5
	fcmp/eq	fr10,fr12
	movt	r0
	xor	#1,r0			! odd: the sign not the even triangles'
	mov.w	r0,@(6,r5)
	bra	.Lks_changed
	mov.l	@r15+,r5
.Lks_close:
	mov	r1,r0			! the run closes at the last one's last
	add	#-2,r0			! corner: r1 - 3 - first + 1
	sub	r6,r0
	mov.w	r0,@(4,r5)
	add	#8,r5
	mov	#0,r6
	mov.l	r5,@(4,r15)
	bra	.Lks_changed
	mov.l	@r15+,r5
.Lks_refill:
	mov.l	@r10+,r4		! the mask's next word
	bra	.Lks_refilled
	mov	#32,r14
.Lks_done:
	mov.l	@r15+,r5		! (the next run)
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
