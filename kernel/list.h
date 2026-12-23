/* Circular doubly linked lists. Removing an entry needs no search. */
#ifndef LIST_H
#define LIST_H

#include "rtos.h"

static inline void list_init(rtos_node_t *head)
{
    head->prev = head->next = head;
    head->owner = NULL;
}

static inline void node_init(rtos_node_t *node, rtos_task_t *owner)
{
    node->prev = node->next = NULL;
    node->owner = owner;
}

static inline bool list_empty(const rtos_node_t *head)
{
    return head->next == head;
}

static inline bool node_linked(const rtos_node_t *node)
{
    return node->next != NULL;
}

static inline void list_insert_before(rtos_node_t *at, rtos_node_t *node)
{
    node->next = at;
    node->prev = at->prev;
    at->prev->next = node;
    at->prev = node;
}

static inline void list_push_back(rtos_node_t *head, rtos_node_t *node)
{
    list_insert_before(head, node);
}

static inline void list_push_front(rtos_node_t *head, rtos_node_t *node)
{
    list_insert_before(head->next, node);
}

static inline void list_remove(rtos_node_t *node)
{
    node->prev->next = node->next;
    node->next->prev = node->prev;
    node->prev = node->next = NULL;
}

#endif
