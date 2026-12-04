#!/bin/sh
# Native scan wire/bounds/security checks, without loading either kext.
set -eu
cd "$(dirname "$0")/.."
mkdir -p build/test
python3 tests/extract_mac_worker.py > build/test/mac_worker_impl.cpp
clang++ -D__MAC_15_2=150200 -D__IO80211_TARGET=150200 -std=c++17 -g -fsanitize=address,undefined tests/mac_worker_test.cpp -o build/test/mac_worker_test
build/test/mac_worker_test
clang++ -D__MAC_15_2=150200 -D__IO80211_TARGET=150200 -std=c++17 -g -fsanitize=address,undefined tests/sae_join_test.cpp -o build/test/sae_join_test
build/test/sae_join_test
clang++ -D__MAC_15_2=150200 -D__IO80211_TARGET=150200 -std=c++17 -g -fsanitize=address,undefined tests/sixghz_test.cpp -o build/test/sixghz_test
build/test/sixghz_test
clang++ -std=c++17 -g -fsanitize=address,undefined tests/sixghz_profile_test.cpp -o build/test/sixghz_profile_test
build/test/sixghz_profile_test
python3 tests/extract_boot_power.py > build/test/boot_power_impl.cpp
clang++ -std=c++17 -g -fsanitize=address,undefined tests/boot_power_test.cpp -o build/test/boot_power_test
build/test/boot_power_test
clang++ -D__MAC_15_2=150200 -D__IO80211_TARGET=150200 -std=c++14 -g -fsanitize=address,undefined tests/airport_scan_test.cpp \
    -o build/test/airport_scan_test
build/test/airport_scan_test

# Radio power worker: deterministic concurrent request during a slow OFF.
clang++ -D__MAC_15_2=150200 -D__IO80211_TARGET=150200 -std=c++14 -pthread -g -fsanitize=address,undefined tests/airport_power_test.cpp \
    -o build/test/airport_power_test
build/test/airport_power_test

# Native join bounds, PMK handling and association completion.
clang++ -D__MAC_15_2=150200 -D__IO80211_TARGET=150200 -std=c++14 -g -fsanitize=address,undefined tests/airport_join_test.cpp \
    -o build/test/airport_join_test
build/test/airport_join_test

# Current-BSS response required by WCL before accepting a completed join.
clang++ -D__MAC_15_2=150200 -D__IO80211_TARGET=150200 -std=c++14 -g -fsanitize=address,undefined tests/airport_extended_bss_test.cpp \
    -o build/test/airport_extended_bss_test
build/test/airport_extended_bss_test

# airportd's post-join CHANNEL request must report actual negotiated metadata.
clang++ -D__MAC_15_2=150200 -D__IO80211_TARGET=150200 -std=c++14 -g -fsanitize=address,undefined tests/airport_current_link_test.cpp \
    -o build/test/airport_current_link_test
build/test/airport_current_link_test

# Match allocation sizes and withdraw borrowed registration slots before
# superclass typed cleanup; covers OOM, failed init, stop and final release.
clang++ -std=c++14 -g -fsanitize=address,undefined tests/airport_registration_test.cpp \
    -o build/test/airport_registration_test
build/test/airport_registration_test

# Actual native TX function and ownership at the framework queue boundary.
python3 tests/extract_airport_tx.py airport/QwzAirport.cpp > build/test/airport_tx_impl.cpp
clang++ -std=c++17 -g -fsanitize=address,undefined tests/airport_tx_test.cpp -o build/test/airport_tx_test
build/test/airport_tx_test

# Real IRQ dispatcher: coalesced repolls, foreign thread and stopping state.
python3 tests/extract_irq_poll.py kext/os_bridge.cpp > build/test/irq_poll_impl.cpp
clang++ -std=c++17 -g -fsanitize=address,undefined tests/irq_poll_test.cpp -o build/test/irq_poll_test
build/test/irq_poll_test

# Real native RX handoff and all local failure ownership paths.
python3 tests/extract_airport_rx.py airport/QwzAirport.cpp > build/test/airport_rx_impl.cpp
clang++ -std=c++17 -g -fsanitize=address,undefined tests/airport_rx_test.cpp -o build/test/airport_rx_test
build/test/airport_rx_test
