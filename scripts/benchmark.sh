#!/bin/bash

for s in 64 1200 1500; do
  taskset -c 2 ./cmake-build-release/bench_fwd tests/data/bench/ipv6_$s.pcap 3
done