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
#include "mos/mnet/interface.h"
#include "mos/mnet/ip6/ip6.h"
#include "mos/mnet/ip6/ip6_hdr.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/scratch/scratch.h"

enum {
	NODE_NEXT_DROP,
	NODE_NEXT_IP6_LOOKUP,
};

struct esp_encrypt_data {
	IMB_MGR *mgr;
	struct mnet_ipsec_sad_k_table
		*k_table; /* Contains slow changing keys and precomputed headers */
	struct mnet_ipsec_sad_c_table *c_table; /* Contains rapidly changing counters */
	struct mnet_interface_table *iface_table;
};

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	struct mlib_frame *frame = mlib_frame_pool_get(worker->frame_pool, frame_handle);
	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	struct esp_encrypt_data *data = rte->data;

	uint16_t nexts[MLIB_FRAME_MAX_SIZE];

	for (size_t i = 0; i < frame->count; i++) {
		struct mlib_buffer *buf = mlib_pool_get_buffer(worker->pool, frame->bufs[i]);
		struct mnet_scratch *scratch = mlib_buffer_get_scratch(buf);

		if (scratch->sa_idx >= MNET_IPSEC_SA_MAX_N) {
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		struct mnet_ipsec_sad_k_entry *k_entry =
			mnet_ipsec_sad_k_table_get(data->k_table, scratch->sa_idx);
		struct mnet_ipsec_sad_c_entry *c_entry =
			mnet_ipsec_sad_c_table_get(data->c_table, scratch->sa_idx);

		if (!k_entry || !c_entry) {
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		struct mnet_interface *iface =
			mnet_interface_table_get(data->iface_table, k_entry->tun_ifindex);
		/* Not branching here; at this point, we know for sho that the iface exists (because
		 * ip6-tun-rewrite verified it) */

		/*
		 * Calculating padding length
		 * Basically a shorter, more efficient form of solving for pad_len in equation:
		 *	(data_len + 2 + pad_len) % 4 = 0
		 */
		uint32_t pad_length = (sizeof(struct mnet_esp_trailer) - buf->data_len) & 3;

		void *payload_start = mlib_buffer_get_data(buf);
		uint32_t payload_length = buf->data_len;

		/* Check for bounds */
		if ((buf->data_off + buf->data_len + pad_length + sizeof(struct mnet_esp_trailer) +
		     16 /* ICV */) > (MLIB_BUF_DATA_SIZE + MLIB_BUF_HEADROOM_SIZE)) {
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		/* Filling in padding as 1,2,3,4... as recommended */
		uint8_t *buf_tail = mlib_buffer_get_data_with_offset(buf, buf->data_len);
		for (size_t k = 0; k < pad_length; k++, buf_tail++) {
			*buf_tail = k + 1;
		}

		/* Writing the trailer */
		struct mnet_esp_trailer *esp_trailer =
			mlib_buffer_get_data_with_offset(buf, buf->data_len + pad_length);
		esp_trailer->pad_length = pad_length;
		esp_trailer->next_hdr = MNET_IP_PROTO_IP6;
		buf->data_len += pad_length + sizeof(struct mnet_esp_trailer) + 16 /* ICV */;

		/* Header: read seq number, increase it by 1 and write it back */
		struct mnet_esp_header *esp_header =
			mlib_buffer_prepend_bytes(buf, sizeof(*esp_header) + 8 /* IV */);
		if (!esp_header) {
			/* No more headroom */
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		esp_header->spi = k_entry->spi;

		uint64_t seq_num;
		{
			MOS_RCU_MARK_UNSAFE_OKAY();
			seq_num = MOS_RCU_UNSAFE_LOAD(c_entry->seq_number) + 1;
		}

		esp_header->seq_number = mos_htonl(seq_num);
		MOS_RCU_STORE_RELAXED(c_entry->seq_number, seq_num);

		uint64_t seq_num_nll = mos_htonll(seq_num);

		/* IV = SEQ_N since that's always unique */
		memcpy(esp_header + 1, &seq_num_nll, sizeof(uint64_t));

		/* Initialization Vector: salt(4) concat. seq.number(8) */
		uint8_t IV[12];
		memcpy(IV, k_entry->salt, 4);
		memcpy(IV + 4, &seq_num_nll, sizeof(uint64_t));

		struct gcm_context_data ctx;
		IMB_AES128_GCM_ENC(
			data->mgr, &k_entry->key_data, &ctx, payload_start, payload_start,
			payload_length + pad_length + sizeof(struct mnet_esp_trailer), IV,
			esp_header, sizeof(struct mnet_esp_header), esp_trailer->icv, 16);

		/* After encryption */
		struct mnet_ip6_header *ip6_header =
			mlib_buffer_prepend_bytes(buf, sizeof(*ip6_header));
		if (!ip6_header) {
			/* No more headroom */
			nexts[i] = NODE_NEXT_DROP;
			continue;
		}

		memcpy(ip6_header, &iface->precomputed_ip6_tun_hdr, sizeof(struct mnet_ip6_header));
		ip6_header->next_hdr = MNET_IP_PROTO_ESP;
		ip6_header->payload_len = mos_htons(buf->data_len - sizeof(struct mnet_ip6_header));

		nexts[i] = NODE_NEXT_IP6_LOOKUP;
	}

	return mlib_worker_node_send_to_nexts(worker, this_node_rte_handle, frame->bufs, nexts,
					      frame->count);
}

static int init(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	(void)worker;

	struct esp_encrypt_data *data = malloc(sizeof(*data));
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
	data->iface_table = worker->modules[MNET_WM_IFACE_TABLE];

	MOS_ASSERT(data->k_table != NULL);
	MOS_ASSERT(data->c_table != NULL);
	MOS_ASSERT(data->iface_table != NULL);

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
	struct esp_encrypt_data *data = rte->data;
	if (data) {
		free_mb_mgr(data->mgr);
		free(data);
	}

	return 0;
}

MLIB_NODE_REGISTER(esp_encrypt) = {
	.name = "esp-encrypt",
	.process_frame = process_frame,
	.init = init,
	.deinit = deinit,
	.nexts =
		{
			[NODE_NEXT_DROP] = "drop",
			[NODE_NEXT_IP6_LOOKUP] = "ip6-lookup",
		},
	.type = MLIB_NODE_TYPE_INTERNAL,
};
