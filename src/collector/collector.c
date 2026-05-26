#include "collector.h"

#include "../../libs/edsa/export/edsa.h"

#include <setjmp.h>
#include <string.h>

size_t collector_hash(void *ptr) { return hash_fnv1a(&ptr, sizeof(ptr)); }

static size_t
collector_validate_item(ArenaCollector *gc, size_t index, size_t id) {
  (void)gc;
  return index - (id - 1);
}

static void collector_iterate_mark(ArenaCollector *gc, void *ptr);

static void collector_mark_gc_garbage(ArenaCollector *gc, size_t value) {
  size_t i;
  for(i = 0; i < gc->garbage[value].size / sizeof(void *); i++) {
    collector_iterate_mark(gc, ((void **)gc->garbage[value].ptr)[i]);
  }
}

static void collector_iterate_mark(ArenaCollector *gc, void *ptr) {
  size_t index = 0;
  size_t value;

  if(
    (size_t)ptr < gc->low_memory_bound || (size_t)ptr > gc->high_memory_bound
  ) {
    return;
  }

  value = collector_hash(ptr) % gc->gc_size;

  while(true) {
    size_t id = gc->garbage[value].id;
    if(id == 0 || collector_validate_item(gc, value, id) < index) {
      return;
    }
    if(ptr == gc->garbage[value].ptr) {
      if(gc->garbage[value].marked) {
        return;
      }
      gc->garbage[value].marked = true;
      collector_mark_gc_garbage(gc, value);
      return;
    }
    value = (value + 1) % gc->gc_size;
    index++;
  }
}

static void collector_mark_stack(ArenaCollector *gc) {
  void *stack_top;
  void *esp = &stack_top;
  void *ebp = gc->bottom_of_stack;
  char *lo;
  char *hi;
  char *p;

  if(ebp == esp) {
    return;
  }

  lo = (esp < ebp) ? esp : ebp;
  hi = (esp < ebp) ? ebp : esp;
  for(p = lo; p <= hi; p += sizeof(void *)) {
    collector_iterate_mark(gc, *((void **)p));
  }
}

static void collector_mark(ArenaCollector *gc) {
  size_t value;
  jmp_buf regs;
  volatile int flush;
  void (*volatile mark_stack)(ArenaCollector *);

  if(gc->number_of_garbage == 0) {
    return;
  }

  for(value = 0; value < gc->gc_size; value++) {
    if(gc->garbage[value].id != 0 && !gc->garbage[value].marked &&
       gc->garbage[value].root) {
      gc->garbage[value].marked = true;
      collector_mark_gc_garbage(gc, value);
    }
  }

  flush = setjmp(regs);
  (void)flush;
  memset(&regs, 0, sizeof(jmp_buf));

  mark_stack = collector_mark_stack;
  mark_stack(gc);
}

static void
collector_zero_out_memory_subtrees(ArenaCollector *gc, size_t value) {
  size_t index;

  memset(&gc->garbage[value], 0, sizeof(struct ArenaCollectorGarbage));
  index = value;

  while(true) {
    size_t sub_index = (index + 1) % gc->gc_size;
    size_t sub_id    = gc->garbage[sub_index].id;

    if(sub_id != 0 && collector_validate_item(gc, sub_index, sub_id) > 0) {
      gc->garbage[index] = gc->garbage[sub_index];
      memset(&gc->garbage[sub_index], 0, sizeof(struct ArenaCollectorGarbage));
      index = sub_index;
    } else {
      break;
    }
  }
  gc->number_of_garbage--;
}

static void
collector_set_ptr(ArenaCollector *gc, void *ptr, size_t size, bool root) {
  struct ArenaCollectorGarbage item;
  size_t value = collector_hash(ptr) % gc->gc_size;
  size_t index = 0;

  item.ptr    = ptr;
  item.id     = value + 1;
  item.root   = root;
  item.marked = 0;
  item.size   = size;

  while(true) {
    size_t ptr_location;
    size_t id = gc->garbage[value].id;
    if(id == 0) {
      gc->garbage[value] = item;
      return;
    }
    if(gc->garbage[value].ptr == item.ptr) {
      return;
    }

    ptr_location = collector_validate_item(gc, value, id);
    if(index >= ptr_location) {
      struct ArenaCollectorGarbage temp = gc->garbage[value];
      gc->garbage[value]                = item;
      item                              = temp;
      index                             = ptr_location;
    }
    value = (value + 1) % gc->gc_size;
    index++;
  }
}

static struct ArenaCollectorGarbage *
collector_get(ArenaCollector *gc, void *ptr) {
  size_t value = collector_hash(ptr) % gc->gc_size;
  size_t index = 0;

  while(true) {
    size_t id = gc->garbage[value].id;
    if(id == 0 || collector_validate_item(gc, value, id) < index) {
      return NULL;
    }
    if(gc->garbage[value].ptr == ptr) {
      return &gc->garbage[value];
    }
    value = (value + 1) % gc->gc_size;
    index++;
  }
}

static bool collector_rehash(ArenaCollector *gc, size_t new_size) {
  size_t value;
  struct ArenaCollectorGarbage *old_items = gc->garbage;
  size_t old_size                         = gc->gc_size;

  gc->gc_size = new_size;
  gc->garbage = calloc(gc->gc_size, sizeof(struct ArenaCollectorGarbage));

  if(gc->garbage == NULL) {
    gc->gc_size = old_size;
    gc->garbage = old_items;
    return false;
  }

  for(value = 0; value < old_size; value++) {
    if(old_items[value].id != 0) {
      collector_set_ptr(
        gc, old_items[value].ptr, old_items[value].size, old_items[value].root
      );
    }
  }

  free(old_items);
  return true;
}

static bool collector_decrease_size(ArenaCollector *gc) {
  size_t new_size;
  size_t old_size;

  gc->available_memory_slots =
    gc->number_of_garbage + gc->number_of_garbage / 1.5 + 1;
  new_size = (size_t)((double)(gc->number_of_garbage + 1) * 1.5);
  old_size = gc->gc_size;
  return ((size_t)(old_size / 1.5) < new_size) ? collector_rehash(gc, new_size)
                                               : true;
}

static bool collector_increase_size(ArenaCollector *gc) {
  size_t new_size = (size_t)((double)(gc->number_of_garbage + 1) * 1.5);
  size_t old_size = gc->gc_size;
  return (old_size * 1.5 < new_size) ? collector_rehash(gc, new_size) : true;
}

static void collector_remove(ArenaCollector *gc, void *ptr) {
  size_t i;
  size_t value;
  size_t index;

  if(gc->gc_size == 0) {
    return;
  }

  for(i = 0; i < gc->number_of_unreachable_elements; i++) {
    if(gc->list_of_unreachable_elements[i].ptr == ptr) {
      gc->list_of_unreachable_elements[i].ptr = NULL;
    }
  }

  value = collector_hash(ptr) % gc->gc_size;
  index = 0;
  while(true) {
    size_t id = gc->garbage[value].id;
    if(id == 0 || collector_validate_item(gc, value, id) < index) {
      return;
    }
    if(gc->garbage[value].ptr == ptr) {
      collector_zero_out_memory_subtrees(gc, value);
      return;
    }
    value = (value + 1) % gc->gc_size;
    index++;
  }

  collector_decrease_size(gc);
}

static void collector_sweep(ArenaCollector *gc) {
  size_t value;
  size_t free_index = 0;

  if(gc->number_of_garbage == 0) {
    return;
  }

  gc->number_of_unreachable_elements = 0;
  for(value = 0; value < gc->gc_size; value++) {
    if(gc->garbage[value].id != 0 && !gc->garbage[value].marked &&
       !gc->garbage[value].root) {
      gc->number_of_unreachable_elements++;
    }
  }

  gc->list_of_unreachable_elements = realloc(
    gc->list_of_unreachable_elements,
    sizeof(struct ArenaCollectorGarbage) * gc->number_of_unreachable_elements
  );
  if(gc->list_of_unreachable_elements == NULL) {
    return;
  }

  for(value = 0; value < gc->gc_size; value++) {
    if(gc->garbage[value].id == 0 || gc->garbage[value].marked ||
       gc->garbage[value].root) {
      continue;
    }
    gc->list_of_unreachable_elements[free_index++] = gc->garbage[value];
    collector_zero_out_memory_subtrees(gc, value);
    value--;
  }

  for(value = 0; value < gc->gc_size; value++) {
    if(gc->garbage[value].id != 0) {
      gc->garbage[value].marked = false;
    }
  }

  collector_decrease_size(gc);

  for(value = 0; value < gc->number_of_unreachable_elements; value++) {
    if(gc->list_of_unreachable_elements[value].ptr) {
      free(gc->list_of_unreachable_elements[value].ptr);
    }
  }

  free(gc->list_of_unreachable_elements);
  gc->list_of_unreachable_elements   = NULL;
  gc->number_of_unreachable_elements = 0;
}

void collector_collect(ArenaCollector *gc) {
  collector_mark(gc);
  collector_sweep(gc);
}

static void
collector_set(ArenaCollector *gc, void *ptr, size_t size, bool root) {
  gc->number_of_garbage++;

  if(((size_t)ptr) + size > gc->high_memory_bound) {
    gc->high_memory_bound = ((size_t)ptr) + size;
  }
  if(((size_t)ptr) < gc->low_memory_bound) {
    gc->low_memory_bound = (size_t)ptr;
  }

  if(collector_increase_size(gc)) {
    collector_set_ptr(gc, ptr, size, root);
    if(gc->number_of_garbage > gc->available_memory_slots) {
      collector_collect(gc);
    }
  } else {
    gc->number_of_garbage--;
    free(ptr);
  }
}

void collector_new(ArenaCollector *gc, void *stack_base) {
  gc->bottom_of_stack                = stack_base;
  gc->number_of_garbage              = 0;
  gc->gc_size                        = 0;
  gc->available_memory_slots         = 0;
  gc->high_memory_bound              = 0;
  gc->low_memory_bound               = SIZE_MAX;
  gc->garbage                        = NULL;
  gc->list_of_unreachable_elements   = NULL;
  gc->number_of_unreachable_elements = 0;
}

void collector_terminate(ArenaCollector *gc) {
  collector_sweep(gc);
  free(gc->garbage);
  free(gc->list_of_unreachable_elements);
}

void *collector_malloc(ArenaCollector *gc, size_t size) {
  void *ptr = malloc(size);
  if(ptr != NULL) {
    collector_set(gc, ptr, size, false);
  }
  return ptr;
}

void *collector_calloc(ArenaCollector *gc, size_t nitems, size_t size) {
  void *ptr = calloc(nitems, size);
  if(ptr != NULL) {
    collector_set(gc, ptr, nitems * size, false);
  }
  return ptr;
}

void *collector_realloc(ArenaCollector *gc, void *ptr, size_t new_size) {
  struct ArenaCollectorGarbage *item;
  void *new_ptr = realloc(ptr, new_size);

  if(new_ptr == NULL) {
    collector_remove(gc, ptr);
    return NULL;
  }
  if(ptr == NULL) {
    collector_set(gc, new_ptr, new_size, false);
    return new_ptr;
  }

  item = collector_get(gc, ptr);
  if(item == NULL) {
    return NULL;
  }

  if(new_ptr == ptr) {
    item->size = new_size;
  } else {
    bool root = item->root;
    collector_remove(gc, ptr);
    collector_set(gc, new_ptr, new_size, root);
  }
  return new_ptr;
}

void collector_free(ArenaCollector *gc, void *ptr) {
  if(collector_get(gc, ptr)) {
    free(ptr);
    collector_remove(gc, ptr);
  }
}
