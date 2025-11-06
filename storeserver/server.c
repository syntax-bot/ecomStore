#include <stdio.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <json-c/json.h>
#include <pthread.h>
#include <sys/time.h> // For the timeout struct
#include <errno.h>    // For the error codes (EAGAIN, EWOULDBLOCK)

#include "db.h"
#include "cache.h"
#include "circular_queue.h"
#include "variables.h"


Cache *cache;

void error(char *msg)
{
    perror(msg);
    exit(1);
}

char *create_error_response(const char *message)
{
    // new json object then add custom feilds
    struct json_object *error_json = json_object_new_object();
    json_object_object_add(error_json, "status", json_object_new_string("error"));
    json_object_object_add(error_json, "message", json_object_new_string(message));

    // json object to string
    const char *temp_str = json_object_to_json_string(error_json);

    // Copy it to a new buffer (because json_object_put will free temp_str)
    char *response = strdup(temp_str);
    json_object_put(error_json);

    return response;
}

char *process_request(PGconn *db_conn, char *request_obj)
{
    char *response_str = NULL;
    struct json_object *parsed_json = json_tokener_parse(request_obj);

    if (parsed_json == NULL)
    {
        fprintf(stderr, "Error: Failed to parse JSON string: %s\n", request_obj);
        // We can just return this directly
        return create_error_response("Invalid JSON format");
    }

    struct json_object *type_obj;
    if (!json_object_object_get_ex(parsed_json, "type", &type_obj) || json_object_get_type(type_obj) != json_type_string)
    {
        fprintf(stderr, "Error: JSON missing 'type' field or it's not a string.\n");
        response_str = create_error_response("Missing or invalid 'type' field");
        goto cleanup; // Go to cleanup to free parsed_json
    }

    const char *type_str = json_object_get_string(type_obj);

    struct json_object *payload_obj;
    if (!json_object_object_get_ex(parsed_json, "payload", &payload_obj))
    {
        fprintf(stderr, "Error: JSON missing 'payload' object.\n");
        response_str = create_error_response("Missing 'payload' field");
        goto cleanup;
    }

    if (strcmp(type_str, "GET") == 0)
    {

        struct json_object *id_obj;
        if (!json_object_object_get_ex(payload_obj, "id", &id_obj) || json_object_get_type(id_obj) != json_type_string)
        {
            fprintf(stderr, "Error: JSON missing 'id' field or it's not a string.\n");
            response_str = create_error_response("Missing or invalid 'id' field");
            goto cleanup; // Go to cleanup to free parsed_json
        }
        const char *id_str = json_object_get_string(id_obj);

        // checking in cache
        response_str = cache_get(cache, id_str);
        if (response_str)
        {
            printf("Worker: Cache HIT for key: %s\n", id_str);
        }

        if (!response_str)
        {
            printf("Worker: Cache MISS for key: %s. Querying DB.\n", id_str);
            response_str = db_get_product(db_conn, payload_obj);

            // strstr check if response have a substring as error
            if (response_str && strstr(response_str, "\"status\":\"error\"") == NULL)
            {
                printf("Worker: Caching new item: %s\n", id_str);
                cache_put(cache, id_str, response_str);
            }
        }
    }
    else if (strcmp(type_str, "UPSERT") == 0)
    {
        response_str = db_upsert_product(db_conn, payload_obj);

        // If it was NOT an error, invalidate the cache.
        if (response_str && strstr(response_str, "\"status\":\"error\"") == NULL)
        {
            // We must extract the id_str *here* for invalidation.
            struct json_object *id_obj;
            if (json_object_object_get_ex(payload_obj, "id", &id_obj) && json_object_get_type(id_obj) == json_type_string)
            {
                const char *id_str = json_object_get_string(id_obj);
                printf("Worker: Deleting item from cache: %s\n", id_str);
                cache_delete(cache, id_str);
            }
        }
    }
    else if (strcmp(type_str, "DELETE") == 0)
    {
        response_str = db_delete_product(db_conn, payload_obj);

        // If it was NOT an error, invalidate the cache.
        if (response_str && strstr(response_str, "\"status\":\"error\"") == NULL)
        {
            struct json_object *id_obj;
            if (json_object_object_get_ex(payload_obj, "id", &id_obj) && json_object_get_type(id_obj) == json_type_string)
            {
                const char *id_str = json_object_get_string(id_obj);
                printf("Worker: Deleting item from cache: %s\n", id_str);
                cache_delete(cache, id_str);
            }
        }
    }
    else if (strcmp(type_str, "QUERY") == 0)
    {
        response_str = db_query_by_count(db_conn, payload_obj);
    }
    else
    {
        fprintf(stderr, "Error: Unknown request type: %s\n", type_str);
        response_str = create_error_response("Unknown request type");
    }

cleanup:
    json_object_put(parsed_json);
    return response_str;
}

void *res_func(void *arg)
{
    int worker_id = *(int *)arg;

    // each thread gets its own DB connection ---
    const char *db_url = getenv("STORESEVER_DB_URL");
    if (!db_url)
    {
        fprintf(stderr, "Worker %d: Error: DB_URL not set. Thread exiting.\n", worker_id);
        return NULL;
    }

    PGconn *db_conn = db_connect(db_url);
    if (!db_conn)
    {
        fprintf(stderr, "Worker %d: Failed to connect to database. Thread exiting.\n", worker_id);
        return NULL;
    }

    printf("Worker %d: Successfully connected to PostgreSQL.\n", worker_id);

    while (1)
    {
        int newsockfd = dequeue();
        printf("Worker %d: Handling client (fd-%d)\n", worker_id, newsockfd);

        // set timeout timer for socket
        struct timeval tv;
        tv.tv_sec = TIMEOUT_TIME; // From variables.h
        tv.tv_usec = 0;
        if (setsockopt(newsockfd, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv, sizeof tv) < 0)
        {
            perror("setsockopt failed");
            close(newsockfd);
            continue; // Get a new connection
        }

        while (1)
        {
            char *request_obj = NULL;
            char *response_obj = NULL;

            uint32_t net_request_len;
            int read_status = read(newsockfd, &net_request_len, sizeof(uint32_t));

            if (read_status <= 0)
            {
                if (read_status == 0)
                {
                    printf("Worker %d: Client (fd-%d) disconnected.\n", worker_id, newsockfd);
                }
                else if (errno == EAGAIN || errno == EWOULDBLOCK)
                {
                    printf("Worker %d: Client (fd-%d) timed out. Closing idle connection.\n", worker_id, newsockfd);
                }
                else
                {
                    perror("Worker read len error");
                }
                break;
            }

            uint32_t request_len = ntohl(net_request_len);

            // Add a basic sanity check for request length
            if (request_len == 0 || request_len > 10 * 1024 * 1024)
            { // e.g., 10MB limit
                fprintf(stderr, "Worker %d: Invalid request length: %u\n", worker_id, request_len);
                break; // Close connection
            }

            request_obj = malloc(request_len + 1);

            if (!request_obj)
            {
                perror("Failed to allocate memory for request buffer");
                break;
            }

            int total_bytes_read = 0;
            while (total_bytes_read < request_len)
            {
                int bytes_read = read(newsockfd, request_obj + total_bytes_read, request_len - total_bytes_read);
                if (bytes_read <= 0)
                {
                    perror("Failed to read JSON payload or client disconnected");
                    free(request_obj);
                    request_obj = NULL;
                    break;
                }
                total_bytes_read += bytes_read;
            }

            if (request_obj)
            {
                request_obj[request_len] = '\0';
                response_obj = process_request(db_conn, request_obj);

                if (response_obj)
                {
                    uint32_t response_len = strlen(response_obj);
                    uint32_t net_response_len = htonl(response_len);

                    int write_status = write(newsockfd, &net_response_len, sizeof(uint32_t));

                    if (write_status < 0)
                    {
                        perror("ERROR: Failed to write response length");
                    }
                    else
                    {
                        int total_bytes_write = 0;
                        while (total_bytes_write < response_len)
                        {
                            int bytes_write = write(newsockfd, response_obj + total_bytes_write, response_len - total_bytes_write);

                            if (bytes_write <= 0)
                            {
                                perror("ERROR: Failed to write JSON payload");
                                break;
                            }
                            total_bytes_write += bytes_write;
                        }
                        printf("Worker %d (fd-%d) Sent response: %s\n", worker_id, newsockfd, response_obj);
                    }

                    free(response_obj);
                }
                else
                {
                    fprintf(stderr, "Worker %d (fd-%d): process_request returned NULL\n", worker_id, newsockfd);
                }

                free(request_obj);
            }
        }
        printf("Worker %d: Closing connection for (fd-%d)\n", worker_id, newsockfd);
        close(newsockfd);
    }

    // Clean up the thread's connection ---
    PQfinish(db_conn);
    printf("Worker %d: Database connection closed. Thread exiting.\n", worker_id);
    return NULL;
}

int main(int argc, char *argv[])
{
    int sockfd, newsockfd, portno;
    struct sockaddr_in serv_addr, cli_addr;
    socklen_t clilen;

    // just checks for the variable ---
    const char *db_url = getenv("STORESEVER_DB_URL");
    if (!db_url)
        error("Warning: DB_URL not set.");

    // initializing in momory cache
    int cache_size = CACHE_SIZE;
    int cache_bukkets = CACHE_BUCKETS_NUM;

    cache = cache_init(cache_size, cache_bukkets);

    printf("In-memory cache initialized (size: %d, bukkets: %d).\n", cache_size, cache_bukkets);

    queue_init();

    printf("COMMON POOL for new connections initialized.\n");

    // creating workers threads
    int workers_number[WORKER_THREADS_NUM];
    pthread_t worker_id[WORKER_THREADS_NUM];

    for (int i = 0; i < WORKER_THREADS_NUM; i++)
    {
        workers_number[i] = i;
        int rc = pthread_create(&worker_id[i], NULL, res_func, &workers_number[i]);
        if (rc)
        {
            error("ERROR: return code from pthread_create()");
        }
        else
        {
            pthread_detach(worker_id[i]);
        }
    }

    printf("%d WORKER THREADS CREATED.\n", WORKER_THREADS_NUM);

    // creating socket
    sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0)
        error("ERROR opening socket");

    bzero((char *)&serv_addr, sizeof(serv_addr));

    const char *portno_str = getenv("STORESERVER_PORT");
    if (!portno_str)
        error("Warning: PORTNO. not set.");

    portno = atoi(portno_str);

    serv_addr.sin_family = AF_INET;
    serv_addr.sin_addr.s_addr = INADDR_ANY;
    serv_addr.sin_port = htons(portno);

    // Allow address reuse
    int opt = 1;
    if (setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0)
    {
        perror("setsockopt(SO_REUSEADDR) failed");
    }

    /* bind socket */
    if (bind(sockfd, (struct sockaddr *)&serv_addr,
             sizeof(serv_addr)) < 0)
        error("ERROR on binding");

    /* listen for incoming connection requests */
    listen(sockfd, 5);
    clilen = sizeof(cli_addr);

    printf("SERVER STARTED LISTENING ON 0.0.0.0:%d\n", portno);

    while (1)
    {
        newsockfd = accept(sockfd, (struct sockaddr *)&cli_addr, &clilen);
        if (newsockfd < 0)
        {
            perror("ERROR on accept");
            continue; // Don't crash the server, just log and continue
        }
        enqueue(newsockfd);
    }

    // Cleanup -we can use some signal
    printf("Shutting down server...\n");
    cache_destroy(cache);
    close(sockfd);
    return 0;
}