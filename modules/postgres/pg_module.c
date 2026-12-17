#include "fs_api.h"
#include "pg_client.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEFAULT_CONNINFO                                                       \
  "host=127.0.0.1 port=5432 dbname=fsfs user=fsfs password=fsfs"

typedef struct {
  char *table;
  char *pk_col;
  char *pk_val;
} pg_node_data_t;

static pg_node_data_t *make_data(const char *table, const char *pk_col,
                                 const char *pk_val) {
  pg_node_data_t *d = calloc(1, sizeof(pg_node_data_t));
  if (d == NULL)
    return NULL;
  d->table = table ? strdup(table) : NULL;
  d->pk_col = pk_col ? strdup(pk_col) : NULL;
  d->pk_val = pk_val ? strdup(pk_val) : NULL;
  return d;
}

static void free_data(pg_node_data_t *d) {
  if (d == NULL)
    return;
  free(d->table);
  free(d->pk_col);
  free(d->pk_val);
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

static int on_change_query(fs_t *fs, fs_node_t *node) {
  pg_client_t *client = fs->userdata;
  char *sql = malloc(node->file.size + 1);
  if (sql == NULL)
    return -ENOMEM;
  if (node->file.size > 0)
    memcpy(sql, node->file.content, node->file.size);
  sql[node->file.size] = '\0';

  char *result = NULL;
  int check = pg_exec_query(client, sql, &result);
  free(sql);
  if (check != 0)
    return check;

  check = fs_set_content(node, result, strlen(result));
  free(result);
  return check;
}

static const fs_callback_t query_callbacks = {
    .on_change = on_change_query,
};

static int on_read_schema(fs_t *fs, fs_node_t *node) {
  pg_client_t *client = fs->userdata;
  pg_node_data_t *d = node->userdata;
  char *text = NULL;
  int check = pg_table_schema(client, d->table, &text);
  if (check != 0)
    return check;
  check = fs_set_content(node, text, strlen(text));
  free(text);
  return check;
}

static const fs_callback_t schema_callbacks = {
    .on_read = on_read_schema,
};

static int on_read_row(fs_t *fs, fs_node_t *node) {
  pg_client_t *client = fs->userdata;
  pg_node_data_t *d = node->userdata;
  char *json = NULL;
  int check = pg_get_row(client, d->table, d->pk_col, d->pk_val, &json);
  if (check != 0)
    return check;
  check = fs_set_content(node, json, strlen(json));
  free(json);
  return check;
}

static int on_change_row(fs_t *fs, fs_node_t *node) {
  pg_client_t *client = fs->userdata;
  pg_node_data_t *d = node->userdata;
  char *json = malloc(node->file.size + 1);
  if (json == NULL)
    return -ENOMEM;
  if (node->file.size > 0)
    memcpy(json, node->file.content, node->file.size);
  json[node->file.size] = '\0';

  int check = pg_update_row(client, d->table, d->pk_col, d->pk_val, json);
  free(json);
  return check;
}

static int on_delete_row(fs_t *fs, fs_node_t *node) {
  pg_client_t *client = fs->userdata;
  pg_node_data_t *d = node->userdata;
  int check = pg_delete_row(client, d->table, d->pk_col, d->pk_val);
  if (check == 0) {
    free_data(d);
    node->userdata = NULL;
  }
  return check;
}

static const fs_callback_t row_callbacks = {
    .on_read = on_read_row,
    .on_change = on_change_row,
    .on_delete = on_delete_row,
};

static int on_populate_table(fs_t *fs, fs_node_t *dir) {
  pg_client_t *client = fs->userdata;
  pg_node_data_t *td = dir->userdata;

  char dir_path[256];
  snprintf(dir_path, sizeof(dir_path), "/%s", td->table);

  fs_node_t *sf = NULL;
  if (fs_insert(fs->root, dir_path, ".schema", FS_NODE_FILE, 0444, &sf) == 0) {
    sf->read_only = true;
    sf->callbacks = &schema_callbacks;
    sf->userdata = make_data(td->table, NULL, NULL);
  }

  char *pk_col = NULL;
  if (pg_table_pk(client, td->table, &pk_col) != 0)
    return 0;

  char **pks = NULL;
  size_t count = 0;
  if (pg_list_pks(client, td->table, pk_col, &pks, &count) == 0) {
    for (size_t i = 0; i < count; i++) {
      char fname[128];
      snprintf(fname, sizeof(fname), "%s.json", pks[i]);
      fs_node_t *f = NULL;
      if (fs_insert(fs->root, dir_path, fname, FS_NODE_FILE, 0644, &f) == 0) {
        f->callbacks = &row_callbacks;
        f->userdata = make_data(td->table, pk_col, pks[i]);
      }
    }
    pg_list_free(pks, count);
  }
  free(pk_col);
  return 0;
}

static int on_insert_row(fs_t *fs, fs_node_t *node) {
  pg_client_t *client = fs->userdata;
  pg_node_data_t *d = node->userdata;
  char *json = malloc(node->file.size + 1);
  if (json == NULL)
    return -ENOMEM;
  if (node->file.size > 0)
    memcpy(json, node->file.content, node->file.size);
  json[node->file.size] = '\0';

  int check = pg_insert_row(client, d->table, json);
  free(json);
  if (check != 0) {
    free_data(d);
    node->userdata = NULL;
    fs_remove(node);
  }
  return check;
}

static const fs_callback_t new_row_callbacks = {
    .on_change = on_insert_row,
};

static int on_create_row(fs_t *fs, fs_node_t *dir, fs_node_t *child) {
  (void)fs;
  if (child->type != FS_NODE_FILE)
    return -EROFS;
  pg_node_data_t *td = dir->userdata;
  child->callbacks = &new_row_callbacks;
  child->userdata = make_data(td->table, NULL, NULL);
  return 0;
}

static const fs_callback_t table_callbacks = {
    .on_populate = on_populate_table,
    .on_create = on_create_row,
};

static int pg_init(fs_t *fs, const fs_opt_t *opts, size_t count) {
  const char *conninfo = fs_opt_get(opts, count, "conninfo");
  if (conninfo == NULL)
    conninfo = getenv("PGCONNINFO");
  if (conninfo == NULL)
    conninfo = DEFAULT_CONNINFO;

  pg_client_t *client = pg_connect(conninfo);
  if (client == NULL)
    return -EIO;
  fs->userdata = client;
  fs->root->read_only = true;

  fs_node_t *qf = NULL;
  if (fs_insert(fs->root, "/", ".query", FS_NODE_FILE, 0644, &qf) == 0) {
    qf->callbacks = &query_callbacks;
    const char *hint = "-- Write SQL here and cat /.query\n";
    fs_set_content(qf, hint, strlen(hint));
  }

  char **tables = NULL;
  size_t n_tables = 0;
  if (pg_list_tables(client, &tables, &n_tables) == 0) {
    for (size_t i = 0; i < n_tables; i++) {
      fs_node_t *dir = NULL;
      if (fs_insert(fs->root, "/", tables[i], FS_NODE_DIR, 0755, &dir) == 0) {
        dir->dir.lazy = true;
        dir->callbacks = &table_callbacks;
        dir->userdata = make_data(tables[i], NULL, NULL);
      }
    }
    pg_list_free(tables, n_tables);
  }
  return 0;
}

static void pg_destroy(fs_t *fs) {
  free_tree_userdata(fs->root);
  pg_disconnect(fs->userdata);
  fs->userdata = NULL;
}

static const fs_module_t module = {
    .name = "postgres",
    .init = pg_init,
    .destroy = pg_destroy,
};

const fs_module_t *fs_module_get(void) { return &module; }
