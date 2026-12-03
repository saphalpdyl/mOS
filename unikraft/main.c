#include <stdint.h>
#include <stdio.h>

#include "mos/lib/core/buffer_pool.h"
#include "mos/lib/graph/worker.h"

static struct mlib_pool pool;
static struct mlib_worker worker;

int main(void)
{
	if (mlib_pool_init(&pool, 1024) != 0) {
		printf("pool init failed\n");
		return 1;
	}

	int res = mlib_worker_init(&worker, &pool, NULL);
	printf("worker init: %d, rtes: %u\n", res, worker.n_rtes);
	for (uint32_t i = 0; i < worker.n_rtes; i++)
		printf("  %s\n", worker.rtes[i].name);

	return 0;
}