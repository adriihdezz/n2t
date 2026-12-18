/* Only linked into the optional P7.2 text archive test. */
#include "n2t_client.h"
#include <errno.h>
#include <stdio.h>

n2t_client *__wrap_n2t_client_connect_uri(const char *uri, const n2t_client_crypto *crypto)
{
    int rd, wr;
    if (crypto || sscanf(uri, "pipes:%d,%d", &rd, &wr) != 2) {
        errno = EINVAL;
        return NULL;
    }
    n2t_transport *t = n2t_transport_stdio_open(rd, wr);
    if (!t)
        return NULL;
    n2t_client *client = n2t_client_from_transport(t);
    if (!client)
        n2t_transport_destroy(t);
    return client;
}
