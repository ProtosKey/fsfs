#ifndef FSFS_TYPES_H
#define FSFS_TYPES_H

#include <pthread.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <time.h>

typedef enum {
  FS_NODE_FILE = 1,
  FS_NODE_DIR = 2,
} fs_node_type_t;

typedef struct fs fs_t;
typedef struct fs_node fs_node_t;

typedef struct {
  int (*on_read)(fs_t *fs, fs_node_t *node);
  int (*on_change)(fs_t *fs, fs_node_t *node);
  int (*on_delete)(fs_t *fs, fs_node_t *node);
  int (*on_populate)(fs_t *fs, fs_node_t *dir);
  int (*on_create)(fs_t *fs, fs_node_t *dir, fs_node_t *child);
} fs_callback_t;

typedef struct fs_node {
  char *name;
  mode_t mode;
  bool read_only;
  fs_node_type_t type;

  time_t active_time;
  time_t modify_time;
  time_t change_time;

  struct fs_node *parent;
  const fs_callback_t *callbacks;
  void *userdata;

  union {
    struct {
      size_t count;
      size_t subdirs;
      size_t capacity;
      struct fs_node **children;
      bool lazy;
      bool populated;
    } dir;

    struct {
      size_t size;
      size_t capacity;
      uint8_t *content;
      bool loaded;
      bool dirty;
    } file;
  };
} fs_node_t;

struct fs {
  fs_node_t *root;
  pthread_rwlock_t lock;
  void *userdata;
};

#endif
