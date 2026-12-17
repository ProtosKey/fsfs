#include "github_client.h"

#include <cjson/cJSON.h>
#include <curl/curl.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  uint8_t *data;
  size_t len;
} gh_buf_t;

static size_t write_cb(void *ptr, size_t size, size_t nmemb, void *ud) {
  size_t n = size * nmemb;
  gh_buf_t *b = ud;
  uint8_t *nb = realloc(b->data, b->len + n + 1);
  if (nb == NULL)
    return 0;
  b->data = nb;
  memcpy(b->data + b->len, ptr, n);
  b->len += n;
  b->data[b->len] = '\0';
  return n;
}

int gh_download(const char *token, const char *url, uint8_t **out_data,
                size_t *out_len) {
  if (url == NULL || *url == '\0')
    return -ENOENT;

  CURL *curl = curl_easy_init();
  if (curl == NULL)
    return -ENOMEM;

  gh_buf_t buf = {0};
  struct curl_slist *hdrs = curl_slist_append(NULL, "User-Agent: fsfs/1.0");
  if (token != NULL && *token != '\0') {
    char auth[256];
    snprintf(auth, sizeof(auth), "Authorization: Bearer %s", token);
    hdrs = curl_slist_append(hdrs, auth);
  }

  curl_easy_setopt(curl, CURLOPT_URL, url);
  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, hdrs);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &buf);
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);

  CURLcode res = curl_easy_perform(curl);
  long code = 0;
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
  curl_slist_free_all(hdrs);
  curl_easy_cleanup(curl);

  if (res != CURLE_OK || code < 200 || code >= 300) {
    free(buf.data);
    return (code == 404) ? -ENOENT : -EIO;
  }

  *out_data = buf.data ? buf.data : (uint8_t *)strdup("");
  *out_len = buf.len;
  return 0;
}

int gh_list_dir(const char *repo, const char *token, const char *repo_path,
                gh_entry_t **out_entries, size_t *out_count) {
  char url[1024];
  if (repo_path != NULL && *repo_path != '\0')
    snprintf(url, sizeof(url), "https://api.github.com/repos/%s/contents/%s",
             repo, repo_path);
  else
    snprintf(url, sizeof(url), "https://api.github.com/repos/%s/contents", repo);

  uint8_t *raw = NULL;
  size_t raw_len = 0;
  int check = gh_download(token, url, &raw, &raw_len);
  if (check != 0)
    return check;

  cJSON *arr = cJSON_Parse((const char *)raw);
  free(raw);
  if (arr == NULL || !cJSON_IsArray(arr)) {
    cJSON_Delete(arr);
    return -EIO;
  }

  size_t n = (size_t)cJSON_GetArraySize(arr);
  gh_entry_t *entries = calloc(n ? n : 1, sizeof(gh_entry_t));
  if (entries == NULL) {
    cJSON_Delete(arr);
    return -ENOMEM;
  }

  size_t count = 0;
  cJSON *it = NULL;
  cJSON_ArrayForEach(it, arr) {
    cJSON *jn = cJSON_GetObjectItemCaseSensitive(it, "name");
    cJSON *jp = cJSON_GetObjectItemCaseSensitive(it, "path");
    cJSON *js = cJSON_GetObjectItemCaseSensitive(it, "sha");
    cJSON *jt = cJSON_GetObjectItemCaseSensitive(it, "type");
    cJSON *jd = cJSON_GetObjectItemCaseSensitive(it, "download_url");
    if (!cJSON_IsString(jn) || !cJSON_IsString(jt))
      continue;
    entries[count].name = strdup(jn->valuestring);
    entries[count].path =
        strdup(cJSON_IsString(jp) ? jp->valuestring : jn->valuestring);
    entries[count].sha = cJSON_IsString(js) ? strdup(js->valuestring) : NULL;
    entries[count].download_url =
        cJSON_IsString(jd) ? strdup(jd->valuestring) : NULL;
    entries[count].is_dir = (strcmp(jt->valuestring, "dir") == 0);
    count++;
  }

  cJSON_Delete(arr);
  *out_entries = entries;
  *out_count = count;
  return 0;
}

void gh_entries_free(gh_entry_t *entries, size_t count) {
  if (entries == NULL)
    return;
  for (size_t i = 0; i < count; i++) {
    free(entries[i].name);
    free(entries[i].path);
    free(entries[i].sha);
    free(entries[i].download_url);
  }
  free(entries);
}

static char *base64_encode(const uint8_t *in, size_t len) {
  static const char tbl[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  char *out = malloc(((len + 2) / 3) * 4 + 1);
  if (out == NULL)
    return NULL;
  size_t j = 0;
  for (size_t i = 0; i < len; i += 3) {
    uint32_t v = (uint32_t)in[i] << 16;
    if (i + 1 < len)
      v |= (uint32_t)in[i + 1] << 8;
    if (i + 2 < len)
      v |= in[i + 2];
    out[j++] = tbl[(v >> 18) & 63];
    out[j++] = tbl[(v >> 12) & 63];
    out[j++] = (i + 1 < len) ? tbl[(v >> 6) & 63] : '=';
    out[j++] = (i + 2 < len) ? tbl[v & 63] : '=';
  }
  out[j] = '\0';
  return out;
}

int gh_put_file(const char *repo, const char *token, const char *repo_path,
                const char *sha, const char *message, const uint8_t *data,
                size_t len, char **out_new_sha) {
  if (token == NULL || *token == '\0')
    return -EROFS;

  char *b64 = base64_encode(data ? data : (const uint8_t *)"", len);
  if (b64 == NULL)
    return -ENOMEM;

  cJSON *body = cJSON_CreateObject();
  cJSON_AddStringToObject(body, "message",
                          (message && *message) ? message : "Update via fsfs");
  cJSON_AddStringToObject(body, "content", b64);
  if (sha != NULL && *sha != '\0')
    cJSON_AddStringToObject(body, "sha", sha);
  char *payload = cJSON_PrintUnformatted(body);
  cJSON_Delete(body);
  free(b64);
  if (payload == NULL)
    return -ENOMEM;

  CURL *curl = curl_easy_init();
  if (curl == NULL) {
    free(payload);
    return -ENOMEM;
  }

  char url[1024], auth[256];
  snprintf(url, sizeof(url), "https://api.github.com/repos/%s/contents/%s",
           repo, repo_path);
  snprintf(auth, sizeof(auth), "Authorization: Bearer %s", token);

  gh_buf_t resp = {0};
  struct curl_slist *hdrs = curl_slist_append(NULL, "User-Agent: fsfs/1.0");
  hdrs = curl_slist_append(hdrs, "Content-Type: application/json");
  hdrs = curl_slist_append(hdrs, auth);

  curl_easy_setopt(curl, CURLOPT_URL, url);
  curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "PUT");
  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, hdrs);
  curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &resp);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);

  CURLcode res = curl_easy_perform(curl);
  long code = 0;
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
  curl_slist_free_all(hdrs);
  curl_easy_cleanup(curl);
  free(payload);

  if (res != CURLE_OK || code < 200 || code >= 300) {
    free(resp.data);
    return (code == 401 || code == 403) ? -EACCES : -EIO;
  }

  if (out_new_sha != NULL && resp.data != NULL) {
    cJSON *root = cJSON_Parse((const char *)resp.data);
    cJSON *content =
        root ? cJSON_GetObjectItemCaseSensitive(root, "content") : NULL;
    cJSON *new_sha =
        content ? cJSON_GetObjectItemCaseSensitive(content, "sha") : NULL;
    if (cJSON_IsString(new_sha))
      *out_new_sha = strdup(new_sha->valuestring);
    cJSON_Delete(root);
  }
  free(resp.data);
  return 0;
}
