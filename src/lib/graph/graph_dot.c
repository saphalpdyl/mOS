/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

/*
 * Debug only: dumps the node graph as Graphviz DOT once the edges are linked.
 * Render with: dot -Tsvg mos_graph.dot -o mos_graph.svg
 */

#ifndef NDEBUG

#include <stdio.h>

#include "mos/lib/core/log.h"
#include "mos/lib/graph/node.h"
#include "mos/lib/graph/worker.h"

#ifndef MLIB_GRAPH_DOT_PATH
#define MLIB_GRAPH_DOT_PATH "mos_graph.dot"
#endif

static int dump_graph_dot(struct mlib_worker *worker)
{
	FILE *f = fopen(MLIB_GRAPH_DOT_PATH, "w");
	if (!f) {
		/* Debug aid; never fail init over it */
		MLIB_LOG_WARN("can't open %s for the graph dump", MLIB_GRAPH_DOT_PATH);
		return 0;
	}

	fprintf(f, "digraph mos {\n\trankdir=LR;\n\tnode [shape=box];\n");

	for (uint32_t i = 0; i < worker->n_rtes; i++) {
		const struct mlib_rte *rte = &worker->rtes[i];
		const struct mlib_node *node = mlib_get_node(rte->this_node_reg);

		if (node->type == MLIB_NODE_TYPE_INPUT)
			fprintf(f, "\t\"%s\" [shape=ellipse];\n", node->name);

		/* Label = edge index local to this node */
		for (uint32_t k = 0; k < rte->n_nexts; k++) {
			const struct mlib_node *next =
				mlib_get_node(mlib_get_rte(rte->nexts[k])->this_node_reg);
			fprintf(f, "\t\"%s\" -> \"%s\" [label=\"%u\"];\n", node->name, next->name,
				k);
		}
	}

	fprintf(f, "}\n");
	fclose(f);

	return 0;
}

MLIB_WORKER_INIT_FUNCTION(mlib_graph_dot) = {
	.init = dump_graph_dot,
	.name = "mlib_graph_dot",
	.hook = MLIB_WORKER_INIT_HOOK_POST_LINK_PASS,
};

#endif /* NDEBUG */
