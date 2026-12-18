/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

/*
 * Debug only: dumps the node graph as Graphviz DOT once every node has initialised.
 * Render with: dot -Tsvg mos_graph.dot -o mos_graph.svg
 *
 *   ellipse          INPUT node
 *   red octagon      drop
 *   dashed box       dynamic instance, grouped in a box per template
 *   red border       unreachable: not INPUT and nothing points to it
 *   dashed edge      added at runtime (past the node's static .nexts)
 */

#ifndef NDEBUG

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "mos/mlib/core/log.h"
#include "mos/mlib/graph/node.h"
#include "mos/mlib/graph/worker.h"

#ifndef MLIB_GRAPH_DOT_PATH
#define MLIB_GRAPH_DOT_PATH "mos_graph.dot"
#endif

static uint32_t count_static_nexts(const struct mlib_node *node)
{
	uint32_t n = 0;
	while (n < MLIB_NODE_MAX_NEXT && node->nexts[n])
		n++;
	return n;
}

/* reached[i] = some rte has an edge to rtes[i] */
static void mark_reached(const struct mlib_worker *worker, bool *reached)
{
	for (uint32_t i = 0; i < worker->n_rtes; i++) {
		const struct mlib_rte *rte = &worker->rtes[i];
		for (uint32_t k = 0; k < rte->n_nexts; k++) {
			ptrdiff_t idx = mlib_get_rte(rte->nexts[k]) - worker->rtes;
			if (idx >= 0 && (uint32_t)idx < worker->n_rtes)
				reached[idx] = true;
		}
	}
}

static void emit_node(FILE *f, const struct mlib_rte *rte, bool reached, const char *indent)
{
	const struct mlib_node *node = mlib_get_node(rte->this_node_reg);
	const char *shape = "box";
	const char *style = "solid";
	const char *fill = "";

	if (mlib_node_is_input(node)) {
		shape = "ellipse";
		style = "filled";
		fill = ", fillcolor=\"#dbeafe\"";
	} else if (strcmp(rte->name, "drop") == 0) {
		shape = "octagon";
		style = "filled";
		fill = ", fillcolor=\"#fecaca\", color=\"#b91c1c\"";
	}
	/* Dynamic instance; keep the input fill */
	if (mlib_node_is_template(node) && !rte->standalone)
		style = mlib_node_is_input(node) ? "\"filled,dashed\"" : "dashed";

	bool unreachable = !reached && !mlib_node_is_input(node);

	fprintf(f, "%s\"%s\" [shape=%s, style=%s%s", indent, rte->name, shape, style, fill);
	if (unreachable)
		fprintf(f, ", color=\"#dc2626\", penwidth=2, label=\"%s\\n(unreachable)\"",
			rte->name);
	fprintf(f, "];\n");
}

static int dump_graph_dot(struct mlib_worker *worker)
{
	FILE *f = fopen(MLIB_GRAPH_DOT_PATH, "w");
	if (!f) {
		/* Debug aid; never fail init over it */
		MLIB_LOG_WARN("can't open %s for the graph dump", MLIB_GRAPH_DOT_PATH);
		return 0;
	}

	bool reached[MLIB_WORKER_MAX_RTES] = {0};
	mark_reached(worker, reached);

	fprintf(f, "digraph mos {\n\trankdir=LR;\n"
		   "\tgraph [fontname=\"monospace\"];\n"
		   "\tnode [shape=box, fontname=\"monospace\"];\n"
		   "\tedge [fontname=\"monospace\"];\n");

	/* Static nodes */
	for (uint32_t i = 0; i < worker->n_rtes; i++) {
		const struct mlib_rte *rte = &worker->rtes[i];
		if (!mlib_node_is_template(mlib_get_node(rte->this_node_reg)) || rte->standalone)
			emit_node(f, rte, reached[i], "\t");
	}

	/* One box per template, holding all of its instances */
	for (uint32_t i = 0; i < worker->n_rtes; i++) {
		const struct mlib_node *tmpl = mlib_get_node(worker->rtes[i].this_node_reg);
		if (!mlib_node_is_template(tmpl) || worker->rtes[i].standalone)
			continue;

		/* First instance of this template only */
		bool seen = false;
		for (uint32_t j = 0; j < i && !seen; j++)
			seen = mlib_get_node(worker->rtes[j].this_node_reg) == tmpl &&
			       !worker->rtes[j].standalone;
		if (seen)
			continue;

		fprintf(f,
			"\tsubgraph cluster_%u "
			"{\n\t\tlabel=\"%s*\";\n\t\tstyle=\"rounded,dashed\";\n"
			"\t\tcolor=\"#6b7280\";\n",
			i, tmpl->name);
		for (uint32_t j = i; j < worker->n_rtes; j++) {
			if (mlib_get_node(worker->rtes[j].this_node_reg) == tmpl &&
			    !worker->rtes[j].standalone)
				emit_node(f, &worker->rtes[j], reached[j], "\t\t");
		}
		fprintf(f, "\t}\n");
	}

	/* Edges; label = edge index local to the source node */
	for (uint32_t i = 0; i < worker->n_rtes; i++) {
		const struct mlib_rte *rte = &worker->rtes[i];
		uint32_t n_static = count_static_nexts(mlib_get_node(rte->this_node_reg));

		for (uint32_t k = 0; k < rte->n_nexts; k++) {
			const struct mlib_rte *next = mlib_get_rte(rte->nexts[k]);
			fprintf(f, "\t\"%s\" -> \"%s\" [label=\"%u\"%s];\n", rte->name, next->name,
				k, k < n_static ? "" : ", style=dashed");
		}
	}

	fprintf(f, "}\n");
	fclose(f);

	return 0;
}

MLIB_WORKER_INIT_FUNCTION(mlib_graph_dot) = {
	.init = dump_graph_dot,
	.name = "mlib_graph_dot",
	/* After node inits, so edges they add (e.g. rewrite -> interface-tx@) show up */
	.hook = MLIB_WORKER_INIT_HOOK_POST_INIT,
};

#endif /* NDEBUG */
