#!/bin/bash
# Build PTaH 2015 (ptah.ext.so) on Linux. 32-bit (g++-multilib), SM 1.7 / MM 1.10 / hl2sdk-csgo.
# B = folder with the clones (default ./build):
#   git clone -b 1.7-dev  --recursive https://github.com/alliedmodders/sourcemod  $B/sourcemod-1.7
#   git clone -b 1.10-dev https://github.com/alliedmodders/metamod-source       $B/mmsource-1.10
#   git clone -b csgo     https://github.com/alliedmodders/hl2sdk               $B/hl2sdk-csgo
# The shipped ptah.ext.so was built from sourcemod 09045f4, metamod-source 80e8ff0, hl2sdk 9cf2f32.
# Output: ptah.ext.so next to this script.
set -e
B=${B:-$(pwd)/build}
SM=$B/sourcemod-1.7
MM=$B/mmsource-1.10
SDK=$B/hl2sdk-csgo
SRC=$(cd "$(dirname "$0")" && pwd)
OUT=$SRC/ptah.ext.so

# SM extension SDK + ISDKTools.h from the clone
cp -f "$SM/public/smsdk_ext.cpp" "$SRC/smsdk_ext.cpp"
cp -f "$SM/public/smsdk_ext.h"   "$SRC/smsdk_ext.h"
cp -f "$SM/public/extensions/ISDKTools.h" "$SRC/ISDKTools.h"

INC="-I$SRC \
 -I$SM/public -I$SM/public/extensions -I$SM/public/sourcepawn \
 -I$SM/public/amtl -I$SM/public/amtl/amtl \
 -I$MM/core -I$MM/core/sourcehook \
 -I$SDK/public -I$SDK/public/engine -I$SDK/public/mathlib -I$SDK/public/vstdlib \
 -I$SDK/public/tier0 -I$SDK/public/tier1 -I$SDK/public/game/server \
 -I$SDK/public/toolframework -I$SDK/game/shared -I$SDK/common"

DEF="-Dstricmp=strcasecmp -D_stricmp=strcasecmp -D_snprintf=snprintf -D_vsnprintf=vsnprintf \
 -DHAVE_STDINT_H -DHAVE_STRING_H -DGNUC -D_LINUX -DPOSIX -DCOMPILER_GCC -DNDEBUG \
 -DSOURCE_ENGINE=20 \
 -DSE_EPISODEONE=1 -DSE_DARKMESSIAH=2 -DSE_ORANGEBOX=3 -DSE_BLOODYGOODTIME=4 -DSE_EYE=5 \
 -DSE_CSS=6 -DSE_HL2DM=7 -DSE_DODS=8 -DSE_SDK2013=9 -DSE_BMS=10 -DSE_TF2=11 -DSE_LEFT4DEAD=12 \
 -DSE_NUCLEARDAWN=13 -DSE_CONTAGION=14 -DSE_LEFT4DEAD2=15 -DSE_ALIENSWARM=16 -DSE_PORTAL2=17 \
 -DSE_BLADE=18 -DSE_INSURGENCY=19 -DSE_CSGO=20 -DSE_DOTA=21"

CFLAGS="-m32 -msse -pipe -fno-strict-aliasing -fvisibility=hidden -fPIC \
 -Wno-unused -Wno-switch -Wno-array-bounds -Wno-narrowing"
CXXFLAGS="-std=c++14 -fno-exceptions -fno-threadsafe-statics -fvisibility-inlines-hidden \
 -Wno-non-virtual-dtor -Wno-overloaded-virtual -Wno-unknown-warning-option"

echo ">>> compiling extension.cpp"
g++ $CFLAGS $CXXFLAGS $DEF $INC -c "$SRC/extension.cpp"  -o "$SRC/extension.o"
echo ">>> compiling smsdk_ext.cpp"
g++ $CFLAGS $CXXFLAGS $DEF $INC -c "$SRC/smsdk_ext.cpp"  -o "$SRC/smsdk_ext.o"
echo ">>> linking $OUT"
g++ -m32 -shared -static-libgcc -static-libstdc++ -Wl,--exclude-libs,ALL \
 "$SRC/extension.o" "$SRC/smsdk_ext.o" \
 "$SDK/lib/linux/tier1_i486.a" "$SDK/lib/linux/mathlib_i486.a" "$SDK/lib/linux/interfaces_i486.a" \
 -L"$SDK/lib/linux" -ltier0 -lvstdlib -lm -o "$OUT"
echo ">>> done"; ls -la "$OUT"; file "$OUT"
