#ifndef N2T_FILES_CORE_H
#define N2T_FILES_CORE_H

#include "../image/image_core.h"
#include "../picker/picker_core.h"

typedef struct n2t_files n2t_files;

/* Browse the filesystem of the process running the plugin. Returns NULL with errno. */
n2t_files *n2t_files_create(const char *path);
void n2t_files_destroy(n2t_files *files);
const char *n2t_files_path(const n2t_files *files);
/* Borrowed for pointer and scroll input. Reacquire after navigation,
 * refresh, filtering, or expanding or collapsing a directory. */
n2t_picker *n2t_files_picker(n2t_files *files);
const char *n2t_files_query(const n2t_files *files);
n2t_picker_action n2t_files_handle_text(n2t_files *files, n2t_string text);
void n2t_files_resize(n2t_files *files, uint32_t width, uint32_t height);
n2t_picker_action n2t_files_handle_key(n2t_files *files, const n2t_key_event *key);
n2t_picker_action n2t_files_activate(n2t_files *files);

/* Append a frame to an initialized builder and emit dirty preview tiles within
 * the raster payload limit. Pass zero to disable raster previews. The caller
 * submits the draw list and tiles in the same frame. */
int n2t_files_render(n2t_files *files, n2t_draw_builder *draw, uint32_t raster_payload_limit,
                     n2t_image_emit emit, void *ctx);

#endif
