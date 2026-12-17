#ifndef FS_API_H
#define FS_API_H

#include "tree.h" // IWYU pragma: keep
#include "types.h"
#include <string.h>

typedef struct {
  const char *key;
  const char *value;
} fs_opt_t;

static inline const char *fs_opt_get(const fs_opt_t *opts, size_t count,
                                     const char *key) {
  for (size_t i = 0; i < count; i++)
    if (strcmp(opts[i].key, key) == 0)
      return opts[i].value;
  return NULL;
}

typedef struct {
  const char *name;
  int (*init)(fs_t *fs, const fs_opt_t *opts, size_t count);
  void (*destroy)(fs_t *fs);
} fs_module_t;

typedef const fs_module_t *(*fs_module_get_fn)(void);
const fs_module_t *fs_module_get(void);

#endif
