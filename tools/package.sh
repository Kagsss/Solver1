#!/bin/bash
# builds the Windows programs and the zip. usage: tools/package.sh
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd $ROOT; V=v1.4; OUT=$ROOT/out/preflop-solver-$V; rm -rf $ROOT/out; mkdir -p $OUT/source
python3 tools/mkpage.py ui/index.html build/page.cpp
for v in "haswell:PreflopSolver.exe" "x86_64:PreflopSolver_oldcpu.exe"; do python3 -m ziglang c++ -target x86_64-windows-gnu -mcpu=${v%%:*} -O3 -std=c++17 -static -s src/app.cpp build/page.cpp -lws2_32 -lshell32 -o $OUT/${v##*:}; done
g++ -O3 -march=native -std=c++17 -pthread -Wno-array-bounds src/app.cpp build/page.cpp -o build/PreflopSolver
cp README.txt ACCURACY.txt THREADING.txt $OUT/; mkdir -p $OUT/source/src $OUT/source/test $OUT/source/tools $OUT/source/ui $OUT/source/cfg
cp src/engine.h src/squid.h src/app.cpp src/main.cpp $OUT/source/src/; cp test/*.cpp $OUT/source/test/; cp tools/*.py tools/*.sh tools/*.js $OUT/source/tools/; cp ui/index.html $OUT/source/ui/; cp cfg/*.json $OUT/source/cfg/
if [ -f testrun/SUMMARY.txt ]; then cp testrun/SUMMARY.txt $OUT/source/TEST_RESULTS.txt; else cp TEST_RESULTS.txt $OUT/source/TEST_RESULTS.txt; fi
cat > $OUT/source/BUILD.txt <<'B'
Build (Linux, for testing):   python3 tools/mkpage.py ui/index.html build/page.cpp && g++ -O3 -march=native -std=c++17 -pthread src/app.cpp build/page.cpp -o PreflopSolver
Command-line tool:            g++ -O3 -march=native -std=c++17 -pthread src/main.cpp -o pre     (pre tree|solve|show|dump|chiptest|tabletest|squidtest|squidtest2|icmtest)
Windows programs:             pip install ziglang, then tools/package.sh
All checks:                   tools/runtests.sh "<MonkerViewer ranges folder>"
Threading checks:             see THREADING.txt
B
cd $ROOT/out && rm -f preflop-solver-$V.zip && zip -q -r preflop-solver-$V.zip preflop-solver-$V && ls -la preflop-solver-$V.zip && unzip -l preflop-solver-$V.zip | tail -30
