# Cross-compile on the PC:  make
# Copy to the board:        scp build/rt_latency debian@192.168.7.2:~/
# Run on the board:         sudo ./rt_latency

APP     = rt_latency
BIN_DIR = ./build
# Chaine croisee ARM (GCC arm-none-linux-gnueabihf). Par defaut, elle est cherchee
# dans le PATH ; sinon : make CROSS=/chemin/vers/bin/arm-none-linux-gnueabihf-
CROSS  ?= arm-none-linux-gnueabihf-
CC      = $(CROSS)gcc

SYSR   ?= $(abspath $(CURDIR)/../sysroot_bbb)

CFLAGS   = -Wall -Wextra -O2
INCLUDES = -I$(SYSR)/usr/include/arm-linux-gnueabihf
LIBDIRS  = -L$(SYSR)/usr/lib/arm-linux-gnueabihf

$(BIN_DIR)/$(APP): $(APP).c
	mkdir -p $(BIN_DIR)
	$(CC) --sysroot=$(SYSR) $(CFLAGS) $(INCLUDES) \
	  -o $@ $< $(LIBDIRS) -B$(SYSR)/usr/lib/arm-linux-gnueabihf

.PHONY: clean
clean:
	rm -f $(BIN_DIR)/$(APP)
