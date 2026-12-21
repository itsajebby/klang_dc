/*
DC_UNALIGNED.C

The SH-4 faults on a misaligned load or store (a data address error), where
the Xbox's x86 and OpenCE's other targets (ARM64, wasm) carry on, and so
does Flycast: code from the Xbox can hold such accesses and crash only on a
console (the first: debug_malloc's trailing signature, fixed in its
port: hunk). This handler makes the console forgive them as the Xbox did: it
decodes the faulting instruction, does its access a byte at a time, updates
the registers as the instruction would, and steps past it. Each new site is
logged once ("halo: unaligned: ..."), to be fixed where it is hot: a trap
costs about a microsecond and a half against a cycle.

Handled: mov.w and mov.l, loads and stores, in every addressing form
(@Rn, @Rn+, @-Rn, @(disp,Rn), @(R0,Rn), @(disp,GBR)), and fmov.s with
FPSCR.SZ clear. Anything else, or a fault in a branch's delay slot (the
saved PC is then the branch's), takes the handler away and returns: the
access faults again and KOS's own report and panic follow, as before.
*/

#include <kos.h>
#include <stdio.h>
#include <string.h>

#define TEA (*(volatile uint32_t *)0xff00000c) /* the faulting address */

/* dc_stub.c: the serial port's registers past KOS, no lock (printf's
stdio lock isn't safe in an exception: the faulting code may hold it) */
void halo_dc_serial_line(const char *text);
#define SITES_TOLD 32

static uint32_t sites[SITES_TOLD];
static int site_count;

static uint32_t load(uint32_t address, int size)
{
	const uint8_t *bytes = (const uint8_t *)address;

	return size == 4 ? (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 |
		(uint32_t)bytes[3] << 24 : (uint32_t)(int32_t)(int16_t)(bytes[0] | bytes[1] << 8);
}

static void store(uint32_t address, int size, uint32_t value)
{
	uint8_t *bytes = (uint8_t *)address;

	bytes[0] = (uint8_t)value;
	bytes[1] = (uint8_t)(value >> 8);
	if (size == 4)
	{
		bytes[2] = (uint8_t)(value >> 16);
		bytes[3] = (uint8_t)(value >> 24);
	}
}

static void site_tell(uint32_t pc, uint32_t address, uint16_t opcode)
{
	int index;

	for (index = 0; index < site_count; index++)
		if (sites[index] == pc)
			return;
	if (site_count == SITES_TOLD)
		return;
	sites[site_count++] = pc;
	{
		char line[96];

		snprintf(line, sizeof(line), "halo: unaligned: pc %08lx, address %08lx, instruction %04x (emulated)\n",
			(unsigned long)pc, (unsigned long)address, opcode);
		halo_dc_serial_line(line);
	}
}

/* the instruction's access done, its registers as it leaves them; 0 if it
isn't one of the forms handled */
static int emulate(irq_context_t *context, uint16_t opcode)
{
	uint32_t *r = context->r;
	int n = (opcode >> 8) & 15, m = (opcode >> 4) & 15, disp = opcode & 15;
	uint32_t address;

	switch (opcode >> 12)
	{
	case 0x0:
		switch (opcode & 15)
		{
		case 0x5: store(r[0] + r[n], 2, r[m]); return 1;                       /* mov.w Rm,@(R0,Rn) */
		case 0x6: store(r[0] + r[n], 4, r[m]); return 1;                       /* mov.l Rm,@(R0,Rn) */
		case 0xd: r[n] = load(r[0] + r[m], 2); return 1;                       /* mov.w @(R0,Rm),Rn */
		case 0xe: r[n] = load(r[0] + r[m], 4); return 1;                       /* mov.l @(R0,Rm),Rn */
		}
		return 0;
	case 0x1:                                                                    /* mov.l Rm,@(disp,Rn) */
		store(r[n] + disp * 4, 4, r[m]);
		return 1;
	case 0x2:
		switch (opcode & 15)
		{
		case 0x1: store(r[n], 2, r[m]); return 1;                              /* mov.w Rm,@Rn */
		case 0x2: store(r[n], 4, r[m]); return 1;                              /* mov.l Rm,@Rn */
		case 0x5: address = r[n] - 2; store(address, 2, r[m]); r[n] = address; return 1; /* mov.w Rm,@-Rn */
		case 0x6: address = r[n] - 4; store(address, 4, r[m]); r[n] = address; return 1; /* mov.l Rm,@-Rn */
		}
		return 0;
	case 0x5:                                                                    /* mov.l @(disp,Rm),Rn */
		r[n] = load(r[m] + disp * 4, 4);
		return 1;
	case 0x6:
		switch (opcode & 15)
		{
		case 0x1: r[n] = load(r[m], 2); return 1;                              /* mov.w @Rm,Rn */
		case 0x2: r[n] = load(r[m], 4); return 1;                              /* mov.l @Rm,Rn */
		case 0x5: address = r[m]; r[n] = load(address, 2); if (n != m) r[m] = address + 2; return 1; /* mov.w @Rm+,Rn */
		case 0x6: address = r[m]; r[n] = load(address, 4); if (n != m) r[m] = address + 4; return 1; /* mov.l @Rm+,Rn */
		}
		return 0;
	case 0x8:
		switch ((opcode >> 8) & 15)
		{
		case 0x1: store(r[m] + disp * 2, 2, r[0]); return 1;                   /* mov.w R0,@(disp,Rn) */
		case 0x5: r[0] = load(r[m] + disp * 2, 2); return 1;                   /* mov.w @(disp,Rm),R0 */
		}
		return 0;
	case 0xc:
		switch ((opcode >> 8) & 15)
		{
		case 0x1: store(context->gbr + (opcode & 255) * 2, 2, r[0]); return 1; /* mov.w R0,@(disp,GBR) */
		case 0x2: store(context->gbr + (opcode & 255) * 4, 4, r[0]); return 1; /* mov.l R0,@(disp,GBR) */
		case 0x5: r[0] = load(context->gbr + (opcode & 255) * 2, 2); return 1; /* mov.w @(disp,GBR),R0 */
		case 0x6: r[0] = load(context->gbr + (opcode & 255) * 4, 4); return 1; /* mov.l @(disp,GBR),R0 */
		}
		return 0;
	case 0xf:
		/* fmov.s, single precision only (FPSCR.SZ clear) */
		if (context->fpscr & (1 << 20))
			return 0;
		switch (opcode & 15)
		{
		case 0x6: context->fr[n] = load(r[0] + r[m], 4); return 1;            /* fmov.s @(R0,Rm),FRn */
		case 0x7: store(r[0] + r[n], 4, context->fr[m]); return 1;            /* fmov.s FRm,@(R0,Rn) */
		case 0x8: context->fr[n] = load(r[m], 4); return 1;                    /* fmov.s @Rm,FRn */
		case 0x9: context->fr[n] = load(r[m], 4); r[m] += 4; return 1;        /* fmov.s @Rm+,FRn */
		case 0xa: store(r[n], 4, context->fr[m]); return 1;                    /* fmov.s FRm,@Rn */
		case 0xb: r[n] -= 4; store(r[n], 4, context->fr[m]); return 1;        /* fmov.s FRm,@-Rn */
		}
		return 0;
	}
	return 0;
}

static void address_error(irq_t code, irq_context_t *context, void *data)
{
	uint16_t opcode = *(const uint16_t *)context->pc;
	uint32_t address = TEA;

	(void)data;
	if (emulate(context, opcode))
	{
		site_tell(context->pc, address, opcode);
		context->pc += 2;
		return;
	}
	/* (not ours to emulate: the next fault is KOS's to report) */
	{
		char line[96];

		snprintf(line, sizeof(line), "halo: unaligned: pc %08lx, address %08lx, instruction %04x not emulated\n",
			(unsigned long)context->pc, (unsigned long)address, opcode);
		halo_dc_serial_line(line);
	}
	irq_set_handler(code, NULL, NULL);
}

__attribute__((constructor))
static void unaligned_handler_install(void)
{
	irq_set_handler(EXC_DATA_ADDRESS_READ, address_error, NULL);
	irq_set_handler(EXC_DATA_ADDRESS_WRITE, address_error, NULL);
}
