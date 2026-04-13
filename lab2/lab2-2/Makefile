KDIR = /lib/modules/`uname -r`/build

.PHONY: kbuild clean

kbuild:
	make -C $(KDIR) M=`pwd` modules

clean:
	make -C $(KDIR) M=`pwd` clean

