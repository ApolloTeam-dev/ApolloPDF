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
MUPDF_OPTS := OS=amiga build=release OUT=$(MUOUT) APDF_PORT=$(TOP)/port \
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

.PHONY: all mupdf mutool viewer clean dist icon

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

# The tool icon: tools/mkicon.py draws the PNGs, ApolloOS-R10-Dev's
# tools/mkpngicon.py makes the .info (both results are in the repository).
R10DEV ?= $(HOME)/ApolloProjects/ApolloOS-R10-Dev
icon:
	python3 tools/mkicon.py icons
	python3 $(R10DEV)/tools/mkpngicon.py icons/ApolloPDF.info icons/ApolloPDF.png icons/ApolloPDF_on.png \
		--type tool --stack 65536 --tooltype "CACHE=32" --tooltype "(TIMING)"

# The SYS: tree of a release: build/dist/Tools/ApolloPDF/...
dist: viewer
	rm -rf $(BUILD)/dist
	mkdir -p $(BUILD)/dist/Tools/ApolloPDF
	cp $(BUILD)/bin/ApolloPDF icons/ApolloPDF.info $(BUILD)/dist/Tools/ApolloPDF/
	cp COPYING $(BUILD)/dist/Tools/ApolloPDF/COPYING.txt
	cp dist/ApolloPDF.readme $(BUILD)/dist/Tools/ApolloPDF/
