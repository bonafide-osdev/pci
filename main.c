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

// Any of the packets that devmgr sends
union packet {
	devmgr_packet header;
	devmgr_add_driver driver;
	devmgr_add_bus bus;
	devmgr_bus_add_device device;
	devmgr_bus_get_info info;
};

// Wait for a packet of this type and size from devmgr
static void wait_for(cap_id *devmgr, union packet *p, u32 type, size_t size){
	cap_id cap;
	size_t s;
	do{
		cap = *devmgr; // (CAP_ALL: from anyone, and then it says who)
		s = ipc_recv(&cap, p, sizeof(*p), NULL, 0, true);
	}while(s != size || p->header.type != type);
	*devmgr = cap;
}

// The header of a packet of this type, for data like this
#define HEADER(TYPE, DATA) { TYPE, sizeof(DATA) - sizeof(devmgr_packet) }

// Tell devmgr that this driver (id is devmgr's for it) has the PCI bus, and get
// the bus's ids. Returns whether it worked
static bool add_bus(cap_id devmgr, u32 id, devmgr_bus_ids *bus){
	union packet p = { .bus = {
		.header = HEADER(DEVMGR_ADD_BUS, devmgr_add_bus),
		.name = "PCI",
		.id = { .DMD = id },
	} };
	if(!ipc_reply(devmgr, &p, sizeof(p.bus), NULL, 0)){
		return false;
	}
	wait_for(&devmgr, &p, DEVMGR_ADD_BUS, sizeof(p.bus));
	*bus = p.bus.id;
	return bus->DMB != 0;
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

// Our id for a device: where it is
static u32 device_id(const struct pci_device *d){
	return (d->bus << 16) + (d->dev << 8) + d->func;
}

static struct pci_device *find_device(u32 id){
	for(size_t i = 0; i < device_count; i++){
		if(device_id(&devices[i]) == id){
			return &devices[i];
		}
	}
	return NULL;
}

// Tell devmgr about the devices
static bool add_devices(cap_id devmgr, const devmgr_bus_ids *bus){
	for(size_t i = 0; i < device_count; i++){
		devmgr_bus_add_device dbad = {
			.header = HEADER(DEVMGR_BUS_ADD_DEVICE, dbad),
			.id = *bus,
			.Did = device_id(&devices[i]),
			.status = DEVICE_CONNECTED | DEVICE_ACTIVE,
		};
		if(!ipc_reply(devmgr, &dbad, sizeof(dbad), NULL, 0)){
			return false;
		}
	}
	return true;
}

// devmgr has given a device an id
static void device_added(const devmgr_bus_add_device *dbad){
	static size_t added = 0;
	struct pci_device *d = find_device(dbad->Did);
	if(d == NULL || dbad->DMid == 0){
		debug_printf("PCI: FAILURE adding a device (0x%x)\n", dbad->Did);
		return;
	}
	d->id = dbad->DMid;
	if(++added == device_count){
		debug_printf("PCI: devmgr knows about them\n");
	}
}

// devmgr wants to know something about a device
static void get_info(cap_id devmgr, devmgr_bus_get_info *dbgi){
	const struct pci_device *d = find_device(dbgi->Did);
	if(d == NULL || d->id != dbgi->DMid){
		debug_printf("PCI: devmgr asked about 0x%x, which isn't there\n", dbgi->Did);
		return;
	}
	switch(dbgi->dit){
		case devmgr_vendev:
			dbgi->info.start = d->vendor_id;
			dbgi->info.length = d->device_id;
			dbgi->info.extra = 0;
			if(!ipc_reply(devmgr, dbgi, sizeof(*dbgi), NULL, 0)){
				debug_printf("PCI: FAILURE answering devmgr\n");
			}
			break;
		default:
			debug_printf("PCI: cant get information about %u atm (sorry)\n", dbgi->dit);
			break;
	}
}

int main(void){
	union packet p;
	devmgr_bus_ids bus;
	// devmgr's the first to say something (it's what loader told it about us)
	cap_id devmgr = { CAP_ALL };
	wait_for(&devmgr, &p, DEVMGR_ADD_DRIVER, sizeof(p.driver));
	if(!pci_find()){
		debug_printf("PCI: not found\n");
		return 1;
	}
	debug_printf("PCI: is a go (driver id = %u)\n", p.driver.id);
	if(!add_bus(devmgr, p.driver.id, &bus)){
		debug_printf("PCI: FAILURE getting a bus id\n");
		return 1;
	}
	debug_printf("PCI: we got a bus id of %u\n", bus.DMB);
	if(!find_devices()){
		debug_printf("PCI: no memory\n");
		return 1;
	}
	debug_printf("PCI: found a total of %u devices\n", (unsigned)device_count);
	if(!add_devices(devmgr, &bus)){
		debug_printf("PCI: FAILURE telling devmgr about them\n");
		return 1;
	}
	while(1){
		cap_id from = { CAP_ALL };
		size_t s = ipc_recv(&from, &p, sizeof(p), NULL, 0, true);
		if(s == 0){
			continue; // (it doesn't wait yet)
		}
		if(s == sizeof(p.device) && p.header.type == DEVMGR_BUS_ADD_DEVICE){
			device_added(&p.device);
		}else if(s == sizeof(p.info) && p.header.type == DEVMGR_BUS_GET_INFO){
			get_info(from, &p.info);
		}else{
			debug_printf("PCI: not handling 0x%x atm\n", s < sizeof(p.header) ? 0 : p.header.type);
		}
	}
}
