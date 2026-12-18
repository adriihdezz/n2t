# Reuse the Xvfb runner with the connect suite in the SSH slot.
connect_runner := $(TEST_DIR)/native/connect
connect_obj := $(OBJ_DIR)/tests/native/connect.o
$(connect_obj): tests/native/connect.cpp tests/native/connect.mk $(CONFIG)
	@mkdir -p $(@D)
	$(CXX) $(CPPFLAGS) $(CFLAGS) $(CXXFLAGS) -std=c++17 $(WARNINGS) \
	    $(shell $(PKG_CONFIG) --cflags $(smoke_packages)) -MMD -MP -c $< -o $@

-include $(connect_obj:.o=.d)

$(connect_runner): $(connect_obj) $(filter-out %/ssh_cli.o,$(smoke_objects)) $(N2T_LIB)
	@mkdir -p $(@D)
	$(CXX) $(CFLAGS) $(CXXFLAGS) $(LDFLAGS) $^ -o $@ $(shell $(PKG_CONFIG) --libs $(smoke_packages)) $(N2T_LIB_LIBS) $(LDLIBS)

.PHONY: smoke-connect
smoke-connect: $(connect_runner) $(BUILD_DIR)/n2t $(addprefix $(BUILD_DIR)/n2t-,connect server term bridge gui)
	xvfb-run $(smoke_display) -s "-screen 0 1280x800x24" \
	    sh -c 'N2T_TEST_DISPLAY="$$DISPLAY" exec "$$@"' sh "$(connect_runner)" smoke-ssh-cli "$(BUILD_DIR)"
