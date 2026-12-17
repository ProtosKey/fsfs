#include "fuse.h"
#include "logger.h"
#include "tree.h"

#include <pthread.h>
#include <string.h>

static const struct fuse_operations operations = {
    .getattr = fs_getattr,
    .readdir = fs_readdir,
    .open = fs_open,
    .read = fs_read,
    .write = fs_write,
    .truncate = fs_truncate,
    .create = fs_create,
    .mkdir = fs_mkdir,
    .unlink = fs_unlink,
    .rmdir = fs_rmdir,
    .utimens = fs_utimens,
    .release = fs_release,
};

int main(int argc, char *argv[]) {
  fs_node_t *root = fs_create_root();
  if (root == NULL) {
    log_error("Failed to create root node");
    return 1;
  }
  fs_t fs = {.root = root};
  pthread_rwlock_init(&fs.lock, NULL);
  int check = fuse_main(argc, argv, &operations, &fs);
  pthread_rwlock_destroy(&fs.lock);
  fs_free(root);
  return check;
}
