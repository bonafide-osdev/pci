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

// Tell devmgr that this is the PCI bus's driver
static bool add_bus(cap_id devmgr){
	char data[sizeof(devmgr_packet) + sizeof(devmgr_add_bus)] __attribute__((aligned(4)));
	devmgr_packet *dp = (devmgr_packet *)data;
	devmgr_add_bus *dab = (devmgr_add_bus *)dp->data;
	memset(data, 0, sizeof(data));
	dp->type = DEVMGR_ADD_BUS;
	dp->data_length = sizeof(devmgr_add_bus);
	strcpy(dab->name, "PCI");
	return ipc_reply(devmgr, data, sizeof(data), NULL, 0);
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
	if(!add_bus(devmgr)){
		debug_printf("PCI: Couldn't talk to devmgr\n");
		return;
	}
	debug_printf("PCI: sent\n");
	while(1){
		yield(); // (there's nothing to do yet)
	}
}
