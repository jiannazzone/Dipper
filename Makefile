##############################################################################
# Build global options
# NOTE: Can be overridden externally.
#

# Compiler options here.
ifeq ($(USE_OPT),)
USE_OPT = -O2 -fno-inline-small-functions -ggdb -fomit-frame-pointer -falign-functions=16 --specs=nano.specs -fstack-usage -std=c11
endif
# additional options, use math optimisations
USE_OPT+= -ffast-math -fsingle-precision-constant
# additional size optimisations (also give small speedup)
USE_OPT+= -fno-reorder-blocks
# small size optimisations (slowdown code)
#USE_OPT+= -fno-jump-tables -fno-move-loop-invariants

# C specific options here (added to USE_OPT).
ifeq ($(USE_COPT),)
  USE_COPT =
endif

# C++ specific options here (added to USE_OPT).
ifeq ($(USE_CPPOPT),)
  USE_CPPOPT = -fno-rtti
endif

# Enable this if you want the linker to remove unused code and data
ifeq ($(USE_LINK_GC),)
  USE_LINK_GC = yes
endif

# Linker extra options here.
ifeq ($(USE_LDOPT),)
  USE_LDOPT =
endif

# Enable this if you want link time optimizations (LTO)
ifeq ($(USE_LTO),)
  USE_LTO = no
endif

# If enabled, this option allows to compile the application in THUMB mode.
ifeq ($(USE_THUMB),)
  USE_THUMB = yes
endif

# Enable this if you want to see the full log while compiling.
ifeq ($(USE_VERBOSE_COMPILE),)
  USE_VERBOSE_COMPILE = no
endif

# If enabled, this option makes the build process faster by not compiling
# modules not used in the current configuration.
ifeq ($(USE_SMART_BUILD),)
  USE_SMART_BUILD = yes
endif

#
# Build global options
##############################################################################

# The build: the commit it was built from, "-dirty" with uncommitted changes
# (#23). Written to build/dipper_build.h only when it changes, so a new commit
# rebuilds the files that show it. Override with make DIPPER_BUILD=...
ifeq ($(DIPPER_BUILD),)
  DIPPER_BUILD := $(shell c=$$(git rev-parse --short=7 HEAD 2>/dev/null) && \
    { git update-index -q --refresh; git diff-index --quiet HEAD -- || c=$$c-dirty; echo $$c; } || echo unknown)
endif
DIPPER_BUILD_H = \#define DIPPER_BUILD "$(DIPPER_BUILD)"
$(shell mkdir -p build; echo '$(DIPPER_BUILD_H)' | cmp -s - build/dipper_build.h || echo '$(DIPPER_BUILD_H)' > build/dipper_build.h)

##############################################################################
# Architecture or project specific options
#

# Stack size to be allocated to the Cortex-M process stack. This stack is
# the stack used by the main() thread.
ifeq ($(USE_PROCESS_STACKSIZE),)
  USE_PROCESS_STACKSIZE = 0x200
endif
# Stack size to the allocated to the Cortex-M main/exceptions stack. This
# stack is used for processing interrupts and exceptions.
ifeq ($(USE_EXCEPTIONS_STACKSIZE),)
  USE_EXCEPTIONS_STACKSIZE = 0x100
endif
#
# Architecture or project specific options
##############################################################################

##############################################################################
# Project, sources and paths
#

# Define project name here
PROJECT = Dipper-H

# Imported source files and paths
#CHIBIOS = ../ChibiOS-RT
CHIBIOS = ChibiOS
PROJ = .
# Startup files.
# HAL-OSAL files (optional).
include $(CHIBIOS)/os/common/startup/ARMCMx/compilers/GCC/mk/startup_stm32f0xx.mk
include $(CHIBIOS)/os/hal/hal.mk
include $(CHIBIOS)/os/hal/ports/STM32/STM32F0xx/platform.mk
include NANOVNA_STM32_F072/board.mk

include $(CHIBIOS)/os/hal/osal/rt/osal.mk
# RTOS files (optional).
include $(CHIBIOS)/os/rt/rt.mk
include $(CHIBIOS)/os/common/ports/ARMCMx/compilers/GCC/mk/port_v6m.mk
# Other files (optional).
#include $(CHIBIOS)/test/rt/test.mk
include $(CHIBIOS)/os/hal/lib/streams/streams.mk
#include $(CHIBIOS)/os/various/shell/shell.mk

# Define linker script file here
LDSCRIPT= NANOVNA_STM32_F072/STM32F072xB.ld

# C sources that can be compiled in ARM or THUMB mode depending on the global
# setting.
CSRC = $(STARTUPSRC) \
       $(KERNSRC) \
       $(PORTSRC) \
       $(OSALSRC) \
       $(HALSRC) \
       $(PLATFORMSRC) \
       $(BOARDSRC) \
       $(STREAMSSRC) \
       FatFs/ff.c \
       FatFs/ffunicode.c \
       fonts/Font5x7.c \
       fonts/Font6x10.c \
       usbcfg.c \
       gfx/dt_gfx.c gfx/dt_fonts.c \
       main.c common.c si5351.c tlv320aic3204.c dsp.c ui.c screens.c bands.c cal_check.c lcd.c data_storage.c hardware.c vna_math.c

# C++ sources that can be compiled in ARM or THUMB mode depending on the global
# setting.
CPPSRC =

# C sources to be compiled in ARM mode regardless of the global setting.
# NOTE: Mixing ARM and THUMB mode enables the -mthumb-interwork compiler
#       option that results in lower performance and larger code size.
ACSRC =

# C++ sources to be compiled in ARM mode regardless of the global setting.
# NOTE: Mixing ARM and THUMB mode enables the -mthumb-interwork compiler
#       option that results in lower performance and larger code size.
ACPPSRC =

# C sources to be compiled in THUMB mode regardless of the global setting.
# NOTE: Mixing ARM and THUMB mode enables the -mthumb-interwork compiler
#       option that results in lower performance and larger code size.
TCSRC =

# C sources to be compiled in THUMB mode regardless of the global setting.
# NOTE: Mixing ARM and THUMB mode enables the -mthumb-interwork compiler
#       option that results in lower performance and larger code size.
TCPPSRC =

# List ASM source files here
ASMSRC = $(STARTUPASM) $(PORTASM) $(OSALASM)

INCDIR = $(STARTUPINC) $(KERNINC) $(PORTINC) $(OSALINC) \
         $(HALINC) $(PLATFORMINC) $(BOARDINC)  \
         $(STREAMSINC)

#
# Project, sources and paths
##############################################################################

##############################################################################
# Compiler settings
#

MCU  = cortex-m0

#TRGT = arm-elf-
TRGT = arm-none-eabi-
CC   = $(TRGT)gcc
CPPC = $(TRGT)g++
# Enable loading with g++ only if you need C++ runtime support.
# NOTE: You can use C++ even without C++ support if you are careful. C++
#       runtime support makes code size explode.
LD   = $(TRGT)gcc
#LD   = $(TRGT)g++
CP   = $(TRGT)objcopy
AS   = $(TRGT)gcc -x assembler-with-cpp
AR   = $(TRGT)ar
OD   = $(TRGT)objdump
SZ   = $(TRGT)size
HEX  = $(CP) -O ihex
BIN  = $(CP) -O binary
ELF  = $(CP) -O elf

# ARM-specific options here
AOPT =

# THUMB-specific options here
TOPT = -mthumb -DTHUMB

# Define C warning options here
CWARN = -Wall -Wextra -Wundef -Wstrict-prototypes

# Define C++ warning options here
CPPWARN = -Wall -Wextra -Wundef

#
# Compiler settings
##############################################################################

##############################################################################
# Start of user section
#

# List all user C define here, like -D_DEBUG=1
UDEFS = -DARM_MATH_CM0
#Enable if use RTC and need auto select source LSE or LSI
UDEFS+= -DVNA_AUTO_SELECT_RTC_SOURCE
#Enable if install external 32.768kHz clock quartz on PC14 and PC15 pins on STM32 CPU and no VNA_AUTO_SELECT_RTC_SOURCE
#UDEFS+= -DVNA_USE_LSE

# Define ASM defines here
UADEFS =

# List all user directories here
UINCDIR = gfx build

# List the user directory to look for the libraries here
ULIBDIR =

# List all user libraries here
ULIBS = -lm

#
# End of user defines
##############################################################################

RULESPATH = $(CHIBIOS)/os/common/startup/ARMCMx/compilers/GCC
include $(RULESPATH)/rules.mk

flash: build/$(PROJECT).bin
	dfu-util -d 0483:df11 -a 0 -s 0x08000000:leave -D build/$(PROJECT).bin

TAGS: Makefile
	@etags *.[ch] NANOVNA_STM32_F072/*.[ch] $(shell find ChibiOS/os/hal/ports/STM32/STM32F0xx ChibiOS/os -name \*.\[ch\] -print)
	@ls -l TAGS


# Host tests: built and run on this machine, not the H
HOSTCC ?= cc
test:
	@mkdir -p build/host
	$(HOSTCC) -std=c11 -Wall -Wextra -Werror -I. -o build/host/cal_store_test tools/sim/cal_store_test.c -lm
	build/host/cal_store_test
	$(HOSTCC) -std=c11 -Wall -Wextra -Werror -I. -o build/host/cal_check_test tools/sim/cal_check_test.c cal_check.c -lm
	build/host/cal_check_test
	$(HOSTCC) -std=c11 -Wall -Wextra -Werror -I. -o build/host/touch_map_test tools/sim/touch_map_test.c
	build/host/touch_map_test

# PC simulator: Dipper's screens drawn through dt_gfx, saved as build/sim/*.png
sim:
	@tools/sim/check-env.sh
	@mkdir -p build/host build/sim
	$(HOSTCC) -std=c11 -Wall -Wextra -Werror -DDIPPER_SIM -DDT_GFX_PEAKS -Itools/sim -Igfx -I. \
	  -o build/host/sim tools/sim/sim.c screens.c bands.c cal_check.c gfx/dt_gfx.c gfx/dt_fonts.c -lm
	build/host/sim build/sim

.PHONY: test sim
