include tools/bench/pipe-server.mk

$(BUILD_DIR)/n2t-term $(BUILD_DIR)/n2t-nvim $(BUILD_DIR)/peer: $(OBJ_DIR)/tools/bench/text-pipes.o
$(BUILD_DIR)/n2t-term $(BUILD_DIR)/n2t-nvim $(BUILD_DIR)/peer: private LDFLAGS += -Wl,--wrap=n2t_client_connect_uri
