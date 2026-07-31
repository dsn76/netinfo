/*
 * printer.c — text / JSON / YAML / raw formatters (per TZ)
 */

#include "netinfo.h"

#include <stdio.h>
#include <string.h>

static struct tree_node *find_root(struct netinfo_ctx *ctx, const char *domain)
{
    char fqdn[MAX_FQDN];

    snprintf(fqdn, sizeof(fqdn), "%s.%s", NETINFO_PREFIX, domain);
    return tree_find_by_fqdn(ctx, fqdn);
}

static struct tree_node *find_child(struct netinfo_ctx *ctx, const char *child)
{
    char fqdn[MAX_FQDN];

    tree_child_fqdn(child, ctx->domain, fqdn, sizeof(fqdn));
    return tree_find_by_fqdn(ctx, fqdn);
}

static void capitalize_key(const char *key, char *out, size_t outlen)
{
    size_t i;

    if (outlen == 0)
        return;
    for (i = 0; key[i] && i + 1 < outlen; i++) {
        char c = key[i];
        if (i == 0 && c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        out[i] = c;
    }
    out[i] = '\0';
}

static int print_text_flat(struct tree_node *root, const char *domain)
{
    int i;

    printf("%s\n", domain);

    for (i = 0; i < root->rec.nkv; i++) {
        char title[MAX_LABEL];

        if (strcmp(root->rec.kv[i].key, "children") == 0)
            continue;
        printf("\n");
        capitalize_key(root->rec.kv[i].key, title, sizeof(title));
        printf("%s:\n    %s\n", title, root->rec.kv[i].value);
    }

    if (root->nchildren > 0) {
        printf("\nChildren\n\n");
        for (i = 0; i < root->nchildren; i++) {
            printf("%s %s\n",
                   (i == root->nchildren - 1) ? "└──" : "├──",
                   root->children[i]);
        }
    }

    return 0;
}

static void print_props_tree(struct tree_node *node, const char *branch_prefix,
                             int has_children)
{
    int i;
    int remaining = 0;

    for (i = 0; i < node->rec.nkv; i++) {
        if (strcmp(node->rec.kv[i].key, "children") != 0)
            remaining++;
    }

    for (i = 0; i < node->rec.nkv; i++) {
        int last;

        if (strcmp(node->rec.kv[i].key, "children") == 0)
            continue;

        remaining--;
        last = (remaining == 0) && !has_children;
        printf("%s%s %-10s %s\n",
               branch_prefix,
               last ? "└──" : "├──",
               node->rec.kv[i].key,
               node->rec.kv[i].value);
    }
}

static void print_node_recursive(struct netinfo_ctx *ctx, struct tree_node *node,
                                 const char *prefix, int is_last)
{
    char next_prefix[512];
    int i;
    int has_child_nodes = (node->nchildren > 0);

    printf("%s%s %s\n", prefix, is_last ? "└──" : "├──", node->label);

    snprintf(next_prefix, sizeof(next_prefix), "%s%s",
             prefix, is_last ? "    " : "│   ");

    print_props_tree(node, next_prefix, has_child_nodes);

    for (i = 0; i < node->nchildren; i++) {
        struct tree_node *child = find_child(ctx, node->children[i]);
        if (!child) {
            printf("%s%s %s\n", next_prefix,
                   (i == node->nchildren - 1) ? "└──" : "├──",
                   node->children[i]);
            continue;
        }
        print_node_recursive(ctx, child, next_prefix, i == node->nchildren - 1);
    }
}

int printer_text(struct netinfo_ctx *ctx, const char *domain, int recursive)
{
    struct tree_node *root = find_root(ctx, domain);
    int i;

    if (!root) {
        fprintf(stderr, "No NetInfo record found.\n");
        return -1;
    }

    if (!recursive)
        return print_text_flat(root, domain);

    printf("%s\n", domain);

    if (root->nchildren == 0) {
        for (i = 0; i < root->rec.nkv; i++) {
            if (strcmp(root->rec.kv[i].key, "children") == 0)
                continue;
            printf("├── %-10s %s\n", root->rec.kv[i].key, root->rec.kv[i].value);
        }
        return 0;
    }

    for (i = 0; i < root->nchildren; i++) {
        struct tree_node *child = find_child(ctx, root->children[i]);
        if (!child) {
            printf("%s %s\n",
                   (i == root->nchildren - 1) ? "└──" : "├──",
                   root->children[i]);
            continue;
        }
        print_node_recursive(ctx, child, "", i == root->nchildren - 1);
    }

    return 0;
}

static void json_print_node(struct netinfo_ctx *ctx, struct tree_node *node,
                            int recursive, int indent)
{
    int i;
    int prop_count = 0;
    int first;

    for (i = 0; i < indent; i++)
        putchar(' ');
    printf("{\n");

    for (i = 0; i < indent + 2; i++)
        putchar(' ');
    printf("\"name\": ");
    json_escape(stdout, node->label);
    printf(",\n");

    for (i = 0; i < node->rec.nkv; i++) {
        if (strcmp(node->rec.kv[i].key, "children") != 0)
            prop_count++;
    }

    for (i = 0; i < indent + 2; i++)
        putchar(' ');
    printf("\"properties\": {");
    if (prop_count == 0) {
        printf("}");
    } else {
        printf("\n");
        first = 1;
        for (i = 0; i < node->rec.nkv; i++) {
            int j;
            if (strcmp(node->rec.kv[i].key, "children") == 0)
                continue;
            if (!first)
                printf(",\n");
            first = 0;
            for (j = 0; j < indent + 4; j++)
                putchar(' ');
            json_escape(stdout, node->rec.kv[i].key);
            printf(": ");
            json_escape(stdout, node->rec.kv[i].value);
        }
        printf("\n");
        for (i = 0; i < indent + 2; i++)
            putchar(' ');
        printf("}");
    }

    printf(",\n");
    for (i = 0; i < indent + 2; i++)
        putchar(' ');
    printf("\"children\": [");

    if (node->nchildren == 0) {
        printf("]\n");
    } else if (!recursive) {
        printf("\n");
        for (i = 0; i < node->nchildren; i++) {
            int j;
            for (j = 0; j < indent + 4; j++)
                putchar(' ');
            printf("{\n");
            for (j = 0; j < indent + 6; j++)
                putchar(' ');
            printf("\"name\": ");
            json_escape(stdout, node->children[i]);
            printf("\n");
            for (j = 0; j < indent + 4; j++)
                putchar(' ');
            printf("}%s\n", (i + 1 < node->nchildren) ? "," : "");
        }
        for (i = 0; i < indent + 2; i++)
            putchar(' ');
        printf("]\n");
    } else {
        printf("\n");
        for (i = 0; i < node->nchildren; i++) {
            struct tree_node *child = find_child(ctx, node->children[i]);
            if (!child) {
                int j;
                for (j = 0; j < indent + 4; j++)
                    putchar(' ');
                printf("{\"name\": ");
                json_escape(stdout, node->children[i]);
                printf("}%s\n", (i + 1 < node->nchildren) ? "," : "");
                continue;
            }
            json_print_node(ctx, child, 1, indent + 4);
            if (i + 1 < node->nchildren)
                printf(",");
            printf("\n");
        }
        for (i = 0; i < indent + 2; i++)
            putchar(' ');
        printf("]\n");
    }

    for (i = 0; i < indent; i++)
        putchar(' ');
    printf("}");
}

int printer_json(struct netinfo_ctx *ctx, const char *domain)
{
    struct tree_node *root = find_root(ctx, domain);
    int recursive = (ctx->flags & OPT_RECURSIVE) != 0;

    if (!root) {
        fprintf(stderr, "No NetInfo record found.\n");
        return -1;
    }

    strncpy(root->label, domain, MAX_LABEL - 1);
    root->label[MAX_LABEL - 1] = '\0';

    json_print_node(ctx, root, recursive, 0);
    printf("\n");
    return 0;
}

int printer_yaml(struct netinfo_ctx *ctx, const char *domain)
{
    struct tree_node *root = find_root(ctx, domain);
    int recursive = (ctx->flags & OPT_RECURSIVE) != 0;
    int i;

    if (!root) {
        fprintf(stderr, "No NetInfo record found.\n");
        return -1;
    }

    printf("name: %s\n", domain);
    printf("properties:\n");
    {
        int any = 0;
        for (i = 0; i < root->rec.nkv; i++) {
            if (strcmp(root->rec.kv[i].key, "children") == 0)
                continue;
            any = 1;
            printf("  %s: %s\n", root->rec.kv[i].key, root->rec.kv[i].value);
        }
        if (!any)
            printf("  {}\n");
    }

    printf("children:\n");
    if (root->nchildren == 0) {
        printf("  []\n");
        return 0;
    }

    for (i = 0; i < root->nchildren; i++) {
        struct tree_node *child;

        if (!recursive) {
            printf("  - name: %s\n", root->children[i]);
            continue;
        }

        child = find_child(ctx, root->children[i]);
        if (!child) {
            printf("  - name: %s\n", root->children[i]);
            continue;
        }

        printf("  - name: %s\n", child->label);
        {
            int j;
            for (j = 0; j < child->rec.nkv; j++) {
                if (strcmp(child->rec.kv[j].key, "children") == 0)
                    continue;
                printf("    %s: %s\n", child->rec.kv[j].key, child->rec.kv[j].value);
            }
            if (child->nchildren > 0) {
                printf("    children:\n");
                for (j = 0; j < child->nchildren; j++) {
                    struct tree_node *gc = find_child(ctx, child->children[j]);
                    if (gc) {
                        int k;
                        printf("      - name: %s\n", gc->label);
                        for (k = 0; k < gc->rec.nkv; k++) {
                            if (strcmp(gc->rec.kv[k].key, "children") == 0)
                                continue;
                            printf("        %s: %s\n",
                                   gc->rec.kv[k].key, gc->rec.kv[k].value);
                        }
                        if (gc->nchildren > 0) {
                            int m;
                            printf("        children:\n");
                            for (m = 0; m < gc->nchildren; m++)
                                printf("          - name: %s\n", gc->children[m]);
                        }
                    } else {
                        printf("      - name: %s\n", child->children[j]);
                    }
                }
            }
        }
    }

    return 0;
}

static void raw_print_node(struct netinfo_ctx *ctx, struct tree_node *node, int recursive)
{
    int i;

    printf("%s\n", node->name);
    for (i = 0; i < node->rec.nkv; i++)
        printf("%s=%s\n", node->rec.kv[i].key, node->rec.kv[i].value);

    if (!recursive)
        return;

    for (i = 0; i < node->nchildren; i++) {
        struct tree_node *child = find_child(ctx, node->children[i]);
        if (!child)
            continue;
        printf("\n");
        raw_print_node(ctx, child, 1);
    }
}

int printer_raw(struct netinfo_ctx *ctx, const char *domain)
{
    struct tree_node *root = find_root(ctx, domain);
    int recursive = (ctx->flags & OPT_RECURSIVE) != 0;

    if (!root) {
        fprintf(stderr, "No NetInfo record found.\n");
        return -1;
    }

    raw_print_node(ctx, root, recursive);
    return 0;
}
