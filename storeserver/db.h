#ifndef DB_H
#define DB_H

#include <libpq-fe.h>
#include <json-c/json.h> // Use the same JSON library as the server

// Connect to the database
PGconn *db_connect(const char *db_url);

char *db_get_product(PGconn *conn, struct json_object *payload);

char *db_upsert_product(PGconn *conn, struct json_object *payload);

char *db_delete_product(PGconn *conn, struct json_object *payload);

char *db_query_by_count(PGconn *conn, struct json_object *payload);

#endif // DB_H
