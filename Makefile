# ApolloPDF: MuPDF-based PDF viewer for ApolloOS R10 on the Apollo V4 (68080 + SAGA, RTG).
# Toolchain: ApolloCrossDev GCC-6.50-Dev (m68k-amigaos-*), libnix, Amiga HUNK output.
#
#   make            libmupdf, mutool and the ApolloPDF viewer
#   make mupdf      libmupdf + libmupdf-third only
#   make mutool     the MuPDF command-line tool (for speed tests)
#   make clean

APOLLOCROSSDEV ?= $(HOME)/ApolloCrossDev
PREFIX   ?= $(APOLLOCROSSDEV)/Compilers/GCC-6.50-Dev
CROSS    := $(PREFIX)/bin/m68k-amigaos-
CC       := $(CROSS)gcc
CXX      := $(CROSS)g++
AR       := $(CROSS)ar
STRIP    := $(CROSS)strip

# AKB toolchain/c-compiler-options.md: -O2 -m68080 -m68881 -ffast-math -fomit-frame-pointer, libnix.
CPUFLAGS := -noixemul -m68080 -m68881 -ffast-math -fomit-frame-pointer
OPTFLAGS := -O2

TOP      := $(CURDIR)
BUILD    := $(TOP)/build
MUOUT    := $(BUILD)/mupdf
MUPDF    := $(TOP)/mupdf

# MuPDF features: no JavaScript, ICC, threads, curl, barcodes, signatures, OCR,
# DOCX output. Base14 fonts only (tofu + tofu_cjk). PDF, XPS, EPUB, CBZ, FB2,
# MOBI, SVG and images stay on.
MUPDF_OPTS := OS=amiga build=release OUT=$(MUOUT) \
	CC=$(CC) CXX=$(CXX) AR=$(AR) LD=$(CROSS)ld RANLIB=$(CROSS)ranlib \
	HAVE_X11=no HAVE_GLUT=no HAVE_WIN32=no HAVE_LIBCRYPTO=no HAVE_OBJCOPY=no \
	HAVE_PTHREAD=no HAVE_LCMS2=no HAVE_CURL=no HAVE_LIBARCHIVE=no \
	mujs=no barcode=no tesseract=no extract=no tofu=yes tofu_cjk=yes \
	XCFLAGS="$(CPUFLAGS) -fno-strict-aliasing -DFZ_ENABLE_ICC=0 -include $(TOP)/port/amiga_compat.h" \
	XLDFLAGS="$(CPUFLAGS)" \
	XLIBS="$(BUILD)/amiga_compat.o"

# Keep the host's pkg-config out of the cross build.
MUPDF_ENV := PATH="$(TOP)/port/nopkgconfig:$(PREFIX)/bin:$$PATH"

MUPDF_MAKE := $(MUPDF_ENV) $(MAKE) -C $(MUPDF) -f Makefile -f $(TOP)/port/amiga.mk $(MUPDF_OPTS)

LIBMUPDF := $(MUOUT)/libmupdf.a $(MUOUT)/libmupdf-third.a

.PHONY: all mupdf mutool viewer clean dist

all: mutool viewer

$(BUILD)/amiga_compat.o: port/amiga_compat.c port/amiga_compat.h
	@mkdir -p $(BUILD)
	$(CC) $(CPUFLAGS) $(OPTFLAGS) -Wall -c $< -o $@

mupdf: $(BUILD)/amiga_compat.o
	$(MUPDF_MAKE) libs

mutool: mupdf
	$(MUPDF_MAKE) $(MUOUT)/mutool
	@mkdir -p $(BUILD)/bin
	cp $(MUOUT)/mutool $(BUILD)/bin/mutool

viewer: mupdf
	$(MAKE) -C src TOP=$(TOP) CC=$(CC) CPUFLAGS="$(CPUFLAGS)" OPTFLAGS="$(OPTFLAGS)"

clean:
	rm -rf $(BUILD)
	$(MAKE) -C src clean TOP=$(TOP)
