-include $(ROOT_DIR)/Makefile.inc

# The menu app over the client API. It includes the public headers (include/) and the menu shell
# (platform/shell/), nothing else of platform/.

DEPFLAGS = -MT $@ -MMD -MP -MF $(DEPDIR)/$*.d

CXXFLAGS+=-lnemgmt -lstdc++fs
LIBS+=-L$(ROOT_DIR)/lib/

DEPDIR   = .deps
SRCDIR   = .
OBJDIR   = .

CURDIR_  = $(shell basename $(CURDIR))
PROTARGET = $(CURDIR_)

INC	+=-I$(ROOT_DIR)/include/ -I$(ROOT_DIR)/platform/shell/

SOURCES  := $(wildcard $(SRCDIR)/*.cpp)
OBJECTS  := $(SOURCES:$(SRCDIR)/%.cpp=$(OBJDIR)/%.o)
DEPFILES := $(SOURCES:$(SRCDIR)/%.cpp=$(DEPDIR)/%.d)

rm       = rm -f

all: $(PROTARGET)

$(PROTARGET): $(OBJECTS)
	$(CXX)  $(INC) $(LIBS) $(OBJECTS) -o $@ $(CXXLDFLAG) $(EXTERN_LIB)   $(CXXFLAGS)
	@echo "Create program "$@" successfully!"

$(OBJECTS): $(OBJDIR)/%.o : $(SRCDIR)/%.cpp $(DEPDIR)/%.d | $(DEPDIR)
	$(CXX) $(DEPFLAGS) $(CXXFLAGS) $(INC) $(LIBS) -c $< -o $@
	@echo "Compiled "$@" successfully!"

$(DEPFILES):
$(DEPDIR):
	@mkdir -p $@

-include $(DEPFILES)

clean:
	@$(rm) $(OBJECTS)
	@$(rm) $(PROTARGET)
	@$(rm) $(DEPFILES)
	@echo "Cleanup complete!"

.PHONY: all clean
