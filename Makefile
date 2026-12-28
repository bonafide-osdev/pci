MODULE_NAME = pci
C_CODE = main.c pci.c message.c move.c
ASM_CODE =
CLEAN =
ALL_TARGETS =

LDOPTS = $(STAGING)/lib/libdevmgr.a
ALL_OBJS = $(STAGING)/lib/libdevmgr.a

include $(BUILD_HELPERS)/Makefile.user
