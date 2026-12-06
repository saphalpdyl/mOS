#include <errno.h>
#include <stdio.h>
#include <uk/alloc.h>
#include <uk/netbuf.h>
#include <uk/netdev.h>

#include "mos/config.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/graph/worker.h"
#include "uktest/scenarios.h"

#define MACSTR	   "%02x:%02x:%02x:%02x:%02x:%02x"
#define MAC2STR(a) (a)[0], (a)[1], (a)[2], (a)[3], (a)[4], (a)[5]

#define MOS_LOG_ERR(x, ...) fprintf(stderr, x "\n", ##__VA_ARGS__)

static struct mos_config config;
static struct mlib_pool pool;
static struct mlib_worker worker;

int main(int argc, char *argv[])
{
	mos_config_init(&config);

	const char *scenario = argc > 1 ? argv[1] : "end";
	if (mos_uktest_config(&config, scenario) < 0) {
		MOS_LOG_ERR("unknown scenario '%s'", scenario);
		return -EINVAL;
	}

	int err;
	if ((err = mlib_pool_init(&pool, MLIB_POOL_N)) != 0) {
		MOS_LOG_ERR("pool init failed: %d", err);
		return err;
	}
	if ((err = mlib_worker_init(&worker, &pool, &config)) != 0) {
		MOS_LOG_ERR("worker init failed: %d", err);
		return err;
	}

	printf("READY %s\n", scenario);
	fflush(stdout);

	for (;;)
		mlib_worker_run_once(&worker);
}
