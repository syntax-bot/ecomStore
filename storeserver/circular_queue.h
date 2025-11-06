#ifndef QUEUE_H
#define QUEUE_H

#include "variables.h"

void queue_init(void);

void enqueue(int sockfd);

int dequeue(void);

#endif