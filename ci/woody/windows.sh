#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
set -eu
sdk=/build/sysroots/windows-msvc/amd64
target=x86_64-pc-windows-msvc
export INCLUDE="$sdk/crt/include;$sdk/sdk/include/ucrt;$sdk/sdk/include/shared;$sdk/sdk/include/um;$sdk/sdk/include/winrt"
export LIB="$sdk/crt/lib/x86_64;$sdk/sdk/lib/ucrt/x86_64;$sdk/sdk/lib/um/x86_64"
for d in $(echo "$LIB" | tr ';' ' '); do test -d "$d" || { echo "Missing Windows SDK directory $d"; exit 1; }; done
export CC=clang-cl CXX=clang-cl RC=llvm-rc
export CFLAGS="--target=$target -imsvc$sdk/crt/include -imsvc$sdk/sdk/include/ucrt -imsvc$sdk/sdk/include/shared -imsvc$sdk/sdk/include/um -imsvc$sdk/sdk/include/winrt"
export CXXFLAGS="$CFLAGS"
export LDFLAGS="/libpath:$sdk/crt/lib/x86_64 /libpath:$sdk/sdk/lib/ucrt/x86_64 /libpath:$sdk/sdk/lib/um/x86_64"
export RCFLAGS="/I$sdk/sdk/include/um /I$sdk/sdk/include/shared /I$sdk/sdk/include/ucrt /I$sdk/crt/include"
export CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_LINKER=lld-link
export CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_RUSTFLAGS="-Clink-arg=/libpath:$sdk/crt/lib/x86_64 -Clink-arg=/libpath:$sdk/sdk/lib/ucrt/x86_64 -Clink-arg=/libpath:$sdk/sdk/lib/um/x86_64"
# CMake's compiler probes otherwise use Debug (/MDd) even in a Release build.
# Keep the real link test and let LLD embed manifests in non-incremental links.
set -- -DCMAKE_TRY_COMPILE_CONFIGURATION=Release -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL
if mt=$(command -v llvm-mt); then set -- "$@" -DCMAKE_MT="$mt"; fi
set -- "$@" -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=AMD64 -DCMAKE_LINKER="$(command -v lld-link)" -DCMAKE_AR="$(command -v llvm-lib)" -DCMAKE_RC_COMPILER="$(command -v llvm-rc)" -DCMAKE_C_COMPILER_TARGET="$target" -DCMAKE_CXX_COMPILER_TARGET="$target"
src=.
cmake -G Ninja -S "$src" -B build "$@" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PWD/install" -DCMAKE_INSTALL_LIBDIR=lib -DNJ2K_INSTALL=ON -DNJ2K_BUILD_TESTS=OFF -DNJ2K_BUILD_BENCH=OFF -DNJ2K_BUILD_TOOLS=OFF -DNJ2K_BUILD_FUZZERS=OFF -DNJ2K_BUILD_STATIC=ON -DNJ2K_MSVC_STATIC_RUNTIME=OFF -DNJ2K_SIMD=AVX2 -DNJ2K_BUILD_SHARED=ON -DNJ2K_MODULE_OPENJP2=ON -DNJ2K_PROFILE_OPENSIM=ON
cmake --build build --parallel 2
cmake --install build
test -s install/lib/neoj2k_static.lib
cmake -G Ninja -S "$src" -B standalone "$@" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PWD/install" -DCMAKE_INSTALL_LIBDIR=lib -DNJ2K_INSTALL=OFF -DNJ2K_BUILD_TESTS=OFF -DNJ2K_BUILD_BENCH=OFF -DNJ2K_BUILD_TOOLS=OFF -DNJ2K_BUILD_FUZZERS=OFF -DNJ2K_BUILD_STATIC=ON -DNJ2K_MSVC_STATIC_RUNTIME=ON -DNJ2K_SIMD=AVX2 -DNJ2K_BUILD_SHARED=OFF -DNJ2K_MODULE_OPENJP2=ON -DNJ2K_PROFILE_OPENSIM=ON
cmake --build standalone --target neoj2k_openjp2 --parallel 2
set -- install/bin/neoj2k.dll install/bin/openjp2.dll standalone/modules/openjp2/openjp2.dll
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
python3 -I ci/woody/bundle.py windows
