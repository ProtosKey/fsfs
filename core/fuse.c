#include "fuse.h"
#include "tree.h"
#include <errno.h>
#include <string.h>
#include <unistd.h>

int fs_getattr(const char *path, struct stat *stbuf,
               struct fuse_file_info *file) {
  (void)file;
  memset(stbuf, 0, sizeof(*stbuf));

  fs_node_t *root = fuse_get_context()->private_data;
  fs_node_t *node = fs_find(root, path);
  if (node == NULL)
    return -ENOENT;

  stbuf->st_uid = getuid();
  stbuf->st_gid = getgid();
  stbuf->st_atime = node->active_time;
  stbuf->st_mtime = node->modify_time;
  stbuf->st_ctime = node->change_time;

  if (node->type == FS_NODE_DIR) {
    stbuf->st_mode = S_IFDIR | node->mode;
    stbuf->st_nlink = 2;
  } else {
    stbuf->st_mode = S_IFREG | node->mode;
    stbuf->st_nlink = 1;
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

  fs_node_t *root = fuse_get_context()->private_data;
  fs_node_t *node = fs_find(root, path);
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

  fs_node_t *root = fuse_get_context()->private_data;
  fs_node_t *node = fs_find(root, path);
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

  fs_node_t *root = fuse_get_context()->private_data;
  fs_node_t *node = fs_find(root, path);
  if (node == NULL)
    return -ENOENT;
  if (node->type != FS_NODE_FILE)
    return -EISDIR;

  if ((size_t)offset >= node->file.size)
    return 0;
  if ((size_t)offset + size > node->file.size)
    size = node->file.size - (size_t)offset;

  memcpy(buf, node->file.content + offset, size);
  return (int)size;
}
