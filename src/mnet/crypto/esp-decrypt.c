/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <intel-ipsec-mb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mos/mlib/core/buffer.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/graph/frame.h"
#include "mos/mlib/graph/node.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/crypto/ipsec.h"
#include "mos/mnet/endian.h"
#include "mos/mnet/ip6/ip6.h"
#include "mos/mnet/ip6/ip6_hdr.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/scratch/scratch.h"

enum {
	NODE_NEXT_DROP,
	NODE_NEXT_IP6_INPUT,
	NODE_NEXT_IP6_ICMP_INPUT,
};

struct esp_decrypt_data {
	IMB_MGR *mgr;
	struct mnet_ipsec_sad_k_table
		*k_table; /* Contains slow changing keys and precomputed headers */
	struct mnet_ipsec_sad_c_table *c_table; /* Contains rapidly changing counters */
};

static uint32_t fetch_k_table(uint32_t spi /* Assumes host order */,
			      struct mnet_ipsec_sad_k_table *k_table,
			      struct mnet_ipsec_sad_k_entry **out_entry)
{
	MOS_ASSERT(out_entry != NULL);

	if (spi > MNET_IPSEC_SA_SPI_BASE && spi < (MNET_IPSEC_SA_MAX_N + MNET_IPSEC_SA_SPI_BASE)) {
		*out_entry = mnet_ipsec_sad_k_table_get(k_table, spi - MNET_IPSEC_SA_SPI_BASE);

		if (*out_entry != NULL && mos_htonl(spi) == (*out_entry)->spi) {
			return spi - MNET_IPSEC_SA_SPI_BASE;
		}
	}

	return mnet_ipsec_sad_k_table_IDX_INVALID;
}

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	struct mlib_frame *frame = mlib_frame_pool_get(worker->frame_pool, frame_handle);
	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	struct esp_decrypt_data *data = rte->data;

	uint16_t nexts[MLIB_FRAME_MAX_SIZE];

	for (size_t i = 0; i < frame->count; i++) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(worker->pool, frame->bufs[i]);
		struct mnet_scratch *scratch = mlib_buffer_get_scratch(buf);

		struct mnet_ip6_header *hdr = mlib_buffer_get_data(buf);
		uint32_t esp_total =
			(sizeof(struct mnet_ip6_header) + mos_ntohs(hdr->payload_len)) -
			scratch->ip6_ext_hdrs.ext_upper_proto;

		struct mnet_esp_header *esp_hdr = mlib_buffer_get_data_with_offset(
			buf, scratch->ip6_ext_hdrs.ext_upper_proto);

		/* Try find the coresponding K-table entry */
		struct mnet_ipsec_sad_k_entry *k_entry = NULL;
		if (fetch_k_table(mos_ntohl(esp_hdr->spi), data->k_table, &k_entry) ==
		    mnet_ipsec_sad_k_table_IDX_INVALID) {
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		/* This SA protects no interface, so this packet is bogus */
		if (!k_entry->is_bound) {
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		buf->rx_if = k_entry->tun_ifindex;

		/* Assumes AES-128-GCM always */
		uint32_t cipher_len =
			esp_total - sizeof(struct mnet_esp_header) - 8 /* IV */ - 16 /* ICV */;
		void *cipher_src_without_IV = ((uint8_t *)esp_hdr) + sizeof(struct mnet_esp_header);

		uint8_t *cipher_src = cipher_src_without_IV + 8 /* IV */;
		uint8_t tag[16];
		uint8_t IV[12];

		memcpy(IV, k_entry->salt, 4);
		memcpy(IV + 4, cipher_src_without_IV, 8);

		struct gcm_context_data ctx_data;
		IMB_AES128_GCM_DEC(data->mgr, &k_entry->key_data, &ctx_data, cipher_src, cipher_src,
				   cipher_len, IV, esp_hdr, sizeof(struct mnet_esp_header), tag,
				   16);
		if (imb_get_errno(data->mgr)) {

			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		/* Go to trailer */
		struct mnet_esp_trailer *trailer =
			(void *)(cipher_src + cipher_len - sizeof(struct mnet_esp_trailer));

		if (memcmp(tag, trailer->icv, sizeof(tag)) != 0) {
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		mlib_buffer_strip_bytes(buf, cipher_src - (uint8_t *)hdr);
		buf->data_len = cipher_len - sizeof(struct mnet_esp_trailer) - trailer->pad_length;

		switch (trailer->next_hdr) {
		case MNET_IP_PROTO_IP6:
			nexts[i] = NODE_NEXT_IP6_INPUT;
			continue;
		case MNET_IP_PROTO_ICMP6:
			nexts[i] = NODE_NEXT_IP6_ICMP_INPUT;
			continue;
		default:
			nexts[i] = NODE_NEXT_DROP;
		}
	}

	return mlib_worker_node_send_to_nexts(worker, this_node_rte_handle, frame->bufs, nexts,
					      frame->count);
}

static int init(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	(void)worker;

	struct esp_decrypt_data *data = malloc(sizeof(*data));
	if (!data)
		return -ENOMEM;

	data->mgr = alloc_mb_mgr(0);
	if (!data->mgr) {
		free(data);
		return -ENOMEM;
	}

	/* Initializes IMB_MGR; this assumes that there is a equivalent manager on
	 * the c-core with the same configuration that uses it when generating SAs */
	init_mb_mgr_auto(data->mgr, NULL);
	if (imb_get_errno(data->mgr) != 0)
		goto err;

	data->k_table = worker->modules[MNET_WM_IPSEC_SAD_K_TABLE];
	data->c_table = worker->modules[MNET_WM_IPSEC_SAD_C_TABLE];

	MOS_ASSERT(data->k_table != NULL);
	MOS_ASSERT(data->c_table != NULL);

	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	rte->data = data;
	return 0;

err:
	free_mb_mgr(data->mgr);
	free(data);
	return -EINVAL;
}

static int deinit(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	(void)worker;

	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	struct esp_decrypt_data *data = rte->data;
	if (data) {
		free_mb_mgr(data->mgr);
		free(data);
	}

	return 0;
}

MLIB_NODE_REGISTER(esp_decrypt) = {
	.name = "esp-decrypt",
	.process_frame = process_frame,
	.init = init,
	.deinit = deinit,
	.nexts =
		{
			[NODE_NEXT_DROP] = "drop",
			[NODE_NEXT_IP6_INPUT] = "ip6-input",
			[NODE_NEXT_IP6_ICMP_INPUT] = "ip6-icmp-input",
		},
	.type = MLIB_NODE_TYPE_INTERNAL,
};