# Additional target for the isolated build-pair.sh snapshots.
$(BUILD_DIR)/pipe-server: $(dir $(lastword $(MAKEFILE_LIST)))pipe-server.c $(SERVER_CORE) $(N2T_LIB)
	$(CC) $(CPPFLAGS) $(INCLUDES) $(N2T_LIB_CFLAGS) -O2 -std=gnu11 $(WARNINGS) \
		$^ $(LDFLAGS) $(LUA_LIBS) $(N2T_LIB_LIBS) $(LDLIBS) -o $@
