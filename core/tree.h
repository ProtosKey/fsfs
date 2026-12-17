#ifndef FSFS_TREE_H
#define FSFS_TREE_H

#include "types.h"

typedef void (*fs_visit_fn)(fs_node_t *dir, void *arg);

fs_node_t *fs_find(fs_node_t *root, const char *path);
fs_node_t *fs_find_walk(fs_node_t *root, const char *path, fs_visit_fn on_dir,
                        void *arg, bool visit_leaf);
int fs_insert(fs_node_t *root, const char *path, const char *name,
              fs_node_type_t type, mode_t mode, fs_node_t **out_child);
int fs_set_content(fs_node_t *node, const void *data, size_t len);
fs_node_t *fs_create_root(void);
void fs_free(fs_node_t *node);
int fs_remove(fs_node_t *root);

#endif
