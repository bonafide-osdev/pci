//
// This header file contains definitions of all externally visible
// functions in the PCI driver. It's not split up into separate header
// files because the driver isn't very big.
//

#ifndef pci_internals_h
#define pci_internals_h

#include "types.h"
#include "devmgr/devmgr.h"

// This stores information related to each device on the bus.
// It is used to check that PCI requests are only received from
// devices on the bus.

struct pci_device {
	// Where on the bus the device is located
	int bus, dev, func;
	
	// The ID of the device (not really needed after initialisation)
	int vendor_id, device_id;
	
	// The device driver
	thread_num driver;
};

// After initialisation, this array is valid and has size device_count.
extern struct pci_device * devices;
extern unsigned device_count;

// This is our device ID (for the device manager)
extern device_t myself;

// Functions in bus.c, for reading the bus

// pci_detect()
//  Determines whether a PCI bus supporting mechanism #1 is present
//  Returns true if present, false otherwise
bool pci_detect(void);

// Read byte, word, long values respectively from a device 
unsigned char	pci_readb(int bus, int dev, int func, int reg);
unsigned short	pci_readw(int bus, int dev, int func, int reg);
unsigned long	pci_readl(int bus, int dev, int func, int reg);

// Scans every bus that can be found. If entries != NULL, fills in the array
// given by entries with the bus, vendor, device and function IDs.
// It returns the number of entries that were filled in - call it
// once with entries == NULL to find out how much space to reserve, and
// again with entries != NULL to fill out the information.
unsigned pci_scanbus(int bus, struct pci_device * entries, bool verbose);

// Called once we've heard from device manager and have an ID
void start_driver(void);

#endif
