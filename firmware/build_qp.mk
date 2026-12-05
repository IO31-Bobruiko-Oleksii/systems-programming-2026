KERNEL := Middlewares/FreeRTOS-Kernel
QPC := Middlewares/qpc
QP_APP_SOURCES := $(wildcard qp/src/*.c)
QP_LIB_SOURCES := $(addprefix $(QPC)/src/qf/,qep_hsm.c qep_msm.c qf_act.c qf_defer.c qf_dyn.c qf_mem.c \
                  qf_ps.c qf_qact.c qf_qeq.c qf_qmact.c qf_time.c) $(QPC)/ports/freertos/qf_port.c
KERNEL_SOURCES := rtos/kernel/tasks_lr4.c $(KERNEL)/queue.c $(KERNEL)/list.c \
                  $(KERNEL)/portable/GCC/ARM_CM0/port.c $(KERNEL)/portable/GCC/ARM_CM0/portasm.c

QP_LTO ?= 1
QP_SDPROBE ?= 0

include build.mk

QP_APP_OBJECTS := $(addprefix $(BUILD_DIR)/,$(notdir $(QP_APP_SOURCES:.c=.o)))
QP_LIB_OBJECTS := $(addprefix $(BUILD_DIR)/,$(notdir $(QP_LIB_SOURCES:.c=.o)))
KERNEL_OBJECTS := $(addprefix $(BUILD_DIR)/,$(notdir $(KERNEL_SOURCES:.c=.o)))

vpath %.c $(sort $(dir $(QP_APP_SOURCES) $(QP_LIB_SOURCES) $(KERNEL_SOURCES)))
C_DEFS += -DUSE_FREERTOS -DUSE_QP -DPERF_NO_INT64
ifeq ($(QP_SDPROBE),1)
C_DEFS += -DQP_SDPROBE
endif
C_DEFS += $(QP_DEFS)
C_INCLUDES += -Iqp/inc -I$(KERNEL)/include -I$(KERNEL)/portable/GCC/ARM_CM0 \
              -I$(QPC)/include -I$(QPC)/ports/freertos
OBJECTS += $(QP_APP_OBJECTS) $(QP_LIB_OBJECTS) $(KERNEL_OBJECTS)
$(BUILD_DIR)/$(TARGET).elf: $(QP_APP_OBJECTS) $(QP_LIB_OBJECTS) $(KERNEL_OBJECTS)

$(QP_APP_OBJECTS): CFLAGS += -Wextra -Werror
$(BUILD_DIR)/tinylibc.o: CFLAGS += -fno-lto -fno-builtin -fno-tree-loop-distribute-patterns

ifeq ($(QP_LTO),1)
CFLAGS += -flto
LDFLAGS += -flto -flto-partition=max $(OPT)
endif
