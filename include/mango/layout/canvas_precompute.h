#pragma once
#include "mango/common/types.h"
#include "mango/layout/canvas_pack.h"
#include <stdbool.h>

// background precompute for cascade and auto placement (canvas_precompute, on
// by default) the packing search is O(n^2) per candidate so a worker thread
// keeps the answers ready instead of running on keypress or window map it keeps
// - the final cascade positions for each cluster and for everything: packing,
//   centring, keeping clear of other clusters, mirroring and same size matching
// - the packing alone, which only depends on sizes, so it still answers when
//   positions have just changed
// - the best spot for a new window beside each visible window
// users take the cached answer if it matches the current state and compute it
// right there if not, the same as with the option off

// called at the end of every canvas() arrange
// snapshots the cluster and hands it to the worker if its different from the
// last one
void canvas_precompute_note(Monitor *m);

// fills out[i] with the final cascade positions, mirroring and same size
// matching included, if nothing moved since they were worked out
bool canvas_precompute_cascade(Monitor *m, Client **list, int n, pack_rect *out,
							   bool all);

// fills out[i] (indexed like list, one cluster or everything for scope all)
// with the cached cascade arrangement if its current same windows sizes cluster
// split and scope
bool canvas_precompute_packed(Monitor *m, Client **list, int n, pack_rect *out,
							  bool all);

// cached best spot for a new w x h window beside anchor, ignoring exclude (the
// window being placed) if its current
bool canvas_precompute_spot(Monitor *m, Client *exclude, Client *anchor,
							double w, double h, double *x, double *y);
