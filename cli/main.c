#include "fs_api.h"
#include "fuse.h"
#include "logger.h"
#include <dlfcn.h>
#include <pthread.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define MAX_OPTS 32

typedef struct {
  char *module_path;
  fs_opt_t opts[MAX_OPTS];
  char *opt_buffers[MAX_OPTS];
  size_t opts_count;
} cli_config_t;

enum { KEY_OPT = 1 };

static const struct fuse_opt cli_opt_spec[] = {
    {"-m %s", offsetof(cli_config_t, module_path), 0},
    {"--module=%s", offsetof(cli_config_t, module_path), 0},
    FUSE_OPT_KEY("-O ", KEY_OPT),
    FUSE_OPT_END,
};

static int cli_opt_proc(void *data, const char *arg, int key,
                        struct fuse_args *outargs) {
  (void)outargs;

  cli_config_t *config = data;
  if (key != KEY_OPT)
    return 1;

  const char *pair_value = arg + 2;
  while (*pair_value == ' ')
    pair_value++;

  if (config->opts_count >= MAX_OPTS)
    return 0;
  char *copy = strdup(pair_value);
  if (copy == NULL)
    return -1;
  char *param = strchr(copy, '=');
  if (param == NULL) {
    free(copy);
    return 0;
  }

  *param = '\0'; // slop, but I like it
  config->opts[config->opts_count].key = copy;
  config->opts[config->opts_count++].value = param + 1;
  config->opt_buffers[config->opts_count] = copy;
  return 0;
}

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
    .flush = fs_flush,
};

int main(int argc, char *argv[]) {
  struct fuse_args args = FUSE_ARGS_INIT(argc, argv);
  cli_config_t config = {0};

  if (fuse_opt_parse(&args, &config, cli_opt_spec, cli_opt_proc) != 0) {
    log_error("Failed to parse arguments");
    fuse_opt_free_args(&args);
    return 1;
  }

  fs_node_t *root = fs_create_root();
  if (root == NULL) {
    log_error("Failed to create root node");
    fuse_opt_free_args(&args);
    return 1;
  }

  fs_t fs = {.root = root};
  pthread_rwlock_init(&fs.lock, NULL);

  void *dl = NULL;
  const fs_module_t *fs_module = NULL;
  if (config.module_path != NULL) {
    dl = dlopen(config.module_path, RTLD_NOW);
    if (dl == NULL) {
      log_error("dlopen(%s): %s", config.module_path, dlerror());
      goto error_exit;
    }

    fs_module_get_fn get_fn = NULL;
    *(void **)(&get_fn) = dlsym(dl, "fs_module_get");
    fs_module = get_fn ? get_fn() : NULL;
    if (fs_module == NULL) {
      log_error("Invalid module: %s", config.module_path);
      goto error_exit;
    }

    if (fs_module->init != NULL &&
        fs_module->init(&fs, config.opts, config.opts_count) != 0) {
      log_error("Module '%s' init failed", fs_module->name);
      goto error_exit;
    }
  }

  int check = fuse_main(args.argc, args.argv, &operations, &fs);

  if (fs_module != NULL && fs_module->destroy != NULL)
    fs_module->destroy(&fs);
  goto cleanup;

error_exit:
  check = 1;
cleanup:
  pthread_rwlock_destroy(&fs.lock);
  fs_free(root);
  if (dl != NULL)
    dlclose(dl);
  for (size_t i = 0; i < config.opts_count; i++)
    free(config.opt_buffers[i]);
  free(config.module_path);
  fuse_opt_free_args(&args);
  return check;
}
