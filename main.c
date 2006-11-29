//              ---- main.c ----
// this source code (making up part of the pci driver)
// is copyright 2006 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

#include "os/os.h"
#include "stdlib.h"
#include "string.h"
#include "extra/diag.h"
#include "devmgr/devmgr.h"

#include "pci.h"

#define DATA_SIZE 4096

// Wait for a packet from someone (CAP_ALL: from anyone, and then it says who)
static size_t get_packet(cap_id *from, char *data){
	cap_id cap;
	size_t s;
	do{
		cap = *from;
		s = ipc_recv(&cap, data, DATA_SIZE, NULL, 0, true);
	}while(s == 0); // (it doesn't wait yet)
	*from = cap;
	return s;
}

// Tell devmgr that this is the PCI bus's driver. Returns the id that it gives us
// (0: it didn't), and uses data for its reply
static u32 add_bus(cap_id devmgr, char *data){
	const size_t size = sizeof(devmgr_packet) + sizeof(devmgr_add_bus);
	devmgr_packet *dp = (devmgr_packet *)data;
	devmgr_add_bus *dab = (devmgr_add_bus *)dp->data;
	memset(data, 0, size);
	dp->type = DEVMGR_ADD_BUS;
	dp->data_length = sizeof(devmgr_add_bus);
	strcpy(dab->name, "PCI");
	if(!ipc_reply(devmgr, data, size, NULL, 0)){
		return 0;
	}
	if(get_packet(&devmgr, data) < size || dp->type != DEVMGR_ADD_BUS){
		return 0;
	}
	return dab->id;
}

static struct pci_device *devices;
static size_t device_count;

static bool find_devices(void){
	size_t max = pci_scanbus(0, NULL, 0, false);
	devices = calloc(max, sizeof(struct pci_device));
	if(devices == NULL){
		return false;
	}
	device_count = pci_scanbus(0, devices, max, true);
	if(device_count > max){
		device_count = max;
	}
	return true;
}

void entry(void){
	char *data = malloc(DATA_SIZE);
	if(data == NULL){
		debug_printf("PCI: no memory\n");
		return;
	}
	// devmgr's the first to say something (it's what loader told it about us)
	cap_id devmgr = { CAP_ALL };
	get_packet(&devmgr, data);
	if(!pci_find()){
		debug_printf("PCI: not found\n");
		return;
	}
	debug_printf("PCI: is a go\n");
	u32 id = add_bus(devmgr, data);
	if(id == 0){
		debug_printf("PCI: FAILURE getting a driver id\n");
		return;
	}
	debug_printf("PCI: we got a driver id of %u\n", id);
	if(!find_devices()){
		debug_printf("PCI: no memory\n");
		return;
	}
	debug_printf("PCI: found a total of %u devices\n", (unsigned)device_count);
	while(1){
		cap_id from = { CAP_ALL };
		size_t s = get_packet(&from, data);
		devmgr_packet *dp = (devmgr_packet *)data;
		if(s >= sizeof(devmgr_packet)){
			debug_printf("PCI: not handling 0x%x atm\n", dp->type);
		}
	}
}
