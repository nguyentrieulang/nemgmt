include $(ROOT_DIR)/Makefile.inc

PLATFORM_DIR = $(ROOT_DIR)/platform
DEPFLAGS = -MT $@ -MMD -MP -MF $(DEPDIR)/$*.d

CXXFLAGS+=
LIBS+=-L$(ROOT_DIR)/lib/ $(EXTERN_LIB)

DEPDIR   = .deps
SRCDIR   = .
INCDIR   = .
OBJDIR   = $(PLATFORM_DIR)/build/obj
LIBDIR   = $(PLATFORM_DIR)/build/lib
INC     +=-I$(ROOT_DIR)/include/ -I$(ROOT_DIR)/platform/include

CURDIR_  = $(shell basename $(CURDIR))
LIBTARGET = $(LIBDIR)/libcc$(CURDIR_).a

SOURCES  := $(wildcard $(SRCDIR)/*.cpp)
INCLUDES := $(wildcard $(INCDIR)/*.h)

OBJECTS  := $(SOURCES:$(SRCDIR)/%.cpp=$(OBJDIR)/%.o)
DEPENDS  := $(SOURCES:$(SRCDIR)/%.cpp=$(DEPDIR)/%.d)

rm       = rm -f

all: $(LIBTARGET)

$(LIBTARGET): $(OBJECTS) | $(LIBDIR)
	$(AR) $(AR_OPT) $(AFLAGS) $(LIBTARGET) $(OBJECTS)
	@echo "Create lib "$@" successfully!"

$(OBJECTS): $(OBJDIR)/%.o : $(SRCDIR)/%.cpp $(DEPDIR)/%.d | $(DEPDIR) $(OBJDIR)
	$(CXX) $(DEPFLAGS) $(CXXFLAGS) $(INC) $(LIBS) -c $< -o $@
	@echo "Compiled "$@" successfully!"

$(DEPENDS):
$(DEPDIR):
	@echo "make directory"$@
	@mkdir -p $@;
$(OBJDIR):
	@echo "make directory"$@
	@mkdir -p $@;
$(LIBDIR):
	@echo "make directory"$@
	@mkdir -p $@;


DEPFILES := $(SOURCES:$(SRCDIR)/%.cpp=$(DEPDIR)/%.d)
-include $(DEPFILES)

clean:
	@$(rm) $(OBJECTS)
	@$(rm) $(LIBTARGET)
	@$(rm) $(DEPFILES)
	@echo "Cleanup complete!"
.PHONY: all
.PHONY: clean
