# Cross-compile on the PC:  make
# Copy to the board:        scp build/regul_pid debian@192.168.7.2:~/
# Run on the board:         sudo ./regul_pid   (module pwm_duty charge)

APP     = regul_pid
BIN_DIR = ./build
# Chaine croisee ARM (GCC arm-none-linux-gnueabihf). Par defaut, elle est cherchee
# dans le PATH ; sinon : make CROSS=/chemin/vers/bin/arm-none-linux-gnueabihf-
CROSS  ?= arm-none-linux-gnueabihf-
CC      = $(CROSS)gcc

SYSR   ?= $(abspath $(CURDIR)/../sysroot_bbb)
GPIOD  ?= $(abspath $(CURDIR)/../libgpiod-arm)
# dossier de libgpiod.so.3 sur la carte (utilisateur debian par defaut)
RPATH  ?= /home/debian/lib

CFLAGS  = -Wall -Wextra -O2
# libgpiod v2 include/lib FIRST so the sysroot's v1 gpiod.h is never used
INCLUDES = -I$(GPIOD)/include -I$(SYSR)/usr/include/arm-linux-gnueabihf
LIBDIRS  = -L$(GPIOD)/lib -L$(SYSR)/usr/lib/arm-linux-gnueabihf
LINKLIB  = -lgpiod -lpthread -lrt

$(BIN_DIR)/$(APP): $(APP).c
	mkdir -p $(BIN_DIR)
	$(CC) --sysroot=$(SYSR) $(CFLAGS) $(INCLUDES) \
	  -o $@ $< $(LIBDIRS) -B$(SYSR)/usr/lib/arm-linux-gnueabihf \
	  $(LINKLIB) -Wl,-rpath,$(RPATH)

.PHONY: clean
clean:
	rm -f $(BIN_DIR)/$(APP)
