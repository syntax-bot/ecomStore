#ifndef VARIABLES_H
#define VARIABLES_H

// The number of worker threads to spawn in the pool
#define WORKER_THREADS_NUM 8

// Max pending connections in the queue
#define FD_POOL_SIZE 128

// The number of items to hold in the in-memory product cache
#define CACHE_SIZE 1000

//number of bukets in cache
#define CACHE_BUCKETS_NUM 997

//timeout for each client if its idle
#define TIMEOUT_TIME 60

#endif // VARIABLES_H