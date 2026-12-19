/* errand-lang S6 U7: the host-only part of the Script runner. run_command
   finds the program Entry definition NAME with the checker
   (script_entry_info), then calls run_entry. build/langc and
   build/langc-fault link this file. The runtime archives build/rt/librt.a
   and build/rt/librt-fault.a do not contain it, because they must not
   contain checker symbols (check-rt-nm). */
#include "run/run.h"
#include "front/check.h"

#include <string.h>

int run_command(Machine *m, const char *name, char *const *args, int arg_count, FILE *err) {
  uint32_t i;
  uint64_t budget = 0u;
  uint64_t cleanup = 0u;
  ServeInfo si;

  for (i = 0u; i < m->def_count; i++) {
    if (m->defs[i].origin == ORIGIN_PROGRAM && def_visible(&m->defs[i]) && strcmp(m->defs[i].name, name) == 0)
      break;
  }
  /* errand-lang S7 U4 (Q-S7-1 (a)): a program Serve definition runs on the
     evaluator engine. */
  if (i < m->def_count && serve_entry_info(m, i, &si))
    return run_serve(m, i, name, si.budget, si.cleanup, si.frame_cap, si.state_cap, args, arg_count, err);
  if (i == m->def_count || !script_entry_info(m, i, &budget, &cleanup)) {
    fprintf(err, "langc: RUN_ENTRY: %s: no Entry definition has this name\n", name);
    if (m->diag != NULL)
      m->diag->set = 0;
    return 126;
  }
  return run_entry(m, i, name, budget, cleanup, args, arg_count, err);
}
