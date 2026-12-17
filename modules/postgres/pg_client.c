#include "pg_client.h"

#include <cjson/cJSON.h>
#include <errno.h>
#include <libpq-fe.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct pg_client {
  PGconn *conn;
};

pg_client_t *pg_connect(const char *conninfo) {
  PGconn *conn = PQconnectdb(conninfo ? conninfo : "");
  if (PQstatus(conn) != CONNECTION_OK) {
    fprintf(stderr, "pg: %s", PQerrorMessage(conn));
    PQfinish(conn);
    return NULL;
  }
  pg_client_t *client = calloc(1, sizeof(pg_client_t));
  if (client == NULL) {
    PQfinish(conn);
    return NULL;
  }
  client->conn = conn;
  return client;
}

void pg_disconnect(pg_client_t *client) {
  if (client == NULL)
    return;
  PQfinish(client->conn);
  free(client);
}

void pg_list_free(char **list, size_t count) {
  for (size_t i = 0; i < count; i++)
    free(list[i]);
  free(list);
}

static int fetch_col0(PGresult *res, char ***out, size_t *count) {
  if (PQresultStatus(res) != PGRES_TUPLES_OK) {
    PQclear(res);
    return -EIO;
  }
  int n = PQntuples(res);
  char **list = calloc(n ? (size_t)n : 1, sizeof(char *));
  if (list == NULL) {
    PQclear(res);
    return -ENOMEM;
  }
  for (int i = 0; i < n; i++)
    list[i] = strdup(PQgetvalue(res, i, 0));
  PQclear(res);
  *out = list;
  *count = (size_t)n;
  return 0;
}

int pg_list_tables(pg_client_t *client, char ***out, size_t *count) {
  PGresult *res = PQexec(
      client->conn,
      "SELECT table_name FROM information_schema.tables "
      "WHERE table_schema='public' AND table_type='BASE TABLE' "
      "ORDER BY table_name");
  return fetch_col0(res, out, count);
}

int pg_table_schema(pg_client_t *client, const char *table, char **out_text) {
  const char *params[1] = {table};
  PGresult *res = PQexecParams(
      client->conn,
      "SELECT column_name, data_type, is_nullable "
      "FROM information_schema.columns "
      "WHERE table_schema='public' AND table_name=$1 "
      "ORDER BY ordinal_position",
      1, NULL, params, NULL, NULL, 0);
  if (PQresultStatus(res) != PGRES_TUPLES_OK) {
    PQclear(res);
    return -EIO;
  }

  int n = PQntuples(res);
  size_t cap = (size_t)n * 128 + 64;
  char *buf = malloc(cap);
  if (buf == NULL) {
    PQclear(res);
    return -ENOMEM;
  }

  size_t pos = 0;
  for (int i = 0; i < n; i++) {
    const char *col = PQgetvalue(res, i, 0);
    const char *dtype = PQgetvalue(res, i, 1);
    const char *nullable = PQgetvalue(res, i, 2);
    pos += (size_t)snprintf(buf + pos, cap - pos, "%s: %s%s\n", col, dtype,
                            strcmp(nullable, "NO") == 0 ? " (NOT NULL)" : "");
  }
  PQclear(res);
  *out_text = buf;
  return 0;
}

int pg_table_pk(pg_client_t *client, const char *table, char **out_pk) {
  const char *params[1] = {table};
  PGresult *res = PQexecParams(
      client->conn,
      "SELECT kcu.column_name FROM information_schema.table_constraints tc "
      "JOIN information_schema.key_column_usage kcu "
      "  USING (constraint_name, table_schema) "
      "WHERE tc.constraint_type='PRIMARY KEY' AND tc.table_schema='public' "
      "  AND tc.table_name=$1 LIMIT 1",
      1, NULL, params, NULL, NULL, 0);
  if (PQresultStatus(res) != PGRES_TUPLES_OK || PQntuples(res) == 0) {
    PQclear(res);
    return -ENOENT;
  }
  *out_pk = strdup(PQgetvalue(res, 0, 0));
  PQclear(res);
  return *out_pk ? 0 : -ENOMEM;
}

int pg_list_pks(pg_client_t *client, const char *table, const char *pk,
                char ***out, size_t *count) {
  char *et = PQescapeIdentifier(client->conn, table, strlen(table));
  char *ep = PQescapeIdentifier(client->conn, pk, strlen(pk));
  char sql[512];
  snprintf(sql, sizeof(sql),
           "SELECT %s::text FROM public.%s ORDER BY %s LIMIT 200", ep, et, ep);
  PQfreemem(et);
  PQfreemem(ep);
  return fetch_col0(PQexec(client->conn, sql), out, count);
}

int pg_get_row(pg_client_t *client, const char *table, const char *pk,
               const char *val, char **out_json) {
  char *et = PQescapeIdentifier(client->conn, table, strlen(table));
  char *ep = PQescapeIdentifier(client->conn, pk, strlen(pk));
  char sql[512];
  snprintf(sql, sizeof(sql),
           "SELECT row_to_json(t)::text FROM public.%s t "
           "WHERE %s::text=$1 LIMIT 1",
           et, ep);
  PQfreemem(et);
  PQfreemem(ep);

  const char *params[1] = {val};
  PGresult *res =
      PQexecParams(client->conn, sql, 1, NULL, params, NULL, NULL, 0);
  if (PQresultStatus(res) != PGRES_TUPLES_OK || PQntuples(res) == 0) {
    PQclear(res);
    return -ENOENT;
  }
  const char *raw = PQgetvalue(res, 0, 0);
  size_t len = strlen(raw);
  *out_json = malloc(len + 2);
  if (*out_json != NULL)
    snprintf(*out_json, len + 2, "%s\n", raw);
  PQclear(res);
  return *out_json ? 0 : -ENOMEM;
}

int pg_update_row(pg_client_t *client, const char *table, const char *pk,
                  const char *val, const char *json) {
  cJSON *obj = cJSON_Parse(json);
  if (obj == NULL || !cJSON_IsObject(obj)) {
    cJSON_Delete(obj);
    return -EINVAL;
  }

  char *et = PQescapeIdentifier(client->conn, table, strlen(table));
  char *ep = PQescapeIdentifier(client->conn, pk, strlen(pk));
  char sql[2048];
  size_t pos = (size_t)snprintf(sql, sizeof(sql), "UPDATE public.%s SET ", et);
  char *params[64];
  int idx = 0;

  cJSON *it = NULL;
  cJSON_ArrayForEach(it, obj) {
    if (it->string == NULL || strcmp(it->string, pk) == 0 || idx >= 62)
      continue;
    char *ec = PQescapeIdentifier(client->conn, it->string, strlen(it->string));
    pos += (size_t)snprintf(sql + pos, sizeof(sql) - pos, "%s%s=$%d",
                            idx ? ", " : "", ec, idx + 1);
    PQfreemem(ec);
    if (cJSON_IsNull(it))
      params[idx++] = NULL;
    else if (cJSON_IsString(it))
      params[idx++] = strdup(it->valuestring);
    else if (cJSON_IsBool(it))
      params[idx++] = strdup(cJSON_IsTrue(it) ? "true" : "false");
    else
      params[idx++] = cJSON_PrintUnformatted(it);
  }

  int ret = 0;
  if (idx > 0) {
    snprintf(sql + pos, sizeof(sql) - pos, " WHERE %s::text=$%d", ep, idx + 1);
    params[idx] = strdup(val);
    PGresult *res = PQexecParams(client->conn, sql, idx + 1, NULL,
                                 (const char *const *)params, NULL, NULL, 0);
    ret = (PQresultStatus(res) == PGRES_COMMAND_OK) ? 0 : -EIO;
    PQclear(res);
    for (int i = 0; i <= idx; i++)
      free(params[i]);
  }

  PQfreemem(et);
  PQfreemem(ep);
  cJSON_Delete(obj);
  return ret;
}

int pg_insert_row(pg_client_t *client, const char *table, const char *json) {
  cJSON *obj = cJSON_Parse(json);
  if (obj == NULL || !cJSON_IsObject(obj)) {
    cJSON_Delete(obj);
    return -EINVAL;
  }

  char *et = PQescapeIdentifier(client->conn, table, strlen(table));
  char cols[1024] = {0};
  char phs[512] = {0};
  char *params[64];
  size_t cpos = 0, ppos = 0;
  int idx = 0;

  cJSON *it = NULL;
  cJSON_ArrayForEach(it, obj) {
    if (it->string == NULL || idx >= 64)
      continue;
    char *ec = PQescapeIdentifier(client->conn, it->string, strlen(it->string));
    cpos += (size_t)snprintf(cols + cpos, sizeof(cols) - cpos, "%s%s",
                             idx ? ", " : "", ec);
    ppos += (size_t)snprintf(phs + ppos, sizeof(phs) - ppos, "%s$%d",
                             idx ? ", " : "", idx + 1);
    PQfreemem(ec);
    if (cJSON_IsNull(it))
      params[idx++] = NULL;
    else if (cJSON_IsString(it))
      params[idx++] = strdup(it->valuestring);
    else if (cJSON_IsBool(it))
      params[idx++] = strdup(cJSON_IsTrue(it) ? "true" : "false");
    else
      params[idx++] = cJSON_PrintUnformatted(it);
  }

  int ret = -EINVAL;
  if (idx > 0) {
    char sql[2048];
    snprintf(sql, sizeof(sql), "INSERT INTO public.%s (%s) VALUES (%s)", et,
             cols, phs);
    PGresult *res = PQexecParams(client->conn, sql, idx, NULL,
                                 (const char *const *)params, NULL, NULL, 0);
    ret = (PQresultStatus(res) == PGRES_COMMAND_OK) ? 0 : -EIO;
    PQclear(res);
  }

  for (int i = 0; i < idx; i++)
    free(params[i]);
  PQfreemem(et);
  cJSON_Delete(obj);
  return ret;
}

int pg_delete_row(pg_client_t *client, const char *table, const char *pk,
                  const char *val) {
  char *et = PQescapeIdentifier(client->conn, table, strlen(table));
  char *ep = PQescapeIdentifier(client->conn, pk, strlen(pk));
  char sql[512];
  snprintf(sql, sizeof(sql), "DELETE FROM public.%s WHERE %s::text=$1", et, ep);
  PQfreemem(et);
  PQfreemem(ep);

  const char *params[1] = {val};
  PGresult *res =
      PQexecParams(client->conn, sql, 1, NULL, params, NULL, NULL, 0);
  int ret = (PQresultStatus(res) == PGRES_COMMAND_OK) ? 0 : -EIO;
  PQclear(res);
  return ret;
}

int pg_exec_query(pg_client_t *client, const char *sql, char **out_result) {
  PGresult *res = PQexec(client->conn, sql);
  ExecStatusType st = PQresultStatus(res);

  if (st == PGRES_COMMAND_OK) {
    const char *cmd = PQcmdStatus(res);
    size_t len = strlen(cmd);
    *out_result = malloc(len + 2);
    if (*out_result != NULL)
      snprintf(*out_result, len + 2, "%s\n", cmd);
    PQclear(res);
    return *out_result ? 0 : -ENOMEM;
  }

  if (st != PGRES_TUPLES_OK) {
    const char *err = PQerrorMessage(client->conn);
    *out_result = strdup(err ? err : "Query error\n");
    PQclear(res);
    return *out_result ? 0 : -ENOMEM;
  }

  int ncols = PQnfields(res);
  int nrows = PQntuples(res);
  size_t cap = 4096;
  size_t pos = 0;
  char *buf = malloc(cap);
  if (buf == NULL) {
    PQclear(res);
    return -ENOMEM;
  }

  for (int r = -1; r < nrows; r++) {
    for (int c = 0; c < ncols; c++) {
      const char *val = (r < 0)
                            ? PQfname(res, c)
                            : (PQgetisnull(res, r, c) ? "NULL" : PQgetvalue(res, r, c));
      size_t need = strlen(val) + 4;
      if (pos + need > cap) {
        cap = (pos + need) * 2;
        char *nb = realloc(buf, cap);
        if (nb == NULL) {
          free(buf);
          PQclear(res);
          return -ENOMEM;
        }
        buf = nb;
      }
      pos += (size_t)snprintf(buf + pos, cap - pos, "%s%s", c ? "\t" : "", val);
    }
    buf[pos++] = '\n';
  }
  buf[pos] = '\0';
  PQclear(res);
  *out_result = buf;
  return 0;
}
