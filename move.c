//              ---- move.c ----
// this source code (making up part of the pci driver)
// is copyright 2026-2027 Scott Parlane
// SPDX-License-Identifier: GPL-3.0-only

// The BIOS can put a device's registers above 4 GB, where most of our drivers can't get to them. (32-bit page tables
// can't have those addresses.) So they're moved to somewhere below that. The BIOS doesn't say what's unused there, so
// this looks for somewhere next to what it has given to another device, as that's an address that gets to the bus

#include "stdlib.h"
#include "sys/os.h"
#include "extra/diag.h"

#include "pci.h"

#define PAGE 4096
#define CLASS_DISK 0x01
#define CLASS_NETWORK 0x02
#define CLASS_SERIAL_BUS 0x0C // (such as USB)
#define MAX_MOVED 0x100000 // (what's bigger than this isn't registers)
#define ROOT_END 0xFEC00000 // from here on it's the interrupt controllers, and the BIOS

// A bridge's registers
#define BRIDGE_MEM 0x20 // the first and last addresses that it passes on
#define BRIDGE_PREFETCH 0x24 // and some more, which can be above 4 GB:
#define BRIDGE_PREFETCH_HIGH 0x28
#define PREFETCH_64 0x1

#define DEVICE_ROM 0x30
#define ROM_ENABLE 0x1

struct range {
	u64 start, end; // (end's the first address after it)
};

#define MAX_RANGES 256
struct ranges {
	size_t count;
	bool full; // there wasn't room for all of them
	struct range list[MAX_RANGES];
};

static void range_add(struct ranges *r, u64 start, u64 end){
	if(start == 0 || end <= start){
		return; // (it isn't used)
	}
	if(r->count == MAX_RANGES){
		r->full = true;
		return;
	}
	r->list[r->count++] = (struct range){ start, end };
}

static bool range_free(const struct ranges *r, u64 start, u64 end){
	for(size_t i = 0; i < r->count; i++){
		if(start < r->list[i].end && r->list[i].start < end){
			return false;
		}
	}
	return true;
}

// What a bridge passes on that's below 4 GB
static void add_windows(struct ranges *r, u16 bus, u16 dev, u16 func){
	const u32 mem = pci_readl(bus, dev, func, BRIDGE_MEM), prefetch = pci_readl(bus, dev, func, BRIDGE_PREFETCH);
	range_add(r, (mem & 0xFFF0) << 16, (u64)(mem | 0xFFFFF) + 1);
	if(!(prefetch & PREFETCH_64) || pci_readl(bus, dev, func, BRIDGE_PREFETCH_HIGH) == 0){
		range_add(r, (prefetch & 0xFFF0) << 16, (u64)(prefetch | 0xFFFFF) + 1);
	}
}

// Where one device's memory is
static void add_device(struct ranges *r, u16 bus, u16 dev, u16 func){
	const u8 type = pci_readb(bus, dev, func, PCI_HEADER_TYPE) & ~PCI_MULTI_FUNCTION;
	const int bars = (type == PCI_BRIDGE) ? 2 : pci_bars(bus, dev, func);
	for(int i = 0; i < bars; i++){
		const u16 reg = PCI_BAR0 + i * 4;
		const u32 bar = pci_readl(bus, dev, func, reg);
		if(bar & 1){
			continue; // (I/O ports)
		}
		const bool is_64 = (bar & 7) == 4 && i + 1 < bars;
		const u32 start = bar & ~0xFu;
		if(start != 0 && (!is_64 || pci_readl(bus, dev, func, reg + 4) == 0)){
			range_add(r, start, (u64)start + pci_bar_size(bus, dev, func, reg));
		}
		i += is_64;
	}
	if(type == PCI_BRIDGE){
		add_windows(r, bus, dev, func);
	}else if(bars != 0 && (pci_readl(bus, dev, func, DEVICE_ROM) & ROM_ENABLE)){
		// (how big it could be, from where it is)
		const u32 rom = pci_readl(bus, dev, func, DEVICE_ROM) & 0xFFFFF800;
		range_add(r, rom, (u64)rom + (rom & -rom));
	}
}

// Do something with each device on a bus
typedef void (*device_func)(struct ranges *r, u16 bus, u16 dev, u16 func);
static void each_device(u16 bus, device_func call, struct ranges *r){
	for(u16 dev = 0; dev < 32; dev++){
		const u16 funcs = (pci_readb(bus, dev, 0, PCI_HEADER_TYPE) & PCI_MULTI_FUNCTION) ? 8 : 1;
		for(u16 func = 0; func < funcs; func++){
			const u16 vendor = pci_readw(bus, dev, func, 0);
			if(vendor != 0xFFFF && vendor != 0){
				call(r, bus, dev, func);
			}
		}
	}
}

// Find the bridge to a bus: what it passes on is all that can be used there
static bool find_windows(struct ranges *r, u16 to){
	for(u16 bus = 0; bus < to; bus++){
		for(u16 dev = 0; dev < 32; dev++){
			for(u16 func = 0; func < 8; func++){
				if(pci_readw(bus, dev, func, 0) != 0xFFFF
						&& (pci_readb(bus, dev, func, PCI_HEADER_TYPE) & ~PCI_MULTI_FUNCTION) == PCI_BRIDGE
						&& pci_readb(bus, dev, func, PCI_BRIDGE_TO) == to){
					add_windows(r, bus, dev, func);
					return true;
				}
			}
		}
	}
	return false;
}

// Could this be part of the devices' configuration ? (PCI Express has it in memory too: 1 MB for each bus, and
// there are 64, 128 or 256 of those.) The first thing in it is the first device's ids
static bool is_config(u32 address){
	for(u32 size = 0x4000000; size <= 0x10000000; size *= 2){
		volatile u32 *first = palloc(address & ~(size - 1), PAGE);
		if(first != NULL){
			const bool same = (*first == pci_readl(0, 0, 0, 0));
			bunalloc((pointer)first, PAGE);
			if(same){
				return true;
			}
		}
	}
	return false;
}

// When nothing answers, everything reads as the same
static bool looks_unused(u32 address, u32 size){
	volatile u32 *mapped = palloc(address, size);
	if(mapped == NULL){
		return false; // (something has it)
	}
	bool unused = (mapped[0] == 0xFFFFFFFF || mapped[0] == 0);
	for(u32 i = 0; i < size / 4 && unused; i += 16){
		unused = (mapped[i] == mapped[0]);
	}
	bunalloc((pointer)mapped, size);
	return unused && !is_config(address);
}

struct place {
	const struct ranges *used, *windows;
	u32 size;
};

static bool can_use(const struct place *p, u64 start){
	const u64 end = start + p->size;
	bool inside = false;
	for(size_t i = 0; i < p->windows->count && !inside; i++){
		inside = (start >= p->windows->list[i].start && end <= p->windows->list[i].end);
	}
	return inside && range_free(p->used, start, end) && looks_unused(start, p->size);
}

// Somewhere for this much: 0 if there isn't anywhere
static u32 find_place(const struct place *p, bool root){
	const u64 mask = ~((u64)p->size - 1);
	u64 lowest = ROOT_END;
	for(size_t i = 0; i < p->used->count; i++){ // after something
		const struct range *r = &p->used->list[i];
		const u64 start = (r->end + p->size - 1) & mask;
		if(can_use(p, start)){
			return start;
		}
		lowest = (r->start < lowest) ? r->start : lowest;
	}
	if(root){ // before all of them
		const u64 start = (lowest & mask) - p->size;
		return (p->used->count != 0 && can_use(p, start)) ? start : 0;
	}
	for(size_t i = 0; i < p->windows->count; i++){ // (there might be nothing else there)
		const u64 start = (p->windows->list[i].start + p->size - 1) & mask;
		if(can_use(p, start)){
			return start;
		}
	}
	return 0;
}

static void move(const struct pci_device *d, u16 reg, u32 size, struct ranges *used, struct ranges *windows){
	used->count = windows->count = 0;
	used->full = windows->full = false;
	each_device(d->bus, add_device, used);
	if(d->bus == 0){
		range_add(windows, PAGE, ROOT_END);
	}else if(!find_windows(windows, d->bus)){
		return;
	}
	const struct place p = { used, windows, (size < PAGE) ? PAGE : size };
	const u32 to = used->full ? 0 : find_place(&p, d->bus == 0);
	const u32 low = pci_readl(d->bus, d->dev, d->func, reg);
	const u32 high = ((low & 7) == 4) ? pci_readl(d->bus, d->dev, d->func, reg + 4) : 0;
	if(to == 0){
		printf("PCI: %u.%u.%u has registers at 0x%x%08x, and there's nowhere to move them to\n", d->bus, d->dev, d->func,
			(unsigned)high, (unsigned)(low & ~0xFu));
		return;
	}
	pci_bar_move(d->bus, d->dev, d->func, reg, to);
	printf("PCI: moved %u.%u.%u's registers from 0x%x%08x to 0x%x\n", d->bus, d->dev, d->func, (unsigned)high,
		(unsigned)(low & ~0xFu), (unsigned)to);
}

// Each page of registers can only be for one program, but the BIOS can put several devices' in the same one. Is another
// device that could have a driver here ?
static bool has_driver(const struct pci_device *d){
	const u8 class = pci_readl(d->bus, d->dev, d->func, PCI_REVISION) >> 24;
	return class == CLASS_DISK || class == CLASS_NETWORK || class == CLASS_SERIAL_BUS;
}

static bool is_shared(const struct pci_device *devices, size_t before, u32 where){
	for(size_t n = 0; n < before; n++){
		const struct pci_device *d = &devices[n];
		const int bars = has_driver(d) ? pci_bars(d->bus, d->dev, d->func) : 0;
		for(int i = 0; i < bars; i++){
			const u32 bar = pci_readl(d->bus, d->dev, d->func, PCI_BAR0 + i * 4);
			if(!(bar & 1) && (bar & ~0xFu) != 0 && bar / PAGE == where / PAGE){
				return true;
			}
			i += ((bar & 7) == 4); // (the next is the top half of it)
		}
	}
	return false;
}

static void move_shared(const struct pci_device *devices, size_t which, struct ranges *used, struct ranges *windows){
	const struct pci_device *d = &devices[which];
	const int bars = has_driver(d) ? pci_bars(d->bus, d->dev, d->func) : 0;
	for(int i = 0; i < bars; i++){
		const u16 reg = PCI_BAR0 + i * 4;
		const u32 bar = pci_readl(d->bus, d->dev, d->func, reg);
		if(!(bar & 1) && (bar & ~0xFu) != 0 && is_shared(devices, which, bar)){
			move(d, reg, PAGE, used, windows); // (they're smaller than that, or they couldn't share one)
		}
		i += ((bar & 7) == 4);
	}
}

// Finding out how big things are turns them off for a moment, so this has to be before they have drivers. (If this
// driver's been started again they do, but there's nothing left to move then. What's above 4 GB can't have one)
void pci_move_registers(const struct pci_device *devices, size_t count){
	struct ranges *used = malloc(sizeof(*used)), *windows = malloc(sizeof(*windows));
	for(size_t n = 0; n < count && used != NULL && windows != NULL; n++){
		const struct pci_device *d = &devices[n];
		const int bars = pci_bars(d->bus, d->dev, d->func);
		for(int i = 0; i + 1 < bars; i++){
			const u16 reg = PCI_BAR0 + i * 4;
			if((pci_readl(d->bus, d->dev, d->func, reg) & 7) != 4){
				continue;
			}
			i++; // (the next is the top half of it)
			if(pci_readl(d->bus, d->dev, d->func, reg + 4) != 0){
				const u32 size = pci_bar_size(d->bus, d->dev, d->func, reg);
				if(size != 0 && size <= MAX_MOVED){
					move(d, reg, size, used, windows);
				}
			}
		}
	}
	for(size_t n = 1; n < count && used != NULL && windows != NULL; n++){
		move_shared(devices, n, used, windows);
	}
	free(used);
	free(windows);
}
