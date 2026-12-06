// SPDX-License-Identifier: BSD-3-Clause
// Replays a pcap out of an interface as fast as possible, looping, for N seconds (root).
// Usage: blast <iface> <pcap> <seconds>

#define _GNU_SOURCE
#include <errno.h>
#include <linux/if_packet.h>
#include <net/ethernet.h>
#include <net/if.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>

#define BATCH 64

struct frame {
	uint8_t *data;
	uint32_t len;
};

static double now(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static struct frame *load(const char *path, uint32_t *n_out)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		perror(path);
		return NULL;
	}

	uint32_t hdr[6];
	if (fread(hdr, sizeof(hdr), 1, f) != 1 ||
	    (hdr[0] != 0xA1B2C3D4 && hdr[0] != 0xA1B23C4D)) {
		fprintf(stderr, "%s: not a little-endian pcap\n", path);
		fclose(f);
		return NULL;
	}

	uint32_t cap = 1024, n = 0;
	struct frame *fr = malloc(cap * sizeof(*fr));
	uint32_t rec[4];
	while (fr && fread(rec, sizeof(rec), 1, f) == 1) {
		if (n == cap) {
			cap *= 2;
			fr = realloc(fr, cap * sizeof(*fr));
			if (!fr)
				break;
		}
		fr[n].len = rec[2];
		fr[n].data = malloc(rec[2]);
		if (!fr[n].data || fread(fr[n].data, rec[2], 1, f) != 1)
			break;
		n++;
	}
	fclose(f);

	*n_out = n;
	return fr;
}

int main(int argc, char **argv)
{
	if (argc != 4) {
		fprintf(stderr, "usage: %s <iface> <pcap> <seconds>\n", argv[0]);
		return 2;
	}

	uint32_t n;
	struct frame *fr = load(argv[2], &n);
	if (!fr || n == 0)
		return 1;

	int fd = socket(AF_PACKET, SOCK_RAW, 0);
	if (fd < 0) {
		perror("socket");
		return 1;
	}

	struct sockaddr_ll sll = {
		.sll_family = AF_PACKET,
		.sll_ifindex = (int)if_nametoindex(argv[1]),
		.sll_halen = ETH_ALEN,
	};
	if (!sll.sll_ifindex || bind(fd, (struct sockaddr *)&sll, sizeof(sll)) < 0) {
		perror(argv[1]);
		return 1;
	}

	int one = 1;
	setsockopt(fd, SOL_PACKET, PACKET_QDISC_BYPASS, &one, sizeof(one));

	struct mmsghdr msgs[BATCH];
	struct iovec iov[BATCH];
	memset(msgs, 0, sizeof(msgs));

	uint64_t sent = 0, full = 0;
	uint32_t next = 0;
	double t0 = now(), deadline = t0 + atof(argv[3]);

	while (now() < deadline) {
		for (int i = 0; i < BATCH; i++) {
			iov[i].iov_base = fr[next].data;
			iov[i].iov_len = fr[next].len;
			msgs[i].msg_hdr.msg_iov = &iov[i];
			msgs[i].msg_hdr.msg_iovlen = 1;
			next = next + 1 == n ? 0 : next + 1;
		}

		int r = sendmmsg(fd, msgs, BATCH, 0);
		if (r < 0) {
			if (errno == ENOBUFS || errno == EAGAIN) {
				full++;
				continue;
			}
			perror("sendmmsg");
			break;
		}
		sent += (uint64_t)r;
	}

	double dt = now() - t0;
	printf("SENT %llu %.3f\n", (unsigned long long)sent, dt);
	fprintf(stderr, "blast: %llu frames in %.2f s (%.2f Mpps offered), %llu full-queue retries\n",
		(unsigned long long)sent, dt, (double)sent / dt / 1e6, (unsigned long long)full);
	return 0;
}
