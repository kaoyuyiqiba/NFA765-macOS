#!/bin/sh
# Original ESnet 3.22 source plus log-only patch; traffic/error handling unchanged.
set -eu
cd "$(dirname "$0")"
shasum -a 256 -c source.sha256
tar -xzf iperf-3.22.tar.gz
cd iperf-3.22
patch -p1 < ../iperf3-worker-error.patch
./configure --disable-shared --without-openssl
make -j6
cp src/iperf3 ../../Tools/iperf3
