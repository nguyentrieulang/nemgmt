-include $(ROOT_DIR)/Makefile.inc
#include $(ROOT_DIR)/src/platform/platform.inc




DEPFLAGS = -MT $@ -MMD -MP -MF $(DEPDIR)/$*.d

CXXFLAGS+=-lccplatform -lstdc++fs
LIBS+=-L$(ROOT_DIR)/lib/

DEPDIR   = .deps
SRCDIR   = .
INCDIR   = .
OBJDIR   = .
LIBDIR   = $(PLATFORM_DIR)/build/lib

CURDIR_  = $(shell basename $(CURDIR))
PROTARGET = $(CURDIR_)

INC	+=-I$(ROOT_DIR)/platform/include/ -I$(ROOT_DIR)/platform/ -I$(ROOT_DIR)/include/


SOURCES  := $(wildcard $(SRCDIR)/*.cpp)
INCLUDES := $(wildcard $(INCDIR)/*.h)

OBJECTS  := $(SOURCES:$(SRCDIR)/%.cpp=$(OBJDIR)/%.o)
DEPENDS  := $(SOURCES:$(SRCDIR)/%.cpp=$(DEPDIR)/%.d)

rm       = rm -f


all: $(PROTARGET)

$(PROTARGET): $(OBJECTS) 
	$(CXX)  $(INC) $(LIBS) $(OBJECTS) -o $@ $(CXXLDFLAG) $(EXTERN_LIB)   $(CXXFLAGS) 
#	$(CXX) $(CXXFLAGS) $(INC) $(LIBS) $(OBJECTS) $(CXXLDFLAG) $(EXTERN_LIB) -o $@
	@echo "Create program "$@" successfully!"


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
	@$(rm) $(PROTARGET)
	@$(rm) $(DEPFILES)
	@echo "Cleanup complete!"
.PHONY: all
.PHONY: clean
