#ifndef FSFS_FUSE_OPS_H
#define FSFS_FUSE_OPS_H

#define FUSE_USE_VERSION 31
#include <fuse3/fuse.h>

int fs_getattr(const char *path, struct stat *stbuf,
               struct fuse_file_info *file);
int fs_readdir(const char *path, void *buf, fuse_fill_dir_t filler,
               off_t offset, struct fuse_file_info *fi,
               enum fuse_readdir_flags flags);
int fs_open(const char *path, struct fuse_file_info *fi);
int fs_read(const char *path, char *buf, size_t size, off_t offset,
            struct fuse_file_info *fi);
int fs_write(const char *path, const char *buf, size_t size, off_t offset,
             struct fuse_file_info *fi);
int fs_truncate(const char *path, off_t new_size, struct fuse_file_info *fi);
int fs_create(const char *path, mode_t mode, struct fuse_file_info *fi);
int fs_mkdir(const char *path, mode_t mode);
int fs_unlink(const char *path);
int fs_rmdir(const char *path);
int fs_utimens(const char *path, const struct timespec tv[2],
               struct fuse_file_info *file);
int fs_release(const char *path, struct fuse_file_info *file);

#endif
