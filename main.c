/* TODO / METHOD / COMMENTS

	Sorry guys, can't continue working on this any
	more. I'll quickly run over the plans that there
	were for this:-
	
		A simple IPC protocol which would allow
		the drivers to read config settings and
		write them.
		
		Security would be implemented by having
		another "device manager" module (would
		also deal with USB etc.) which keeps a
		list of the drivers loaded and what
		device they're for. On every request
		(shouldn't be too many to the pci mod
		to slow things down) an IPC would be
		sent to the device manager to check that
		the thread was the driver for that
		device.
		
	Good Luck to whoever continues this...
*/

// BFOS - PCI Bus Driver
// 
// Revision History:-
//	12-04	Therx			Initial Implementation
//					Only supports Config Mechanism #1

#include "os.h"
#include "io.h"
#include "diag.h"
#include "console.h"
#include "locks.h"

#define PCI_CONFIG_ADDR		0xCF8
#define PCI_CONFIG_DATA		0xCFC

unsigned char	pci_detect(void);

unsigned char	pci_readb(int bus, int dev, int func, int reg);
unsigned short	pci_readw(int bus, int dev, int func, int reg);
unsigned long	pci_readl(int bus, int dev, int func, int reg);

void		pci_scanbus(int bus);

void entry(void)
{	
	set_ipc_name("pci");
	
	grab_ioports(PCI_CONFIG_ADDR, 4);
	grab_ioports(PCI_CONFIG_DATA, 4);

	dprintf("Checking for PCI Bus (mechanism #1)...\n");
	if(!pci_detect())
	{
		dprintf("not found\n");
		release_ioports(PCI_CONFIG_ADDR, 4);
		release_ioports(PCI_CONFIG_DATA, 4);
		return;
	}
	
	dprintf("found\n");
	
	dprintf("Searching Host Bus...\n");
	pci_scanbus(0);
	
	while(1) i_give_up();
}


void pci_scanbus(int bus)
{
	int dev, func, vendor;

	for(dev = 0; dev < 32; dev++)
	{
		for(func = 0; func < 8; func++)
		{
			vendor = pci_readw(bus, dev, func, 0);
			if((vendor == 0xFFFF) || (vendor == 0))
				continue;
			
			if(pci_readb(bus, dev, func, 0x0E) == 1)
			{
				dprintf("PCI to PCI Bridge : Bus %d to %d\n", pci_readb(bus, dev, func, 0x18), pci_readb(bus, dev, func, 0x19));					
				pci_scanbus(pci_readb(bus, dev, func, 0x19));
			}
			else
			{					
				dprintf("Found device %x by vendor %x @ %d.%d.%d\n", pci_readw(bus, dev, func, 0x2), vendor, bus, dev, func);
			}
		}
	}
	
}

// pci_detect()
//  Determines whether a PCI bus supporting mechanism #1 is present
//  Returns 1 if present, 0 otherwise
unsigned char pci_detect(void)
{
	unsigned long temp;

	outportb(PCI_CONFIG_ADDR + 3, 0x01);					// Some weird detection bit, not in any spec...
	temp = inportl(PCI_CONFIG_ADDR);
	outportl(PCI_CONFIG_ADDR, 0x80000000L);
	if(inportl(PCI_CONFIG_ADDR) == 0x80000000L)
	{
		outportl(PCI_CONFIG_ADDR, temp);
		return 1;
	}
	return 0;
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
