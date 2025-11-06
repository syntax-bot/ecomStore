#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cache.h"


 //Simple DJB2 hash function.
 //Converts a string key into a bucket index.
 //Internal function: assumes lock is already hel
static unsigned long hash_string(const char *str, int num_buckets) {
    unsigned long hash = 5381;
    int c;
    while ((c = *str++))
        hash = ((hash << 5) + hash) + c; // hash * 33 + c
    return hash % num_buckets;
}


static void lru_list_remove(Cache *cache, CacheEntry *entry) {
    if (entry->lru_next) {
        entry->lru_next->lru_prev = entry->lru_prev;
    } else {
        // This was the head (MRU)
        cache->lru_head = entry->lru_prev;
    }
    
    if (entry->lru_prev) {
        entry->lru_prev->lru_next = entry->lru_next;
    } else {
        // This was the tail (LRU)
        cache->lru_tail = entry->lru_next;
    }
}


static void lru_list_add(Cache *cache, CacheEntry *entry) {
    entry->lru_prev = cache->lru_head;
    entry->lru_next = NULL;
    
    //if not empty then add old heads next to this 
    if (cache->lru_head) {
        cache->lru_head->lru_next = entry;
    }
    //setting head
    cache->lru_head = entry;
    
    if (cache->lru_tail == NULL) {
        // This is the first item in the list
        cache->lru_tail = entry;
    }
}

static void cache_entry_destroy(CacheEntry *entry) {
    if (!entry) return;
    free(entry->key);
    free(entry->value);
    free(entry);
}

static void hash_table_remove(Cache *cache, CacheEntry *entry) {
    unsigned long index = hash_string(entry->key, cache->num_buckets);
    CacheEntry *current = cache->buckets[index];

    if (current == entry) {
        // It's the first item in the bucket
        cache->buckets[index] = entry->next;
        return;
    }
    
    // Find the item in the bucket's chain
    while (current) {
        if (current->next == entry) {
            current->next = entry->next;
            return;
        }
        current = current->next;
    }
}



// --- Public API Functions ---

Cache* cache_init(int max_size, int num_buckets) {
    if (max_size <= 0 || num_buckets <= 0) {
        return NULL;
    }
    
    Cache *cache = (Cache*) malloc(sizeof(Cache));
    if (!cache) {
        return NULL;
    }
    
    // calloc initializes memory to zero (NULL pointers)
    cache->buckets = (CacheEntry**) calloc(num_buckets, sizeof(CacheEntry*));
    if (!cache->buckets) {
        free(cache);
        return NULL;
    }
    
    cache->max_size = max_size;
    cache->current_size = 0;
    cache->num_buckets = num_buckets;
    cache->lru_head = NULL;
    cache->lru_tail = NULL;
    
    // Initialize the mutex
    if (pthread_mutex_init(&cache->lock, NULL) != 0) {
        free(cache->buckets);
        free(cache);
        return NULL;
    }
    
    return cache;
}

void cache_destroy(Cache* cache) {
    if (!cache) return;
    
    pthread_mutex_lock(&cache->lock);
    
    // Free all entries (by walking the LRU list, which is simpler)
    CacheEntry *entry = cache->lru_head;
    while(entry) {
        CacheEntry *next = entry->lru_prev;
        cache_entry_destroy(entry);
        entry = next;
    }
    
    pthread_mutex_unlock(&cache->lock);
    
    // Destroy the mutex and free remaining structures
    pthread_mutex_destroy(&cache->lock);
    free(cache->buckets);
    free(cache);
}

void cache_put(Cache* cache, const char* key, const char* value) {
    if (!cache || !key || !value) return;
    
    pthread_mutex_lock(&cache->lock);
    
    unsigned long index = hash_string(key, cache->num_buckets);
    
    //Check if key already exists
    CacheEntry *entry = cache->buckets[index];
    while (entry) {
        if (strcmp(entry->key, key) == 0) {
            // --- Key found (Update) ---
            free(entry->value); // Free old value
            entry->value = strdup(value); // Set new value
            
            // Move to head of LRU list (mark as MRU)
            lru_list_remove(cache, entry);
            lru_list_add(cache, entry);
            
            pthread_mutex_unlock(&cache->lock);
            return;
        }
        entry = entry->next;
    }
    
    //not found
    
    //Check if cache is full
    if (cache->current_size >= cache->max_size) {
        // Evict the LRU item (tail of the list)
        CacheEntry *victim = cache->lru_tail;
        if (victim) {
            hash_table_remove(cache, victim);
            lru_list_remove(cache, victim);
            cache_entry_destroy(victim);
            cache->current_size--;
        }
    }
    
    //Create and add new entry
    entry = (CacheEntry*) malloc(sizeof(CacheEntry));
    entry->key = strdup(key);
    entry->value = strdup(value);
    
    // Add to hash table (at the head of the bucket's list)
    entry->next = cache->buckets[index];
    cache->buckets[index] = entry;
    
    // Add to head of LRU list (mark as MRU)
    lru_list_add(cache, entry);
    
    cache->current_size++;
    
    pthread_mutex_unlock(&cache->lock);
}

char* cache_get(Cache* cache, const char* key) {
    if (!cache || !key) return NULL;
    
    pthread_mutex_lock(&cache->lock);
    
    unsigned long index = hash_string(key, cache->num_buckets);
    CacheEntry *entry = cache->buckets[index];
    
    while (entry) {
        if (strcmp(entry->key, key) == 0) {
            // Key found
            lru_list_remove(cache, entry);
            lru_list_add(cache, entry);
            
            //return a copy 
            char *value_copy = strdup(entry->value);
            
            pthread_mutex_unlock(&cache->lock);
            return value_copy;
        }
        entry = entry->next;
    }
    
    //not found
    pthread_mutex_unlock(&cache->lock);
    return NULL;
}

void cache_delete(Cache* cache, const char* key) {
    if (!cache || !key) return;
    pthread_mutex_lock(&cache->lock);

    unsigned long index = hash_string(key, cache->num_buckets);
    CacheEntry *entry = cache->buckets[index];
    
    // Search the bucket's chain for the key
    while (entry) {
        if (strcmp(entry->key, key) == 0) {
            //found
            hash_table_remove(cache, entry);
            lru_list_remove(cache, entry);
            cache_entry_destroy(entry);
            cache->current_size--;
            break;
        }
        entry = entry->next;
    }
    // Key not found
    // Unlock the cache
    pthread_mutex_unlock(&cache->lock);
}