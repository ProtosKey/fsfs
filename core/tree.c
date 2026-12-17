#include "tree.h"
#include "types.h"
#include "utils.h"
#include <errno.h> // IWYU pragma: keep
#include <limits.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

static bool equals(const char *s1, const char *s2) {
  if (s1 == NULL || s2 == NULL)
    return s1 == s2;
  return strcmp(s1, s2) == 0;
}

fs_node_t *fs_find_walk(fs_node_t *root, const char *path, fs_visit_fn visit,
                        void *arg, bool visit_leaf) {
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
    if (visit != NULL)
      visit(current, arg);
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
  if (visit_leaf && visit != NULL && current->type == FS_NODE_DIR)
    visit(current, arg);
  return current;
error_exit:
  free(copy);
  return NULL;
}

fs_node_t *fs_find(fs_node_t *root, const char *path) {
  return fs_find_walk(root, path, NULL, NULL, false);
}

#define DEFAULT_CAPACITY 8

int fs_insert(fs_node_t *root, const char *path, const char *name,
              fs_node_type_t type, mode_t mode, fs_node_t **out_child) {
  if (name == NULL || equals(name, ".") || equals(name, "..") || *name == '\0')
    return -EINVAL;

  fs_node_t *node = fs_find(root, path);
  if (node == NULL)
    return -ENOENT;
  if (node->type != FS_NODE_DIR)
    return -ENOTDIR;

  for (size_t i = 0; i < node->dir.count; i++)
    if (equals(name, node->dir.children[i]->name))
      return -EEXIST;

  if (node->dir.count == node->dir.capacity) {
    size_t capacity =
        node->dir.capacity ? node->dir.capacity * 2 : DEFAULT_CAPACITY;
    fs_node_t **children =
        realloc(node->dir.children, capacity * sizeof(fs_node_t *));
    if (children == NULL)
      return -ENOMEM;
    node->dir.children = children;
    node->dir.capacity = capacity;
  }

  fs_node_t *child = malloc(sizeof(fs_node_t));
  if (child == NULL)
    goto exit_child;
  memset(child, 0, sizeof(fs_node_t));

  child->name = strdup(name);
  if (child->name == NULL)
    goto exit_child;

  time_t current = time(NULL);
  child->type = type;
  child->mode = mode;
  child->parent = node;

  child->active_time = current;
  child->modify_time = current;
  child->change_time = current;

  node->modify_time = current;
  node->change_time = current;
  node->dir.children[node->dir.count++] = child;
  if (type == FS_NODE_DIR)
    node->dir.subdirs++;
  if (out_child != NULL)
    *out_child = child;

  return 0;
exit_child:
  free(child);
  return -ENOMEM;
}

int fs_set_content(fs_node_t *node, const void *data, size_t size) {
  if (node == NULL || (size > 0 && data == NULL))
    return -EINVAL;
  if (node->type != FS_NODE_FILE)
    return -EISDIR;

  if (size > node->file.capacity) {
    size_t capacity = get_next_size(size);
    uint8_t *buffer = realloc(node->file.content, capacity);
    if (buffer == NULL)
      return -ENOMEM;
    node->file.content = buffer;
    node->file.capacity = capacity;
  }

  node->file.size = size;
  if (size > 0)
    memcpy(node->file.content, data, size);

  time_t current = time(NULL);
  node->modify_time = current;
  node->change_time = current;
  return 0;
}

#define ROOT_NAME ""
#define ROOT_MODE 0755

fs_node_t *fs_create_root(void) {
  fs_node_t *root = malloc(sizeof(fs_node_t));
  if (root == NULL)
    goto error_exit;
  memset(root, 0, sizeof(fs_node_t));

  char *name = strdup(ROOT_NAME);
  if (name == NULL)
    goto error_exit;

  root->name = name;
  root->mode = ROOT_MODE;
  root->type = FS_NODE_DIR;

  time_t current = time(NULL);
  root->active_time = current;
  root->modify_time = current;
  root->change_time = current;

  return root;
error_exit:
  free(root);
  return NULL;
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

int fs_remove(fs_node_t *node) {
  if (node == NULL)
    return -EINVAL;
  if (node->parent == NULL)
    return -EBUSY;

  fs_node_t *parent = node->parent;
  for (size_t i = 0; i < parent->dir.count; i++)
    if (parent->dir.children[i] == node) {
      if (i + 1 < parent->dir.count--)
        memmove(&parent->dir.children[i], &parent->dir.children[i + 1],
                (parent->dir.count - i) * sizeof(fs_node_t *));
      time_t current = time(NULL);
      parent->modify_time = current;
      parent->change_time = current;
      if (node->type == FS_NODE_DIR)
        parent->dir.subdirs--;
      fs_free(node);
      return 0;
    }
  return -ENOENT;
}
