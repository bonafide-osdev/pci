//              ---- pci.c ----
// this source code (making up part of the pci driver)
// is copyright 2006 Scott Parlane, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

#include "sys/os.h"
#include "extra/diag.h"
#include "extra/io.h"

#include "pci.h"

// What's in a device's configuration
#define VENDOR_ID 0x0
#define DEVICE_ID 0x2
#define COMMAND 0x4
#define COMMAND_IO 0x1
#define COMMAND_MEM 0x2
#define COMMAND_MASTER 0x4 // (it can use the system's memory)
#define COMMAND_NO_INTERRUPT 0x400

#define ENABLE 0x80000000

bool pci_find(void){
	outportl(PCI_CONFIG_ADDR, ENABLE);
	return inportl(PCI_CONFIG_ADDR) == ENABLE;
}

// Say which register to read
static u32 set_address(u16 bus, u16 dev, u16 func, u16 reg){
	const u32 address = ENABLE // b31    = Enable Data Register
		| (u32)bus << 16   // b23:16 = Bus
		| (u32)dev << 11   // b15:11 = Dev
		| (u32)func << 8   // b10:8  = Func
		| (reg & 0xFC);    // b7:2   = Register (dword) - b1:0 = 0
	outportl(PCI_CONFIG_ADDR, address);
	return address;
}

// The BIOS can run at any time while it has the USB controllers, without us knowing, and could leave the address as
// something else. Then that's what was read (or written), so it has to be done again
#define TRIES 10
static bool address_changed(u32 address, int *tries){
	static bool said = false;
	const u32 now = inportl(PCI_CONFIG_ADDR);
	if(now == address){
		return false;
	}
	if(!said){
		said = true;
		printf("PCI: something else changed the address from 0x%x to 0x%x\n", (unsigned)address, (unsigned)now);
	}
	return ++*tries < TRIES;
}

u8 pci_readb(u16 bus, u16 dev, u16 func, u16 reg){
	u8 value;
	u32 address;
	int tries = 0;
	do{
		address = set_address(bus, dev, func, reg);
		value = inportb(PCI_CONFIG_DATA + (reg & 3));
	}while(address_changed(address, &tries));
	return value;
}

u16 pci_readw(u16 bus, u16 dev, u16 func, u16 reg){
	u16 value;
	u32 address;
	int tries = 0;
	do{
		address = set_address(bus, dev, func, reg);
		value = inportw(PCI_CONFIG_DATA + (reg & 2));
	}while(address_changed(address, &tries));
	return value;
}

u32 pci_readl(u16 bus, u16 dev, u16 func, u16 reg){
	u32 value;
	u32 address;
	int tries = 0;
	do{
		address = set_address(bus, dev, func, reg);
		value = inportl(PCI_CONFIG_DATA);
	}while(address_changed(address, &tries));
	return value;
}

void pci_writew(u16 bus, u16 dev, u16 func, u16 reg, u16 value){
	u32 address;
	int tries = 0;
	do{
		address = set_address(bus, dev, func, reg);
		outportw(PCI_CONFIG_DATA + (reg & 2), value);
	}while(address_changed(address, &tries));
}

void pci_writel(u16 bus, u16 dev, u16 func, u16 reg, u32 value){
	u32 address;
	int tries = 0;
	do{
		address = set_address(bus, dev, func, reg);
		outportl(PCI_CONFIG_DATA, value);
	}while(address_changed(address, &tries));
}

void pci_enable(u16 bus, u16 dev, u16 func){
	u16 command = pci_readw(bus, dev, func, COMMAND);
	pci_writew(bus, dev, func, COMMAND, (command | COMMAND_IO | COMMAND_MEM | COMMAND_MASTER) & ~COMMAND_NO_INTERRUPT);
}

void pci_disable(u16 bus, u16 dev, u16 func){
	u16 command = pci_readw(bus, dev, func, COMMAND);
	pci_writew(bus, dev, func, COMMAND, (command & ~COMMAND_MASTER) | COMMAND_NO_INTERRUPT);
}

// (in the USB 3 controller's configuration: which ports it has, and which it could have)
#define INTEL 0x8086
#define SERIES_7_USB3 0x1E31
#define USB2_PORTS 0xD0
#define USB2_PORTS_MASK 0xD4
#define USB3_PORTS 0xD8
#define USB3_PORTS_MASK 0xDC

static void take_usb3_ports(const struct pci_device *d){
	// (the fast half of them first, or something fast would be found on the slow half)
	const u32 fast = pci_readl(d->bus, d->dev, d->func, USB3_PORTS_MASK);
	pci_writel(d->bus, d->dev, d->func, USB3_PORTS, fast);
	const u32 slow = pci_readl(d->bus, d->dev, d->func, USB2_PORTS_MASK);
	pci_writel(d->bus, d->dev, d->func, USB2_PORTS, slow);
	printf("PCI: the USB 3 controller has ports 0x%x and 0x%x now\n", (unsigned)pci_readl(d->bus, d->dev, d->func, USB3_PORTS),
		(unsigned)pci_readl(d->bus, d->dev, d->func, USB2_PORTS));
}

// The BIOS uses the USB controllers, so that keyboards work before (and for) systems that don't know about USB. These say
// that it can't have them any more. (UHCI's has a bit for the controller's interrupt too, and what's in the top half
// is cleared by writing it back)
#define CLASS_UHCI 0x0C0300
#define CLASS_EHCI 0x0C0320
#define UHCI_LEGACY 0xC0
#define UHCI_LEGACY_OFF 0xAF00
#define UHCI_LEGACY_USED 0x00FF // (what the BIOS wants to be told about)
#define UHCI_BAR 0x20 // its I/O ports, and two of those:
#define UHCI_COMMAND 0x00
#define UHCI_INTERRUPTS 0x04
#define EHCI_CAPABILITIES 0x08 // (in its registers: where the first is, in its configuration)
#define EHCI_LEGACY 1 // (which one it is)
#define EHCI_BIOS 0x00010000
#define EHCI_SYSTEM 0x01000000
#define EHCI_LEGACY_CLEAR 0xE0000000

static void take_ehci(const struct pci_device *d){
	if(!(pci_readw(d->bus, d->dev, d->func, COMMAND) & COMMAND_MEM)){
		return; // (it's off, so the BIOS isn't using it)
	}
	const u32 bar = pci_readl(d->bus, d->dev, d->func, PCI_BAR0) & 0xFFFFFFF0;
	volatile u32 *registers = (bar != 0) ? palloc(bar & ~4095u, 4096) : NULL;
	if(registers == NULL){
		return;
	}
	u16 at = registers[((bar & 4095) + EHCI_CAPABILITIES) / 4] >> 8 & 0xFC;
	bunalloc((pointer)registers, 4096); // (its driver needs them)
	while(at >= 0x40 && (pci_readl(d->bus, d->dev, d->func, at) & 0xFF) != EHCI_LEGACY){
		at = pci_readl(d->bus, d->dev, d->func, at) >> 8 & 0xFC;
	}
	if(at < 0x40){
		return;
	}
	u32 legacy = pci_readl(d->bus, d->dev, d->func, at);
	if(!(legacy & EHCI_BIOS)){
		return; // (it doesn't have it, or we've done this)
	}
	printf("PCI: taking %u.%u.%u from the BIOS\n", d->bus, d->dev, d->func);
	pci_writel(d->bus, d->dev, d->func, at, legacy | EHCI_SYSTEM);
	for(int tries = 0; ((legacy = pci_readl(d->bus, d->dev, d->func, at)) & EHCI_BIOS) && tries < 100; tries++){
		thread_sleep(10);
	}
	if(legacy & EHCI_BIOS){
		printf("PCI: the BIOS still has %u.%u.%u, but we need it\n", d->bus, d->dev, d->func);
		pci_writel(d->bus, d->dev, d->func, at, (legacy & ~EHCI_BIOS) | EHCI_SYSTEM);
	}
	pci_writel(d->bus, d->dev, d->func, at + 4, EHCI_LEGACY_CLEAR);
	printf("PCI: %u.%u.%u is ours\n", d->bus, d->dev, d->func);
}

// There's nothing to ask it with for these, so it's just not told about them any more. It leaves those that it was using
// running, and they'd still be using its memory
static void take_uhci(const struct pci_device *d){
	const u16 legacy = pci_readw(d->bus, d->dev, d->func, UHCI_LEGACY);
	pci_writew(d->bus, d->dev, d->func, UHCI_LEGACY, UHCI_LEGACY_OFF);
	const u32 bar = pci_readl(d->bus, d->dev, d->func, UHCI_BAR);
	if((legacy & UHCI_LEGACY_USED) && (bar & 1) && (bar & 0xFFFC) != 0){ // (if not, our driver could have it)
		outportw((bar & 0xFFFC) + UHCI_INTERRUPTS, 0);
		outportw((bar & 0xFFFC) + UHCI_COMMAND, 0);
		printf("PCI: took %u.%u.%u from the BIOS (0x%x)\n", d->bus, d->dev, d->func, legacy);
	}
}

void pci_take_from_bios(const struct pci_device *devices, size_t count){
	const u32 order[] = { CLASS_EHCI, CLASS_UHCI };
	for(size_t o = 0; o < 2; o++){
		for(size_t n = 0; n < count; n++){
			const struct pci_device *d = &devices[n];
			if(pci_readl(d->bus, d->dev, d->func, PCI_REVISION) >> 8 == order[o]){
				(o == 0 ? take_ehci : take_uhci)(d);
			}
		}
	}
}

void pci_quiet(const struct pci_device *devices, size_t count){
	for(size_t n = 0; n < count; n++){
		if(pci_readw(devices[n].bus, devices[n].dev, devices[n].func, COMMAND) & COMMAND_NO_INTERRUPT){
			return; // (the BIOS doesn't do that, so it was us)
		}
	}
	for(size_t n = 0; n < count; n++){
		const struct pci_device *d = &devices[n];
		pci_writew(d->bus, d->dev, d->func, COMMAND, pci_readw(d->bus, d->dev, d->func, COMMAND) | COMMAND_NO_INTERRUPT);
	}
}

void pci_take_usb3_ports(const struct pci_device *d){
	if(d->vendor_id == INTEL && d->device_id == SERIES_7_USB3){
		take_usb3_ports(d);
	}
}

int pci_bars(u16 bus, u16 dev, u16 func){
	return (pci_readb(bus, dev, func, PCI_HEADER_TYPE) & ~PCI_MULTI_FUNCTION) == 0 ? 6 : 0;
}

u32 pci_bar_size(u16 bus, u16 dev, u16 func, u16 reg){
	u16 command = pci_readw(bus, dev, func, COMMAND);
	u32 bar = pci_readl(bus, dev, func, reg);
	// The bits that can't be set are those within it
	pci_writew(bus, dev, func, COMMAND, command & ~(COMMAND_IO | COMMAND_MEM));
	pci_writel(bus, dev, func, reg, 0xFFFFFFFF);
	u32 size = pci_readl(bus, dev, func, reg);
	pci_writel(bus, dev, func, reg, bar);
	pci_writew(bus, dev, func, COMMAND, command);
	if(bar & 1){
		return -(size & 0xFFFFFFFC) & 0xFFFF; // (there are only 0x10000 ports)
	}
	return -(size & 0xFFFFFFF0);
}

void pci_bar_move(u16 bus, u16 dev, u16 func, u16 reg, u32 to){
	const u16 command = pci_readw(bus, dev, func, COMMAND);
	pci_writew(bus, dev, func, COMMAND, command & ~(COMMAND_IO | COMMAND_MEM));
	const bool is_64 = (pci_readl(bus, dev, func, reg) & 7) == 4;
	pci_writel(bus, dev, func, reg, to);
	if(is_64){ // (the next one's the top half of it)
		pci_writel(bus, dev, func, reg + 4, 0);
	}
	pci_writew(bus, dev, func, COMMAND, command);
}

// Look for one device (or what's on the other side of a bridge)
static size_t pci_devadd(u16 bus, u16 dev, u16 func, struct pci_device *devices, size_t max, bool verbose){
	u16 vendor = pci_readw(bus, dev, func, VENDOR_ID);
	if(vendor == 0xFFFF || vendor == 0){
		return 0;
	}
	if((pci_readb(bus, dev, func, PCI_HEADER_TYPE) & ~PCI_MULTI_FUNCTION) == PCI_BRIDGE){
		u16 to = pci_readb(bus, dev, func, PCI_BRIDGE_TO);
		if(verbose){
			printf("PCI to PCI Bridge : Bus %u to %u\n", bus, to);
		}
		// (it's always a later one, if the BIOS has set the bridge up)
		return (to > bus) ? pci_scanbus(to, devices, max, verbose) : 0;
	}
	u16 device = pci_readw(bus, dev, func, DEVICE_ID);
	if(verbose){
		printf("Found device %x by vendor %x @ %u.%u.%u\n", device, vendor, bus, dev, func);
	}
	if(max > 0){
		*devices = (struct pci_device){ bus, dev, func, vendor, device, 0 };
	}
	return 1;
}

size_t pci_scanbus(u16 bus, struct pci_device *devices, size_t max, bool verbose){
	size_t total = 0;
	for(u16 dev = 0; dev < 32; dev++){
		u16 funcs = (pci_readb(bus, dev, 0, PCI_HEADER_TYPE) & PCI_MULTI_FUNCTION) ? 8 : 1;
		for(u16 func = 0; func < funcs; func++){
			size_t used = (total < max) ? total : max;
			total += pci_devadd(bus, dev, func, devices + used, max - used, verbose);
		}
	}
	return total;
}
