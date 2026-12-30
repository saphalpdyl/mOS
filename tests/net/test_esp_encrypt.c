/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

/*
 * esp-encrypt: tools/pcapgen/gen.py (gen_esp_encrypt) sends plain IPv6 to 2001:db8:c::5,
 * routed into tun0 (lko TUN). What leaves pcap0 must be RFC 4303/4106 ESP tunnel mode from
 * 2001:db8::ff to the peer. The test decrypts it itself, so it does not depend on how
 * esp-encrypt picks its IV. Inner packets over tun0's MTU get ICMPv6 Packet Too Big instead.
 */

#include <intel-ipsec-mb.h>
#include <string.h>

#include "mos/mlib/core/buffer.h"
#include "mos/mnet/crypto/ipsec.h"
#include "mos/mnet/endian.h"
#include "mos/mnet/ethernet/ethernet.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/ip6/ip6_hdr.h"
#include "mos/mnet/mnet.h"

#include "test_common.h"
#include "test_pcap_common.h"

#define IN		"/esp_encrypt.pcap"
#define IN_PATH		MOS_TEST_DATA_DIR IN
#define OUT_PATH	MOS_TEST_DATA_DIR "/out" IN
#define IN_MTU		"/esp_encrypt_mtu.pcap"
#define OUT_MTU_PATH	MOS_TEST_DATA_DIR "/out" IN_MTU
/* 1500 (pcap0) - 72 (outer 40, ESP 8, IV 8, ICV 16): inner + 2 must stay <= 1428 */
#define TUN_MTU		1426
#define TUN_IFINDEX	1
#define SA_SLOT		1
#define SA_SPI		(MNET_IPSEC_SA_SPI_BASE + SA_SLOT)
#define ESP_IV_LEN	8
#define ESP_ICV_LEN	16

/* Key/salt: draft-mcgrew-gcm-test-01, 2nd AES-128 case (same as test_esp_decrypt.c) */
static const uint8_t sa_key[16] = {0xfe, 0xff, 0xe9, 0x92, 0x86, 0x65, 0x73, 0x1c,
				   0x6d, 0x6a, 0x8f, 0x94, 0x67, 0x30, 0x83, 0x08};
static const uint8_t sa_salt[4] = {0xca, 0xfe, 0xba, 0xbe};
/* The peer; inside 2001:db8::/32, so the outer packet leaves through pcap0 */
static const mnet_ip6_t peer = {0x20, 0x01, 0x0d, 0xb8, 0, 0x0b, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01};

/*
 * SETUP_CONFIG plus: tun0 (ifindex 1), 2001:db8:c::/48 -> lko 2 {TUN, tun0}, and SA 257 in
 * slot 1. Static config has no tunnel fields yet, so after START_WORKER the tun's outer header
 * and SA binding are written straight into the tables (bind = 0 leaves tun0 without an SA)
 */
#define SETUP_ESP_ENCRYPT(pcap, bind)                                                         \
	SETUP_CONFIG(pcap);                                                                   \
	config.interfaces[1] = (struct mnet_interface_config){                                \
		.name = "tun0", .type = MNET_INTERFACE_TYPE_TUN, .ifindex = TUN_IFINDEX,      \
		.mtu = TUN_MTU};                                                              \
	config.n_interfaces = 2;                                                              \
	lkos[1] = (struct mnet_fib_lko_config_static){.index = TUN_IFINDEX,                   \
						      .next_type = MNET_FIB_LKO_TUN};         \
	config.n_static_lkos = 2;                                                             \
	routes[1] = (struct mnet_fib_route_config_static){                                    \
		.ip6 = {0x20, 0x01, 0x0d, 0xb8, 0x00, 0x0c},                                  \
		.prefix_length = 48,                                                          \
		.fib_index = 0,                                                               \
		.lko_index = 2,                                                               \
	};                                                                                    \
	config.n_static_routes = 2;                                                           \
	struct mnet_ipsec_sad_config_static sas[] = {{.spi = SA_SPI}};                        \
	memcpy(sas[0].key, sa_key, sizeof(sa_key));                                           \
	memcpy(sas[0].salt, sa_salt, sizeof(sa_salt));                                        \
	config.static_ipsec_sas = sas;                                                        \
	config.n_static_ipsec_sas = 1;                                                        \
	START_WORKER();                                                                       \
	CHECK(worker_res == 0);                                                               \
	if (worker_res == 0)                                                                  \
		bind_tun(mctrl->glts_store.modules, bind)

/* What mctrl's iface set (type tun --src --dst) and protect would write */
static void bind_tun(void **modules, int bind)
{
	struct mnet_interface *tun =
		mnet_interface_table_get(modules[MNET_WM_IFACE_TABLE], TUN_IFINDEX);
	struct mnet_ipsec_sad_k_entry *k =
		mnet_ipsec_sad_k_table_get(modules[MNET_WM_IPSEC_SAD_K_TABLE], SA_SLOT);
	CHECK(tun != NULL && k != NULL);
	if (!tun || !k)
		return;

	struct mnet_ip6_header *h = &tun->precomputed_ip6_tun_hdr;
	memset(h, 0, sizeof(*h));
	h->labels = mos_htonl(6u << 28);
	h->next_hdr = MNET_IP_PROTO_ESP;
	h->hop_limit = 64;
	memcpy(h->sa, test_mos_ip6, sizeof(mnet_ip6_t));
	memcpy(h->da, peer, sizeof(mnet_ip6_t));

	if (bind) {
		tun->outbound_SA_slot = SA_SLOT;
		k->tun_ifindex = TUN_IFINDEX;
		k->is_bound = 1;
	}
}

TEST(test_esp_encrypt_tunnel)
{
	SETUP_ESP_ENCRYPT(IN, 1);
	mlib_worker_run_once(&worker);
	CLEANUP_WORKER();

	CHECK(count_pcap_frames(OUT_PATH) == 1);

	struct mlib_buffer in_buf, out_buf;
	if (read_pcap_frame(IN_PATH, 0, &in_buf) != 0 || read_pcap_frame(OUT_PATH, 0, &out_buf) != 0) {
		CHECK(!"can't read the in or out pcap");
		return;
	}

	/* The inner packet as mOS forwarded it: hop limit - 1 */
	uint8_t *inner = (uint8_t *)mlib_buffer_get_data(&in_buf) + sizeof(struct mnet_ethernet_header);
	uint32_t inner_len = in_buf.data_len - sizeof(struct mnet_ethernet_header);
	((struct mnet_ip6_header *)inner)->hop_limit--;

	/* 61-byte inner -> 1 byte of padding -> 64 encrypted */
	uint32_t pad_len = (4 - (inner_len + 2) % 4) % 4;
	uint32_t cipher_len = inner_len + pad_len + sizeof(struct mnet_esp_trailer);
	uint32_t esp_len = sizeof(struct mnet_esp_header) + ESP_IV_LEN + cipher_len + ESP_ICV_LEN;

	CHECK(out_buf.data_len == sizeof(struct mnet_ethernet_header) +
					  sizeof(struct mnet_ip6_header) + esp_len);
	if (out_buf.data_len != sizeof(struct mnet_ethernet_header) +
					sizeof(struct mnet_ip6_header) + esp_len)
		return;

	/* Outer: 2001:db8::ff -> peer, ESP, routed once (64 -> 63) */
	struct mnet_ip6_header *outer = (void *)((uint8_t *)mlib_buffer_get_data(&out_buf) +
						 sizeof(struct mnet_ethernet_header));
	CHECK(mnet_ip6_hdr_get_version(outer) == 6);
	CHECK(outer->next_hdr == MNET_IP_PROTO_ESP);
	CHECK(outer->hop_limit == 63);
	CHECK(mos_ntohs(outer->payload_len) == esp_len);
	CHECK(memcmp(outer->sa, test_mos_ip6, sizeof(mnet_ip6_t)) == 0);
	CHECK(memcmp(outer->da, peer, sizeof(mnet_ip6_t)) == 0);

	/* ESP: our SA, first packet on it */
	struct mnet_esp_header *esp = (void *)(outer + 1);
	CHECK(mos_ntohl(esp->spi) == SA_SPI);
	CHECK(mos_ntohl(esp->seq_number) == 1);

	/* Decrypt it ourselves: nonce = salt || IV, AAD = spi || seq */
	uint8_t *iv = (uint8_t *)(esp + 1);
	uint8_t *cipher = iv + ESP_IV_LEN;
	uint8_t nonce[IMB_GCM_IV_DATA_LEN];
	memcpy(nonce, sa_salt, sizeof(sa_salt));
	memcpy(nonce + sizeof(sa_salt), iv, ESP_IV_LEN);

	IMB_MGR *mgr = alloc_mb_mgr(0);
	CHECK(mgr != NULL);
	if (!mgr)
		return;
	init_mb_mgr_auto(mgr, NULL);

	struct gcm_key_data key_data __attribute__((aligned(64)));
	struct gcm_context_data ctx;
	uint8_t plain[256], tag[ESP_ICV_LEN];
	IMB_AES128_GCM_PRE(mgr, sa_key, &key_data);
	IMB_AES128_GCM_DEC(mgr, &key_data, &ctx, plain, cipher, cipher_len, nonce, esp,
			   sizeof(*esp), tag, sizeof(tag));
	CHECK(imb_get_errno(mgr) == 0);
	free_mb_mgr(mgr);

	CHECK(memcmp(tag, cipher + cipher_len, ESP_ICV_LEN) == 0);

	/* Plaintext: the forwarded inner packet, padding 1, 2, ..., then pad length and 41 */
	CHECK(memcmp(plain, inner, inner_len) == 0);
	for (uint32_t k = 0; k < pad_len; k++)
		CHECK(plain[inner_len + k] == k + 1);
	struct mnet_esp_trailer *trailer = (void *)(plain + inner_len + pad_len);
	CHECK(trailer->pad_length == pad_len);
	CHECK(trailer->next_hdr == MNET_IP_PROTO_IP6);
}

/* tun0 without an outbound SA: nothing leaves */
TEST(test_esp_encrypt_unbound_tun_drops)
{
	SETUP_ESP_ENCRYPT(IN, 0);
	mlib_worker_run_once(&worker);
	CLEANUP_WORKER();

	CHECK(count_pcap_frames(OUT_PATH) == 0);
}

/*
 * esp_encrypt_mtu.pcap: inner 1427 (one over tun0's MTU), then 1426 (exactly at it).
 * The first comes back to the sender as Packet Too Big carrying the MTU, quoting the
 * packet; the second leaves as ESP filling pcap0's 1500 exactly. Order out isn't fixed
 */
TEST(test_esp_encrypt_pkt_too_big)
{
	SETUP_ESP_ENCRYPT(IN_MTU, 1);
	mlib_worker_run_once(&worker);
	CLEANUP_WORKER();

	CHECK(count_pcap_frames(OUT_MTU_PATH) == 2);

	static const mnet_ip6_t inner_da = {0x20, 0x01, 0x0d, 0xb8, 0, 0x0c, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x05};
	uint32_t n_ptb = 0, n_esp = 0;
	struct mlib_buffer buf;
	for (uint32_t i = 0; i < 2; i++) {
		if (read_pcap_frame(OUT_MTU_PATH, i, &buf) != 0) {
			CHECK(!"can't read the out pcap");
			return;
		}

		struct mnet_ip6_header *ip = (void *)((uint8_t *)mlib_buffer_get_data(&buf) +
						      sizeof(struct mnet_ethernet_header));
		if (ip->next_hdr == MNET_IP_PROTO_ESP) {
			/* 1426 + 2 = 1428 encrypted, + 72 = 1500 */
			CHECK(mos_ntohs(ip->payload_len) + sizeof(*ip) == 1500);
			n_esp++;
			continue;
		}

		struct test_icmp6_out o;
		if (test_parse_icmp6_out(&buf, &o) != 0) {
			CHECK(!"frame is neither ESP nor ICMPv6");
			continue;
		}

		/* RFC 4443 3.2: type 2, code 0, the MTU; the error fits in the minimum MTU */
		struct mnet_icmp6_pkt_too_big_header *ptb = (void *)o.icmp;
		CHECK(o.icmp->type == MNET_ICMP6_TYPE_PKT_TOO_BIG);
		CHECK(o.icmp->code == 0);
		CHECK(mos_ntohl(ptb->mtu) == TUN_MTU);
		CHECK(sizeof(*o.ip) + o.icmp_len <= 1280);

		/* It quotes the 1427-byte packet, header first */
		CHECK(o.icmp_len >= sizeof(*ptb) + sizeof(struct mnet_ip6_header));
		const struct mnet_ip6_header *quoted = (void *)((uint8_t *)o.icmp + sizeof(*ptb));
		CHECK(memcmp(quoted->sa, test_sender_ip6, sizeof(mnet_ip6_t)) == 0);
		CHECK(memcmp(quoted->da, inner_da, sizeof(mnet_ip6_t)) == 0);
		CHECK(mos_ntohs(quoted->payload_len) + sizeof(*quoted) == 1427);
		n_ptb++;
	}

	CHECK(n_ptb == 1);
	CHECK(n_esp == 1);
}
