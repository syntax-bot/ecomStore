#include "db.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h> // For strdup
#include <json-c/json.h>

//new heap-allocated JSON string. The caller must free this.

static char *db_error(const char *message)
{
    struct json_object *error_json = json_object_new_object();
    json_object_object_add(error_json, "status", json_object_new_string("error"));
    json_object_object_add(error_json, "message", json_object_new_string(message));

    const char *temp_str = json_object_to_json_string(error_json);
    char *response = strdup(temp_str);
    json_object_put(error_json);
    return response;
}

PGconn *db_connect(const char *db_url)
{
    PGconn *conn = PQconnectdb(db_url);
    if (PQstatus(conn) != CONNECTION_OK)
    {
        fprintf(stderr, "DB connection failed: %s\n", PQerrorMessage(conn));
        PQfinish(conn);
        return NULL;
    }
    return conn;
}


char *db_upsert_product(PGconn *conn, struct json_object *payload_obj)
{
    //Extract & validate JSON fields
    struct json_object *id_obj, *price_obj, *count_obj, *desc_obj;

    if (!json_object_object_get_ex(payload_obj, "id", &id_obj) ||
        !json_object_object_get_ex(payload_obj, "price", &price_obj) ||
        !json_object_object_get_ex(payload_obj, "count", &count_obj) ||
        !json_object_object_get_ex(payload_obj, "description", &desc_obj))
    {
        return db_error("JSON missing one or more fields");
    }

    //Check for STRING type on all fields for consistency
    if (json_object_get_type(id_obj) != json_type_string ||
        json_object_get_type(price_obj) != json_type_string ||
        json_object_get_type(count_obj) != json_type_string ||
        json_object_get_type(desc_obj) != json_type_string)
    {
        return db_error("JSON invalid field types (all fields must be strings)");
    }

    // Get string values directly
    const char *id_str = json_object_get_string(id_obj);
    const char *price_str = json_object_get_string(price_obj);
    const char *count_str = json_object_get_string(count_obj);
    const char *desc_str = json_object_get_string(desc_obj);


    //Prepare the "Upsert" query
    const char *sql =
        "INSERT INTO products (id, price, count, description) "
        "VALUES ($1::INT, $2::DECIMAL, $3::INT, $4) "
        "ON CONFLICT (id) DO UPDATE SET "
        "  price = EXCLUDED.price, "
        "  count = EXCLUDED.count, "
        "  description = EXCLUDED.description;";

    const char *paramValues[4] = {id_str, price_str, count_str, desc_str};

    // Execute
    PGresult *res = PQexecParams(conn, sql, 4, NULL, paramValues, NULL, NULL, 0);

    char *response = NULL;
    if (PQresultStatus(res) != PGRES_COMMAND_OK)
    {
        fprintf(stderr, "DB upsert failed: %s\n", PQerrorMessage(conn));
        response = db_error(PQerrorMessage(conn));
    }
    else
    {
        // Success!
        struct json_object *resp_json = json_object_new_object();
        json_object_object_add(resp_json, "status", json_object_new_string("ok"));
        json_object_object_add(resp_json, "id_processed", json_object_new_string(id_str));
        
        const char *temp_str = json_object_to_json_string(resp_json);
        response = strdup(temp_str);
        json_object_put(resp_json);
    }

    PQclear(res);
    return response;
}

char *db_get_product(PGconn *conn, struct json_object *payload_obj)
{
    struct json_object *id_obj;
    if (!json_object_object_get_ex(payload_obj, "id", &id_obj) || json_object_get_type(id_obj) != json_type_string)
    {
        return db_error("Missing or invalid 'id' field (must be string)");
    }
    const char *id_str = json_object_get_string(id_obj);

    const char *sql = "SELECT id, price, count, description FROM products WHERE id = $1::INT";
    const char *paramValues[1] = {id_str};

    PGresult *res = PQexecParams(conn, sql, 1, NULL, paramValues, NULL, NULL, 0);

    if (PQresultStatus(res) != PGRES_TUPLES_OK)
    {
        PQclear(res);
        return db_error(PQerrorMessage(conn));
    }
    
    if (PQntuples(res) != 1)
    {
        PQclear(res);
        return db_error("Product not found");
    }

    // Build the JSON response from the single row
    struct json_object *resp_json = json_object_new_object();
    json_object_object_add(resp_json, "status", json_object_new_string("ok"));
    
    // Create a product object
    struct json_object *product_obj = json_object_new_object();
    json_object_object_add(product_obj, "id", json_object_new_int(atoi(PQgetvalue(res, 0, 0))));
    json_object_object_add(product_obj, "price", json_object_new_double(atof(PQgetvalue(res, 0, 1))));
    json_object_object_add(product_obj, "count", json_object_new_int(atoi(PQgetvalue(res, 0, 2))));
    json_object_object_add(product_obj, "description", json_object_new_string(PQgetvalue(res, 0, 3)));
    
    json_object_object_add(resp_json, "product", product_obj);

    const char *temp_str = json_object_to_json_string(resp_json);
    char *response = strdup(temp_str);
    json_object_put(resp_json);
    
    PQclear(res);
    return response;
}

char *db_delete_product(PGconn *conn, struct json_object *payload_obj)
{
    struct json_object *id_obj;
    if (!json_object_object_get_ex(payload_obj, "id", &id_obj) || json_object_get_type(id_obj) != json_type_string)
    {
        return db_error("Missing or invalid 'id' field (must be string)");
    }
    const char *id_str = json_object_get_string(id_obj);

    const char *sql = "DELETE FROM products WHERE id = $1::INT";
    const char *paramValues[1] = {id_str};

    PGresult *res = PQexecParams(conn, sql, 1, NULL, paramValues, NULL, NULL, 0);

    char *response = NULL;
    if (PQresultStatus(res) != PGRES_COMMAND_OK)
    {
        response = db_error(PQerrorMessage(conn));
    }
    else
    {
        int rows_affected = atoi(PQcmdTuples(res));
        if (rows_affected == 0)
        {
            response = db_error("Product not found, nothing deleted");
        }
        else
        {
            struct json_object *resp_json = json_object_new_object();
            json_object_object_add(resp_json, "status", json_object_new_string("ok"));
            json_object_object_add(resp_json, "deleted_id", json_object_new_string(id_str));
            
            const char *temp_str = json_object_to_json_string(resp_json);
            response = strdup(temp_str);
            json_object_put(resp_json);
        }
    }

    PQclear(res);
    return response;
}

char *db_query_by_count(PGconn *conn, struct json_object *payload_obj)
{
    struct json_object *count_obj;
    if (!json_object_object_get_ex(payload_obj, "count", &count_obj) || json_object_get_type(count_obj) != json_type_string)
    {
        return db_error("Missing or invalid 'count' field (must be string)");
    }
    const char *count_str = json_object_get_string(count_obj);
    
    const char *sql = "SELECT id, price, count, description FROM products WHERE count < $1::INT";
    const char *paramValues[1] = {count_str};

    PGresult *res = PQexecParams(conn, sql, 1, NULL, paramValues, NULL, NULL, 0);

    if (PQresultStatus(res) != PGRES_TUPLES_OK)
    {
        PQclear(res);
        return db_error(PQerrorMessage(conn));
    }

    int rows = PQntuples(res);

    // Use json-c to build the JSON array.
    struct json_object *resp_json = json_object_new_object();
    struct json_object *products_array = json_object_new_array();
    
    json_object_object_add(resp_json, "status", json_object_new_string("ok"));
    json_object_object_add(resp_json, "count", json_object_new_int(rows));
    json_object_object_add(resp_json, "products", products_array);


    for (int i = 0; i < rows; i++)
    {
        struct json_object *product_obj = json_object_new_object();

        json_object_object_add(product_obj, "id", json_object_new_int(atoi(PQgetvalue(res, i, 0))));
        json_object_object_add(product_obj, "price", json_object_new_double(atof(PQgetvalue(res, i, 1))));
        json_object_object_add(product_obj, "count", json_object_new_int(atoi(PQgetvalue(res, i, 2))));
        json_object_object_add(product_obj, "description", json_object_new_string(PQgetvalue(res, i, 3)));

        json_object_array_add(products_array, product_obj);
    }

    char *response = strdup(json_object_to_json_string(resp_json));

    json_object_put(resp_json);
    PQclear(res);

    return response;
}

