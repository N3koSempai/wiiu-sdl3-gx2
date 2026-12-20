#-------------------------------------------------------------------------------
.SUFFIXES:
#-------------------------------------------------------------------------------

ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif

TOPDIR ?= $(CURDIR)
MODDIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
PROJ := $(abspath $(MODDIR)/../..)

include $(DEVKITPRO)/wums/share/wums_rules

WUMS_ROOT := $(DEVKITPRO)/wums
WUT_ROOT := $(DEVKITPRO)/wut
#-------------------------------------------------------------------------------
# TARGET is the name of the output
# BUILD is the directory where object files & intermediate files will be placed
# SOURCES is a list of directories containing source code
# DATA is a list of directories containing data files
# INCLUDES is a list of directories containing header files
#-------------------------------------------------------------------------------
TARGET		:=	sdl3
BUILD		:=	build
SOURCES		:=	$(MODDIR) $(PROJ)/src/gpu_gx2
DATA		:=
SDLSRC		:=	$(PROJ)/external/SDL
SDLBLD		:=	$(PROJ)/workspace/sdl_build
INCLUDES	:=	$(MODDIR) $(PROJ)/src/gpu_gx2 $(SDLBLD)/include-config-release/build_config $(SDLBLD)/include-revision $(SDLSRC)/include $(SDLSRC)/src

#-------------------------------------------------------------------------------
# options for code generation
#-------------------------------------------------------------------------------
CFLAGS	:=	-Wall -Wextra -O2 -ffunction-sections\
			$(MACHDEP)

CFLAGS	+=	$(INCLUDE) -D__WIIU__ -D__WUT__ -DSDL_STATIC_LIB -DUSING_GENERATED_CONFIG_H -Wno-unused-function

CXXFLAGS	:= $(CFLAGS) -std=c++17 

ASFLAGS	:=	-g $(ARCH)
LDFLAGS	=	-g $(ARCH) $(RPXSPECS) -Wl,-Map,$(notdir $*.map) $(WUMSSPECS) 

# NEVER --wrap a variable (e.g. MEMAllocFromDefaultHeapEx / MEMFreeToDefaultHeap are function-pointer VARIABLES in wut): the module
# then crashes while Aroma boots. Run tools/check-module-wraps.sh on every DIAG=1 build before copying it to the SD.
# DIAG=1: versión de diagnóstico (trazas de hilos en la SD, ver src/module/main.c). Borrar build/main.o al cambiarlo.
ifeq ($(DIAG),1)
CFLAGS += -DSDL3_MODULE_DIAG
LDFLAGS += -Wl,--wrap=OSCreateThread -Wl,--wrap=OSJoinThread -Wl,--wrap=OSEffectiveToPhysical \
  -Wl,--wrap=SDL_OpenAudioDeviceStream -Wl,--wrap=SDL_calloc -Wl,--wrap=SDL_aligned_alloc \
  -Wl,--wrap=OSGetThreadAffinity -Wl,--wrap=OSResumeThread -Wl,--wrap=OSInitEvent -Wl,--wrap=SDL_UpdatedAudioDeviceFormat \
  -Wl,--wrap=AXIsInit -Wl,--wrap=AXInitWithParams -Wl,--wrap=AXGetInputSamplesPerSec -Wl,--wrap=AXGetInputSamplesPerFrame
endif

ifeq ($(DEBUG),1)
CXXFLAGS += -DDEBUG -g
CFLAGS += -DDEBUG -g
endif

LIBS	:= $(SDLBLD)/libSDL3_iso.a -lm -lwums -lwut

#-------------------------------------------------------------------------------
# list of directories containing libraries, this must be the top level
# containing include and lib
#-------------------------------------------------------------------------------
LIBDIRS	:= $(PORTLIBS) $(WUT_ROOT) $(WUMS_ROOT)

#-------------------------------------------------------------------------------
# no real need to edit anything past this point unless you need to add additional
# rules for different file extensions
#-------------------------------------------------------------------------------
ifneq ($(BUILD),$(notdir $(CURDIR)))
#-------------------------------------------------------------------------------

export OUTPUT	:=	$(CURDIR)/$(TARGET)
export TOPDIR	:=	$(CURDIR)

export VPATH	:=	$(SOURCES) \
			$(foreach dir,$(DATA),$(CURDIR)/$(dir))

export DEPSDIR	:=	$(CURDIR)/$(BUILD)

CFILES		:=	main.c exports_gen.c
CPPFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
SFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
BINFILES	:=	$(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))

#-------------------------------------------------------------------------------
# use CXX for linking C++ projects, CC for standard C
#-------------------------------------------------------------------------------
ifeq ($(strip $(CPPFILES)),)
#-------------------------------------------------------------------------------
	export LD	:=	$(CC)
#-------------------------------------------------------------------------------
else
#-------------------------------------------------------------------------------
	export LD	:=	$(CXX)
#-------------------------------------------------------------------------------
endif
#-------------------------------------------------------------------------------

export OFILES_BIN	:=	$(addsuffix .o,$(BINFILES))
export OFILES_SRC	:=	$(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o) gx2_driver_iso.o
export OFILES 	:=	$(OFILES_BIN) $(OFILES_SRC)
export HFILES_BIN	:=	$(addsuffix .h,$(subst .,_,$(BINFILES)))

export INCLUDE	:=	$(foreach dir,$(INCLUDES),-I$(dir)) \
			$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
			-I$(CURDIR)/$(BUILD)

export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)

.PHONY: $(BUILD) clean all

#-------------------------------------------------------------------------------
all: $(BUILD)

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

#-------------------------------------------------------------------------------
clean:
	@echo clean ...
	@rm -fr $(BUILD) $(TARGET).wms $(TARGET).elf

#-------------------------------------------------------------------------------
else
.PHONY:	all

# gx2_driver.o no está en OFILES (solo su versión aislada), pero su .d lista los .c que incluye (compilación unitaria): hay que leerlo
DEPENDS	:=	$(OFILES:.o=.d) gx2_driver.d

#-------------------------------------------------------------------------------
# main targets
#-------------------------------------------------------------------------------
all	:	 $(OUTPUT).wms

$(OUTPUT).wms	:	$(OUTPUT).elf
$(OUTPUT).elf	:   $(OFILES)

$(OFILES_SRC)	: $(HFILES_BIN)

# El estado global del driver se aísla igual que el de SDL (ver tools/isolate-object.sh y main.c)
gx2_driver_iso.o : gx2_driver.o $(PROJ)/tools/isolate-object.sh
	@$(PROJ)/tools/isolate-object.sh $< $@

#-------------------------------------------------------------------------------
# you need a rule like this for each extension you use as binary data
#-------------------------------------------------------------------------------
%.bin.o	%_bin.h :	%.bin
#-------------------------------------------------------------------------------
	@echo $(notdir $<)
	@$(bin2o)

#---------------------------------------------------------------------------------
%.o: %.s
	@echo $(notdir $<)
	@$(CC) -MMD -MP -MF $(DEPSDIR)/$*.d -x assembler-with-cpp $(ASFLAGS) -c $< -o $@ $(ERROR_FILTER)

-include $(DEPENDS)

#-------------------------------------------------------------------------------
endif
#-------------------------------------------------------------------------------
