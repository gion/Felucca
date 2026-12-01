#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# PENTARCADE web simulator: core + host -> one self-contained HTML page (build/pentarcade-sim.html)
set -e
cd "$(dirname "$0")"
mkdir -p ../../build
clang --target=wasm32 -O2 -std=gnu99 -Wall -Wextra -Wno-unused-parameter -nostdlib -ffreestanding \
    -fvisibility=hidden -Wl,--no-entry -Wl,--export-dynamic -Wl,-z,stack-size=65536 \
    -o ../../build/pentarcade.wasm host_web.c
python3 -c "
import base64,sys
w=base64.b64encode(open('../../build/pentarcade.wasm','rb').read()).decode()
h=open('index.html').read().replace('__WASM_B64__',w)
open('../../build/pentarcade-sim.html','w').write(h)
print('sim:', len(h), 'bytes')"
