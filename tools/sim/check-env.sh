#!/bin/sh
# tools/sim/sim_env.h copies some values from nanovna.h (the lines marked
# "// nanovna.h"): fail if any of them no longer matches. Run by make sim.
#
# GPL v3 or later, same as NanoVNA-D.
cd "$(dirname "$0")/../.." || exit 1
status=0
# A define without its comment and spaces, e.g. "CALSTAT_APPLY(1<<5)"
define() { grep -E "^#define[[:space:]]+$1[[:space:]]" "$2" | sed 's://.*::; s:/\*.*::; s/^#define//; s/[[:space:]]//g'; }
for name in $(grep -E '^#define[[:space:]].*// nanovna\.h' tools/sim/sim_env.h | awk '{print $2}'); do
  sim=$(define "$name" tools/sim/sim_env.h)
  fw=$(define "$name" nanovna.h)
  if [ "$sim" != "$fw" ]; then
    echo "tools/sim/sim_env.h: $name is '${sim#"$name"}', nanovna.h has '${fw#"$name"}'"
    status=1
  fi
done
exit $status
