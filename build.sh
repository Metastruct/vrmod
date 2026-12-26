#!/bin/bash
# Builds the 64-bit Linux module into build/
set -e
cd "$(dirname "$0")"
LIB=deps/openvr/lib_linux64
if [ ! -f $LIB/libopenvr_api.so ]; then
	mkdir -p $LIB
	curl -fL https://github.com/ValveSoftware/openvr/raw/v2.15.6/bin/linux64/libopenvr_api.so -o $LIB/libopenvr_api.so
fi
mkdir -p build
g++ -fPIC -shared -m64 -O2 -I deps src/vrmod.cpp -o build/gmcl_vrmod_linux64.dll -L $LIB -lopenvr_api -ldl -Wl,-rpath='$ORIGIN' -Wl,-z,defs
cp $LIB/libopenvr_api.so build/
