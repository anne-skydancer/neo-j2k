#!/bin/sh
set -eu
sdk=/build/sysroots/devuan-excalibur/amd64
test -r "$sdk/usr/include/stdio.h"
target=x86_64-unknown-linux-gnu
flags="--target=x86_64-linux-gnu --sysroot=$sdk --gcc-install-dir=$sdk/usr/lib/gcc/x86_64-linux-gnu/14"
export CC=clang CXX=clang++ CFLAGS="$flags" CXXFLAGS="$flags -stdlib=libstdc++" LDFLAGS="-fuse-ld=lld"
export CARGO_TARGET_X86_64_UNKNOWN_LINUX_GNU_LINKER=clang
export CARGO_TARGET_X86_64_UNKNOWN_LINUX_GNU_RUSTFLAGS="-Clink-arg=--target=x86_64-linux-gnu -Clink-arg=--sysroot=$sdk -Clink-arg=--gcc-install-dir=$sdk/usr/lib/gcc/x86_64-linux-gnu/14 -Clink-arg=-fuse-ld=lld"
set -- -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=x86_64 -DCMAKE_SYSROOT="$sdk"
src=.
cmake -G Ninja -S "$src" -B build "$@" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PWD/install" -DCMAKE_INSTALL_LIBDIR=lib -DNJ2K_INSTALL=ON -DNJ2K_BUILD_TESTS=OFF -DNJ2K_BUILD_BENCH=OFF -DNJ2K_BUILD_TOOLS=OFF -DNJ2K_BUILD_FUZZERS=OFF -DNJ2K_BUILD_STATIC=ON -DNJ2K_MSVC_STATIC_RUNTIME=OFF -DNJ2K_SIMD=AVX2 -DNJ2K_BUILD_SHARED=ON -DNJ2K_MODULE_OPENJP2=ON -DNJ2K_PROFILE_OPENSIM=ON
cmake --build build --parallel 2
cmake --install build
test -s install/lib/libneoj2k.a
set -- install/lib/libneoj2k.so install/lib/libopenjp2.so
python3 - "$@" <<'ENDPY'
import re, subprocess,sys
for p in sys.argv[1:]:
    def llvm(*args):return subprocess.check_output(args+ (p,),text=True)
    if p.endswith(('.dll','.exe')):
        if 'IMAGE_FILE_MACHINE_AMD64' not in llvm('llvm-readobj','--file-headers'):sys.exit('Wrong PE machine: '+p)
        print('PASS: AMD64 PE',p)
        continue
    text=llvm('llvm-readelf','-h','-d','-V')
    if not re.search(r'Machine:.*(?:X86-64|x86-64|AMD64)',text) or 'ELF64' not in text:sys.exit('Wrong ELF: '+p)
    if re.search(r'\((RPATH|RUNPATH)\)|GLIBC_PRIVATE|libc\.so\.7\b',text):sys.exit('Unexpected ABI or embedded path: '+p)
    need=text.split('Version needs section')[-1]
    versions={}
    for k,cap in [('GLIBC',(2,41)),('GLIBCXX',(3,4,33)),('CXXABI',(1,3,15))]:
        v=max((tuple(map(int,m.split('.'))) for m in re.findall(r'Name:\s+'+k+r'_([0-9.]+)',need)),default=())
        if v>cap:sys.exit('Latest ABI limit exceeded: '+p+' '+k+str(v))
        versions[k]=v
    if not versions['GLIBC']:sys.exit('No glibc imports detected: '+p)
    print('PASS: Linux Latest direct imports',p,versions,flush=True)
    if versions['GLIBC']>(2,39):sys.exit('Linux LTS direct glibc requirement exceeds 2.39: '+p)
    print('PASS: Linux LTS direct symbol limits',p)
ENDPY
echo 'PASS: cross-build and link only. Runtime and release packaging pending.'
