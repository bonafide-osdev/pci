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
//
//	05-05   Nick8325		Now uses the device manager

#include "os.h"
#include "diag.h"
#include "locks.h"
#include "devmgr/devmgr.h"
#include "malloc.h"
#include "internals.h"
#include "pci/pci_ipc.h"

unsigned device_count;
struct pci_device * devices;
device_t myself;

void start_driver(void)
{	
	unsigned i;
	
	dprintf("Checking for PCI Bus (mechanism #1)...");
	if(!pci_detect())
	{
		dprintf("not found\n");
		return;
	}
	
	dprintf("found\n");
	
	dprintf("Searching Host Bus...\n");
	
	// Find out how many devices there are
	device_count = pci_scanbus(0, NULL, false);
	
	// Now fill in all the device entries
	devices = (struct pci_device *)
		malloc(device_count * sizeof(struct pci_device));
		
	if (!devices) {
		dprintf("Ran out of memory!\n");
		return;
	}
	
	pci_scanbus(0, devices, true);
	
	// Now try to connect each device to a driver
	for (i = 0; i < device_count; i++) {
		// PCI device names are stored as "pci" + vendor ID + device ID
		hash_t h = hash_str(0, "pci");
		h = hash_int(h, devices[i].vendor_id);
		h = hash_int(h, devices[i].device_id);
		
		// The device manager already sends the new device our thread ID.
		// All we need to send on top of that is the slot number
		// TODO: Replace 0 with a valid device_id for the PCI driver
		devices[i].driver = new_device(myself, h, &i, sizeof(i));
	}
}

static bool check_slot(pid_t sender, unsigned slot) {
	if (slot >= device_count) return false;
	
	return devices[slot].driver == sender;
}

void entry(void) {
	
	// Pick a size. Any size. This is ugly. We need a better way of IPC.
	char buffer[1024];
	struct pci_request * r;
	
	set_ipc_name("pci.bin");
	
	dprintf("Waiting for device manager...\n");
	
	while(1) {
		int bus, dev, func;
		
		struct ipc_mesg ipc_in = { .to = INVALID_PID, .copy_data = buffer, .copy_length = 1024 };
		receive_ipc(&ipc_in);
		pid_t sender = ipc_in.to;
		u32 code = ipc_in.message;
		
		if (dispatch_devmgr_ipc(sender, code, buffer, 1024)) continue;
		
		r = (struct pci_request *)(&buffer[0]);
		
		switch(code) {
			case code_read:
				if (check_slot(sender, r->slot)) {
					bus = devices[r->slot].bus;
					dev = devices[r->slot].dev;
					func = devices[r->slot].func;
								
					if (r->all.read.size == 0)
						code = pci_readb(bus, dev, func, r->all.read.reg);
					else if (r->all.read.size == 1)
						code = pci_readw(bus, dev, func, r->all.read.reg);
					else if (r->all.read.size == 2)
						code = pci_readl(bus, dev, func, r->all.read.reg);
					else
						code = 0;
						
					post_ipc(sender, code, NULL, 0, NULL, 0);
				}
				
				break;
			default:
				dprintf("Unknown IPC\n");
		}
	}
}

bool cb_new_device(device_t parent, device_t yourself, unsigned device_type,
	void * data, size_t size)
{
	// Just allow one PCI bus.
	static bool inited = false;

	(void)parent;
	(void)data;
	(void)size;
	
	if (inited)
		return false;
	else if (device_type == hash_str(0, "PCI bus")) {
		inited = true;
		myself = yourself;
		start_driver();
		return true;
	} else return false;
}
