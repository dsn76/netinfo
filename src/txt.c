/*
 * txt.c — parse TXT records from a DNS answer
 */

#define _POSIX_C_SOURCE 200809L

#include "netinfo.h"

#include <stdio.h>
#include <string.h>

/* Advance past a DNS name (handles compression pointers). */
static const uint8_t *skip_name(const uint8_t *p, const uint8_t *end)
{
    while (p < end) {
        uint8_t lab = *p;

        if ((lab & 0xC0) == 0xC0) {
            if (p + 1 >= end)
                return end;
            return p + 2;
        }

        if (lab == 0)
            return p + 1;

        if ((lab & 0xC0) != 0)
            return end; /* reserved / unknown label types */

        if (p + 1 + lab > end)
            return end;

        p += 1 + lab;
    }

    return end;
}

static int parse_txt_rdata(const uint8_t *rdata, int rdlen,
                           struct key_value *kv, int *nkv, int max_kv)
{
    const uint8_t *p = rdata;
    const uint8_t *end = rdata + rdlen;

    while (p < end && *nkv < max_kv) {
        int str_len;
        const void *v_eq;
        const uint8_t *eq;
        int key_len, val_len;
        struct key_value *ent;

        str_len = *p++;
        if (str_len <= 0 || p + str_len > end)
            break;

        v_eq = memchr(p, '=', (size_t)str_len);
        if (!v_eq) {
            fprintf(stderr, "Ignoring malformed TXT:\n%.*s\n", str_len, (const char *)p);
            p += str_len;
            continue;
        }

        eq = (const uint8_t *)v_eq;
        key_len = (int)(eq - p);
        val_len = str_len - key_len - 1;

        if (key_len <= 0 || key_len >= MAX_LABEL) {
            fprintf(stderr, "Ignoring malformed TXT:\n%.*s\n", str_len, (const char *)p);
            p += str_len;
            continue;
        }

        if (val_len < 0 || val_len >= MAX_VALUE) {
            fprintf(stderr, "Ignoring malformed TXT:\n%.*s\n", str_len, (const char *)p);
            p += str_len;
            continue;
        }

        ent = &kv[*nkv];
        memcpy(ent->key, p, (size_t)key_len);
        ent->key[key_len] = '\0';
        if (val_len > 0)
            memcpy(ent->value, eq + 1, (size_t)val_len);
        ent->value[val_len] = '\0';

        (*nkv)++;
        p += str_len;
    }

    return 0;
}

int txt_parse(const uint8_t *data, int len, struct dns_record *rec)
{
    const uint8_t *p;
    const uint8_t *end;
    uint16_t qdcount, ancount;
    int i;

    if (!data || !rec || len < 12)
        return -1;

    memset(rec, 0, sizeof(*rec));

    memcpy(&qdcount, data + 4, 2);
    memcpy(&ancount, data + 6, 2);
    qdcount = ntohs(qdcount);
    ancount = ntohs(ancount);

    p = data + 12;
    end = data + len;

    /* Skip questions */
    for (i = 0; i < qdcount; i++) {
        p = skip_name(p, end);
        if (p + 4 > end)
            return -1;
        p += 4;
    }

    for (i = 0; i < ancount && rec->nkv < MAX_KEYS; i++) {
        uint16_t rtype, rdlength;

        p = skip_name(p, end);
        if (p + 10 > end)
            return -1;

        memcpy(&rtype, p, 2);
        memcpy(&rdlength, p + 8, 2);
        rtype = ntohs(rtype);
        rdlength = ntohs(rdlength);
        p += 10;

        if (p + rdlength > end)
            return -1;

        if (rtype == 16) /* TXT */
            parse_txt_rdata(p, (int)rdlength, rec->kv, &rec->nkv, MAX_KEYS);

        p += rdlength;
    }

    return 0;
}
