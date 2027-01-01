//              ---- pci.h ----
// this source code (making up part of the pci driver)
// is copyright 2006 Scott Parlane, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

#ifndef pci_h
#define pci_h

#include "sys/types.h"
#include "sys/os.h"

#define PCI_CONFIG_ADDR	0xCF8
#define PCI_CONFIG_DATA	0xCFC

// What's in a device's configuration (pci.c has the rest of what's used)
#define PCI_BAR0 0x10
#define PCI_REVISION 0x8 // (its class, subclass and interface are above this)
#define PCI_HEADER_TYPE 0xE
#define PCI_MULTI_FUNCTION 0x80 // (part of the header type)
#define PCI_BRIDGE 1 // the rest of it, when it's a bridge to another bus
#define PCI_BRIDGE_TO 0x19 // which one that is
#define PCI_INTERRUPT_LINE 0x3C // (as the BIOS set it up)
#define PCI_WIRES 16 // (how many there are)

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
void pci_writew(u16 bus, u16 dev, u16 func, u16 reg, u16 value);
void pci_writel(u16 bus, u16 dev, u16 func, u16 reg, u32 value);

// Turn on a device's I/O ports and memory, and let it use the system's memory
void pci_enable(u16 bus, u16 dev, u16 func);
// Stop it from using the system's memory, or its interrupt (until it's enabled again)
void pci_disable(u16 bus, u16 dev, u16 func);

// Take the USB 1 and 2 controllers from the BIOS. Its code can run at any time while it has any of them, and the whole
// computer can stop if something isn't how it left it. So this is before anything about any device is changed, and the
// USB 2 ones are first, as it puts what it's using back on the others when it's asked for those
void pci_take_from_bios(const struct pci_device *devices, size_t count);

// A device that nothing has a driver for can want an interrupt (the BIOS was using it), and would keep the wire that it
// shares with others on for ever. So they're all off until pci_enable. (If this driver's been started again, the other
// drivers are still using theirs, and this doesn't do anything)
void pci_quiet(const struct pci_device *devices, size_t count);

// Intel's 7 series chipsets start with their USB 3 ports connected to the USB 2 controller, for systems that don't know
// about the other one: if this is that, connect them to it
void pci_take_usb3_ports(const struct pci_device *d);

// Have it write a message for each interrupt, instead of using a wire (message.c). false: it can't
bool pci_use_message(const struct pci_device *d, const struct irq_msg *message);
void pci_use_wire(const struct pci_device *d);

// Its base address registers say where its I/O ports and memory are. How many it has:
int pci_bars(u16 bus, u16 dev, u16 func);
// and how much one of them is for (it's off for a moment, while this finds out)
u32 pci_bar_size(u16 bus, u16 dev, u16 func, u16 reg);
// Move the memory that one of them (or two, if it's 64-bit) is for to somewhere below 4 GB
void pci_bar_move(u16 bus, u16 dev, u16 func, u16 reg, u32 to);

// Do that for all the registers that are above 4 GB, and those that share a page with another device's, if there's room
// (move.c)
void pci_move_registers(const struct pci_device *devices, size_t count);

// Find the devices on a bus, and on those that are connected to it. Returns how
// many there are. It fills in up to max of devices (which can be NULL if it's 0:
// find out how much space to reserve first, and then fill it in)
size_t pci_scanbus(u16 bus, struct pci_device *devices, size_t max, bool verbose);

#endif
