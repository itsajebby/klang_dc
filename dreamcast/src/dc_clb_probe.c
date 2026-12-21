/*
DC_CLB_PROBE.C

port: PROBE, phase CLB (an internal note): build.py
--probe-define HALO_DC_PROBE_CLB, never in a play or shipping build. On the
console, main b9d93171's image runs some fights at about 78 ms a frame and
then, from some frame on, at twice that on every line, on game state
identical to Flycast's; a probe that moved the image's layout did not climb.
So this probe leaves the layout alone: every address of the game's keeps its
value modulo 16 KB (the operand cache's size, twice the instruction
cache's), so both caches see the same sets.

- Built without LTO (build.py), so the game's LTO object is the same; its
  code (.clb_text) and read-only data go in a 16 KB block at .text's end, and its
  .bss in a 16 KB block after all of .bss (build.py's linker script): the
  game's .rodata, .data, .bss and heap each move by a multiple of 16 KB.
- No call from the game's code, no reference to a game symbol and no KOS
  function the image did not already link: a constructor puts the census
  in front of each handled interrupt and exception code, and an atexit
  handler.
- The census (each such interrupt and exception, before its own handler)
  counts, in 4 s periods: which thread the interrupt found running (TMU0's
  100 Hz scheduler tick is a fair sample) with the last PC it found it at,
  and the interrupt's code; and the watch on the input thread's event handle
  and a canary (below).
- At the program's end (exit), "clb:" lines: a line a period and the
  threads' table (label, priority, state, CPU ms, PC).
*/

#ifdef HALO_DC_PROBE_CLB

#include <kos.h>
#include <arch/irq.h>
#include <dc/dcload.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* (every function in .clb_text: build.py's block at .text's end) */
#define CLB __attribute__((section(".clb_text"), noinline))

#define PERIOD_MS 5000
#define PERIODS 48
#define TIDS 32
#define CODES 16

struct period
{
	uint16_t tid[TIDS];
	uint16_t code[CODES];
	uint32_t pc[TIDS];
};

static struct period periods[PERIODS];
static uint8_t code_slot[128]; /* (evt >> 5)'s slot + 1, 0: none yet */
static uint16_t slot_code[CODES];
static int slots;
static uint64_t start_ms;
static uint32_t past_end;

/* ---------- the watch (phase CLB, 2026-11-26): the input thread's update event. Its handle, read by
input_keyboard_thread's WaitForSingleObject, stopped reading as a handle in the climbing runs, so the wait failed at
once and the thread spun at the game's priority. WATCH is &input_globals.update_event_handle in this image:
b9d93171's 0x8c34ab2c + 0x228, + 0x4000 for the probe's 16 KB of code (input_xbox.c; dc_clb_probe.c's own layout).
(A UBC break on these writes lost the console on 2026-11-26, 22:37: not used.) At each census, the pointer and its handle's first words are compared with what they were once valid; the first
change is kept with the 64 bytes around each, the thread running and every DMA channel's registers. A canary of 2 KB
in the probe's own .bss (where a stray write landed on 2026-11-26) is checked 128 bytes a census */
#ifndef CLB_WATCH
#define CLB_WATCH 0x8c34ed54UL
#endif
#define HANDLE_SIGNATURE 0x686e646cUL /* xbox_kernel.c's 'hndl' */
#define CANARY_WORDS 512
#define CANARY(i) (0xc1b00000UL ^ ((uint32_t)(i) * 2654435761UL))
static uint32_t canary[CANARY_WORDS];
static int canary_ready, canary_at, canary_hits;
static struct
{
	int state; /* 0 not yet valid, 1 armed, 2 fired */
	uint32_t pointer, before[16], after[16], slot_before[16], slot_after[16];
	uint32_t ms, tid, pc, dma[40];
} watch;
struct canary_hit
{
	uint32_t ms, address, tid, pc, words[8], dma[40];
};
static struct canary_hit canary_hit[2];

#define DMA_REGISTERS 40
static const uint32_t dma_addresses[DMA_REGISTERS] =
{
	/* the SH-4's DMAC: SAR, DAR, DMATCR, CHCR of channels 0-3, DMAOR */
	0xffa00000, 0xffa00004, 0xffa00008, 0xffa0000c, 0xffa00010, 0xffa00014, 0xffa00018, 0xffa0001c,
	0xffa00020, 0xffa00024, 0xffa00028, 0xffa0002c, 0xffa00030, 0xffa00034, 0xffa00038, 0xffa0003c, 0xffa00040,
	/* Holly: ch2 (TA) start address, length, start; Maple's table address, enable, start */
	0xa05f6800, 0xa05f6804, 0xa05f6808, 0xa05f6c04, 0xa05f6c14, 0xa05f6c18,
	/* GD-ROM: start address, length, direction, enable, start, address and length so far */
	0xa05f7404, 0xa05f7408, 0xa05f740c, 0xa05f7414, 0xa05f7418, 0xa05f74f4, 0xa05f74f8,
	/* G2's AICA channel: G2 address, SH-4 address, length, enable, start */
	0xa05f7800, 0xa05f7804, 0xa05f7808, 0xa05f7814, 0xa05f7818,
	/* PVR-DMA: PVR address, SH-4 address, length, start */
	0xa05f7c00, 0xa05f7c04, 0xa05f7c08, 0xa05f7c18,
};

CLB static void dma_copy(uint32_t *to)
{
	int k;

	for (k = 0; k < DMA_REGISTERS; k++)
		to[k] = *(volatile uint32_t *)dma_addresses[k];
}

CLB static void watch_check(uint32_t ms, kthread_t *running, irq_context_t *context)
{
	uint32_t pointer = *(volatile uint32_t *)CLB_WATCH;
	int k;

	if (watch.state == 0)
	{
		if (pointer >= 0x8c010000UL && pointer < 0x8d000000UL && !(pointer & 3) &&
			*(volatile uint32_t *)pointer == HANDLE_SIGNATURE)
		{
			watch.pointer = pointer;
			for (k = 0; k < 16; k++)
			{
				watch.before[k] = ((volatile uint32_t *)(pointer - 16))[k];
				watch.slot_before[k] = ((volatile uint32_t *)(CLB_WATCH - 32))[k];
			}
			watch.ms = ms;
			watch.state = 1;
		}
	}
	else if (watch.state == 1)
	{
		if (pointer != watch.pointer || *(volatile uint32_t *)watch.pointer != HANDLE_SIGNATURE ||
			((volatile uint32_t *)watch.pointer)[1] != watch.before[5])
		{
			for (k = 0; k < 16; k++)
			{
				watch.after[k] = ((volatile uint32_t *)(watch.pointer - 16))[k];
				watch.slot_after[k] = ((volatile uint32_t *)(CLB_WATCH - 32))[k];
			}
			watch.ms = ms;
			watch.tid = running ? (uint32_t)running->tid : 0;
			watch.pc = context ? context->pc : 0;
			dma_copy(watch.dma);
			watch.state = 2;
		}
	}
	if (!canary_ready)
		return;
	for (k = 0; k < 32; k++, canary_at = (canary_at + 1) % CANARY_WORDS)
		if (canary[canary_at] != CANARY(canary_at))
		{
			if (canary_hits < 2)
			{
				struct canary_hit *hit = &canary_hit[canary_hits];
				int first = canary_at & ~7, j;

				hit->ms = ms;
				hit->address = (uint32_t)(uintptr_t)&canary[canary_at];
				hit->tid = running ? (uint32_t)running->tid : 0;
				hit->pc = context ? context->pc : 0;
				for (j = 0; j < 8; j++)
					hit->words[j] = canary[(first + j) % CANARY_WORDS];
				dma_copy(hit->dma);
			}
			canary_hits++;
			/* (put back: a hit is counted once) */
			canary[canary_at] = CANARY(canary_at);
		}
}

/* (each handled code's own handler, which census calls after counting) */
static irq_cb_t chained[128];

CLB static void census(irq_t code, irq_context_t *context, void *data)
{
	irq_cb_t const *own = &chained[(uintptr_t)data & 127];

	uint32_t index = (uint32_t)(timer_ms_gettime64() - start_ms) / PERIOD_MS;
	struct period *p;
	kthread_t *running = thd_current;
	int slot;

	watch_check((uint32_t)(timer_ms_gettime64() - start_ms), running, context);
	if (index >= PERIODS)
	{
		past_end++;
		if (own->hdl)
			own->hdl(code, context, own->data);
		return;
	}
	p = &periods[index];
	if (running && running->tid < TIDS)
	{
		p->tid[running->tid]++;
		p->pc[running->tid] = context ? context->pc : 0;
	}
	slot = code_slot[(code >> 5) & 127];
	if (!slot && slots < CODES)
	{
		slot_code[slots] = (uint16_t)code;
		code_slot[(code >> 5) & 127] = (uint8_t)(++slots);
		slot = slots;
	}
	if (slot)
		p->code[slot - 1]++;
	if (own->hdl)
		own->hdl(code, context, own->data);
}

static char *out;
static int out_length, out_room;

static void put(const char *format, ...) __attribute__((format(printf, 1, 2)));

#include <stdarg.h>
CLB static void put(const char *format, ...)
{
	va_list arguments;
	int n;

	if (!out || out_length >= out_room - 1)
		return;
	va_start(arguments, format);
	n = vsnprintf(out + out_length, (size_t)(out_room - out_length), format, arguments);
	va_end(arguments);
	if (n > 0)
		out_length += n;
	if (out_length > out_room - 1)
		out_length = out_room - 1;
}

CLB static int thread_line(kthread_t *thread, void *unused)
{
	(void)unused;
	put("clb: thread %d %.16s prio %d state %d cpu_ms %lu pc %08lx pr %08lx\n", (int)thread->tid, thread->label,
		(int)thread->prio, (int)thread->state, (unsigned long)thread->cpu_time.total, (unsigned long)thread->context.pc,
		(unsigned long)thread->context.pr);
	return 0;
}

CLB static void dump(void)
{
	uint32_t last = (uint32_t)(timer_ms_gettime64() - start_ms) / PERIOD_MS;
	uint32_t index;
	int k;

	out_room = 24 * 1024;
	out = malloc((size_t)out_room);
	if (!out)
		return;
	out_length = 0;
	put("clb: neutral probe: %lu periods of %d ms, %lu past the end\n", (unsigned long)last + 1, PERIOD_MS,
		(unsigned long)past_end);
	for (index = 0; index <= last && index < PERIODS; index++)
	{
		struct period *p = &periods[index];

		put("clb: p=%lu t=%lu thr", (unsigned long)index, (unsigned long)(index * PERIOD_MS / 1000));
		for (k = 0; k < TIDS; k++)
			if (p->tid[k])
				put(" %d:%u", k, p->tid[k]);
		put(" irq");
		for (k = 0; k < slots; k++)
			if (p->code[k])
				put(" %03x:%u", slot_code[k], p->code[k]);
		put(" pc");
		for (k = 0; k < TIDS; k++)
			if (p->tid[k])
				put(" %d:%08lx", k, (unsigned long)p->pc[k]);
		put("\n");
	}
	put("clb: watch %08lx state %d pointer %08lx at %lu ms, tid %lu pc %08lx\n", (unsigned long)CLB_WATCH, watch.state,
		(unsigned long)watch.pointer, (unsigned long)watch.ms, (unsigned long)watch.tid, (unsigned long)watch.pc);
	put("clb: watch handle-16 before");
	for (k = 0; k < 16; k++)
		put(" %08lx", (unsigned long)watch.before[k]);
	put("\nclb: watch handle-16 after ");
	for (k = 0; k < 16; k++)
		put(" %08lx", (unsigned long)watch.after[k]);
	put("\nclb: watch slot-32 before");
	for (k = 0; k < 16; k++)
		put(" %08lx", (unsigned long)watch.slot_before[k]);
	put("\nclb: watch slot-32 after ");
	for (k = 0; k < 16; k++)
		put(" %08lx", (unsigned long)watch.slot_after[k]);
	put("\nclb: watch dma");
	for (k = 0; k < DMA_REGISTERS; k++)
		put(" %08lx", (unsigned long)watch.dma[k]);
	put("\n");
	{
		/* (every word of RAM equal to the stray write's first word, 0x89d63122, with the word after it; the code's own
		is at 0x8c1ac108, in KOS's dma_map_src_dst) */
		uint32_t a, found = 0;

		put("clb: scan 89d63122:");
		for (a = 0x8c010000UL; a < 0x8d000000UL; a += 4)
			if (*(volatile uint32_t *)a == 0x89d63122UL)
			{
				if (found < 48)
					put(" %08lx=%08lx", (unsigned long)a, (unsigned long)((volatile uint32_t *)a)[1]);
				found++;
			}
		put(" (%lu)\n", (unsigned long)found);
	}
	put("clb: canary %08lx..%08lx hits %d\n", (unsigned long)(uintptr_t)canary,
		(unsigned long)(uintptr_t)(canary + CANARY_WORDS), canary_hits);
	for (k = 0; k < canary_hits && k < 2; k++)
	{
		int j;

		put("clb: canary hit %08lx at %lu ms, tid %lu pc %08lx, line", (unsigned long)canary_hit[k].address,
			(unsigned long)canary_hit[k].ms, (unsigned long)canary_hit[k].tid, (unsigned long)canary_hit[k].pc);
		for (j = 0; j < 8; j++)
			put(" %08lx", (unsigned long)canary_hit[k].words[j]);
		put(" dma");
		for (j = 0; j < DMA_REGISTERS; j++)
			put(" %08lx", (unsigned long)canary_hit[k].dma[j]);
		put("\n");
	}
	for (k = 1; k < 64; k++)
	{
		kthread_t *thread = thd_by_tid((tid_t)k);

		if (thread)
			thread_line(thread, NULL);
	}
	{
		int state = irq_disable();

		dcload_write(1, (const uint8_t *)out, (size_t)out_length);
		irq_restore(state);
	}
}

__attribute__((constructor)) CLB
static void clb_start(void)
{
	uint32_t k;

	start_ms = timer_ms_gettime64();
	for (k = 0; k < CANARY_WORDS; k++)
		canary[k] = CANARY(k);
	canary_ready = 1;
	/* (no global handler: irq_set_global_handler is not in the image, and linking it would move KOS's code. Each code
	that has a handler gets census in front of it, with interrupts off) */
	{
		int state = irq_disable();

		/* (KOS's table: exception and interrupt codes under 0x900) */
		for (k = 0; k < (0x900 >> 5); k++)
		{
			chained[k] = irq_get_handler((irq_t)(k << 5));
			if (chained[k].hdl)
				irq_set_handler((irq_t)(k << 5), census, (void *)(uintptr_t)k);
		}
		irq_restore(state);
	}
	atexit(dump);
}

#endif
