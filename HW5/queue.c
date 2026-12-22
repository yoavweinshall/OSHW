#include <stdatomic.h>
#include <stddef.h>
#include <stdlib.h>
#include <threads.h>

typedef struct node {
    void *data;
    struct node *next;
} node_t;

typedef struct waiter {
    cnd_t condition;
    void *data;
    int ready;
    struct waiter *next;
} waiter_t;

typedef struct queue {
    mtx_t lock;
    node_t *head;
    node_t *tail;
    waiter_t *waiters_head;
    waiter_t *waiters_tail;
    atomic_size_t visited_count;
} queue_t;

static queue_t *queue;

void initQueue(void) {
    queue = malloc(sizeof(*queue));
    mtx_init(&queue->lock, mtx_plain);
    queue->head = NULL;
    queue->tail = NULL;
    queue->waiters_head = NULL;
    queue->waiters_tail = NULL;
    atomic_init(&queue->visited_count, 0);
}

void destroyQueue(void) {
    mtx_destroy(&queue->lock);
    free(queue);
    queue = NULL;
}

void enqueue(void *element) {
    //allocate a new node for the element to be enqueued. 
    // We don't need to lock yet since we are just allocating memory.
    node_t *new_node = malloc(sizeof(*new_node));
    new_node->data = element;
    new_node->next = NULL;

    mtx_lock(&queue->lock);
    // critical section: check if there are any waiters waiting for an item. 
    //skip the queue and signal the waiter if there is one. 
    // Otherwise, add the new node to the end of the queue.
    if (queue->waiters_head != NULL) {
        
        waiter_t *waiter = queue->waiters_head;
        queue->waiters_head = waiter->next;
        if (queue->waiters_head == NULL) {
            queue->waiters_tail = NULL;
        }
        waiter->data = element;
        waiter->ready = 1;
        cnd_signal(&waiter->condition);
        mtx_unlock(&queue->lock);
        free(new_node);
    } else {
        // No waiters, add the new node to the end of the queue
        if (queue->tail == NULL) {
            queue->head = new_node;
        } else {
            queue->tail->next = new_node;
        }
        queue->tail = new_node;
        mtx_unlock(&queue->lock);
    }
}

void *dequeue(void) {
    void *element = NULL;
    mtx_lock(&queue->lock);
    if (queue->head != NULL) {
        node_t *node = queue->head;
        queue->head = node->next;
        if (queue->head == NULL) {
            queue->tail = NULL;
        }
        mtx_unlock(&queue->lock);
        element = node->data;
        free(node);
    } else {
    // queue is empty, wait for an item to be enqueued. 
    waiter_t waiter = { .data = NULL, .ready = 0, .next = NULL };
    cnd_init(&waiter.condition);
    if (queue->waiters_tail == NULL) {
        queue->waiters_head = &waiter;
    } else {
        queue->waiters_tail->next = &waiter;
    }
    queue->waiters_tail = &waiter;
    while (!waiter.ready) {
        cnd_wait(&waiter.condition, &queue->lock);
    }
    element = waiter.data;
    mtx_unlock(&queue->lock);
    cnd_destroy(&waiter.condition);
    }
    ++queue->visited_count;

    return element;
}

size_t visited(void) {
    return queue->visited_count;
}
