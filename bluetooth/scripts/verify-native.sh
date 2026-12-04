#!/bin/bash
set -euo pipefail

echo '== NFA765 firmware loader =='
kmutil showloaded | rg 'org\.nfa765\.bluetooth\.firmware|BlueToolFixup' || true
ioreg -r -l -c Nfa765Bluetooth -w0 || true

echo '== USB 0489:E0E1 and children =='
ioreg -p IOUSB -l -w0 | rg -n -C 18 '"idProduct" = 57569|Nfa765|Bluetooth' || true

echo '== Native Bluetooth report =='
system_profiler SPBluetoothDataType

echo '== Current-boot loader log =='
log show --last boot --style compact \
  --predicate 'eventMessage CONTAINS[c] "Nfa765Bluetooth"' 2>/dev/null || true
