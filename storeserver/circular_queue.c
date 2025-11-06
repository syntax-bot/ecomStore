#include "circular_queue.h"
#include "variables.h"
#include <pthread.h>
#include <stdio.h>


static int COMMON_FD_POOL[FD_POOL_SIZE] = {0};
static int front = 0, end = 0;

static pthread_mutex_t mutex;
static pthread_cond_t not_empty; // Signal for workers
static pthread_cond_t not_full;  // Signal for producer (server)

// Initializes the mutex and condition variables

void queue_init(void)
{
    pthread_mutex_init(&mutex, NULL);
    pthread_cond_init(&not_empty, NULL);
    pthread_cond_init(&not_full, NULL);
}

void enqueue(int sockfd)
{
    pthread_mutex_lock(&mutex);

    int next = (end + 1) % FD_POOL_SIZE;

    while (next == front)
    {
        printf("Main thread: Queue is full. Waiting...\n");
        pthread_cond_wait(&not_full, &mutex);

        next = (end + 1) % FD_POOL_SIZE;
    }

    COMMON_FD_POOL[end] = sockfd;
    end = next;

    pthread_cond_signal(&not_empty);
    pthread_mutex_unlock(&mutex);
}

int dequeue(void)
{
    pthread_mutex_lock(&mutex);
    while (front == end)
    {
        pthread_cond_wait(&not_empty, &mutex);
    }

    int sockfd = COMMON_FD_POOL[front];
    front = (front + 1) % FD_POOL_SIZE;

    pthread_cond_signal(&not_full);
    pthread_mutex_unlock(&mutex);

    return sockfd;
}