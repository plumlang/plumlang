/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/* What net.c lends the modules built on its connections (websocket.c). */
#ifndef PLUM_STDLIB_NET_H
#define PLUM_STDLIB_NET_H

#include "stdlib/native.h"

#include <stdbool.h>
#include <stddef.h>

/*
 * Read what's there into the connection's buffer (h->in, h->in_len), at
 * most `max` bytes, waiting as read() does: true with *got = 0 at the end
 * of the stream. Returns false after throwing or giving way (the native
 * call is then made again once the socket is ready).
 */
bool plum_net_fill(PlumNative *n, PlumHandle *h, size_t max, double timeout, size_t *got);

#endif /* PLUM_STDLIB_NET_H */
