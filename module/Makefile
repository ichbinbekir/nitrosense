obj-m += acer_nitro16_wmi.o

KDIR ?= /lib/modules/$(shell uname -r)/build

all:
	$(MAKE) -C $(KDIR) M=$(PWD) modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean

load:
	sudo insmod acer_nitro16_wmi.ko

unload:
	sudo rmmod acer_nitro16_wmi || true
