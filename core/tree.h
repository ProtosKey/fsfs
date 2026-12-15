#ifndef TREE_H
#define TREE_H

#include "types.h"

fs_node_t *fs_create_root(void);
fs_node_t *fs_find(fs_node_t *root, const char *path);
int fs_insert(fs_node_t *root, const char *path, const char *name,
              fs_node_type_t type, mode_t mode);
int fs_set_content(fs_node_t *node, const void *data, size_t len);
int fs_remove(fs_node_t *root, const char *path);
void fs_free(fs_node_t *node);

#endif
