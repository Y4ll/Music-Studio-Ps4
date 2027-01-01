# Adaptado de los ejemplos de OpenOrbis. Requiere OO_PS4_TOOLCHAIN, clang y ld.lld (Linux).
TITLE      := Music Studio PS4
VERSION    := 1.07
TITLE_ID   := MSTU00001
CONTENT_ID := IV0000-MSTU00001_00-MUSICSTUDIOPS400
LIBS       := -lc -lkernel -lc++ -lSceUserService -lSceVideoOut -lSceAudioOut -lSceAudioIn \
              -lScePad -lSceSysmodule -lSceMouse -lSceKeyboard
MODULES    := $(wildcard sce_module/*.prx)

CXX       := clang++
LLD       := ld.lld
TOOLCHAIN := $(OO_PS4_TOOLCHAIN)
TOOLS     := $(TOOLCHAIN)/bin/linux
CXXFLAGS  := --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -O2 -std=gnu++17 -Wall -c \
             -isysroot $(TOOLCHAIN) -isystem $(TOOLCHAIN)/include -isystem $(TOOLCHAIN)/include/c++/v1 -Isrc
LDFLAGS   := -m elf_x86_64 -pie --script $(TOOLCHAIN)/link.x --eh-frame-hdr -L$(TOOLCHAIN)/lib $(LIBS) $(TOOLCHAIN)/lib/crt1.o

all: $(CONTENT_ID).pkg

build/main.o: src/main.cpp $(wildcard src/*.h)
	mkdir -p build
	$(CXX) $(CXXFLAGS) -o $@ $<

eboot.bin: build/main.o
	$(LLD) $< -o build/app.elf $(LDFLAGS)
	$(TOOLS)/create-fself -in=build/app.elf -out=build/app.oelf --eboot eboot.bin --paid 0x3800000000000011

sce_sys/param.sfo: Makefile
	$(TOOLS)/PkgTool.Core sfo_new $@
	$(TOOLS)/PkgTool.Core sfo_setentry $@ APP_TYPE --type Integer --maxsize 4 --value 1
	$(TOOLS)/PkgTool.Core sfo_setentry $@ APP_VER --type Utf8 --maxsize 8 --value '$(VERSION)'
	$(TOOLS)/PkgTool.Core sfo_setentry $@ ATTRIBUTE --type Integer --maxsize 4 --value 0
	$(TOOLS)/PkgTool.Core sfo_setentry $@ CATEGORY --type Utf8 --maxsize 4 --value 'gd'
	$(TOOLS)/PkgTool.Core sfo_setentry $@ CONTENT_ID --type Utf8 --maxsize 48 --value '$(CONTENT_ID)'
	$(TOOLS)/PkgTool.Core sfo_setentry $@ DOWNLOAD_DATA_SIZE --type Integer --maxsize 4 --value 0
	$(TOOLS)/PkgTool.Core sfo_setentry $@ SYSTEM_VER --type Integer --maxsize 4 --value 0
	$(TOOLS)/PkgTool.Core sfo_setentry $@ TITLE --type Utf8 --maxsize 128 --value '$(TITLE)'
	$(TOOLS)/PkgTool.Core sfo_setentry $@ TITLE_ID --type Utf8 --maxsize 12 --value '$(TITLE_ID)'
	$(TOOLS)/PkgTool.Core sfo_setentry $@ VERSION --type Utf8 --maxsize 8 --value '$(VERSION)'

pkg.gp4: eboot.bin sce_sys/about/right.sprx sce_sys/param.sfo sce_sys/icon0.png $(MODULES)
	$(TOOLS)/create-gp4 -out $@ --content-id=$(CONTENT_ID) --files "$^"

$(CONTENT_ID).pkg: pkg.gp4
	$(TOOLS)/PkgTool.Core pkg_build $< .

test:
	mkdir -p build
	g++ -std=c++17 -Wall tests/test_core.cpp -o build/test_core && ./build/test_core
	g++ -std=gnu++17 -O1 -Wall tests/test_app.cpp -o build/test_app && ./build/test_app

clean:
	rm -rf build eboot.bin pkg.gp4 sce_sys/param.sfo *.pkg
