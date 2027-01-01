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
static void set_address(u16 bus, u16 dev, u16 func, u16 reg){
	outportl(PCI_CONFIG_ADDR, ENABLE // b31    = Enable Data Register
		| (u32)bus << 16         // b23:16 = Bus
		| (u32)dev << 11         // b15:11 = Dev
		| (u32)func << 8         // b10:8  = Func
		| (reg & 0xFC));         // b7:2   = Register (dword) - b1:0 = 0
}

u8 pci_readb(u16 bus, u16 dev, u16 func, u16 reg){
	set_address(bus, dev, func, reg);
	return inportb(PCI_CONFIG_DATA + (reg & 3));
}

u16 pci_readw(u16 bus, u16 dev, u16 func, u16 reg){
	set_address(bus, dev, func, reg);
	return inportw(PCI_CONFIG_DATA + (reg & 2));
}

u32 pci_readl(u16 bus, u16 dev, u16 func, u16 reg){
	set_address(bus, dev, func, reg);
	return inportl(PCI_CONFIG_DATA);
}

void pci_writew(u16 bus, u16 dev, u16 func, u16 reg, u16 value){
	set_address(bus, dev, func, reg);
	outportw(PCI_CONFIG_DATA + (reg & 2), value);
}

void pci_writel(u16 bus, u16 dev, u16 func, u16 reg, u32 value){
	set_address(bus, dev, func, reg);
	outportl(PCI_CONFIG_DATA, value);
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

void pci_take_usb_ports(const struct pci_device *d){
	if(d->vendor_id != INTEL || d->device_id != SERIES_7_USB3){
		return;
	}
	// (the fast half of them first, or something fast would be found on the slow half)
	const u32 fast = pci_readl(d->bus, d->dev, d->func, USB3_PORTS_MASK);
	pci_writel(d->bus, d->dev, d->func, USB3_PORTS, fast);
	const u32 slow = pci_readl(d->bus, d->dev, d->func, USB2_PORTS_MASK);
	pci_writel(d->bus, d->dev, d->func, USB2_PORTS, slow);
	printf("PCI: the USB 3 controller has ports 0x%x and 0x%x now\n", (unsigned)pci_readl(d->bus, d->dev, d->func, USB3_PORTS),
		(unsigned)pci_readl(d->bus, d->dev, d->func, USB2_PORTS));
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
