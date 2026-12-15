#ifndef TREE_H
#define TREE_H

#include "types.h"

fs_node_t *fs_find(fs_node_t *root, const char *path);
int fs_insert(fs_node_t *root, const char *path, const char *name,
              fs_node_type_t type, mode_t mode);

#endif
