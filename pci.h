//              ---- pci.h ----
// this source code (making up part of the pci driver)
// is copyright 2006 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

#ifndef pci_h
#define pci_h

#include "sys/types.h"

#define PCI_CONFIG_ADDR	0xCF8
#define PCI_CONFIG_DATA	0xCFC

struct pci_device {
	// Where on the bus the device is located
	u16 bus, dev, func;
	
	// The ID of the device (not really needed after initialisation)
	u16 vendor_id, device_id;
	
	u32 id; // what devmgr calls it
};

bool pci_find(void); // is there one ?

// Read a device's configuration (reg has to be a multiple of what's read's size)
u8 pci_readb(u16 bus, u16 dev, u16 func, u16 reg);
u16 pci_readw(u16 bus, u16 dev, u16 func, u16 reg);
u32 pci_readl(u16 bus, u16 dev, u16 func, u16 reg);

// Find the devices on a bus, and on those that are connected to it. Returns how
// many there are. It fills in up to max of devices (which can be NULL if it's 0:
// find out how much space to reserve first, and then fill it in)
size_t pci_scanbus(u16 bus, struct pci_device *devices, size_t max, bool verbose);

#endif
