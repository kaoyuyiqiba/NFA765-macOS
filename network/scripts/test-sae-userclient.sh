#!/bin/sh
# Production permission/shape/lifecycle checks; does not load kernel code.
set -eu
cd "$(dirname "$0")/.."
mkdir -p build/test
python3 tests/extract_sae_userclient.py > build/test/sae_userclient_impl.cpp
clang -std=gnu11 -g -O1 -fsanitize=address,undefined -Wall -Wextra -c compat/sae_broker.c -o build/test/sae_broker.o
clang -std=gnu11 -g -O1 -fsanitize=address,undefined -Wall -Wextra -c compat/sae_mgmt.c -o build/test/sae_mgmt.o
clang++ -std=c++17 -g -O1 -fsanitize=address,undefined -Wall -Wextra -Wno-unused-parameter -pthread \
    tests/sae_userclient_test.cpp build/test/sae_broker.o build/test/sae_mgmt.o -o build/test/sae_userclient_test
build/test/sae_userclient_test
