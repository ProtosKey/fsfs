#include "fs_api.h"
#include "github_client.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  char *repo;
  char *token;
} gh_mod_t;

typedef struct {
  char *repo_path;
  char *sha;
  char *download_url;
  bool modified;
} gh_node_data_t;

static void free_data(gh_node_data_t *d) {
  if (d == NULL)
    return;
  free(d->repo_path);
  free(d->sha);
  free(d->download_url);
  free(d);
}

static void free_tree_userdata(fs_node_t *node) {
  if (node == NULL)
    return;
  if (node->type == FS_NODE_DIR) {
    for (size_t i = 0; i < node->dir.count; i++)
      free_tree_userdata(node->dir.children[i]);
  }
  free_data(node->userdata);
  node->userdata = NULL;
}

static int on_read_file(fs_t *fs, fs_node_t *node) {
  gh_mod_t *mod = fs->userdata;
  gh_node_data_t *d = node->userdata;
  uint8_t *data = NULL;
  size_t len = 0;
  int check = gh_download(mod->token, d->download_url, &data, &len);
  if (check != 0)
    return check;
  check = fs_set_content(node, data, len);
  free(data);
  return check;
}

static int on_change_file(fs_t *fs, fs_node_t *node) {
  (void)fs;
  gh_node_data_t *d = node->userdata;
  if (d != NULL)
    d->modified = true;
  return 0;
}

static int push_modified(gh_mod_t *mod, fs_node_t *node, const char *msg,
                         int *pushed) {
  if (node == NULL)
    return 0;
  if (node->type == FS_NODE_DIR) {
    for (size_t i = 0; i < node->dir.count; i++) {
      int check = push_modified(mod, node->dir.children[i], msg, pushed);
      if (check != 0)
        return check;
    }
    return 0;
  }

  gh_node_data_t *d = node->userdata;
  if (d == NULL || !d->modified)
    return 0;

  char *new_sha = NULL;
  int check = gh_put_file(mod->repo, mod->token, d->repo_path, d->sha, msg,
                          node->file.content, node->file.size, &new_sha);
  if (check != 0)
    return check;
  if (new_sha != NULL) {
    free(d->sha);
    d->sha = new_sha;
  }
  d->modified = false;
  (*pushed)++;
  return 0;
}

static int on_change_commit(fs_t *fs, fs_node_t *node) {
  gh_mod_t *mod = fs->userdata;
  char msg[256] = {0};
  size_t len = node->file.size < sizeof(msg) - 1 ? node->file.size
                                                 : sizeof(msg) - 1;
  if (len > 0)
    memcpy(msg, node->file.content, len);
  while (len > 0 && (msg[len - 1] == '\n' || msg[len - 1] == '\r'))
    msg[--len] = '\0';

  int pushed = 0;
  int check = push_modified(mod, fs->root, msg, &pushed);
  char status[128];
  if (check == 0)
    snprintf(status, sizeof(status), "Pushed %d file(s): %s\n", pushed, msg);
  else
    snprintf(status, sizeof(status), "Push failed (err=%d)\n", check);
  fs_set_content(node, status, strlen(status));
  return check;
}

static int on_populate_dir(fs_t *fs, fs_node_t *dir);

static const fs_callback_t file_callbacks = {
    .on_read = on_read_file,
    .on_change = on_change_file,
};

static const fs_callback_t commit_callbacks = {
    .on_change = on_change_commit,
};

static const fs_callback_t dir_callbacks = {
    .on_populate = on_populate_dir,
};

static int on_populate_dir(fs_t *fs, fs_node_t *dir) {
  gh_mod_t *mod = fs->userdata;
  gh_node_data_t *dd = dir->userdata;

  gh_entry_t *entries = NULL;
  size_t count = 0;
  int check = gh_list_dir(mod->repo, mod->token, dd->repo_path, &entries, &count);
  if (check != 0)
    return check;

  char dir_path[1024];
  if (dd->repo_path[0] == '\0')
    snprintf(dir_path, sizeof(dir_path), "/");
  else
    snprintf(dir_path, sizeof(dir_path), "/%s", dd->repo_path);

  bool writable = (mod->token != NULL && *mod->token != '\0');
  for (size_t i = 0; i < count; i++) {
    fs_node_type_t type = entries[i].is_dir ? FS_NODE_DIR : FS_NODE_FILE;
    mode_t mode = entries[i].is_dir ? 0555 : (writable ? 0644 : 0444);
    fs_node_t *child = NULL;
    if (fs_insert(fs->root, dir_path, entries[i].name, type, mode, &child) != 0)
      continue;

    gh_node_data_t *cd = calloc(1, sizeof(gh_node_data_t));
    if (cd != NULL) {
      cd->repo_path = strdup(entries[i].path);
      cd->sha = entries[i].sha ? strdup(entries[i].sha) : NULL;
      cd->download_url =
          entries[i].download_url ? strdup(entries[i].download_url) : NULL;
    }
    child->read_only = entries[i].is_dir || !writable;
    child->userdata = cd;
    if (entries[i].is_dir) {
      child->dir.lazy = true;
      child->callbacks = &dir_callbacks;
    } else {
      child->callbacks = &file_callbacks;
    }
  }

  gh_entries_free(entries, count);
  return 0;
}

static int gh_init(fs_t *fs, const fs_opt_t *opts, size_t count) {
  const char *repo = fs_opt_get(opts, count, "repo");
  if (repo == NULL || strchr(repo, '/') == NULL) {
    fprintf(stderr, "github: pass -O repo=owner/name\n");
    return -EINVAL;
  }
  const char *token = fs_opt_get(opts, count, "token");
  if (token == NULL)
    token = getenv("GITHUB_TOKEN");

  gh_mod_t *mod = calloc(1, sizeof(gh_mod_t));
  if (mod == NULL)
    return -ENOMEM;
  mod->repo = strdup(repo);
  mod->token = token ? strdup(token) : NULL;
  fs->userdata = mod;

  gh_node_data_t *root_data = calloc(1, sizeof(gh_node_data_t));
  root_data->repo_path = strdup("");
  fs->root->read_only = true;
  fs->root->dir.lazy = true;
  fs->root->callbacks = &dir_callbacks;
  fs->root->userdata = root_data;

  if (mod->token != NULL && *mod->token != '\0') {
    fs_node_t *cf = NULL;
    if (fs_insert(fs->root, "/", ".commit", FS_NODE_FILE, 0644, &cf) == 0) {
      cf->callbacks = &commit_callbacks;
      const char *hint = "-- Echo commit message here to push modified files\n";
      fs_set_content(cf, hint, strlen(hint));
    }
  }
  return 0;
}

static void gh_destroy(fs_t *fs) {
  free_tree_userdata(fs->root);
  gh_mod_t *mod = fs->userdata;
  if (mod != NULL) {
    free(mod->repo);
    free(mod->token);
    free(mod);
    fs->userdata = NULL;
  }
}

static const fs_module_t module = {
    .name = "github",
    .init = gh_init,
    .destroy = gh_destroy,
};

const fs_module_t *fs_module_get(void) { return &module; }
