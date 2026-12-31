# nemgmt test suite. Build and run in WSL.
#
#   make -j$(nproc) -C tests plain          build run_tests_plain (also: asan-bin, tsan-bin)
#   make -j$(nproc) -C tests test           build and run (also: asan, tsan)
#   make -C tests run CFG=plain T=<name>    build and run one test case (CFG: plain, asan, tsan)
#   make -C tests api-header-check          the public headers as C99 and as C++17 (part of test)
#   make -j$(nproc) -C tests demo           demo_server, demo_client and demo_cmdline
#   make -j$(nproc) -C tests app-run        run the demo apps as processes (CFG: plain, asan, tsan).
#                                           Fixed UDP ports 3388/3399/3400: not part of test, one at a time.
#
# -j is not forced here.
# test, asan and tsan may run at the same time: each gets its own block of 100 UDP ports
# (CCTEST_PORT_BASE, +100, +200; default 23000, below the ephemeral range 32768..60999) and each
# test process its own directory under /tmp. run has three more blocks (+300, +400, +500), so it
# may run beside them. One set of defaults takes 23000..23599: a second user or checkout on the
# same machine picks a base at least 1000 away (24000, 25000, ...), e.g.
# make -C tests test CCTEST_PORT_BASE=24000. Two makes on one checkout share $(BUILD): build
# first (plain, asan-bin, tsan-bin) or give each its own BUILD.
# Objects and binaries go to $(BUILD). From a Windows drive (/mnt/...) the default is a
# directory on the Linux file system, one per checkout, because DrvFs is very slow;
# otherwise it is build/. Override with: make -C tests BUILD=<dir>
CXX  ?= g++
BASE := -std=c++17 -g -pthread -I../platform -I../platform/include
COMMA := ,

ifneq ($(filter /mnt/%,$(CURDIR)),)
BUILD ?= $(HOME)/.cache/nemgmt/tests-build/$(subst /,_,$(patsubst /mnt/%,%,$(CURDIR)))
else
BUILD ?= build
endif
ifeq ($(strip $(BUILD)),)
$(error BUILD must not be empty)
endif
# Kept as given (no abspath): the .d files name objects the same way the rules do.
B := $(BUILD:/=)
$(info tests: BUILD=$(B))

PLATFORM_DIRS := thread lock utils log worker command message transport messaging performancemgmt peermgmt firmwaremgmt api shell
SRCS := $(foreach d,$(PLATFORM_DIRS),$(wildcard ../platform/$(d)/*.cpp)) \
        $(wildcard *_test.cpp) test_main.cpp

# Object names flatten the source path so each config gets one flat directory.
objname = $(subst /,_,$(patsubst ../%,%,$(1:.cpp=.o)))

# First UDP port of each config (testPort() in testlib.h). The environment or the command line
# may set CCTEST_PORT_BASE.
CCTEST_PORT_BASE ?= 23000
ENV_plain := CCTEST_PORT_BASE=$(CCTEST_PORT_BASE)
ENV_asan  := CCTEST_PORT_BASE=$$(($(CCTEST_PORT_BASE)+100))
ENV_tsan  := CCTEST_PORT_BASE=$$(($(CCTEST_PORT_BASE)+200))
# run: the block of its config +300, so it does not collide with test, asan or tsan.
RUN_ENV_plain := CCTEST_PORT_BASE=$$(($(CCTEST_PORT_BASE)+300))
RUN_ENV_asan  := CCTEST_PORT_BASE=$$(($(CCTEST_PORT_BASE)+400))
RUN_ENV_tsan  := CCTEST_PORT_BASE=$$(($(CCTEST_PORT_BASE)+500))

# Without a goal, build the plain test binary.
.DEFAULT_GOAL := $(B)/run_tests_plain

$(B)/plain $(B)/asan $(B)/tsan $(B)/oom $(B)/demo:
	@mkdir -p $@

# $(1)=config name, $(2)=extra flags
define CONFIG
OBJS_$(1) := $$(addprefix $$(B)/$(1)/,$$(foreach s,$$(SRCS),$$(call objname,$$(s))))
$$(foreach s,$$(SRCS),$$(eval $$(B)/$(1)/$$(call objname,$$(s)): $$(s) | $$(B)/$(1) ; \
	$$(CXX) $$(BASE) $(2) $$$$(EXTRA) -MMD -MP -c $$$$< -o $$$$@))
$$(B)/run_tests_$(1): $$(OBJS_$(1))
	$$(CXX) $$(BASE) $(2) $$^ -o $$@
endef

$(eval $(call CONFIG,plain,))
$(eval $(call CONFIG,asan,-fsanitize=address$(COMMA)undefined))
$(eval $(call CONFIG,tsan,-fsanitize=thread))

# spdlog headers are visible to the wrapper object only.
$(foreach c,plain asan tsan,$(B)/$(c)/platform_log_SpdLog.o): EXTRA := -isystem ../thirdparty/spdlog-1.17.0/include

# Allocation-failure injection (X11/R4): own binary, replaces global operator new, so it is NOT
# part of run_tests / asan / tsan. Platform objects of the plain config + this one file.
OOM_OBJ  := $(B)/oom/ledger_oom_main.o
OOM_PLAT := $(filter $(B)/plain/platform_%,$(OBJS_plain))

$(OOM_OBJ): ledger_oom_main.cpp | $(B)/oom
	$(CXX) $(BASE) -MMD -MP -c $< -o $@

$(B)/run_ledger_oom: $(OOM_OBJ) $(OOM_PLAT)
	$(CXX) $(BASE) $^ -o $@

# Demo client/server (build only): plain platform objects + the app sources.
DEMO_PLAT := $(filter $(B)/plain/platform_%,$(OBJS_plain))
DEMO_FLAGS := $(BASE)

DEMO_SERVER_SRCS := ../server/server.cpp
DEMO_CLIENT_SRCS := ../client/client.cpp
# The menu app: the public headers and the menu shell only, so no -I../platform.
CMDLINE_SRCS  := $(wildcard ../cmdline/*.cpp)
CMDLINE_FLAGS := -std=c++17 -g -pthread -I../include -I../platform/shell
CMDLINE_OBJS  := $(addprefix $(B)/demo/,$(foreach s,$(CMDLINE_SRCS),$(call objname,$(s))))
$(foreach s,$(CMDLINE_SRCS),$(eval $(B)/demo/$(call objname,$(s)): $(s) | $(B)/demo ; \
	$$(CXX) $$(CMDLINE_FLAGS) -MMD -MP -c $$< -o $$@))

DEMO_SERVER_OBJS := $(addprefix $(B)/demo/,$(foreach s,$(DEMO_SERVER_SRCS),$(call objname,$(s))))
DEMO_CLIENT_OBJS := $(addprefix $(B)/demo/,$(foreach s,$(DEMO_CLIENT_SRCS),$(call objname,$(s))))

$(foreach s,$(DEMO_SERVER_SRCS) $(DEMO_CLIENT_SRCS),$(eval $(B)/demo/$(call objname,$(s)): $(s) | $(B)/demo ; \
	$$(CXX) $$(DEMO_FLAGS) -MMD -MP -c $$< -o $$@))

$(B)/demo_server: $(DEMO_SERVER_OBJS) $(DEMO_PLAT)
	$(CXX) $(DEMO_FLAGS) $^ -o $@

$(B)/demo_client: $(DEMO_CLIENT_OBJS) $(DEMO_PLAT)
	$(CXX) $(DEMO_FLAGS) $^ -o $@

$(B)/demo_cmdline: $(CMDLINE_OBJS) $(DEMO_PLAT)
	$(CXX) $(CMDLINE_FLAGS) $^ -o $@

demo: $(B)/demo_server $(B)/demo_client $(B)/demo_cmdline

# app-run: the same two apps built with the flags of a sanitizer (plain: the demo binaries).
# $(1)=config name, $(2)=extra flags
define APPS
APP_PLAT_$(1) := $$(filter $$(B)/$(1)/platform_%,$$(OBJS_$(1)))
APP_SERVER_OBJS_$(1) := $$(addprefix $$(B)/demo-$(1)/,$$(foreach s,$$(DEMO_SERVER_SRCS),$$(call objname,$$(s))))
APP_CLIENT_OBJS_$(1) := $$(addprefix $$(B)/demo-$(1)/,$$(foreach s,$$(DEMO_CLIENT_SRCS),$$(call objname,$$(s))))
$$(foreach s,$$(DEMO_SERVER_SRCS) $$(DEMO_CLIENT_SRCS),$$(eval $$(B)/demo-$(1)/$$(call objname,$$(s)): $$(s) | $$(B)/demo-$(1) ; \
	$$$$(CXX) $$$$(DEMO_FLAGS) $(2) -MMD -MP -c $$$$< -o $$$$@))
APP_CMDLINE_OBJS_$(1) := $$(addprefix $$(B)/demo-$(1)/,$$(foreach s,$$(CMDLINE_SRCS),$$(call objname,$$(s))))
$$(foreach s,$$(CMDLINE_SRCS),$$(eval $$(B)/demo-$(1)/$$(call objname,$$(s)): $$(s) | $$(B)/demo-$(1) ; \
	$$$$(CXX) $$$$(CMDLINE_FLAGS) $(2) -MMD -MP -c $$$$< -o $$$$@))
$$(B)/demo_cmdline_$(1): $$(APP_CMDLINE_OBJS_$(1)) $$(APP_PLAT_$(1))
	$$(CXX) $$(CMDLINE_FLAGS) $(2) $$^ -o $$@
$$(B)/demo-$(1):
	@mkdir -p $$@
$$(B)/demo_server_$(1): $$(APP_SERVER_OBJS_$(1)) $$(APP_PLAT_$(1))
	$$(CXX) $$(DEMO_FLAGS) $(2) $$^ -o $$@
$$(B)/demo_client_$(1): $$(APP_CLIENT_OBJS_$(1)) $$(APP_PLAT_$(1))
	$$(CXX) $$(DEMO_FLAGS) $(2) $$^ -o $$@
endef

$(eval $(call APPS,asan,-fsanitize=address$(COMMA)undefined))
$(eval $(call APPS,tsan,-fsanitize=thread))
APP_BINS_plain := $(B)/demo_server $(B)/demo_client $(B)/demo_cmdline
APP_BINS_asan  := $(B)/demo_server_asan $(B)/demo_client_asan $(B)/demo_cmdline_asan
APP_BINS_tsan  := $(B)/demo_server_tsan $(B)/demo_client_tsan $(B)/demo_cmdline_tsan

.PHONY: plain asan-bin tsan-bin test asan tsan run apps-check api-header-check api-c-check demo app-run clean

plain: $(B)/run_tests_plain
asan-bin: $(B)/run_tests_asan
tsan-bin: $(B)/run_tests_tsan

test: api-header-check api-c-check $(B)/run_tests_plain $(B)/run_ledger_oom
	@rc=0; $(ENV_plain) $(B)/run_tests_plain || rc=1; $(B)/run_ledger_oom || rc=1; exit $$rc

asan: $(B)/run_tests_asan
	$(ENV_asan) $(B)/run_tests_asan

tsan: $(B)/run_tests_tsan
	$(ENV_tsan) $(B)/run_tests_tsan

# One test case: make -C tests run CFG=tsan T=<name>
CFG ?= plain
ifneq ($(filter run app-run,$(MAKECMDGOALS)),)
ifeq ($(filter plain asan tsan,$(CFG)),)
$(error CFG must be plain, asan or tsan)
endif
endif
ifneq ($(filter run,$(MAKECMDGOALS)),)
ifeq ($(strip $(T)),)
$(error run needs T=<test name>)
endif
endif

run: $(B)/run_tests_$(CFG)
	$(RUN_ENV_$(CFG)) $(B)/run_tests_$(CFG) $(T)

app-run: $(APP_BINS_$(CFG))
	bash app_run.sh $(wordlist 1,2,$(APP_BINS_$(CFG)))
	bash cmdline_run.sh $(word 1,$(APP_BINS_$(CFG))) $(word 3,$(APP_BINS_$(CFG)))

# Syntax only; no -I, so the headers in include/ must stand on their own.
api-header-check:
	$(CC) -std=c99 -Wall -Wextra -Werror -fsyntax-only api_header_c.c
	$(CXX) -std=c++17 -Wall -Wextra -Werror -fsyntax-only -x c++ api_header_c.c

# api_header_c.c as a C program, linked with the library (C++ runtime) and run.
$(B)/oom/api_header_c.o: api_header_c.c | $(B)/oom
	$(CC) -std=c99 -Wall -Wextra -Werror -MMD -MP -c $< -o $@

$(B)/run_api_c: $(B)/oom/api_header_c.o $(filter $(B)/plain/platform_%,$(OBJS_plain))
	$(CXX) $(BASE) $^ -o $@

api-c-check: $(B)/run_api_c
	$(B)/run_api_c

apps-check:
	@rc=0; for f in ../server/server.cpp ../client/client.cpp; do \
		echo "syntax check $$f"; \
		$(CXX) $(BASE) -fsyntax-only $$f || rc=1; \
	done; \
	for f in $(CMDLINE_SRCS); do \
		echo "syntax check $$f"; \
		$(CXX) $(CMDLINE_FLAGS) -fsyntax-only $$f || rc=1; \
	done; exit $$rc

# Removes only what this Makefile creates, so a BUILD that holds other files is safe.
clean:
	$(RM) -r $(B)/plain $(B)/asan $(B)/tsan $(B)/oom $(B)/demo $(B)/demo-asan $(B)/demo-tsan build
	$(RM) $(B)/run_tests_plain $(B)/run_tests_asan $(B)/run_tests_tsan $(B)/run_ledger_oom $(B)/run_api_c $(B)/demo_server $(B)/demo_client $(B)/demo_cmdline \
		$(APP_BINS_asan) $(APP_BINS_tsan)

-include $(wildcard $(B)/*/*.d)
