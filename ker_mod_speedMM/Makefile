# A compiler SUR LA CARTE (en-tetes linux-headers-$(uname -r) installes) :
#   make            -> speed_measure.ko
#   sudo insmod speed_measure.ko
obj-m += speed_measure.o

KDIR ?= /lib/modules/$(shell uname -r)/build

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) modules

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) clean
