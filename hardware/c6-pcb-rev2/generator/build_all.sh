#!/bin/bash
# place -> route (retry until fully routed) -> finish -> DRC
set -e
cd ~/pcb2
/usr/bin/python3 pcb.py 2>&1 | grep -v -i warn | tail -1
best=99
for i in 1 2 3 4 5 6; do
  timeout 900 /usr/bin/python3 route.py out/erv_proxy.kicad_pcb ${PASSES:-150} >/dev/null 2>&1 || true
  cp out/erv_proxy.kicad_pcb /tmp/base.kicad_pcb
  u=$(/usr/bin/python3 sesimport.py out/erv_proxy.kicad_pcb out/erv_proxy.ses 2>&1 | grep unrouted | awk '{print $2}')
  echo "attempt $i unrouted $u"
  if [ "$u" -lt "$best" ]; then best=$u; cp out/erv_proxy.kicad_pcb /tmp/best.kicad_pcb; cp out/erv_proxy.ses /tmp/best.ses; fi
  [ "$u" = "0" ] && break
  /usr/bin/python3 pcb.py >/dev/null 2>&1
done
cp /tmp/best.kicad_pcb out/erv_proxy.kicad_pcb
/usr/bin/python3 finish.py out/erv_proxy.kicad_pcb 2>&1 | grep -v -i warn
/usr/bin/python3 drc.py out/erv_proxy.kicad_pcb unconnected_items,clearance,shorting,text 2>&1 | grep -v -i "^warn" | grep -E "Found|Counter|@" | head -20
