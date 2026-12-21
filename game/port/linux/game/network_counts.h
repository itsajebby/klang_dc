/*
network_counts.h
port: (phase ND, 2026-11-16) the network tables' high-water lines: one "network: NAME peak N of LIMIT" line each time a
table's most in a tick (or at once) rises, and one line for a refusal (the first, then each 256th). Built when the
network disc is (build.py, HALO_DC_NET_COUNTS), so a fight's log shows what bounds each table the diet shrank
(dreamcast/tools/fightheap.py reads them). Nothing the network sends depends on them.
*/

#ifndef __NETWORK_COUNTS_H
#define __NETWORK_COUNTS_H

#if defined(HALO_DC_NET_COUNTS)
void platform_log(char const *format, ...);

#define NET_PEAK(name, value, limit) \
	do \
	{ \
		static long net_peak_; \
		long net_value_ = (long)(value); \
		if (net_value_ > net_peak_) \
		{ \
			net_peak_ = net_value_; \
			platform_log("network: %s peak %ld of %ld", name, net_peak_, (long)(limit)); \
		} \
	} while (0)

#define NET_REFUSED(name) \
	do \
	{ \
		static long net_refused_; \
		if (!(net_refused_++ & 255)) \
			platform_log("network: %s FULL: %ld refused", name, net_refused_); \
	} while (0)
#else
#define NET_PEAK(name, value, limit) ((void)0)
#define NET_REFUSED(name) ((void)0)
#endif

#endif
