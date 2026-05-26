#ifndef __ARENA_COLLECTOR_MODULE_SPEC_H_
#define __ARENA_COLLECTOR_MODULE_SPEC_H_

#include "../../libs/cSpec/export/cSpec.h"
#include "../../src/collector/collector.h"

static int _call_method(int *arr) {
  int i;
  for(i = 0; i < 10; i++) {
    arr[i] = i + 5;
  }
  return arr[5];
}

module(T_collector, {
  describe("collector", {
    it("allocates memory and retrieves values correctly", {
      ArenaCollector test_gc;
      int stack_base;
      collector_new(&test_gc, &stack_base);

      int *arr = (int *)collector_malloc(&test_gc, sizeof(int) * 10);
      assert_that(arr != NULL);

      int value = _call_method(arr);
      assert_that_int(value equals 10);
      assert_that_int(arr[0] equals 5);
      assert_that_int(arr[9] equals 14);

      collector_terminate(&test_gc);
    });
  });
})

#endif
