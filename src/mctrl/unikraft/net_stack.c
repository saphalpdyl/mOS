/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mctrl/net_stack.h"

#include <endian.h>
#include <errno.h>
#include <lwip/netif.h>
#include <lwip/tcp.h>
#include <lwip/timeouts.h>
#include <netif/uknetdev.h>
#include <stdint.h>
#include <string.h>
#include <uk/netdev.h>

#include "mos/mctrl/lifecycle.h"
#include "mos/mctrl/mctrl.h"
#include "mos/mlib/core/log.h"

#include "stdio.h"

#define MCTRL_PORT	7600
#define MCTRL_CONN_BUF	16384
#define MCTRL_REPLY_BUF 16384

struct mctrl_conn {
	struct tcp_pcb *pcb;
	uint8_t buf[MCTRL_CONN_BUF];
	uint32_t len;
};

static struct netif *ctrl_nif;
static struct mctrl_conn conn;
static struct mctrl_instance *mctrl;
static uint8_t reply[MCTRL_REPLY_BUF];

static void conn_close(struct mctrl_conn *c)
{
	tcp_arg(c->pcb, NULL);
	tcp_recv(c->pcb, NULL);
	tcp_err(c->pcb, NULL);

	if (tcp_close(c->pcb) != ERR_OK) {
		tcp_abort(c->pcb);
	}

	c->pcb = NULL;
	c->len = 0;
}

static int send_reply(struct mctrl_conn *c, const uint8_t *msg, uint32_t len)
{
	uint8_t prefix[4] = {
		len >> 24,
		len >> 16,
		len >> 8,
		len,
	};

	if (tcp_write(c->pcb, prefix, 4, TCP_WRITE_FLAG_COPY) != ERR_OK ||
	    tcp_write(c->pcb, msg, len, TCP_WRITE_FLAG_COPY) != ERR_OK) {
		return -ENOBUFS;
	}

	tcp_output(c->pcb);
	return 0;
}

static int process_buffer(struct mctrl_conn *c)
{
	while (c->len >= 4) {
		uint32_t n = (uint32_t)c->buf[0] << 24 | (uint32_t)c->buf[1] << 16 |
			     (uint32_t)c->buf[2] << 8 | c->buf[3];
		if (n > sizeof(c->buf) - 4) {
			return -EMSGSIZE;
		}

		if (c->len < 4 + n) {
			return 0;
		}

		int reply_len = mctrl_handle_request(mctrl, c->buf + 4, n, reply, sizeof(reply));
		if (reply_len < 0)
			return reply_len;

		if (send_reply(c, reply, (uint32_t)reply_len) < 0) {
			return -ENOBUFS;
		}

		memmove(c->buf, c->buf + 4 + n, c->len - 4 - n);
		c->len -= 4 + n;
	}

	return 0;
}

static err_t on_recv(void *arg, struct tcp_pcb *tpcb, struct pbuf *p, err_t err)
{
	struct mctrl_conn *c = arg;

	if (!p) {
		conn_close(c);
		return ERR_OK;
	}

	if (err != ERR_OK) {
		pbuf_free(p);
		return err;
	}

	if (p->tot_len > sizeof(c->buf) - c->len) {
		MLIB_LOG_ERR("mctrl: request too big, dropping client");
		pbuf_free(p);
		conn_close(c);
		return ERR_OK;
	}

	pbuf_copy_partial(p, c->buf + c->len, p->tot_len, 0);
	c->len += p->tot_len;
	tcp_recved(tpcb, p->tot_len);
	pbuf_free(p);

	int res = process_buffer(c);
	if (res < 0) {
		MLIB_LOG_ERR("mctrl: failed to process buffer (%d), dropping client", res);
		conn_close(c);
	}

	return ERR_OK;
}

static void on_err(void *arg, err_t err)
{
	struct mctrl_conn *c = arg;

	MLIB_LOG_ERR("mctrl: client connection err: %d", err);
	c->pcb = NULL;
	c->len = 0;
}

static err_t on_accept(void *arg, struct tcp_pcb *newpcb, err_t err)
{
	(void)arg;

	if (err != ERR_OK || !newpcb) {
		return ERR_VAL;
	}

	if (conn.pcb) {
		tcp_abort(newpcb);
		return ERR_ABRT;
	}

	conn.pcb = newpcb;
	conn.len = 0;
	tcp_arg(newpcb, &conn);
	tcp_recv(newpcb, on_recv);
	tcp_err(newpcb, on_err);

	return err;
}

static struct mnet_interface_config detected_interfaces[MNET_MAX_INTERFACES] = {0};
static char backend_args[MNET_MAX_INTERFACES][16];
static char interface_names[MNET_MAX_INTERFACES][16];
static uint32_t n_detected_interfaces = 0;
static mnet_ip6_t iface_addrs[] = {
	{0xfe, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xfe, 0, 0, 0x02},
	{0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff},
};

int mctrl_net_init(unsigned int dev_id)
{
	struct uk_netdev *dev = uk_netdev_get(dev_id);
	if (!dev) {
		return -ENODEV;
	}

	ip4_addr_t ip, mask, gw;
	IP4_ADDR(&ip, 10, 99, 0, 2);
	IP4_ADDR(&mask, 255, 255, 255, 0);
	IP4_ADDR(&gw, 10, 99, 0, 8);

	if (uk_netdev_probe(dev) < 0) {
		return -EINVAL;
	}

	ctrl_nif = uknetdev_addif(dev, &ip, &mask, &gw, "mctrl");
	if (!ctrl_nif)
		return -EIO;

	netif_set_default(ctrl_nif);
	netif_set_up(ctrl_nif);

	/* Remember that device_id=0 passed to uk_netdev_get(....) is the control interface. It's
	 * okay for the interface config array to be 0-indexed, but it has to be i+1 when
	 * interfacing with uknetdev itself.
	 */
	for (int i = 0; i < uk_netdev_count() - 1; i++) {
		snprintf(interface_names[i], sizeof(interface_names[i]), "Ethernet/%d", i + 1);
		snprintf(backend_args[i], sizeof(backend_args[i]), "dev=%d", i + 1);

		MLIB_LOG_INFO("found port interface=%s at dev_id=%d", interface_names[i], i + 1);

		detected_interfaces[i] = (struct mnet_interface_config){
			.type = MNET_INTERFACE_TYPE_PORT,
			.backend = "uknetdev",
			.ifindex = i + 1,
			.name = interface_names[i],
			.backend_args = backend_args[i],
			.ip6_addrs = iface_addrs,
			.n_ip6_addrs = 2,
			.is_adv = 1,
		};

		n_detected_interfaces++;
	}

	return 0;
}

struct mnet_interface_config *mnet_net_get_detected_interfaces()
{
	return detected_interfaces;
}

uint32_t mnet_net_get_detected_interfaces_count()
{
	return n_detected_interfaces;
}

int mctrl_net_setup_listener(struct mctrl_instance *instance)
{
	if (!instance)
		return -EINVAL;
	mctrl = instance;

	struct tcp_pcb *pcb = tcp_new();
	if (!pcb)
		return -ENOMEM;

	if (tcp_bind(pcb, IP_ANY_TYPE, 7600) != ERR_OK) {
		tcp_close(pcb);
		return -EADDRINUSE;
	}

	struct tcp_pcb *listener = tcp_listen_with_backlog(pcb, 1);
	if (!listener) {
		tcp_close(pcb);
		return -ENOMEM;
	}

	tcp_accept(listener, on_accept);
	return 0;
}

void mctrl_net_poll(void)
{
	uknetdev_poll(ctrl_nif);
	sys_check_timeouts();
}
