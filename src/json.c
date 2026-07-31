/*
 * netinfo v2 — JSON string escaping
 */

#include "netinfo.h"
#include <stdio.h>
#include <string.h>

/*
 * Write a JSON-escaped string to FILE.
 *
 * fp:    output file
 * s:     input string
 *
 * Returns 0 on success.
 */
int json_escape(FILE *fp, const char *s)
{
    if (!s) {
        fputs("null", fp);
        return 0;
    }

    fputc('"', fp);
    for (; *s; s++) {
        switch (*s) {
        case '"':  fputs("\\\"", fp); break;
        case '\\': fputs("\\\\", fp); break;
        case '\b': fputs("\\b", fp);  break;
        case '\f': fputs("\\f", fp);  break;
        case '\n': fputs("\\n", fp);  break;
        case '\r': fputs("\\r", fp);  break;
        case '\t': fputs("\\t", fp);  break;
        default:
            if ((unsigned char)*s < 0x20) {
                fprintf(fp, "\\u%04x", (unsigned char)*s);
            } else {
                fputc(*s, fp);
            }
            break;
        }
    }
    fputc('"', fp);
    return 0;
}
