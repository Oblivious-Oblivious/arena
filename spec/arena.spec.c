#include "../libs/cSpec/export/cSpec.h"
#include "collector/collector.module.spec.h"

int main(void) {
  cspec_run_suite("all", { T_collector(); });
}
