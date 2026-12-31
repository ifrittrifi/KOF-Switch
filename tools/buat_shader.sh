#!/bin/bash
# Kompilasi shader gsvk ke header C++ (tidak perlu glslang saat build).  Pakai: buat_shader.sh <glslang>
set -e; cd "$(dirname "$0")/../gsvk/shader"; G=${1:-glslang}
{ echo "// dibuat oleh tools/buat_shader.sh, jangan diubah"; echo "#pragma once"; echo "#include <cstdint>"
for f in gs.vert gs.frag; do "$G" -V --target-env vulkan1.0 "$f" -o /tmp/x.spv > /tmp/x.log || { cat /tmp/x.log; exit 1; }
python3 - "$f" <<'P'
import struct,sys
b=open('/tmp/x.spv','rb').read();w=struct.unpack('<%dI'%(len(b)//4),b);n=sys.argv[1].replace('.','_')
print('static const uint32_t spv_%s[] = {'%n);print('\n'.join(','.join('0x%x'%x for x in w[i:i+16])+',' for i in range(0,len(w),16)));print('};')
P
done; } > ../shader_spv.h
