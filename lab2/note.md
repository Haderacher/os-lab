# 步骤

## write kernel module source code


## Compiling kernel modules

Compiling a kernel module differs from compiling an user program. 
1. First, other headers should be used. Also, the module should not be linked to libraries. 
2. And, last but not least, the module must be compiled with the **same options** as the kernel in which we load the module. 

For these reasons, there is a standard compilation method (kbuild). This method requires the use of two files: a Makefile and a Kbuild file.

calling make on the Makefile file in the example shown will result in the make invocation in the kernel source directory (/lib/modules/`uname -r`/build) and referring to the current directory (M = `pwd`). This process ultimately leads to reading the Kbuild file from the current directory and compiling the module as instructed in this file.

An example of a Kbuild file that uses several sub-modules is shown below:

```kbuild
EXTRA_CFLAGS = -Wall -g

obj-m        = supermodule.o
supermodule-y = module-a.o module-b.o
```

For the example above, the steps to compile are:

compile the module-a.c and module-b.c sources, resulting in module-a.o and module-b.o objects
module-a.o and module-b.o will then be linked in supermodule.o
from supermodule.o will be created supermodule.ko module


The suffix of targets in Kbuild determines how they are used, as follows:

- M (modules) is a target for loadable kernel modules
- Y (yes) represents a target for object files to be compiled and then linked to a module ($(mode_name)-y) or within the kernel (obj-y)
- any other target suffix will be ignored by Kbuild and will not be compiled

## Loading/unloading a kernel module

To load a kernel module, use the insmod utility. This utility receives as a parameter the path to the *.ko file in which the module was compiled and linked. Unloading the module from the kernel is done using the rmmod command, which receives the module name as a parameter.

```shell
sudo insmod lab2-1.ko
sudo dmesg | tail -5
```

```shell
sudo rmmod module.ko
```