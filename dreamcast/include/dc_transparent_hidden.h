/*
DC_TRANSPARENT_HIDDEN.H

The structure's hidden transparent pieces (phase N44's second design,
an internal note; build.py --transparent-hidden, off):
each transparent material's surfaces joined by shared vertices into units,
and each unit's verdict for a view in two exact stages: its bounding
sphere beyond a side plane of its cluster's portal frustum, or wholly inside
the shadow of one opaque structure polygon (found by a ray, kept while it
holds). A hidden unit's triangles cannot cover a pixel of the view.
*/

#ifndef __HALO_DC_TRANSPARENT_HIDDEN_H
#define __HALO_DC_TRANSPARENT_HIDDEN_H

/* a structure transparent draw's triangles, the view's visible surfaces
[first, first + count) (render.environment_surface_indices): each hidden
triangle's flag set (hidden[k], 0 or 1), and how many; 0 for a draw it
does not know (not one material's chunk, or larger than its room) */
long dc_transparent_hidden(long first, long count, unsigned char *hidden);

/* the largest draw it tests */
#define DC_TRANSPARENT_HIDDEN_DRAW 2048

/* the self-gating (on with the test; build.py --no-transparent-hidden-gate
leaves it out): a view that hid little over its last frames tested (under
a twentieth of its transparent triangles, or under DC_TRANSPARENT_HIDDEN_
GATE_FLOOR a frame) skips the test, drawing every piece, for a number of
frames or until its camera's cluster changes: exact, as a skipped test
leaves nothing out */
#define DC_TRANSPARENT_HIDDEN_GATE_FLOOR 24
extern long dc_transparent_hidden_skip_until[4];
extern long dc_transparent_hidden_skip_cluster[4];

static inline int dc_transparent_hidden_gated(long frame, int view, long cluster)
{
#ifndef HALO_DC_TRANSPARENT_HIDDEN_NO_GATE
	return view >= 0 && view < 4 && frame < dc_transparent_hidden_skip_until[view] &&
		cluster == dc_transparent_hidden_skip_cluster[view];
#else
	(void)frame;
	(void)view;
	(void)cluster;
	return 0;
#endif
}

#endif
