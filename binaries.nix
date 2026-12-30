{
  pkgsCross,
  minhook,
  tomlplusplus,
  runCommand,
  version,
}:
let
  win = pkgsCross.mingw-msvcrt-x86_64;
  zstd = win.zstd.override { static = true; };
  threads = win.windows.mcfgthreads;
in
runCommand "hoi4-save-shelf-${version}" { } ''
  mkdir -p "$out"/{plugins,tests,licenses/mcfgthread}
  cp ${zstd.src}/LICENSE "$out/licenses/zstd.txt"
  cp ${minhook}/LICENSE.txt "$out/licenses/minhook.txt"
  cp ${tomlplusplus.src}/LICENSE "$out/licenses/tomlplusplus.txt"
  cp -r ${threads.src}/{LICENSE.md,licenses} "$out/licenses/mcfgthread/"
  flags=(
    -std=c++20 -O2 -static -s -Wall -Wextra -Werror -Wno-cast-function-type
    -isystem ${threads.dev}/include -L${threads.out}/lib
    -I${zstd.dev}/include -L${zstd.out}/lib -I${./src}
  )
  build() {
    ${win.stdenv.cc}/bin/x86_64-w64-mingw32-g++ "''${flags[@]}" "$@" -lzstd -lshell32 -lole32 -luuid -lbcrypt
  }
  ${win.stdenv.cc}/bin/x86_64-w64-mingw32-gcc -O2 -c \
    ${minhook}/src/{buffer.c,hook.c,trampoline.c,hde/hde64.c}
  ${win.stdenv.cc}/bin/x86_64-w64-mingw32-g++ "''${flags[@]}" -isystem ${tomlplusplus.src}/include -c ${./src/settings.cpp} -o settings.o
  build -shared -I${minhook}/include ${./src/plugin.cpp} settings.o buffer.o hook.o trampoline.o hde64.o -o "$out"/plugins/hoi4_shelf.dll
  build -municode -mwindows ${./src/archive.cpp} settings.o -o "$out"/plugins/hoi4_shelf_worker.exe
  build ${./tests}/tests.cpp settings.o -o "$out/tests/shelf-tests.exe"
  mkdir "$out/tests/host"
  build -DSHELF_MOCK_HOST -shared -I${minhook}/include ${./src/plugin.cpp} settings.o buffer.o hook.o trampoline.o hde64.o -o "$out/tests/host/mock.dll"
  cp ${./tests/physfs.def} host.def
  build ${./tests/physfs.cpp} host.def -o "$out/tests/host/hoi4.exe"
  build ${./tests/loader.cpp} -o "$out/tests/hoi4.exe"
''
