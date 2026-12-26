# Independent PHASE3B app only. No original BSP or download targets.
.DEFAULT_GOAL := all
BSP := ../bsp
ALT_LIBRARY_ROOT_DIR := $(BSP)
include $(BSP)/public.mk
CC := nios2-elf-gcc
CFLAGS := -Os -g -std=c99 -Wall -Wextra -Werror -ffunction-sections -fdata-sections $(ALT_CFLAGS)
CPPFLAGS := $(ALT_CPPFLAGS) $(addprefix -I,$(ALT_INCLUDE_DIRS)) -I../include -DC1_LOCAL -DPHASE3B_RX_IRQ=1 -DPHASE3B_RX_POLL=0
ELF := s5.elf
OBJECTS := obj/main.o obj/local.o obj/pcb8_protocol.o obj/image_receiver.o obj/image_manager.o obj/image_pair_dma.o obj/hardware_io.o obj/image_stage5.o obj/hardware_controller.o obj/result_manager.o obj/task_manager.o obj/inspection_report.o obj/integration_controller.o obj/sdram_io.o obj/exception_fault.o obj/image_crc_compat.o obj/uart_rx_ring.o obj/uart_rx_start.o obj/uart_rx_stream.o
.PHONY: all
all: $(ELF)
$(ELF): $(OBJECTS) $(BSP)/libhal_bsp.a $(BSP_CRT0) linker.x memory_assertions.ld
	$(CC) $(CFLAGS) -Tlinker.x -Tmemory_assertions.ld -msys-crt0=$(BSP_CRT0) -msys-lib=hal_bsp $(addprefix -L,$(ALT_LIBRARY_DIRS)) $(ALT_LDFLAGS) -Wl,--gc-sections,--undefined=inspection_state_name,--undefined=inspection_error_name,-Map=s5.map -o $@ $(OBJECTS) $(addprefix -l,$(ALT_LIBRARY_NAMES))
	nios2-elf-insert $@ $(ELF_PATCH_FLAG)
	nios2-elf-size $@
	nios2-elf-objdump --disassemble --syms --all-header $@ > s5.objdump
obj/%.o: %.c ../include/pcb8_protocol.h ../include/uart_rx_ring.h ../include/uart_rx_stream.h ../include/phase3b_platform.h
	mkdir -p obj
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@
obj/%.o: %.S
	mkdir -p obj
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
-include $(OBJECTS:.o=.d)
