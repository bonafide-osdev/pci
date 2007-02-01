//              ---- main.c ----
// this source code (making up part of the pci driver)
// is copyright 2006 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

#include "sys/os.h"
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

// Send the packet that's in data, with this type, and so much of its own data
static bool send_packet(cap_id to, char *data, u32 type, size_t data_length){
	devmgr_packet *dp = (devmgr_packet *)data;
	dp->type = type;
	dp->data_length = data_length;
	return ipc_reply(to, data, sizeof(devmgr_packet) + data_length, NULL, 0);
}

// Tell devmgr that this is the PCI bus's driver. Returns the driver's id (0: it
// didn't get one)
static u32 add_bus(cap_id devmgr, char *data){
	devmgr_add_bus *dab = (devmgr_add_bus *)((devmgr_packet *)data)->data;
	memset(dab, 0, sizeof(devmgr_add_bus));
	strcpy(dab->name, "PCI");
	size_t size = sizeof(devmgr_packet) + sizeof(devmgr_add_bus);
	if(!send_packet(devmgr, data, DEVMGR_ADD_BUS, sizeof(devmgr_add_bus)) || get_packet(&devmgr, data) < size || ((devmgr_packet *)data)->type != DEVMGR_ADD_BUS){
		return 0;
	}
	return dab->id2;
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

static u32 bus_id(const struct pci_device *d){
	return (d->bus << 16) + (d->dev << 8) + d->func;
}

static struct pci_device *find_device(u32 id){
	for(size_t i = 0; i < device_count; i++){
		if(bus_id(&devices[i]) == id){
			return &devices[i];
		}
	}
	return NULL;
}

// Tell devmgr about the devices. id is this driver's
static bool add_devices(cap_id devmgr, char *data, u32 id){
	devmgr_bus_add_device *dbad = (devmgr_bus_add_device *)((devmgr_packet *)data)->data;
	for(size_t i = 0; i < device_count; i++){
		dbad->id = bus_id(&devices[i]);
		dbad->busid = id;
		dbad->status = DEVICE_CONNECTED | DEVICE_ACTIVE;
		if(!send_packet(devmgr, data, DEVMGR_BUS_ADD_DEVICE, sizeof(devmgr_bus_add_device))){
			return false;
		}
	}
	return true;
}

// devmgr has given a device an id
static void device_added(const devmgr_bus_add_device *dbad){
	static size_t added = 0;
	struct pci_device *d = find_device(dbad->id);
	if(d == NULL || dbad->status == 0){
		debug_printf("PCI: FAILURE adding a device (0x%x)\n", dbad->id);
		return;
	}
	d->id = dbad->status;
	if(++added == device_count){
		debug_printf("PCI: devmgr knows about them\n");
	}
}

// devmgr wants to know something about a device. The packet's in data
static void get_info(cap_id devmgr, char *data){
	devmgr_bus_get_info *dbgi = (devmgr_bus_get_info *)((devmgr_packet *)data)->data;
	const struct pci_device *d = find_device(dbgi->id);
	if(d == NULL){
		debug_printf("PCI: devmgr asked about 0x%x, which isn't there\n", dbgi->id);
		return;
	}
	switch(dbgi->dit){
		case devmgr_vendev:
			dbgi->id = d->id;
			dbgi->info[0].start = d->vendor_id;
			dbgi->info[0].length = d->device_id;
			dbgi->info[0].extra = 0;
			dbgi->len = 1;
			if(!send_packet(devmgr, data, DEVMGR_BUS_GET_INFO, sizeof(devmgr_bus_get_info) + sizeof(devmgr_bus_get_info_part))){
				debug_printf("PCI: FAILURE answering devmgr\n");
			}
			break;
		default:
			debug_printf("PCI: cant get information about %u atm (sorry)\n", dbgi->dit);
			break;
	}
}

int main(void){
	char *data = malloc(DATA_SIZE);
	if(data == NULL){
		debug_printf("PCI: no memory\n");
		return 1;
	}
	// devmgr's the first to say something (it's what loader told it about us)
	cap_id devmgr = { CAP_ALL };
	get_packet(&devmgr, data);
	if(!pci_find()){
		debug_printf("PCI: not found\n");
		return 1;
	}
	debug_printf("PCI: is a go\n");
	u32 id = add_bus(devmgr, data);
	if(id == 0){
		debug_printf("PCI: FAILURE getting a driver id\n");
		return 1;
	}
	debug_printf("PCI: we got a driver id of %u\n", id);
	if(!find_devices()){
		debug_printf("PCI: no memory\n");
		return 1;
	}
	debug_printf("PCI: found a total of %u devices\n", (unsigned)device_count);
	if(!add_devices(devmgr, data, id)){
		debug_printf("PCI: FAILURE telling devmgr about them\n");
		return 1;
	}
	while(1){
		cap_id from = { CAP_ALL };
		size_t s = get_packet(&from, data);
		devmgr_packet *dp = (devmgr_packet *)data;
		if(s < sizeof(devmgr_packet)){
			continue;
		}
		size_t length = s - sizeof(devmgr_packet);
		if(dp->type == DEVMGR_BUS_ADD_DEVICE && length >= sizeof(devmgr_bus_add_device)){
			device_added((devmgr_bus_add_device *)dp->data);
		}else if(dp->type == DEVMGR_BUS_GET_INFO && length >= sizeof(devmgr_bus_get_info)){
			get_info(from, data);
		}else{
			debug_printf("PCI: not handling 0x%x atm\n", dp->type);
		}
	}
}
