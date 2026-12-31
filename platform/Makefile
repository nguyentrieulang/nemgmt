-include $(ROOT_DIR)/Makefile.inc
include platform.inc
SUBDIRS=thread utils log lock command worker message transport messaging node state performancemgmt peermgmt firmwaremgmt json ini api shell
LIB_NAME=libnemgmt.a
RM=rm

all: check_env $(LIB_NAME) 

$(LIB_NAME):$(SUBDIRS)
	mkdir -p $(ROOT_DIR)/lib/$(HOSTTARGET)
	$(AR) $(AR_OPT) $(OBJ_DIR)/$(LIB_NAME)  $(OBJ_DIR)/*.o
	$(COPY) -rf $(OBJ_DIR)/$(LIB_NAME) $(ROOT_DIR)/lib/
	@echo "****************Create "$(LIB_NAME)" Successfully!!********************"
$(SUBDIRS):
	$(MAKE) -r -C $@ ROOT_DIR=$(ROOT_DIR)

clean:
	for i in $(SUBDIRS); do \
                $(MAKE) -r -C $$i $@ ROOT_DIR=$(ROOT_DIR)  ;  \
        done
	$(RM) -rf $(OBJ_DIR)/*
	$(RM) -rf $(OBJ_DIR)/$(LIB_NAME)
	$(RM) -rf $(ROOT_DIR)/lib/$(LIB_NAME)


.PHONY: all $(SUBDIRS)
check_env:
ifndef ROOT_DIR
        $(error ROOT_DIR is undefined, please run . .settings in oam folder then try again!)
endif
