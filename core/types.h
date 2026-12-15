#ifndef CORE_TYPES_H
#define CORE_TYPES_H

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
  fs_node_type_t type;
  mode_t mode;
  uint32_t flags;

  time_t active_time;
  time_t modify_time;
  time_t change_time;

  struct fs_node *parent;
  void *userdata;

  union {
    struct {
      size_t count;
      size_t capacity;
      struct fs_node **children;
    } dir;

    struct {
      uint8_t *content;
      size_t size;
      size_t capacity;
    } file;
  };
} fs_node_t;

#endif
