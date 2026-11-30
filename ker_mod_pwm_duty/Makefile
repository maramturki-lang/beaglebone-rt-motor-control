# A compiler SUR LA CARTE (en-tetes linux-headers-$(uname -r) installes) :
#   make            -> pwm_duty.ko
#   sudo insmod pwm_duty.ko
obj-m += pwm_duty.o

KDIR ?= /lib/modules/$(shell uname -r)/build

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) modules

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) clean
