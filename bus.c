#include "internals.h"
#include "io.h"
#include "os.h"
#include "types.h"
#include "diag.h"

#define PCI_CONFIG_ADDR		0xCF8
#define PCI_CONFIG_DATA		0xCFC

// Scans a PCI bus. If entries != NULL, fills in the array given by
// entries with the bus, vendor, device and function IDs.
// It returns the number of entries that were filled in - call it
// once with entries == NULL to find out how much space to reserve, and
// again with entries != NULL to fill out the information.
unsigned pci_scanbus(int bus, struct pci_device * entries, bool verbose)
{
	int dev, func, vendor, total, subtotal;
	
	total = 0;

	for(dev = 0; dev < 32; dev++)
	{
		for(func = 0; func < 8; func++)
		{
			vendor = pci_readw(bus, dev, func, 0);
			if((vendor == 0xFFFF) || (vendor == 0))
				continue;
			
			if(pci_readb(bus, dev, func, 0x0E) == 1)
			{
				if (verbose) dprintf("PCI to PCI Bridge : Bus %d to %d\n", pci_readb(bus, dev, func, 0x18), pci_readb(bus, dev, func, 0x19));					
				subtotal = pci_scanbus(pci_readb(bus, dev, func, 0x19), entries, verbose);
				if (entries) entries += subtotal;
				total += subtotal;
			}
			else
			{					
				if (verbose) dprintf("Found device %x by vendor %x @ %d.%d.%d\n", pci_readw(bus, dev, func, 0x2), vendor, bus, dev, func);
				// Fill in a single device entry
				if (entries) {
					entries->bus = bus;
					entries->dev = dev;
					entries->func = func;
					entries->vendor_id = vendor;
					entries->device_id = pci_readw(bus, dev, func, 0x2);
					entries++;
				}
				total++;
			}
		}
	}
	
	return total;	
}

// pci_detect()
//  Determines whether a PCI bus supporting mechanism #1 is present
//  Returns true if present, false otherwise
bool pci_detect(void)
{
	unsigned long temp;

	grab_ioports(PCI_CONFIG_ADDR, 4);
	grab_ioports(PCI_CONFIG_DATA, 4);

	outportb(PCI_CONFIG_ADDR + 3, 0x01);					// Some weird detection bit, not in any spec...
	temp = inportl(PCI_CONFIG_ADDR);
	outportl(PCI_CONFIG_ADDR, 0x80000000L);
	if(inportl(PCI_CONFIG_ADDR) == 0x80000000L)
	{
		outportl(PCI_CONFIG_ADDR, temp);
		return true;
	}

	release_ioports(PCI_CONFIG_ADDR, 4);
	release_ioports(PCI_CONFIG_DATA, 4);
	
	return false;
}

// pci_readb()
//  Returns byte value at bus/dev/func/reg specified
unsigned char pci_readb(int bus, int dev, int func, int reg)
{
	unsigned long cmd;
	
	cmd = 0x80;		// b31    = Enable Data Register
	cmd <<= 8;
	cmd |= bus;		// b23:16 = Bus
	cmd <<= 5;
	cmd |= dev;		// b15:11 = Dev
	cmd <<= 3;
	cmd |= func;		// b10:8  = Func
	cmd <<= 8;
	cmd |= (reg & ~3);	// b7:2   = Register (dword) - b1:0 = 0
	
	outportl(PCI_CONFIG_ADDR, cmd);
	return inportb(PCI_CONFIG_DATA + (reg & 3));
}

// pci_readw()
//  Returns word value at bus/dev/func/reg specified
unsigned short pci_readw(int bus, int dev, int func, int reg)
{
	unsigned long cmd;
	
	cmd = 0x80;		// b31    = Enable Data Register
	cmd <<= 8;
	cmd |= bus;		// b23:16 = Bus
	cmd <<= 5;
	cmd |= dev;		// b15:11 = Dev
	cmd <<= 3;
	cmd |= func;		// b10:8  = Func
	cmd <<= 8;
	cmd |= (reg & ~3);	// b7:2   = Register (dword) - b1:0 = 0
	
	outportl(PCI_CONFIG_ADDR, cmd);
	return inportw(PCI_CONFIG_DATA + (reg & 2));
}

// pci_readl()
//  Returns dword value at bus/dev/func/reg specified
unsigned long pci_readl(int bus, int dev, int func, int reg)
{
	unsigned long cmd;
	
	cmd = 0x80;		// b31    = Enable Data Register
	cmd <<= 8;
	cmd |= bus;		// b23:16 = Bus
	cmd <<= 5;
	cmd |= dev;		// b15:11 = Dev
	cmd <<= 3;
	cmd |= func;		// b10:8  = Func
	cmd <<= 8;
	cmd |= (reg & ~3);	// b7:2   = Register (dword) - b1:0 = 0
	
	outportl(PCI_CONFIG_ADDR, cmd);
	return inportl(PCI_CONFIG_DATA);
}
