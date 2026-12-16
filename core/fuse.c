#include "fuse.h"
#include "tree.h"
#include <errno.h> // IWYU pragma: keep
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static inline fs_node_t *get_node(const char *path) {
  fs_node_t *root = fuse_get_context()->private_data;
  return fs_find(root, path);
}

int fs_getattr(const char *path, struct stat *stbuf,
               struct fuse_file_info *file) {
  (void)file;

  fs_node_t *node = get_node(path);
  if (node == NULL)
    return -ENOENT;
  memset(stbuf, 0, sizeof(*stbuf));

  stbuf->st_uid = getuid();
  stbuf->st_gid = getgid();
  stbuf->st_atime = node->active_time;
  stbuf->st_mtime = node->modify_time;
  stbuf->st_ctime = node->change_time;

  if (node->type == FS_NODE_DIR) {
    stbuf->st_mode = S_IFDIR | node->mode;
    stbuf->st_nlink = 2 + node->dir.subdirs;
  } else {
    stbuf->st_mode = S_IFREG | node->mode;
    stbuf->st_nlink = 1; // no support for hard links
    stbuf->st_size = (off_t)node->file.size;
  }
  return 0;
}

int fs_readdir(const char *path, void *buf, fuse_fill_dir_t filler,
               off_t offset, struct fuse_file_info *file,
               enum fuse_readdir_flags flags) {
  (void)offset;
  (void)file;
  (void)flags;

  fs_node_t *node = get_node(path);
  if (node == NULL)
    return -ENOENT;
  if (node->type != FS_NODE_DIR)
    return -ENOTDIR;

  filler(buf, ".", NULL, 0, 0);
  filler(buf, "..", NULL, 0, 0);
  for (size_t i = 0; i < node->dir.count; i++)
    filler(buf, node->dir.children[i]->name, NULL, 0, 0);
  return 0;
}

int fs_open(const char *path, struct fuse_file_info *file) {
  (void)file;

  fs_node_t *node = get_node(path);
  if (node == NULL)
    return -ENOENT;
  if (node->type != FS_NODE_FILE)
    return -EISDIR;

  return 0;
}

int fs_read(const char *path, char *buf, size_t size, off_t offset,
            struct fuse_file_info *file) {
  (void)file;

  if (offset < 0)
    return -EINVAL;

  fs_node_t *node = get_node(path);
  if (node == NULL)
    return -ENOENT;
  if (node->type != FS_NODE_FILE)
    return -EISDIR;

  if ((size_t)offset >= node->file.size)
    return 0;
  size_t max_value = node->file.size - (size_t)offset;
  if (size > max_value)
    size = max_value;

  memcpy(buf, node->file.content + offset, size);
  return (int)size;
}

int fs_write(const char *path, const char *buf, size_t size, off_t offset,
             struct fuse_file_info *file) {
  (void)file;

  if (offset < 0)
    return -EINVAL;

  fs_node_t *node = get_node(path);
  if (node == NULL)
    return -ENOENT;
  if (node->type != FS_NODE_FILE)
    return -EISDIR;
  if (size > SIZE_MAX - (size_t)offset)
    return -EFBIG;

  size_t end = (size_t)offset + size;
  if (end > node->file.capacity) {
    size_t capacity = node->file.capacity ? node->file.capacity * 2 : 64;
    if (capacity < end)
      capacity = end;
    uint8_t *buffer = realloc(node->file.content, capacity);
    if (!buffer)
      return -ENOMEM;
    node->file.content = buffer;
    node->file.capacity = capacity;
  }

  if ((size_t)offset > node->file.size)
    memset(node->file.content + node->file.size, 0,
           (size_t)offset - node->file.size);

  if (size > 0)
    memcpy(node->file.content + offset, buf, size);
  if (end > node->file.size)
    node->file.size = end;

  time_t current = time(NULL);
  node->modify_time = current;
  node->change_time = current;
  return (int)size;
}

int fs_truncate(const char *path, off_t new_size, struct fuse_file_info *file) {
  (void)file;

  if (new_size < 0)
    return -EINVAL;

  fs_node_t *node = get_node(path);
  if (!node)
    return -ENOENT;
  if (node->type != FS_NODE_FILE)
    return -EISDIR;

  size_t target = (size_t)new_size;
  if (target > node->file.capacity) {
    uint8_t *new_buf = realloc(node->file.content, target);
    if (!new_buf)
      return -ENOMEM;
    node->file.content = new_buf;
    node->file.capacity = target;
  }

  if (target > node->file.size)
    memset(node->file.content + node->file.size, 0, target - node->file.size);
  node->file.size = target;

  time_t now = time(NULL);
  node->modify_time = now;
  node->change_time = now;
  return 0;
}

static int insert_by_path(const char *path, fs_node_type_t type, mode_t mode) {
  if (path == NULL || path[0] != '/')
    return -EINVAL;

  const char *last = strrchr(path, '/');
  const char *name = last + 1;
  if (name == NULL || !*name)
    return -EINVAL;

  fs_node_t *root = fuse_get_context()->private_data;
  if (last == path)
    return fs_insert(root, "/", name, type, mode & 0777);

  size_t size = (size_t)(last - path);
  char *parent = malloc(size + 1);
  if (!parent)
    return -ENOMEM;
  memcpy(parent, path, size);
  parent[size] = '\0';

  int return_value = fs_insert(root, parent, name, type, mode & 0777);
  free(parent);
  return return_value;
}

int fs_create(const char *path, mode_t mode, struct fuse_file_info *file) {
  (void)file;
  return insert_by_path(path, FS_NODE_FILE, mode);
}

int fs_mkdir(const char *path, mode_t mode) {
  return insert_by_path(path, FS_NODE_DIR, mode);
}
