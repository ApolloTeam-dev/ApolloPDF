# ApolloPDF viewer: called from the top-level Makefile (make viewer).
TOP      ?= ..
PREFIX   ?= $(HOME)/ApolloCrossDev/Compilers/GCC-6.50-Dev
CC       ?= $(PREFIX)/bin/m68k-amigaos-gcc
VASM     ?= $(PREFIX)/bin/vasmm68k_mot
CPUFLAGS ?= -noixemul -m68080 -m68881 -ffast-math -fomit-frame-pointer
OPTFLAGS ?= -O2

MUOUT    := $(TOP)/build/mupdf
OBJDIR   := $(TOP)/build/viewer
OUT      := $(TOP)/build/bin/ApolloPDF

# -Wno-pointer-sign: the MUI SDK macros (MUIC_* class names) and the NDK
# STRPTR types are unsigned char, string literals are char.
CFLAGS   := $(CPUFLAGS) $(OPTFLAGS) -fno-common -Wall -Wextra -Wno-unused-parameter -Wno-pointer-sign \
            -I$(TOP)/mupdf/include -I$(PREFIX)/m68k-amigaos/libnix/include \
            -I$(PREFIX)/m68k-amigaos/sys-include -I$(PREFIX)/m68k-amigaos/ndk-include \
            -I$(PREFIX)/m68k-amigaos/include
LIBS     := $(MUOUT)/libmupdf.a $(MUOUT)/libmupdf-third.a $(TOP)/build/amiga_compat.o -lmui -lamiga -lm

OBJS     := $(OBJDIR)/main.o $(OBJDIR)/render.o $(OBJDIR)/stack.o

all: $(OUT)

$(OBJDIR)/%.o: %.c render.h
	@mkdir -p $(OBJDIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJDIR)/stack.o: stack.s
	@mkdir -p $(OBJDIR)
	$(VASM) -quiet -Fhunk -m68080 -m68881 -o $@ $<

$(OUT): $(OBJS) $(MUOUT)/libmupdf.a $(MUOUT)/libmupdf-third.a
	@mkdir -p $(dir $(OUT))
	$(CC) $(CPUFLAGS) $(OPTFLAGS) -s -Wl,--gc-sections -o $@ $(OBJS) $(LIBS)

clean:
	rm -rf $(OBJDIR) $(OUT)

.PHONY: all clean
