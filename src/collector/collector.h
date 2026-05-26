#ifndef __ARENA_COLLECTOR_H_
#define __ARENA_COLLECTOR_H_

#include <stdlib.h> /* size_t, malloc, calloc, realloc, free, NULL */

/**
 * @brief Hash a pointer for open-addressing table slots (width matches void *)
 * @param ptr -> The pointer to hash
 * @return The hashed value
 **/
size_t collector_hash(void *ptr);

/**
 * @brief The definition of the garbage collector element to insert
 * @param ptr -> The void pointer that is saved
 * @param marked -> A flag signaling if the element is reachable or not
 * @param root -> A flag signaling if the element is a root pointer
 * @param id -> A unique hash value that works as an item id
 * @param size -> The size of the element stored as garbage
 **/
struct ArenaCollectorGarbage {
  void *ptr;
  bool marked;
  bool root;
  size_t id;
  size_t size;
};

/**
 * @brief The object defining the garbage collector
 * @param garbage -> A list of garbage* elements to store
 * @param list_of_unreachable_elements -> The list of garbage* to free
 * @param gc_size -> The size of the gc
 * @param number_of_garbage -> The number of saved elements
 * @param available_memory_slots -> The number of available spots
 *                                  for garbage before resizing
 * @param high_memory_bound -> A very high number
 * @param low_memory_bound -> A very low (positive) number
 * @param bottom_of_stack -> The variable holding the current stack 'esp'
 * @param number_of_unreachable_elements -> The count of items to be deleted
 **/
typedef struct ArenaCollector {
  struct ArenaCollectorGarbage *garbage;
  struct ArenaCollectorGarbage *list_of_unreachable_elements;
  size_t gc_size;
  size_t number_of_garbage;
  size_t available_memory_slots;
  size_t high_memory_bound;
  size_t low_memory_bound;
  void *bottom_of_stack;
  size_t number_of_unreachable_elements;
} ArenaCollector;

/**
 * @brief Creates a new collector and initialized the base values
 *          Takes 'argc' as a parameter to signify the stack bottom
 *
 * @param gc -> The collector to use
 * @param stack_base -> 'argc' in most cases
 **/
void collector_new(ArenaCollector *gc, void *stack_base);

/**
 * @brief Sweeps for the remaining elements and stops the collector
 * @param gc -> The collector to stop
 **/
void collector_terminate(ArenaCollector *gc);

/**
 * @brief Performs a garbage collection on the gc elements
 * @param gc -> The collector to perform a garbage collection on
 **/
void collector_collect(ArenaCollector *gc);

/**
 * @brief Performs a malloc operation and saves the pointer on the collector
 * @param gc -> The collector to use
 * @param size -> The size of the memory block to allocate
 * @return The newly create memory
 **/
void *collector_malloc(ArenaCollector *gc, size_t size);

/**
 * @brief Allocates and initializes a memory block, and saves it
 * @param gc -> The collector to use
 * @param nitems -> The number of elements to allocate
 * @param size -> The size of each element
 * @return The newly created memory
 **/
void *collector_calloc(ArenaCollector *gc, size_t nitems, size_t size);

/**
 * @brief Changes the size of the memory and tries to reallocate the memory
 * @param gc -> The collector to use
 * @param ptr -> A pointer to a memory block previously allocated
 * @param new_size -> The new size of the memory block
 * @return The realloced memory block
 **/
void *collector_realloc(ArenaCollector *gc, void *ptr, size_t new_size);

/**
 * @brief Deallocates a memory slot and removes it from the collector
 * @param gc -> The collector to use
 * @param ptr -> The pointer to free of memory
 **/
void collector_free(ArenaCollector *gc, void *ptr);

#define mmalloc(size)           collector_malloc(&gc, size)
#define ccalloc(nitems, size)   collector_calloc(&gc, nitems, size)
#define rrealloc(ptr, new_size) collector_realloc(&gc, ptr, new_size)
#define ffree(ptr)              collector_free(&gc, ptr)

#endif
