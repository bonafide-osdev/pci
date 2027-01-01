//              ---- main.c ----
// this source code (making up part of the pci driver)
// is copyright 2006 Scott Parlane, ALL RIGHTS RESERVED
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
	devmgr_bus_add_device device;
	devmgr_bus_get_info info;
};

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
	pci_take_from_bios(devices, device_count);
	pci_quiet(devices, device_count);
	pci_move_registers(devices, device_count);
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
static bool add_devices(const devmgr_bus_ids *bus){
	for(size_t i = 0; i < device_count; i++){
		if(!devmgr_bus_new_device(bus, device_id(&devices[i]), DEVICE_CONNECTED | DEVICE_ACTIVE)){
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
		printf("PCI: FAILURE adding a device (0x%x)\n", dbad->Did);
		return;
	}
	d->id = dbad->DMid;
	if(++added == device_count){
		printf("PCI: devmgr knows about them\n");
	}
}

// Where the first of a device's I/O ports (or memory) is, and how much there is: it's
// 0 if it doesn't have any
static u32 find_bar(const struct pci_device *d, bool io, u64 *length){
	int bars = pci_bars(d->bus, d->dev, d->func);
	for(int i = 0; i < bars; i++){
		u16 reg = PCI_BAR0 + i * 4;
		u32 bar = pci_readl(d->bus, d->dev, d->func, reg);
		u32 mask = (bar & 1) ? 0xFFFFFFFC : 0xFFFFFFF0;
		if((bar & 1) == io && (bar & mask) != 0){
			*length = pci_bar_size(d->bus, d->dev, d->func, reg);
			return bar & mask;
		}
		if((bar & 7) == 4){ // (a 64-bit one: the next is the top half of it)
			i++;
		}
	}
	*length = 0;
	return 0;
}

// Which interrupt it has: one of its own if it can, or else the wire that the BIOS chose. 0: it hasn't got one
static u8 find_irq(const struct pci_device *d, bool message){
	// (where it is in the list, so it's the same if this is started again)
	const size_t which = d - devices;
	struct irq_msg m;
	if(message && which < MESSAGE_IRQS && irq_message(MESSAGE_IRQ + which, &m) && pci_use_message(d, &m)){
		printf("PCI: %u.%u.%u has an interrupt of its own (%u)\n", d->bus, d->dev, d->func, (unsigned)(MESSAGE_IRQ + which));
		return MESSAGE_IRQ + which;
	}
	pci_use_wire(d);
	const u8 wire = pci_readb(d->bus, d->dev, d->func, PCI_INTERRUPT_LINE);
	return wire < PCI_WIRES ? wire : 0;
}

// devmgr wants to know something about a device
static void get_info(cap_id devmgr, devmgr_bus_get_info *dbgi){
	const struct pci_device *d = find_device(dbgi->Did);
	if(d == NULL || d->id != dbgi->DMid){
		printf("PCI: devmgr asked about 0x%x, which isn't there\n", dbgi->Did);
		return;
	}
	devmgr_bus_get_info_part info = { 0, 0, 0 };
	switch(dbgi->dit){
		case devmgr_vendev:
			info.start = d->vendor_id;
			info.length = d->device_id;
			break;
		case devmgr_io:
		case devmgr_mem:
			// (it has a driver now, as that's who wants this)
			pci_enable(d->bus, d->dev, d->func);
			pci_take_usb3_ports(d);
			info.start = find_bar(d, dbgi->dit == devmgr_io, &info.length);
			break;
		case devmgr_irq:
			info.start = find_irq(d, dbgi->info.extra == DEVMGR_IRQ_MESSAGE);
			break;
		case devmgr_class:
			info.start = pci_readl(d->bus, d->dev, d->func, PCI_REVISION) >> 8;
			break;
		case devmgr_off:
			// (it's still where it was, for its next driver)
			pci_disable(d->bus, d->dev, d->func);
			pci_use_wire(d);
			info.start = 1; // (what it's in the middle of can finish once it's on again)
			break;
		case devmgr_cust: // (part of its configuration)
			info.extra = dbgi->info.extra;
			if(info.extra < 0x100 && info.extra % 4 == 0){
				info.start = pci_readl(d->bus, d->dev, d->func, info.extra);
				info.length = 4;
			}
			break;
		default:
			printf("PCI: cant get information about %u atm (sorry)\n", dbgi->dit);
			return;
	}
	dbgi->info = info;
	if(!ipc_reply(devmgr, dbgi, sizeof(*dbgi), NULL, 0)){
		printf("PCI: FAILURE answering devmgr\n");
	}
}

int main(void){
	union packet p;
	devmgr_bus_ids bus;
	if(!devmgr_driv_init("PCI", "INTERNAL", "BUS")){
		printf("PCI: FAILURE telling devmgr about us\n");
		return 1;
	}
	if(!pci_find()){
		printf("PCI: not found\n");
		return 1;
	}
	printf("PCI: is a go\n");
	if(!devmgr_bus_make("PCI", 0, &bus)){
		printf("PCI: FAILURE getting a bus id\n");
		return 1;
	}
	printf("PCI: we got a bus id of %u\n", bus.DMB);
	if(!find_devices()){
		printf("PCI: no memory\n");
		return 1;
	}
	printf("PCI: found a total of %u devices\n", (unsigned)device_count);
	if(!add_devices(&bus)){
		printf("PCI: FAILURE telling devmgr about them\n");
		return 1;
	}
	while(1){
		cap_id from = devmgr_get_cap();
		size_t s = ipc_recv(&from, &p, sizeof(p), NULL, 0, true);
		if(s == 0){
			continue; // (it doesn't wait yet)
		}
		if(s == sizeof(p.device) && p.header.type == DEVMGR_BUS_ADD_DEVICE){
			device_added(&p.device);
		}else if(s == sizeof(p.info) && p.header.type == DEVMGR_BUS_GET_INFO){
			get_info(from, &p.info);
		}else{
			printf("PCI: not handling 0x%x atm\n", s < sizeof(p.header) ? 0 : p.header.type);
		}
	}
}
