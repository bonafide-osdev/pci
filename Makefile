MODULE_NAME = pci
C_CODE = main.c bus.c
ASM_CODE = 
CLEAN = 
ALL_TARGETS =
# The device manager library (svn r625)
LDOPTS += $(STAGING)/lib/libdevmgr.a

include $(BUILD_HELPERS)/Makefile.user
