#!/bin/sh
# SPDX-License-Identifier: MIT
# Run in a staged consumer directory. Arguments are the workload's feature defines.
set -eu
cc -std=c99 -Os -DNDEBUG -pedantic-errors -MD -c opentlv.c -o opentlv.o
cc -std=c99 -Os -DNDEBUG -pedantic-errors -MD "$@" -c main.c -o main.o
cc main.o opentlv.o -o c-consumer
./c-consumer

cxx_objects="wrappers.o wrapper_peer.o"
if [ -f cursor_address.c ]; then
    cc -std=c99 -Os -pedantic-errors -MD -c cursor_address.c -o cursor_address.o
    cxx_objects="$cxx_objects cursor_address.o"
fi
c++ -std=c++17 -Os -pedantic-errors -MD "$@" -c wrappers.cpp wrapper_peer.cpp
c++ $cxx_objects opentlv.o -o cpp-consumer
./cpp-consumer
