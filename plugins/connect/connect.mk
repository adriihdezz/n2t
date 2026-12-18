$(OBJ_DIR)/plugins/connect/main.o: private DEP_CFLAGS += $(shell $(PKG_CONFIG) --cflags sdl3)
$(BUILD_DIR)/n2t-connect: $(call objects,plugins/connect/main.c gui/n2t_gui_render.c)
$(BUILD_DIR)/n2t-connect: private DEP_LIBS += $(SDL_LIBS)
PROGRAMS += $(BUILD_DIR)/n2t-connect
