#include "os.h"
#include "diag.h"

void entry(void) {
	set_ipc_name("pci");

	while(1) i_give_up();
}
