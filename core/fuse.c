#include "fuse.h"
#include "tree.h"
#include "utils.h"
#include <errno.h> // IWYU pragma: keep
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static void call_populate(fs_node_t *dir, void *arg) {
  fs_t *fs = arg;
  if (dir == NULL || dir->type != FS_NODE_DIR)
    return;
  if (!dir->dir.lazy || dir->dir.populated)
    return;
  if (dir->callbacks == NULL || dir->callbacks->on_populate == NULL)
    return;

  if (dir->callbacks->on_populate(fs, dir) == 0)
    dir->dir.populated = true;
}

static inline fs_node_t *find_node(fs_t *fs, const char *path,
                                   bool populate_leaf) {
  return fs_find_walk(fs->root, path, call_populate, fs, populate_leaf);
}

static int call_read(fs_t *fs, fs_node_t *node) {
  if (node == NULL || node->type != FS_NODE_FILE)
    return 0;
  if (node->file.loaded)
    return 0;
  if (node->callbacks == NULL || node->callbacks->on_read == NULL)
    return 0;

  int check = node->callbacks->on_read(fs, node);
  if (check == 0)
    node->file.loaded = true;
  return check;
}

int fs_getattr(const char *path, struct stat *stbuf,
               struct fuse_file_info *file) {
  (void)file;

  fs_t *fs = fuse_get_context()->private_data;
  pthread_rwlock_wrlock(&fs->lock);
  fs_node_t *node = find_node(fs, path, false);
  if (node == NULL)
    goto error_exit;
  if (node->type == FS_NODE_FILE)
    call_read(fs, node);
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

  pthread_rwlock_unlock(&fs->lock);
  return 0;
error_exit:
  pthread_rwlock_unlock(&fs->lock);
  return -ENOENT;
}

int fs_readdir(const char *path, void *buf, fuse_fill_dir_t filler,
               off_t offset, struct fuse_file_info *file,
               enum fuse_readdir_flags flags) {
  (void)offset;
  (void)file;
  (void)flags;

  fs_t *fs = fuse_get_context()->private_data;
  pthread_rwlock_wrlock(&fs->lock);
  fs_node_t *node = find_node(fs, path, true);
  if (node == NULL)
    goto error_exit_ent;
  if (node->type != FS_NODE_DIR)
    goto error_exit_dir;

  filler(buf, ".", NULL, 0, 0);
  filler(buf, "..", NULL, 0, 0);
  for (size_t i = 0; i < node->dir.count; i++)
    filler(buf, node->dir.children[i]->name, NULL, 0, 0);

  time_t current = time(NULL);
  node->active_time = current;

  pthread_rwlock_unlock(&fs->lock);
  return 0;
error_exit_ent:
  pthread_rwlock_unlock(&fs->lock);
  return -ENOENT;
error_exit_dir:
  pthread_rwlock_unlock(&fs->lock);
  return -ENOTDIR;
}

int fs_open(const char *path, struct fuse_file_info *file) {
  fs_t *fs = fuse_get_context()->private_data;
  pthread_rwlock_wrlock(&fs->lock);
  fs_node_t *node = find_node(fs, path, false);
  if (node == NULL)
    goto error_exit_ent;
  if (node->type != FS_NODE_FILE)
    goto error_exit_dir;
  if (node->read_only && (file->flags & O_ACCMODE) != O_RDONLY)
    goto error_exit_rofs;

  int check = call_read(fs, node);
  pthread_rwlock_unlock(&fs->lock);
  return check;
error_exit_ent:
  pthread_rwlock_unlock(&fs->lock);
  return -ENOENT;
error_exit_dir:
  pthread_rwlock_unlock(&fs->lock);
  return -EISDIR;
error_exit_rofs:
  pthread_rwlock_unlock(&fs->lock);
  return -EROFS;
}

int fs_read(const char *path, char *buf, size_t size, off_t offset,
            struct fuse_file_info *file) {
  (void)file;

  if (offset < 0)
    return -EINVAL;

  fs_t *fs = fuse_get_context()->private_data;
  pthread_rwlock_wrlock(&fs->lock);
  fs_node_t *node = find_node(fs, path, false);
  if (node == NULL)
    goto error_exit_ent;
  if (node->type != FS_NODE_FILE)
    goto error_exit_dir;

  int check = call_read(fs, node);
  if (check != 0) {
    pthread_rwlock_unlock(&fs->lock);
    return check;
  }

  if ((size_t)offset >= node->file.size) {
    pthread_rwlock_unlock(&fs->lock);
    return 0;
  }
  size_t max_value = node->file.size - (size_t)offset;
  if (size > max_value)
    size = max_value;
  memcpy(buf, node->file.content + offset, size);

  node->active_time = time(NULL);
  pthread_rwlock_unlock(&fs->lock);
  return (int)size;
error_exit_ent:
  pthread_rwlock_unlock(&fs->lock);
  return -ENOENT;
error_exit_dir:
  pthread_rwlock_unlock(&fs->lock);
  return -EISDIR;
}

int fs_write(const char *path, const char *buf, size_t size, off_t offset,
             struct fuse_file_info *file) {
  (void)file;

  if (offset < 0)
    return -EINVAL;

  fs_t *fs = fuse_get_context()->private_data;
  pthread_rwlock_wrlock(&fs->lock);
  fs_node_t *node = find_node(fs, path, false);
  if (node == NULL)
    goto error_exit_ent;
  if (node->type != FS_NODE_FILE)
    goto error_exit_dir;
  if (node->read_only)
    goto error_exit_rofs;
  if (size > SIZE_MAX - (size_t)offset)
    goto error_exit_fbig;

  size_t end = (size_t)offset + size;
  if (end > node->file.capacity) {
    size_t capacity = get_next_size(end);
    uint8_t *buffer = realloc(node->file.content, capacity);
    if (!buffer)
      goto error_exit_nomem;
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
  node->file.dirty = true;
  pthread_rwlock_unlock(&fs->lock);
  return (int)size;
error_exit_ent:
  pthread_rwlock_unlock(&fs->lock);
  return -ENOENT;
error_exit_dir:
  pthread_rwlock_unlock(&fs->lock);
  return -EISDIR;
error_exit_rofs:
  pthread_rwlock_unlock(&fs->lock);
  return -EROFS;
error_exit_fbig:
  pthread_rwlock_unlock(&fs->lock);
  return -EFBIG;
error_exit_nomem:
  pthread_rwlock_unlock(&fs->lock);
  return -ENOMEM;
}

int fs_truncate(const char *path, off_t new_size, struct fuse_file_info *file) {
  (void)file;

  if (new_size < 0)
    return -EINVAL;

  fs_t *fs = fuse_get_context()->private_data;
  pthread_rwlock_wrlock(&fs->lock);
  fs_node_t *node = find_node(fs, path, false);
  if (node == NULL)
    goto error_exit_ent;
  if (node->type != FS_NODE_FILE)
    goto error_exit_dir;
  if (node->read_only)
    goto error_exit_rofs;

  size_t size = (size_t)new_size;
  if (size == 0) {
    free(node->file.content);
    node->file.content = NULL;
    node->file.capacity = 0;
  } else {
    size_t capacity = get_next_size(size);
    if (capacity != node->file.capacity) {
      uint8_t *buffer = realloc(node->file.content, capacity);
      if (buffer == NULL)
        goto error_exit_nomem;
      node->file.content = buffer;
      node->file.capacity = capacity;
    }
    if (size > node->file.size)
      memset(node->file.content + node->file.size, 0, size - node->file.size);
  }
  node->file.size = size;

  time_t current = time(NULL);
  node->modify_time = current;
  node->change_time = current;
  node->file.dirty = true;

  pthread_rwlock_unlock(&fs->lock);
  return 0;
error_exit_ent:
  pthread_rwlock_unlock(&fs->lock);
  return -ENOENT;
error_exit_dir:
  pthread_rwlock_unlock(&fs->lock);
  return -EISDIR;
error_exit_rofs:
  pthread_rwlock_unlock(&fs->lock);
  return -EROFS;
error_exit_nomem:
  pthread_rwlock_unlock(&fs->lock);
  return -ENOMEM;
}

static int insert_by_path(const char *path, fs_node_type_t type, mode_t mode) {
  if (path == NULL || path[0] != '/')
    return -EINVAL;

  const char *last = strrchr(path, '/');
  const char *name = last + 1;
  if (name == NULL || !*name)
    return -EINVAL;

  fs_t *fs = fuse_get_context()->private_data;
  pthread_rwlock_wrlock(&fs->lock);

  const char *parent_path = "/";
  char *parent_buffer = NULL;
  if (last != path) {
    parent_buffer = strndup(path, (size_t)(last - path));
    if (parent_buffer == NULL) {
      pthread_rwlock_unlock(&fs->lock);
      return -ENOMEM;
    }
    parent_path = parent_buffer;
  }

  fs_node_t *parent = find_node(fs, parent_path, true);
  int end;
  if (parent == NULL)
    end = -ENOENT;
  else if (parent->type != FS_NODE_DIR)
    end = -ENOTDIR;
  else if (parent->read_only)
    end = -EROFS;
  else {
    end = fs_insert(fs->root, parent_path, name, type, mode & 0777);
    if (end == 0 && parent->callbacks != NULL &&
        parent->callbacks->on_create != NULL) {
      fs_node_t *child = parent->dir.children[parent->dir.count - 1];
      end = parent->callbacks->on_create(fs, parent, child);
      if (end != 0)
        fs_remove(child);
    }
  }

  free(parent_buffer);
  pthread_rwlock_unlock(&fs->lock);
  return end;
}

int fs_create(const char *path, mode_t mode, struct fuse_file_info *file) {
  (void)file;
  return insert_by_path(path, FS_NODE_FILE, mode);
}

int fs_mkdir(const char *path, mode_t mode) {
  return insert_by_path(path, FS_NODE_DIR, mode);
}

int fs_unlink(const char *path) {
  fs_t *fs = fuse_get_context()->private_data;
  pthread_rwlock_wrlock(&fs->lock);
  fs_node_t *node = find_node(fs, path, false);
  if (node == NULL)
    goto error_exit_ent;
  if (node->type != FS_NODE_FILE)
    goto error_exit_dir;
  if (node->read_only)
    goto error_exit_rofs;

  if (node->callbacks != NULL && node->callbacks->on_delete != NULL) {
    int check = node->callbacks->on_delete(fs, node);
    if (check != 0) {
      pthread_rwlock_unlock(&fs->lock);
      return check;
    }
  }

  int end = fs_remove(node);
  pthread_rwlock_unlock(&fs->lock);
  return end;
error_exit_ent:
  pthread_rwlock_unlock(&fs->lock);
  return -ENOENT;
error_exit_dir:
  pthread_rwlock_unlock(&fs->lock);
  return -EISDIR;
error_exit_rofs:
  pthread_rwlock_unlock(&fs->lock);
  return -EROFS;
}

int fs_rmdir(const char *path) {
  fs_t *fs = fuse_get_context()->private_data;
  pthread_rwlock_wrlock(&fs->lock);
  fs_node_t *node = find_node(fs, path, true);
  if (node == NULL)
    goto error_exit_ent;
  if (node->type != FS_NODE_DIR)
    goto error_exit_notdir;
  if (node->read_only)
    goto error_exit_rofs;
  if (node->dir.count > 0)
    goto error_exit_notempty;

  if (node->callbacks != NULL && node->callbacks->on_delete != NULL) {
    int check = node->callbacks->on_delete(fs, node);
    if (check != 0) {
      pthread_rwlock_unlock(&fs->lock);
      return check;
    }
  }

  int end = fs_remove(node);
  pthread_rwlock_unlock(&fs->lock);
  return end;
error_exit_ent:
  pthread_rwlock_unlock(&fs->lock);
  return -ENOENT;
error_exit_notdir:
  pthread_rwlock_unlock(&fs->lock);
  return -ENOTDIR;
error_exit_rofs:
  pthread_rwlock_unlock(&fs->lock);
  return -EROFS;
error_exit_notempty:
  pthread_rwlock_unlock(&fs->lock);
  return -ENOTEMPTY;
}

int fs_utimens(const char *path, const struct timespec time_data[2],
               struct fuse_file_info *file) {
  (void)file;

  fs_t *fs = fuse_get_context()->private_data;
  pthread_rwlock_wrlock(&fs->lock);
  fs_node_t *node = find_node(fs, path, false);
  if (node == NULL)
    goto error_exit_ent;

  time_t current = time(NULL);
  if (time_data == NULL) {
    node->active_time = current;
    node->modify_time = current;
  } else {
    if (time_data[0].tv_nsec == UTIME_NOW)
      node->active_time = current;
    else if (time_data[0].tv_nsec != UTIME_OMIT)
      node->active_time = time_data[0].tv_sec;

    if (time_data[1].tv_nsec == UTIME_NOW)
      node->modify_time = current;
    else if (time_data[1].tv_nsec != UTIME_OMIT)
      node->modify_time = time_data[1].tv_sec;
  }
  node->change_time = current;
  pthread_rwlock_unlock(&fs->lock);
  return 0;
error_exit_ent:
  pthread_rwlock_unlock(&fs->lock);
  return -ENOENT;
}

int fs_flush(const char *path, struct fuse_file_info *file) {
  (void)file;

  fs_t *fs = fuse_get_context()->private_data;
  pthread_rwlock_wrlock(&fs->lock);
  fs_node_t *node = find_node(fs, path, false);
  int check = 0;
  if (node != NULL && node->type == FS_NODE_FILE && node->file.dirty) {
    node->file.dirty = false;
    if (node->callbacks != NULL && node->callbacks->on_change != NULL)
      check = node->callbacks->on_change(fs, node);
  }
  pthread_rwlock_unlock(&fs->lock);
  return check;
}
