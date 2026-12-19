# PSGAMES.PRG - APJ-OS games launcher (box-art wheel, starts STBOX.PRG)
# Build:  make        (produces PSGAMES.PRG)

CROSS   ?= m68k-atari-mint-
MINTBIN ?= /opt/cross-mint/bin
CC       = $(MINTBIN)/$(CROSS)gcc
STRIP    = $(MINTBIN)/$(CROSS)strip
CFLAGS   = -O2 -Wall -m68020-60
TARGET   = PSGAMES.PRG
SRCS     = psgames.c gameui.c gamelib.c ../apjgui/apjskin.c
HDRS     = gameui.h gamelib.h stb_image.h ../apjgui/apjskin.h ../apjgui/apjgui.h

$(TARGET): $(SRCS) $(HDRS)
	$(CC) $(CFLAGS) -o $@ $(SRCS) -lgem
	$(STRIP) $@ 2>/dev/null || true

clean:
	rm -f $(TARGET)

.PHONY: clean
