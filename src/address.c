/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

ADDRESS.C: see address.h */

#include "address.h"

#include <lwip/dhcp.h>
#include <lwip/dns.h>
#include <lwip/etharp.h>
#include <lwip/mem.h>
#include <lwip/netif.h>
#include <lwip/netifapi.h>
#include <lwip/tcpip.h>
#include <nxdk/configsector.h>
#include <nxdk/net.h>
#include <stdio.h>
#include <windows.h>

extern struct netif *g_pnetif;
static int by_hand;	/* what is in use now is what was put in by hand */
enum { AGAIN = 60 * 1000 };

/* Instead of nxdk's own. That one writes on the picture that XVideoSetFB was told about, n we (have to) give
that one an address that only the video chip can use: one "netif_add failed" n the whole xbox hangs */
void debugPrint(const char *format, ...)
{
	(void)format;
}

err_t nvnetif_init(struct netif *netif);

/* The card said no the first time. Nxdk's start can not be called again then: lwip itself runs already, only
its card is missing. So this is the second half of it, with a new start for the cable before it */
static int card_only(const nxdk_network_config_sector_t *saved)
{
	ip4_addr_t ip = { 0 }, mask = { 0 }, router = { 0 };
	ip_addr_t names = { 0 };

	if (by_hand)
	{
		ip.addr = saved->manual.ip;
		mask.addr = saved->manual.subnetMask;
		router.addr = saved->manual.defaultGateway;
	}
	mem_free(g_pnetif->state);
	g_pnetif->state = 0;
	PhyInitialize(TRUE, NULL);
	if (netifapi_netif_add(g_pnetif, &ip, &mask, &router, NULL, nvnetif_init, tcpip_input) != ERR_OK)
		return 0;
	netifapi_netif_set_default(g_pnetif);
	netifapi_netif_set_up(g_pnetif);
	if (!by_hand)
		netifapi_dhcp_start(g_pnetif);
	if (saved->dhcpFlags & NXDK_NETWORK_CONFIG_MANUAL_DNS)
	{
		names.type = IPADDR_TYPE_V4;
		names.u_addr.ip4.addr = saved->manual.primaryDns;
		if (names.u_addr.ip4.addr)
			dns_setserver(0, &names);
		names.u_addr.ip4.addr = saved->manual.secondaryDns;
		if (names.u_addr.ip4.addr)
			dns_setserver(1, &names);
	}
	return 1;
}

int address_start(void)
{
	nxdk_network_config_sector_t saved;

	if (!nxLoadNetworkConfig(&saved))
		return 0;
	by_hand = !!(saved.dhcpFlags & NXDK_NETWORK_CONFIG_MANUAL_IP);
	return g_pnetif ? card_only(&saved) : nxNetInit(NULL) != -1;
}

int address_there(void)
{
	return g_pnetif && !ip4_addr_isany_val(*netif_ip4_addr(g_pnetif));
}

static int stopped(const volatile long *stop)
{
	return stop && *stop;
}

/* does anybody on the cable have the router's address? */
static int router_there(const volatile long *stop)
{
	struct eth_addr *mac;
	const ip4_addr_t *found;
	ip4_addr_t router = *netif_ip4_gw(g_pnetif);
	int i, there = 0;

	if (ip4_addr_isany_val(router) || !ip4_addr_netcmp(&router, netif_ip4_addr(g_pnetif), netif_ip4_netmask(g_pnetif)))
		return 0;
	/* (the other end may need some seconds after the cable got a signal) */
	for (i = 0; i < 50 && !there && !stopped(stop); i++)
	{
		LOCK_TCPIP_CORE();
		if (i % 5 == 0)
			etharp_request(g_pnetif, &router);
		there = etharp_find_addr(g_pnetif, &router, &mac, &found) >= 0;
		UNLOCK_TCPIP_CORE();
		if (!there)
			Sleep(100);
	}
	return there;
}

void address_check(const volatile long *stop)
{
	ip4_addr_t ip, mask, router;
	ip_addr_t dns[2];
	static DWORD tried;
	int i;

	/* (everything that wants something from the net comes by here, it should not take this long every time) */
	if (!by_hand || !address_there() || (tried && GetTickCount() - tried < AGAIN) || router_there(stop) || stopped(stop))
		return;
	ip = *netif_ip4_addr(g_pnetif);
	mask = *netif_ip4_netmask(g_pnetif);
	router = *netif_ip4_gw(g_pnetif);
	LOCK_TCPIP_CORE();
	for (i = 0; i < 2; i++)
		dns[i] = *dns_getserver((u8_t)i);
	netif_set_addr(g_pnetif, IP4_ADDR_ANY4, IP4_ADDR_ANY4, IP4_ADDR_ANY4);
	dhcp_start(g_pnetif);
	UNLOCK_TCPIP_CORE();
	for (i = 0; i < 150 && !address_there() && !stopped(stop); i++)
		Sleep(100);
	LOCK_TCPIP_CORE();
	if (!ip4_addr_isany_val(*netif_ip4_addr(g_pnetif)))
		by_hand = 0;
	else
	{
		/* nobody gives one out: an xbox n a pc with only a cable between em, both by hand */
		dhcp_release_and_stop(g_pnetif);
		netif_set_addr(g_pnetif, &ip, &mask, &router);
		for (i = 0; i < 2; i++)
			dns_setserver((u8_t)i, &dns[i]);
	}
	UNLOCK_TCPIP_CORE();
	tried = GetTickCount();
}

void address_ask(void)
{
	if (g_pnetif && !by_hand && !address_there())
		netifapi_dhcp_start(g_pnetif);
}

void address_words(char *to, int size)
{
	char ip[16] = "", router[16] = "";

	if (g_pnetif)
	{
		ip4addr_ntoa_r(netif_ip4_addr(g_pnetif), ip, sizeof(ip));
		ip4addr_ntoa_r(netif_ip4_gw(g_pnetif), router, sizeof(router));
	}
	snprintf(to, (size_t)size, "%s, router %s%s", ip, router, by_hand ? ", by hand" : "");
}
