#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <threads.h>
#include <time.h>

#include "queue.c"

#define FAIL(...) do { \
    fprintf(stderr, "FAIL: "); \
    fprintf(stderr, __VA_ARGS__); \
    fputc('\n', stderr); \
    return 1; \
} while (0)

typedef struct {
    int id;
    void *result;
} fifo_thread_args_t;

typedef struct {
    atomic_int *seen;
} consumer_args_t;

static int stress_items[8000];

typedef struct {
    void **results;
    int item_count;
} repeated_waiter_args_t;

typedef struct {
    atomic_int *stop;
    atomic_int *failed;
    size_t max_visited;
} visited_monitor_args_t;

static int wait_for_waiter_count(size_t expected) {
    for (int attempt = 0; attempt < 5000; ++attempt) {
        size_t count = 0;
        mtx_lock(&queue->lock);
        for (waiter_t *waiter = queue->waiters_head;
             waiter != NULL; waiter = waiter->next)
            ++count;
        mtx_unlock(&queue->lock);

        if (count == expected)
            return 1;

        struct timespec pause = { .tv_sec = 0, .tv_nsec = 1000000L };
        thrd_sleep(&pause, NULL);
    }
    return 0;
}

static int fifo_dequeue_thread(void *arg) {
    fifo_thread_args_t *args = arg;
    args->result = dequeue();
    return 0;
}

static int basic_test(void) {
    initQueue();

    int a = 10;
    int b = 20;
    enqueue(&a);
    enqueue(&b);

    if (dequeue() != &a)
        FAIL("FIFO buffer test returned the wrong first item");
    if (visited() != 1)
        FAIL("visited() should be 1 after the first dequeue, got %zu", visited());
    if (dequeue() != &b)
        FAIL("FIFO buffer test returned the wrong second item");
    if (visited() != 2)
        FAIL("visited() should be 2 after two dequeues, got %zu", visited());

    destroyQueue();
    initQueue();
    if (visited() != 0)
        FAIL("visited() should reset after initQueue()");

    destroyQueue();
    puts("PASS: basic FIFO and init/destroy");
    return 0;
}

static int fifo_waiters_test(void) {
    enum { WAITER_COUNT = 4 };
    thrd_t threads[WAITER_COUNT];
    fifo_thread_args_t args[WAITER_COUNT];
    int items[WAITER_COUNT] = {101, 202, 303, 404};

    initQueue();

    for (int i = 0; i < WAITER_COUNT; ++i) {
        args[i].id = i;
        args[i].result = NULL;
        if (thrd_create(&threads[i], fifo_dequeue_thread, &args[i]) != thrd_success)
            FAIL("failed to create waiter thread %d", i);
        if (!wait_for_waiter_count((size_t)i + 1))
            FAIL("waiter %d did not block in dequeue", i);
    }

    for (int i = 0; i < WAITER_COUNT; ++i)
        enqueue(&items[i]);

    for (int i = 0; i < WAITER_COUNT; ++i) {
        thrd_join(threads[i], NULL);
        if (args[i].result != &items[i])
            FAIL("waiter %d received wrong item", i);
    }

    if (visited() != WAITER_COUNT)
        FAIL("FIFO waiters: visited() should be %d, got %zu",
             WAITER_COUNT, visited());

    destroyQueue();
    puts("PASS: sleeping dequeue threads receive items in FIFO order");
    return 0;
}

static int many_waiters_test(void) {
    enum { WAITER_COUNT = 64 };
    thrd_t threads[WAITER_COUNT];
    fifo_thread_args_t args[WAITER_COUNT];
    int items[WAITER_COUNT + 1];

    initQueue();

    for (int i = 0; i < WAITER_COUNT; ++i) {
        args[i].id = i;
        args[i].result = NULL;
        if (thrd_create(&threads[i], fifo_dequeue_thread, &args[i]) != thrd_success)
            FAIL("failed to create waiter thread %d", i);
        if (!wait_for_waiter_count((size_t)i + 1))
            FAIL("waiter %d did not block in dequeue", i);
    }

    for (int i = 0; i <= WAITER_COUNT; ++i)
        items[i] = i;
    for (int i = 0; i <= WAITER_COUNT; ++i)
        enqueue(&items[i]);

    for (int i = 0; i < WAITER_COUNT; ++i) {
        thrd_join(threads[i], NULL);
        if (args[i].result != &items[i])
            FAIL("waiter %d received an item out of FIFO order", i);
    }

    if (dequeue() != &items[WAITER_COUNT])
        FAIL("item after the last waiter was not buffered");
    if (visited() != WAITER_COUNT + 1)
        FAIL("many-waiter test has wrong visited() count: %zu", visited());

    destroyQueue();
    puts("PASS: 64 FIFO waiters and excess item buffering");
    return 0;
}

static int null_item_test(void) {
    thrd_t thread;
    fifo_thread_args_t args = { .id = 0, .result = (void *)1 };

    initQueue();
    enqueue(NULL);
    if (dequeue() != NULL)
        FAIL("NULL item was not returned from the buffered queue");

    if (thrd_create(&thread, fifo_dequeue_thread, &args) != thrd_success)
        FAIL("failed to create NULL-item waiter");
    if (!wait_for_waiter_count(1))
        FAIL("NULL-item waiter did not block");
    enqueue(NULL);
    thrd_join(thread, NULL);

    if (args.result != NULL)
        FAIL("NULL item was not returned to the waiting thread");
    if (visited() != 2)
        FAIL("NULL-item test has wrong visited() count: %zu", visited());

    destroyQueue();
    puts("PASS: NULL payload from queue and direct waiter handoff");
    return 0;
}

static int repeated_waiter_thread(void *arg) {
    repeated_waiter_args_t *args = arg;
    for (int i = 0; i < args->item_count; ++i)
        args->results[i] = dequeue();
    return 0;
}

static int repeated_handoff_test(void) {
    enum { ITEM_COUNT = 100 };
    thrd_t thread;
    int items[ITEM_COUNT];
    void *results[ITEM_COUNT];
    repeated_waiter_args_t args = {
        .results = results,
        .item_count = ITEM_COUNT
    };

    initQueue();
    for (int i = 0; i < ITEM_COUNT; ++i)
        items[i] = i;

    if (thrd_create(&thread, repeated_waiter_thread, &args) != thrd_success)
        FAIL("failed to create repeated waiter");

    for (int i = 0; i < ITEM_COUNT; ++i) {
        if (!wait_for_waiter_count(1))
            FAIL("waiter did not re-register before handoff %d", i);
        enqueue(&items[i]);
    }
    thrd_join(thread, NULL);

    for (int i = 0; i < ITEM_COUNT; ++i) {
        if (results[i] != &items[i])
            FAIL("repeated handoff %d returned the wrong item", i);
    }
    if (visited() != ITEM_COUNT)
        FAIL("repeated-handoff test has wrong visited() count: %zu", visited());

    destroyQueue();
    puts("PASS: 100 consecutive waiter handoffs");
    return 0;
}

static int reinitialization_test(void) {
    for (int cycle = 0; cycle < 200; ++cycle) {
        int item = cycle;
        initQueue();
        if (visited() != 0)
            FAIL("visited() did not reset in cycle %d", cycle);
        enqueue(&item);
        if (dequeue() != &item)
            FAIL("queue failed in init/destroy cycle %d", cycle);
        destroyQueue();
    }

    puts("PASS: 200 init/use/destroy cycles");
    return 0;
}

static int visited_monitor_thread(void *arg) {
    visited_monitor_args_t *args = arg;
    size_t previous = 0;

    while (!atomic_load(args->stop)) {
        size_t current = visited();
        if (current < previous || current > args->max_visited) {
            atomic_store(args->failed, 1);
            return 1;
        }
        previous = current;
        thrd_yield();
    }
    return 0;
}

static int producer_thread(void *arg) {
    intptr_t producer = (intptr_t)arg;
    for (int i = 0; i < 1000; ++i)
        enqueue(&stress_items[producer * 1000 + i]);
    return 0;
}

static int consumer_thread(void *arg) {
    consumer_args_t *consumer = arg;
    for (int i = 0; i < 1000; ++i) {
        void *value = dequeue();
        int index = -1;
        for (int item = 0; item < 8000; ++item) {
            if (value == &stress_items[item]) {
                index = item;
                break;
            }
        }
        if (index < 0)
            return 1;

        if (atomic_exchange(&consumer->seen[index], 1) != 0)
            return 2;
    }
    return 0;
}

static int concurrency_test(void) {
    enum { PRODUCER_COUNT = 8 };
    enum { CONSUMER_COUNT = 8 };
    enum { ITEMS_PER_PRODUCER = 1000 };
    enum { ITEM_COUNT = PRODUCER_COUNT * ITEMS_PER_PRODUCER };

    thrd_t producers[PRODUCER_COUNT];
    thrd_t consumers[CONSUMER_COUNT];
    thrd_t monitor;
    atomic_int seen[ITEM_COUNT];
    atomic_int monitor_stop;
    atomic_int monitor_failed;
    consumer_args_t consumers_args[CONSUMER_COUNT];
    visited_monitor_args_t monitor_args = {
        .stop = &monitor_stop,
        .failed = &monitor_failed,
        .max_visited = ITEM_COUNT
    };

    initQueue();

    atomic_init(&monitor_stop, 0);
    atomic_init(&monitor_failed, 0);
    for (int i = 0; i < ITEM_COUNT; ++i)
        atomic_init(&seen[i], 0);

    if (thrd_create(&monitor, visited_monitor_thread, &monitor_args) != thrd_success)
        FAIL("failed to create visited() monitor");

    for (int p = 0; p < PRODUCER_COUNT; ++p) {
        for (int i = 0; i < ITEMS_PER_PRODUCER; ++i)
            stress_items[p * ITEMS_PER_PRODUCER + i] =
                p * ITEMS_PER_PRODUCER + i;
        if (thrd_create(&producers[p], producer_thread,
                         (void *)(intptr_t)p) != thrd_success)
            FAIL("failed to create producer %d", p);
    }

    for (int c = 0; c < CONSUMER_COUNT; ++c) {
        consumers_args[c].seen = seen;
        if (thrd_create(&consumers[c], consumer_thread, &consumers_args[c]) != thrd_success)
            FAIL("failed to create consumer %d", c);
    }

    for (int p = 0; p < PRODUCER_COUNT; ++p)
        thrd_join(producers[p], NULL);

    int all_consumers_valid = 1;
    for (int c = 0; c < CONSUMER_COUNT; ++c) {
        int result;
        thrd_join(consumers[c], &result);
        if (result != 0)
            all_consumers_valid = 0;
    }

    atomic_store(&monitor_stop, 1);
    thrd_join(monitor, NULL);
    if (atomic_load(&monitor_failed))
        FAIL("visited() monitor observed a decreasing or out-of-range count");

    if (!all_consumers_valid)
        FAIL("concurrent dequeue returned invalid or duplicate items");

    for (int i = 0; i < ITEM_COUNT; ++i) {
        if (!atomic_load(&seen[i]))
            FAIL("concurrent dequeue did not receive item %d", i);
    }

    if (visited() != ITEM_COUNT)
        FAIL("concurrency test: visited() should be %d, got %zu",
             ITEM_COUNT, visited());

    destroyQueue();
    puts("PASS: concurrent producers and consumers");
    return 0;
}

int main(void) {
    if (basic_test() != 0)
        return 1;
    if (fifo_waiters_test() != 0)
        return 1;
    if (many_waiters_test() != 0)
        return 1;
    if (null_item_test() != 0)
        return 1;
    if (repeated_handoff_test() != 0)
        return 1;
    if (reinitialization_test() != 0)
        return 1;
    if (concurrency_test() != 0)
        return 1;

    puts("All queue tests passed");
    return 0;
}
