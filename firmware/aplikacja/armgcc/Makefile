# SPD70W - program glowny (nRF52810 + S312).
PROJECT_NAME     := spd70w
TARGETS          := spd70w
# make SD=s112 - wersja pod pakiet radiowy bez ANT (osobny folder i osobny plik .ld)
SD ?= s312
SD_D := $(if $(filter s112,$(SD)),S112,S312)
SUF := $(if $(filter s112,$(SD)),_s112)
OUTPUT_DIRECTORY := _build$(SUF)
# Wlasna sciezka: make SDK_ROOT=/sciezka albo plik firmware/lokalne.mk
-include ../../lokalne.mk
SDK_ROOT ?= $(HOME)/nRF5_SDK_15.3.0_59ac345
PROJ_DIR := ..

$(OUTPUT_DIRECTORY)/spd70w.out: \
  LINKER_SCRIPT  := spd70w$(SUF).ld

SRC_FILES += \
  $(SDK_ROOT)/modules/nrfx/mdk/gcc_startup_nrf52810.S \
  $(SDK_ROOT)/modules/nrfx/mdk/system_nrf52810.c \
  $(SDK_ROOT)/components/softdevice/common/nrf_sdh.c \
  $(SDK_ROOT)/components/softdevice/common/nrf_sdh_ble.c \
  $(SDK_ROOT)/components/libraries/experimental_section_vars/nrf_section_iter.c \
  $(SDK_ROOT)/components/libraries/atomic/nrf_atomic.c \
  $(SDK_ROOT)/components/libraries/util/app_util_platform.c \
  $(PROJ_DIR)/main.c \
  $(PROJ_DIR)/polecenia.c \
  $(PROJ_DIR)/obroty.c \
  $(PROJ_DIR)/harmonogram.c \
  $(PROJ_DIR)/strony.c \
  $(PROJ_DIR)/podglad.c \
  $(PROJ_DIR)/wlasny.c \

INC_FOLDERS += \
  $(PROJ_DIR) \
  $(PROJ_DIR)/config \
  $(SDK_ROOT)/components \
  $(SDK_ROOT)/modules/nrfx/mdk \
  $(SDK_ROOT)/modules/nrfx \
  $(SDK_ROOT)/modules/nrfx/hal \
  $(SDK_ROOT)/integration/nrfx \
  $(SDK_ROOT)/components/toolchain/cmsis/include \
  $(SDK_ROOT)/components/softdevice/common \
  $(SDK_ROOT)/components/softdevice/$(SD)/headers \
  $(SDK_ROOT)/components/softdevice/$(SD)/headers/nrf52 \
  $(SDK_ROOT)/components/ble/common \
  $(SDK_ROOT)/components/ble/ble_services/ble_nus \
  $(SDK_ROOT)/components/ble/ble_link_ctx_manager \
  $(SDK_ROOT)/components/libraries/util \
  $(SDK_ROOT)/components/libraries/log \
  $(SDK_ROOT)/components/libraries/log/src \
  $(SDK_ROOT)/components/libraries/strerror \
  $(SDK_ROOT)/components/libraries/experimental_section_vars \
  $(SDK_ROOT)/components/libraries/atomic_flags \
  $(SDK_ROOT)/components/libraries/atomic \
  $(SDK_ROOT)/components/libraries/delay \

LIB_FILES += \

OPT = -Os -g3
CFLAGS += $(OPT)
CFLAGS += -DNRF52810_XXAA -D$(SD_D) -DSOFTDEVICE_PRESENT -DNRF_SD_BLE_API_VERSION=6
# klucz ewaluacyjny wymagany przez sam SoftDevice S312 przy wlaczaniu, choc ANT nie uzywamy
ifneq ($(SD),s112)
# Klucz probny jest w naglowku nrf_sdm.h pakietu S312 (tylko do uzytku niekomercyjnego) - wpisz go w firmware/lokalne.mk
ifeq ($(ANT_KLUCZ),)
ifeq ($(filter clean,$(MAKECMDGOALS)),)
$(error Brak ANT_KLUCZ - wpisz klucz licencyjny S312 w firmware/lokalne.mk (opis w README) albo buduj z SD=s112)
endif
endif
CFLAGS += -DANT_LICENSE_KEY=\"$(ANT_KLUCZ)\"
endif
CFLAGS += -DCONFIG_GPIO_AS_PINRESET -DFLOAT_ABI_SOFT -DAPP_TIMER_V2
CFLAGS += -mcpu=cortex-m4 -mthumb -mabi=aapcs -mfloat-abi=soft
CFLAGS += -Wall -ffunction-sections -fdata-sections -fno-strict-aliasing -fno-builtin -fshort-enums
CFLAGS += -D__HEAP_SIZE=0 -D__STACK_SIZE=1536
ASMFLAGS += -g3 -mcpu=cortex-m4 -mthumb -mabi=aapcs -mfloat-abi=soft
ASMFLAGS += -DNRF52810_XXAA -D$(SD_D) -DSOFTDEVICE_PRESENT -DCONFIG_GPIO_AS_PINRESET -DFLOAT_ABI_SOFT
ASMFLAGS += -D__HEAP_SIZE=0 -D__STACK_SIZE=1536
# start prosto do main (bss zeruje startup) - bez _start z newlib (atexit, init_array: ok. 640 B)
ASMFLAGS += -D__STARTUP_CLEAR_BSS -D__START=main
LDFLAGS += $(OPT) -mthumb -mabi=aapcs -L$(SDK_ROOT)/modules/nrfx/mdk -T$(LINKER_SCRIPT)
LDFLAGS += -mcpu=cortex-m4 -Wl,--gc-sections --specs=nano.specs
LIB_FILES += -lc -lnosys -lm

.PHONY: default pokaz_sdk
default: spd70w

TEMPLATE_PATH := $(SDK_ROOT)/components/toolchain/gcc
include $(TEMPLATE_PATH)/Makefile.common
$(foreach target, $(TARGETS), $(call define_target, $(target)))

pokaz_sdk:
	@echo $(SDK_ROOT)
