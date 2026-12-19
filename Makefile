# SPDX-License-Identifier: GPL-2.0
#
# Out-of-tree build of platdrv against any kernel tree you point it at.
#
#   make                        # running kernel
#   make KVER=6.6.30            # another installed kernel's headers
#   make KDIR=~/src/linux-6.6   # a prepared source/build tree
#   make clean

MODULE_NAME := platdrv

obj-m := $(MODULE_NAME).o

$(MODULE_NAME)-y := \
	driver/platdrv_main.o \
	driver/platdrv_sysfs.o \
	driver/platdrv_wq.o \
	compat/kcompat.o

# Optional: only linked when the target kernel has debugfs enabled.
$(MODULE_NAME)-$(CONFIG_DEBUG_FS) += driver/platdrv_debugfs.o

ccflags-y += -I$(CURDIR)/include -I$(CURDIR)/compat
ccflags-y += -Wall

KVER ?= $(shell uname -r)
KDIR ?= /lib/modules/$(KVER)/build

all:
	@test -d $(KDIR) || { \
		echo "no kernel build tree at $(KDIR)"; \
		echo "install linux-headers-$(KVER), or pass KVER=/KDIR="; \
		exit 1; }
	$(MAKE) -C $(KDIR) M=$(CURDIR) modules

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) clean

modules_install:
	$(MAKE) -C $(KDIR) M=$(CURDIR) modules_install

help:
	@echo "make                       build against $(KVER)"
	@echo "make KVER=<release>        build against an installed kernel"
	@echo "make KDIR=<linux-tree>     build against a prepared source tree"
	@echo "make clean                 remove build output"

.PHONY: all clean modules_install help
