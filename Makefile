ROOT_DIR=$(shell pwd)
include Makefile.inc
MAKE=make
SUBDIRS=  platform client server 


all: $(SUBDIRS)
$(SUBDIRS):
#	echo $(SUBDIRS)
	$(MAKE) -r -C $@ ROOT_DIR=$(ROOT_DIR)
clean:
	@for i in $(SUBDIRS); do \
                $(MAKE) -C $$i $@ ROOT_DIR=$(ROOT_DIR) ;  \
        done
	rm -rf  $(ROOT_DIR)/src/platform/build/lib/*
.PHONY: all $(SUBDIRS)
