#include "tree.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

static bool equals(const char *s1, const char *s2) {
  if (s1 == NULL || s2 == NULL)
    return s1 == s2;
  return strcmp(s1, s2) == 0;
}

fs_node_t *fs_find(fs_node_t *root, const char *path) {
  if (root == NULL || path == NULL || path[0] != '/')
    return NULL;

  fs_node_t *current = root;
  char *copy = strdup(path);
  if (copy == NULL)
    return NULL;

  char *save = NULL;
  char *token = strtok_r(copy + 1, "/", &save);
  while (token != NULL) {
    if (current->type != FS_NODE_DIR)
      goto error_exit;
    if (equals(token, "..")) {
      if (current->parent != NULL)
        current = current->parent;
    } else if (!equals(token, ".")) {
      bool found = false;
      for (size_t i = 0; i < current->dir.count; i++)
        if (equals(current->dir.children[i]->name, token)) {
          current = current->dir.children[i];
          found = true;
          break;
        }
      if (!found)
        goto error_exit;
    }
    token = strtok_r(NULL, "/", &save);
  }

  free(copy);
  return current;
error_exit:
  free(copy);
  return NULL;
}
