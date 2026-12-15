#include "tree.h"
#include "types.h"
#include <errno.h>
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

int fs_insert(fs_node_t *root, const char *path, const char *name,
              fs_node_type_t type, mode_t mode) {
  if (!name || !*name || equals(name, ".") || equals(name, "..") ||
      strchr(name, '/'))
    return -EINVAL;

  fs_node_t *node = fs_find(root, path);
  if (node == NULL)
    return -ENOENT;
  if (node->type != FS_NODE_DIR)
    return -ENOTDIR;

  for (size_t i = 0; i < node->dir.count; i++) {
    if (equals(node->dir.children[i]->name, name))
      return -EEXIST;
  }

  if (node->dir.count == node->dir.capacity) {
    size_t new_cap = node->dir.capacity ? node->dir.capacity * 2 : 4;
    fs_node_t **new_children =
        realloc(node->dir.children, new_cap * sizeof(fs_node_t *));
    if (new_children == NULL)
      return -ENOMEM;
    node->dir.children = new_children;
    node->dir.capacity = new_cap;
  }

  fs_node_t *child = calloc(1, sizeof(fs_node_t));
  if (child == NULL)
    return -ENOMEM;

  child->name = strdup(name);
  if (child->name == NULL) {
    free(child);
    return -ENOMEM;
  }

  time_t now = time(NULL);
  child->type = type;
  child->mode = mode;
  child->active_time = now;
  child->modify_time = now;
  child->change_time = now;
  child->parent = node;

  node->dir.children[node->dir.count++] = child;
  node->modify_time = now;
  node->change_time = now;
  return 0;
}

int fs_set_content(fs_node_t *node, const void *data, size_t len) {
  if (node == NULL || (len > 0 && data == NULL))
    return -EINVAL;
  if (node->type != FS_NODE_FILE)
    return -EISDIR;

  if (len > node->file.capacity) {
    uint8_t *buffer = realloc(node->file.content, len);
    if (!buffer)
      return -ENOMEM;
    node->file.content = buffer;
    node->file.capacity = len;
  }

  node->file.size = len;
  if (len > 0)
    memcpy(node->file.content, data, len);

  time_t current = time(NULL);
  node->modify_time = current;
  node->change_time = current;
  return 0;
}

fs_node_t *fs_create_root(void) {
  fs_node_t *root = calloc(1, sizeof(fs_node_t));
  if (root == NULL)
    return NULL;

  char *name = strdup("");
  if (name == NULL)
    return NULL;

  root->name = name;
  root->mode = 0755;
  root->type = FS_NODE_DIR;

  time_t current = time(NULL);
  root->active_time = current;
  root->modify_time = current;
  root->change_time = current;
  return root;
}

void fs_free(fs_node_t *node) {
  if (node == NULL)
    return;

  if (node->type == FS_NODE_DIR) {
    for (size_t i = 0; i < node->dir.count; i++)
      fs_free(node->dir.children[i]);
    free(node->dir.children);
  } else
    free(node->file.content);

  free(node->name);
  free(node);
}

int fs_remove(fs_node_t *root, const char *path) {
  fs_node_t *node = fs_find(root, path);
  if (node == NULL)
    return -ENOENT;
  if (node->parent == NULL)
    return -EBUSY;

  fs_node_t *parent = node->parent;
  for (size_t i = 0; i < parent->dir.count; i++) {
    if (parent->dir.children[i] == node) {
      if (i + 1 < parent->dir.count--)
        memmove(&parent->dir.children[i], &parent->dir.children[i + 1],
                (parent->dir.count - i - 1) * sizeof(fs_node_t));
      time_t current = time(NULL);
      parent->modify_time = current;
      parent->change_time = current;
      fs_free(node);
      return 0;
    }
  }
  return -ENOENT;
}
