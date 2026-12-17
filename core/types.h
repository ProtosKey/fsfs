#ifndef FSFS_TYPES_H
#define FSFS_TYPES_H

#include <pthread.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <time.h>

typedef enum {
  FS_NODE_FILE = 1,
  FS_NODE_DIR = 2,
} fs_node_type_t;

typedef struct fs_node {
  char *name;
  mode_t mode;
  uint32_t flags;
  fs_node_type_t type;

  time_t active_time;
  time_t modify_time;
  time_t change_time;

  struct fs_node *parent;
  void *userdata;

  union {
    struct {
      size_t count;
      size_t subdirs;
      size_t capacity;
      struct fs_node **children;
    } dir;

    struct {
      size_t size;
      size_t capacity;
      uint8_t *content;
    } file;
  };
} fs_node_t;

typedef struct {
  fs_node_t *root;
  pthread_rwlock_t lock;
} fs_t;

#endif
