# GCC-6.50-Dev -m68080 ICE "unrecognizable insn" (plus:SI (plus:SI ..) const) with REG_INC
# in ivopts-generated address arithmetic. -fno-ivopts avoids it for these files.
$(OUT)/source/fitz/stext-table.o: CFLAGS += -fno-ivopts
$(OUT)/thirdparty/harfbuzz/src/hb-subset-table-color.o: CFLAGS += -fno-ivopts

# mutool draw prints its timings (-s t) and warnings to stderr, which libnix
# sends to the console window ("*"); a Shell started by a script or over the
# network has none. Route them to stdout so they can be redirected.
$(OUT)/source/tools/mudraw.o: CFLAGS += -include $(APDF_PORT)/stderr_to_stdout.h
