TARGET = PS4UI
OBJS = main.o

CFLAGS = -O2 -G0 -Wall
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBS = -lpng -lz -lm -lpspdebug -lpspdisplay -lpspctrl -lpsprtc

EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = PS4 UI

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak