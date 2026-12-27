//              ---- message.c ----
// this source code (making up part of the pci driver)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

// Interrupts that are messages: the device writes a number to an address that goes to a processor. There are two
// ways for a device to be told what to write. With MSI it's in its configuration, and with MSI-X there's a table in
// its memory, with one for each reason it has. (We only use the first)

#include "sys/os.h"

#include "pci.h"

#define STATUS 0x6
#define STATUS_CAPS 0x10 // it has a list of capabilities
#define FIRST_CAP 0x34
#define MAX_CAPS 48 // (as many as there's room for)

#define CAP_MSI 0x05
#define MSI_CONTROL 2
#define MSI_ENABLE 0x1
#define MSI_COUNT 0x70 // (how many it can use: 0 is just one)
#define MSI_64 0x80 // its address has a top half, which moves what's after it
#define MSI_MASKS 0x100
#define MSI_ADDRESS 4

#define CAP_MSIX 0x11
#define MSIX_CONTROL 2
#define MSIX_ENABLE 0x8000
#define MSIX_MASK 0x4000 // (all of them are off)
#define MSIX_TABLE 4 // which BAR it's in, and where
#define MSIX_ENTRY 16 // (bytes)

#define PAGE 4096

// Where one of its capabilities is (0: it doesn't have that)
static u16 find_cap(const struct pci_device *d, u8 type){
	if(!(pci_readw(d->bus, d->dev, d->func, STATUS) & STATUS_CAPS)){
		return 0;
	}
	u16 at = pci_readb(d->bus, d->dev, d->func, FIRST_CAP) & 0xFC;
	for(int i = 0; at != 0 && i < MAX_CAPS; i++){
		if(pci_readb(d->bus, d->dev, d->func, at) == type){
			return at;
		}
		at = pci_readb(d->bus, d->dev, d->func, at + 1) & 0xFC;
	}
	return 0;
}

static void use_msi(const struct pci_device *d, u16 cap, const struct irq_msg *m){
	const u16 control = pci_readw(d->bus, d->dev, d->func, cap + MSI_CONTROL) & ~(MSI_ENABLE | MSI_COUNT);
	pci_writew(d->bus, d->dev, d->func, cap + MSI_CONTROL, control);
	u16 at = cap + MSI_ADDRESS;
	pci_writel(d->bus, d->dev, d->func, at, (u32)m->address);
	at += 4;
	if(control & MSI_64){
		pci_writel(d->bus, d->dev, d->func, at, (u32)(m->address >> 32));
		at += 4;
	}
	pci_writew(d->bus, d->dev, d->func, at, (u16)m->data);
	if(control & MSI_MASKS){
		pci_writel(d->bus, d->dev, d->func, at + 4, 0);
	}
	pci_writew(d->bus, d->dev, d->func, cap + MSI_CONTROL, control | MSI_ENABLE);
}

// false: we can't get to its table
static bool use_msix(const struct pci_device *d, u16 cap, const struct irq_msg *m){
	const u32 table = pci_readl(d->bus, d->dev, d->func, cap + MSIX_TABLE);
	const int bar = table & 7;
	if(bar >= pci_bars(d->bus, d->dev, d->func)){
		return false;
	}
	const u32 value = pci_readl(d->bus, d->dev, d->func, PCI_BAR0 + bar * 4);
	if((value & 1) || (value & ~0xFu) == 0){
		return false;
	}
	if((value & 7) == 4 && (bar == 5 || pci_readl(d->bus, d->dev, d->func, PCI_BAR0 + bar * 4 + 4) != 0)){
		return false; // (it's past 4 GB)
	}
	const u32 where = (value & ~0xFu) + (table & ~7u);
	volatile u8 *mapped = palloc(where & ~(PAGE - 1u), PAGE);
	if(mapped == NULL){
		return false;
	}
	// (its table can only be used once this is on)
	const u16 control = pci_readw(d->bus, d->dev, d->func, cap + MSIX_CONTROL) | MSIX_ENABLE;
	pci_writew(d->bus, d->dev, d->func, cap + MSIX_CONTROL, control | MSIX_MASK);
	volatile u32 *entry = (volatile u32 *)(mapped + where % PAGE);
	entry[0] = (u32)m->address;
	entry[1] = (u32)(m->address >> 32);
	entry[2] = m->data;
	entry[3] = 0; // (this one's on)
	(void)entry[3]; // (it has all of that before it's told to go)
	pci_writew(d->bus, d->dev, d->func, cap + MSIX_CONTROL, control & ~MSIX_MASK);
	bunalloc((pointer)mapped, PAGE);
	return true;
}

bool pci_use_message(const struct pci_device *d, const struct irq_msg *message){
	pci_use_wire(d); // (never both)
	const u16 msi = find_cap(d, CAP_MSI);
	if(msi != 0){
		use_msi(d, msi, message);
		return true;
	}
	const u16 msix = find_cap(d, CAP_MSIX);
	return msix != 0 && use_msix(d, msix, message);
}

void pci_use_wire(const struct pci_device *d){
	const u16 msi = find_cap(d, CAP_MSI), msix = find_cap(d, CAP_MSIX);
	if(msi != 0){
		pci_writew(d->bus, d->dev, d->func, msi + MSI_CONTROL, pci_readw(d->bus, d->dev, d->func, msi + MSI_CONTROL) & ~MSI_ENABLE);
	}
	if(msix != 0){
		pci_writew(d->bus, d->dev, d->func, msix + MSIX_CONTROL, pci_readw(d->bus, d->dev, d->func, msix + MSIX_CONTROL) & ~MSIX_ENABLE);
	}
}
