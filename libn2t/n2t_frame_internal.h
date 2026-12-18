#ifndef N2T_FRAME_INTERNAL_H
#define N2T_FRAME_INTERNAL_H

#include "n2t_frame.h"

/* Validate len bytes just written to the reserved reader tail. Publish
 * the whole range on success, leaving the unread range intact on error. */
int n2t_frame_reader_commit(n2t_frame_reader *r, size_t len);

#endif
