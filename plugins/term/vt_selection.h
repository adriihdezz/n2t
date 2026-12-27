#ifndef N2T_VT_SELECTION_H
#define N2T_VT_SELECTION_H
#include "vt_backend.h"

/* Ordered inclusive endpoints relative to the viewport, including history. */
int n2t_vt_copy_range(n2t_vt *vt, int x0, int y0, int x1, int y1, n2t_buf *out);
int n2t_vt_viewport_offset(n2t_vt *vt, uint64_t *offset);
/* Save the entry viewport, then hold it relative to the retained history. */
int n2t_vt_copy_begin(n2t_vt *vt);
bool n2t_vt_copy_hold(n2t_vt *vt, int scroll, int first);
/* Finish without restoring the entry viewport. */
void n2t_vt_copy_release(n2t_vt *vt);
bool n2t_vt_copy_end(n2t_vt *vt);
#endif
