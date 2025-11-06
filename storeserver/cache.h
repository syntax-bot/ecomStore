#ifndef CACHE_H
#define CACHE_H

#include <pthread.h>

typedef struct CacheEntry
{
    char *key;
    char *value;

    // chaining for collisions
    struct CacheEntry *next;

    // For the LRU d
    struct CacheEntry *lru_prev; // Points to the "fresher" item
    struct CacheEntry *lru_next; // Points to the "staler" item
} CacheEntry;


//The main cache structure.
typedef struct Cache
{
    int max_size; // Max number of items
    int current_size;
    int num_buckets; // Size of the hash table array

    CacheEntry **buckets; // The hash table (array of bucket lists)

    // Head and tail for the LRU list
    CacheEntry *lru_head; // Most Recently Used (MRU)
    CacheEntry *lru_tail; // Least Recently Used (LRU)

    // Mutex for thread safety
    pthread_mutex_t lock;
} Cache;


/* 
 @param max_size The maximum number of key-value pairs to store.
 @param num_buckets The number of buckets for the internal hash table (a prime number is good).
 @return A pointer to the new Cache, or NULL on failure.
*/
Cache *cache_init(int max_size, int num_buckets);

//Destroys and frees all memory associated with the cache.
void cache_destroy(Cache *cache);

/*
 @param cache The cache.
 @param key The null-terminated string key.
 @param value The null-terminated string value to store. (A copy is made).
 */
void cache_put(Cache *cache, const char *key, const char *value);


/*
@param cache The cache.
@param key The null-terminated string key to look for.
@return A **new heap-allocated string** containing the value,
or NULL if the key is not found. The caller **must free** this string.
*/
char *cache_get(Cache *cache, const char *key);


void cache_delete(Cache* cache, const char* key);

#endif // CACHE_H
