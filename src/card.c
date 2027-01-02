/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

CARD.C: see card.h. This is nxdk's own driver, with something behind it that needs to get at its insides */

#ifdef CARD_TEST
/* (make DEV=... with -DCARD_TEST=2: the card says no that many times first) */
#include <xboxkrnl/xboxkrnl.h>
static NTSTATUS no_card(BOOLEAN again, PVOID more)
{
	static int asked;

	return !again && asked++ < CARD_TEST ? STATUS_UNSUCCESSFUL : PhyInitialize(again, more);
}
#define PhyInitialize no_card
#endif
#include "nvnetdrv.c"
#include "card.h"

#include <lwip/netif.h>
#include <stdio.h>

void card_again(int all_over)
{
	if (!g_running)
		return;
	nvnetdrv_irq_disable();
	if (all_over)
	{
		/* its line to us too, not only the cable */
		KeDisconnectInterrupt(&g_interrupt);
		PhyInitialize(TRUE, NULL);
		KeInitializeInterrupt(&g_interrupt, &nvnetdrv_isr, NULL, g_irq, g_irql, LevelSensitive, TRUE);
		KeConnectInterrupt(&g_interrupt);
	}
	/* the same as when the card says that something changed: speed, duplex, n lwip hears about it */
	nvnetdrv_handle_mii_irq(NVREG_MIISTAT_LINKCHANGE, false);
	/* what it wanted to say n nobody heard. That one lets it speak again after it */
	KeInsertQueueDpc(&g_dpcObj, NULL, NULL);
}

int card_words(char *to, int size)
{
	extern struct netif *netif_default;

	return snprintf(to, size, "card: cable %x speed %x duplex %x status %x %x irq %x mask %x control %x in %u out %u waiting %u, lwip says %s", (unsigned)PhyGetLinkState(TRUE), (unsigned)g_linkSpeed,
		(unsigned)reg32(NvRegDuplexMode), (unsigned)reg32(NvRegTransmitterStatus), (unsigned)reg32(NvRegReceiverStatus), (unsigned)reg32(NvRegIrqStatus),
		(unsigned)reg32(NvRegIrqMask), (unsigned)reg32(NvRegTxRxControl), (unsigned)g_rxRingHead, (unsigned)g_txRingHead, (unsigned)g_txPendingCount,
		!netif_default ? "nothing" : netif_is_link_up(netif_default) ? "up" : "down");
}
