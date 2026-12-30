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
#include "mos/mnet/scratch/scratch.h"

enum {
	NODE_NEXT_DROP,
	NODE_NEXT_IP6_INPUT,
	NODE_NEXT_IP6_ICMP_INPUT,
};

struct esp_decrypt_data {
	struct gcm_key_data key_data; /* first: needs 64-byte alignment */
	IMB_MGR *mgr;
	uint32_t spi; /* network order, compared against the header as-is */
	uint8_t salt[4];
};

/* Hardcoded SA: draft-mcgrew-gcm-test-01, 2nd AES-128 case (spi 0000a5f8, 4-octet seq) */
static const uint32_t hc_spi = 0x0000a5f8;
static const uint8_t hc_key[16] = {0xfe, 0xff, 0xe9, 0x92, 0x86, 0x65, 0x73, 0x1c,
				   0x6d, 0x6a, 0x8f, 0x94, 0x67, 0x30, 0x83, 0x08};
static const uint8_t hc_salt[4] = {0xca, 0xfe, 0xba, 0xbe};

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

		uint32_t cipher_len =
			esp_total - sizeof(struct mnet_esp_header) - 8 /* IV */ - 16 /* ICV */;
		void *cipher_src_without_IV = ((uint8_t *)esp_hdr) + sizeof(struct mnet_esp_header);

		uint8_t *cipher_src = cipher_src_without_IV + 8 /* IV */;

		if (esp_hdr->spi != data->spi) {
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		uint8_t tag[16];
		uint8_t IV[12];

		memcpy(IV, hc_salt, 4);
		memcpy(IV + 4, cipher_src_without_IV, 8);

		struct gcm_context_data ctx_data;
		IMB_AES128_GCM_DEC(data->mgr, &data->key_data, &ctx_data, cipher_src, cipher_src,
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

	struct esp_decrypt_data *data = aligned_alloc(64, sizeof(*data));
	if (!data)
		return -ENOMEM;

	data->mgr = alloc_mb_mgr(0);
	if (!data->mgr) {
		free(data);
		return -ENOMEM;
	}

	init_mb_mgr_auto(data->mgr, NULL);
	if (imb_get_errno(data->mgr) != 0)
		goto err;

	data->spi = mos_htonl(hc_spi);
	memcpy(data->salt, hc_salt, sizeof(data->salt));

	IMB_AES128_GCM_PRE(data->mgr, hc_key, &data->key_data);
	if (imb_get_errno(data->mgr) != 0)
		goto err;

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