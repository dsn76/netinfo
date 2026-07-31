/*
 * util.c — helpers
 */

#include "netinfo.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <ctype.h>

void xerror(const char *fmt, ...)
{
    va_list ap;

    fprintf(stderr, "netinfo: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
    exit(NETINFO_ERR_DATA);
}

void xwarn(const char *fmt, ...)
{
    va_list ap;

    fprintf(stderr, "netinfo: warning: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
}

void *xmalloc(size_t sz)
{
    void *p = calloc(1, sz);
    if (!p && sz)
        xerror("out of memory");
    return p;
}

/* children labels: [a-zA-Z0-9_-]+ */
int valid_child_label(const char *s)
{
    if (!s || !*s)
        return 0;
    for (; *s; s++) {
        if (!(isalnum((unsigned char)*s) || *s == '_' || *s == '-'))
            return 0;
    }
    return 1;
}
