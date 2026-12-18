#ifndef PICKER_DESKTOP_H
#define PICKER_DESKTOP_H
#include "picker_ui.h"

int picker_desktop(n2t_picker_mode mode, const char *endpoint);
int picker_application(picker_ui *p, n2t_catalog_item item);
typedef struct picker_root picker_root;
int picker_load_json(void);
int picker_open_roots(picker_root **roots);
void picker_close_roots(picker_root *roots);
int picker_folders(picker_ui *p, picker_root *roots);
int picker_arguments(picker_ui *p, n2t_bytes *argv);
#endif
