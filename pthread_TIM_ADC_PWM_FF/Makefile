# Cross-compile on the PC:
#   make            -> build/pthread_TIM_ADC_PWM_FF       (PWM 1 kHz, LED P9_12 : tests sans maquette)
#   make maquette   -> build/pthread_TIM_ADC_PWM_FF_10ms  (PWM 10 ms, LED P8_7 : maquette moteur)
# Copy to the board:  scp build/<programme> debian@192.168.7.2:~/
# Run on the board:   sudo ./<programme> [periode_ms] [sim]

APP     = pthread_TIM_ADC_PWM_FF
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
MAQUETTE = -DPWM_PERIOD_NS=10000000 -DGPIO_LINE_NAME='"P8_7"'

$(BIN_DIR)/$(APP): $(APP).c
	mkdir -p $(BIN_DIR)
	$(CC) --sysroot=$(SYSR) $(CFLAGS) $(INCLUDES) \
	  -o $@ $< $(LIBDIRS) -B$(SYSR)/usr/lib/arm-linux-gnueabihf \
	  $(LINKLIB) -Wl,-rpath,$(RPATH)

maquette: $(BIN_DIR)/$(APP)_10ms

$(BIN_DIR)/$(APP)_10ms: $(APP).c
	mkdir -p $(BIN_DIR)
	$(CC) --sysroot=$(SYSR) $(CFLAGS) $(MAQUETTE) $(INCLUDES) \
	  -o $@ $< $(LIBDIRS) -B$(SYSR)/usr/lib/arm-linux-gnueabihf \
	  $(LINKLIB) -Wl,-rpath,$(RPATH)

.PHONY: maquette clean
clean:
	rm -f $(BIN_DIR)/$(APP) $(BIN_DIR)/$(APP)_10ms
