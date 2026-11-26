PS3DEV ?= /opt/ps3sdk
PSL1GHT ?= $(PS3DEV)
export PS3DEV PSL1GHT
include $(PSL1GHT)/ppu_rules
TARGET := saber_shelf
TITLE := SaberShelf
APPID := SHLF00001
CONTENTID := UP0001-$(APPID)_00-SABERSHELF000001
BUILDDIR := $(CURDIR)/build
PKGFILES := $(CURDIR)/local/package
ICON0 := $(CURDIR)/local/ICON0.PNG
SFOXML := $(BUILDDIR)/ss-sfo.xml
CPPFLAGS += -Isrc -I$(PORTLIBS)/include/SDL2 -I$(PORTLIBS)/include -I$(PORTLIBS)/include/freetype2 $(LIBPSL1GHT_INC)
CFLAGS += -std=gnu99 -O2 -Wall -Wextra -ffunction-sections -fdata-sections $(MACHDEP)
CPPFLAGS += -MMD -MP
CPPFLAGS += -DNL_NATIVE_DISPLAY
LDFLAGS += $(LIBPSL1GHT_LIB) -L$(PORTLIBS)/lib -Wl,--gc-sections
LDLIBS := -lSDL2 -lfreetype -lpng -ljpeg -lz -lgcm_sys -lrsx -lsysutil -lio -laudio -lrt -llv2 -lm -lcurl -lmbedtls -lmbedx509 -lmbedcrypto -lnet -lnetctl -lsysmodule
OBJECTS := $(addprefix $(BUILDDIR)/,main.o shelf.o scan.o sfo.o covers.o weblaunch.o ui.o display.o runtime_ps3.o)
.PHONY: all pkg host-test
all: $(TARGET).self
pkg: $(TARGET).pkg
$(TARGET).elf: $(OBJECTS) Makefile
	$(CC) $(LDFLAGS) $(OBJECTS) $(LDLIBS) -o $@
PACKAGE_ASSETS := $(shell find $(PKGFILES) -type f 2>/dev/null)
$(TARGET).pkg: $(TARGET).self Makefile $(ICON0) $(PACKAGE_ASSETS) $(SFOXML)
$(SFOXML): src/version.h tools/make_sfo_xml.py $(PS3DEV)/bin/sfo.xml
	python3 tools/make_sfo_xml.py src/version.h $(PS3DEV)/bin/sfo.xml $@
# Assets are data, so do not search SDK executable/%.o implicit rules for them.
$(PACKAGE_ASSETS): ;
$(BUILDDIR)/%.o: src/%.c Makefile
	mkdir -p $(BUILDDIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
host-test:
	mkdir -p build
	python3 tests/make_fixtures.py build/fixtures
	gcc -std=c99 -Wall -Wextra -Werror -Isrc tests/test_shelf.c src/shelf.c src/scan.c src/sfo.c -o build/test_shelf
	./build/test_shelf build/fixtures build
-include $(OBJECTS:.o=.d)
