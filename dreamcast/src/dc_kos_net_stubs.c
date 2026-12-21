/*
DC_KOS_NET_STUBS.C

The network disc's KOS network without the HIT-0300 LAN adapter's driver
(--network-mp, the LAN menus task; left out for memory on the user's word,
2026-11-03): KOS's hardware.o names the driver's two entry points, which find
no adapter here. The archive's lan_adapter.o is then not in the link (checked
in halo.map): 5.9 KB of the image, which is 5.9 KB of the heap once the base
follows.

The first definition wins at the link (--allow-multiple-definition, and the
archive's members are not pulled for a name already defined).

NOT stubbed, and why (2026-11-10): KOS's IPv6 (net_ipv6, net_ndp, net_icmp6,
net_multicast, 7.6 KB) looked unused, and its calls (net_ipv6_init and the
multicast and NDP inits, net_ipv6_input, net_multicast_check, the checksum
and send) were answered here as KOS would with no IPv6 address. With them
the broadband adapter never came up (Flycast: "bba: link stable", then
"network: no adapter": DHCP did not complete), and the two-Flycast join test
and disc 258's console run went without a network; bisected by build
(--no-stub-ipv6 kept KOS's IPv6 and the adapter came up). The cause is not
found: net_ipv6_init's two net_multicast_add calls program the adapter's
multicast filter, the likeliest. Leave IPv6 in.
*/

int la_init(void)
{
	return -1;
}

void la_shutdown(void)
{
}
