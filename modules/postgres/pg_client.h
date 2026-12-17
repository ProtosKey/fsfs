#ifndef PG_CLIENT_H
#define PG_CLIENT_H

#include <stddef.h>

typedef struct pg_client pg_client_t;

pg_client_t *pg_connect(const char *conninfo);
void pg_disconnect(pg_client_t *client);

int pg_list_tables(pg_client_t *client, char ***out, size_t *count);
int pg_table_schema(pg_client_t *client, const char *table, char **out_text);
int pg_table_pk(pg_client_t *client, const char *table, char **out_pk);
int pg_list_pks(pg_client_t *client, const char *table, const char *pk,
                char ***out, size_t *count);
int pg_get_row(pg_client_t *client, const char *table, const char *pk,
               const char *val, char **out_json);
int pg_update_row(pg_client_t *client, const char *table, const char *pk,
                  const char *val, const char *json);
int pg_insert_row(pg_client_t *client, const char *table, const char *json);
int pg_delete_row(pg_client_t *client, const char *table, const char *pk,
                  const char *val);
int pg_exec_query(pg_client_t *client, const char *sql, char **out_result);
void pg_list_free(char **list, size_t count);

#endif
