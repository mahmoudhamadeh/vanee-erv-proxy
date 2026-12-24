#!/bin/sh
# Builds and runs every test program against the repository's component (components/broan_erv_proxy).
# Usage: ./run_tests.sh            (SIM_VERBOSE=1 ./run_tests.sh prints the component's log lines too)
set -e
cd "$(dirname "$0")"
CXX=${CXX:-g++}
mkdir -p build
total_pass=0; total_fail=0; status=0
for t in test_nest test_watchdog test_bus_a test_bus_b test_link test_rx_fifo test_controls test_fan; do
  $CXX -std=gnu++17 -O1 -Wall -Wno-unused -Istubs -I../../components/broan_erv_proxy -I. -o build/$t $t.cpp ../../components/broan_erv_proxy/broan_erv_proxy.cpp
  if ./build/$t > build/$t.out 2>&1; then :; else status=1; fi
  grep -E "^(FAIL)" build/$t.out || true
  # On GitHub, also show each failed check on the run page.
  if [ -n "$GITHUB_ACTIONS" ]; then grep -E "^(FAIL)" build/$t.out | sed "s/^/::error::$t: /" || true; fi
  line=$(tail -1 build/$t.out); echo "$line"
  p=$(echo "$line" | sed -E 's/.*: ([0-9]+) passed, ([0-9]+) failed/\1/'); f=$(echo "$line" | sed -E 's/.*: ([0-9]+) passed, ([0-9]+) failed/\2/')
  total_pass=$((total_pass + p)); total_fail=$((total_fail + f))
done
echo "TOTAL: $total_pass passed, $total_fail failed"
exit $status
