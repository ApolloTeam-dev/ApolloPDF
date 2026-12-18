# GCC-6.50-Dev -m68080 ICE "unrecognizable insn" (plus:SI (plus:SI ..) const) with REG_INC
# in ivopts-generated address arithmetic. -fno-ivopts avoids it for these files.
$(OUT)/source/fitz/stext-table.o: CFLAGS += -fno-ivopts
$(OUT)/thirdparty/harfbuzz/src/hb-subset-table-color.o: CFLAGS += -fno-ivopts
