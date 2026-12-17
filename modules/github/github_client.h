#ifndef GITHUB_CLIENT_H
#define GITHUB_CLIENT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
  char *name;
  char *path;
  char *sha;
  char *download_url;
  bool is_dir;
} gh_entry_t;

int gh_list_dir(const char *repo, const char *token, const char *repo_path,
                gh_entry_t **out_entries, size_t *out_count);
void gh_entries_free(gh_entry_t *entries, size_t count);
int gh_download(const char *token, const char *url, uint8_t **out_data,
                size_t *out_len);
int gh_put_file(const char *repo, const char *token, const char *repo_path,
                const char *sha, const char *message, const uint8_t *data,
                size_t len, char **out_new_sha);

#endif
