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

// Send devmgr the packet that's in data (with this type, and so much of its own
// data), and get the reply, which is the same sort of packet
static bool ask_devmgr(cap_id devmgr, char *data, u32 type, size_t data_length){
	devmgr_packet *dp = (devmgr_packet *)data;
	size_t size = sizeof(devmgr_packet) + data_length;
	dp->type = type;
	dp->data_length = data_length;
	return ipc_reply(devmgr, data, size, NULL, 0) && get_packet(&devmgr, data) >= size && dp->type == type;
}

// Tell devmgr that this is the PCI bus's driver. Returns the driver's id (0: it
// didn't get one)
static u32 add_bus(cap_id devmgr, char *data){
	devmgr_add_bus *dab = (devmgr_add_bus *)((devmgr_packet *)data)->data;
	memset(dab, 0, sizeof(devmgr_add_bus));
	strcpy(dab->name, "PCI");
	return ask_devmgr(devmgr, data, DEVMGR_ADD_BUS, sizeof(devmgr_add_bus)) ? dab->id2 : 0;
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

// Tell devmgr about the devices. id is this driver's
static bool add_devices(cap_id devmgr, char *data, u32 id){
	devmgr_bus_add_device *dbad = (devmgr_bus_add_device *)((devmgr_packet *)data)->data;
	for(size_t i = 0; i < device_count; i++){
		dbad->id = (devices[i].bus << 16) + (devices[i].dev << 8) + devices[i].func;
		dbad->busid = id;
		dbad->status = DEVICE_CONNECTED | DEVICE_ACTIVE;
		if(!ask_devmgr(devmgr, data, DEVMGR_BUS_ADD_DEVICE, sizeof(devmgr_bus_add_device)) || dbad->status == 0){
			return false;
		}
		devices[i].id = dbad->status;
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
	if(!add_devices(devmgr, data, id)){
		debug_printf("PCI: FAILURE telling devmgr about them\n");
		return;
	}
	debug_printf("PCI: devmgr knows about them\n");
	while(1){
		cap_id from = { CAP_ALL };
		size_t s = get_packet(&from, data);
		devmgr_packet *dp = (devmgr_packet *)data;
		if(s >= sizeof(devmgr_packet)){
			debug_printf("PCI: not handling 0x%x atm\n", dp->type);
		}
	}
}
