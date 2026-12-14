DEFINES ?=
ifeq ($(origin CC),default)
CC := gcc
endif
CXX_ORIGIN := $(origin CXX)
ifeq ($(CXX_ORIGIN),default)
CXX := g++
endif

CRYPTOPP_PKG := $(shell pkg-config --exists libcrypto++ 2>/dev/null && echo libcrypto++ || (pkg-config --exists libcryptopp 2>/dev/null && echo libcryptopp))
ifneq ($(CRYPTOPP_PKG),)
CRYPTOPP_CFLAGS := $(shell pkg-config --cflags $(CRYPTOPP_PKG))
CRYPTOPP_LIBS := $(shell pkg-config --libs $(CRYPTOPP_PKG))
else
CRYPTOPP_CFLAGS :=
CRYPTOPP_LIBS := -lcryptopp
endif

LIBUSB_CFLAGS := $(shell pkg-config --cflags libusb-1.0 2>/dev/null)
LIBUSB_LIBS := $(shell pkg-config --libs libusb-1.0 2>/dev/null || echo -lusb-1.0)

NEED_BUILD := $(if $(MAKECMDGOALS),$(filter-out clean veryclean,$(MAKECMDGOALS)),all)
ifneq ($(NEED_BUILD),)
CRYPTOPP_LINK_PROBE = tmp=$$(mktemp) && printf '\043include <cryptopp/sha.h>\nint main(void){CryptoPP::SHA1 s;(void)s;return 0;}\n' | $(1) -std=c++17 -x c++ - -o "$$tmp" $(CRYPTOPP_CFLAGS) $(2) >/dev/null 2>&1; rc=$$?; rm -f "$$tmp"; [ $$rc -eq 0 ]
ifeq ($(shell $(call CRYPTOPP_LINK_PROBE,$(CXX),$(CRYPTOPP_LIBS)) && echo ok),)
ifeq ($(CXX_ORIGIN),default)
ALT_CXX := $(shell for c in g++-15 g++-14 g++-13 g++-16; do if command -v $$c >/dev/null 2>&1; then tmp=$$(mktemp); printf '\043include <cryptopp/sha.h>\nint main(void){CryptoPP::SHA1 s;(void)s;return 0;}\n' | $$c -std=c++17 -x c++ - -o "$$tmp" $(CRYPTOPP_CFLAGS) $(CRYPTOPP_LIBS) >/dev/null 2>&1; rc=$$?; rm -f "$$tmp"; if [ $$rc -eq 0 ]; then echo $$c; break; fi; fi; done)
ifneq ($(ALT_CXX),)
CXX := $(ALT_CXX)
endif
endif
ifeq ($(shell $(call CRYPTOPP_LINK_PROBE,$(CXX),$(CRYPTOPP_LIBS)) && echo ok),)
ifneq ($(shell $(call CRYPTOPP_LINK_PROBE,$(CXX),$(CRYPTOPP_LIBS) -l:libstdc++.so.6) && echo ok),)
CRYPTOPP_LIBS += -l:libstdc++.so.6
endif
endif
endif
endif

CFLAGS := -O3 -g -std=c99 -Wall $(LIBUSB_CFLAGS) $(DEFINES)
CXXFLAGS := -O3 -g -std=c++17 -Wall $(CRYPTOPP_CFLAGS) $(DEFINES)
BINS := elftosb sbtoelf sbloader rsrctool elftosb1

.PHONY: all clean veryclean

all: $(BINS)

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c -o $@ $<

sbtoelf: sbtoelf.o crc.o crypto.o xorcrypt.o dbparser.o elf.o misc.o sb.o sb1.o
	$(CXX) -o $@ $^ $(CRYPTOPP_LIBS)

elftosb: elftosb.o crc.o crypto.o elf.o dbparser.o misc.o sb.o
	$(CXX) -o $@ $^ $(CRYPTOPP_LIBS)

elftosb1: elftosb1.o xorcrypt.o elf.o misc.o sb1.o
	$(CC) -o $@ $^

sbloader: sbloader.o
	$(CC) -o $@ $^ $(LIBUSB_LIBS)

rsrctool: rsrctool.o rsrc.o misc.o
	$(CC) -o $@ $^

clean:
	rm -fr *.o

veryclean:
	rm -rf $(BINS)
