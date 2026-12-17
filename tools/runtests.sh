#!/bin/bash
# Full check from a clean build. usage: tools/runtests.sh <monker ranges folder> [deals for the Monker comparison]
# Writes everything to testrun/ and a summary to testrun/SUMMARY.txt
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd); M="$1"; DEALS="${2:-4577000}"; T=$ROOT/testrun; rm -rf $T; mkdir -p $T; cd $T
CXX="g++ -O3 -march=native -std=c++17 -pthread -Wno-array-bounds"
$CXX $ROOT/src/main.cpp -o pre || exit 1; $CXX $ROOT/test/pushfold_ref.cpp -o pfref || exit 1; $CXX $ROOT/test/cs_ref.cpp -o csref || exit 1
[ -f $ROOT/b3/preflop_tables.bin ] && cp $ROOT/b3/preflop_tables.bin . 
S=SUMMARY.txt; : > $S
say() { echo "$*" | tee -a $S; }
say "1. Chip accounting"; ./pre chiptest 300000 | tee -a $S
for c in '{"players":6}' '{"players":6,"limpMode":2,"anteType":2,"ante":1}' '{"players":6,"straddle":1}' '{"players":9,"coldCallMask":192,"maxCallers":2,"anteType":1,"ante":0.1}' '{"players":4,"stacks":[23,100,7.5,41],"anteType":3,"ante":1,"limpMode":2}' '{"players":2}'; do echo "$c" > t.json; ./pre tree t.json | grep "chip check" | sed "s|^|   $c  |" | tee -a $S; done
say "2. Hand strength tables and squid value table"; ./pre tabletest preflop_tables.bin | tee -a $S; ./pre squidtest | tee -a $S; ./pre squidtest2 | tee -a $S
say "3. Heads-up push/fold, 10 bb, against the reference solver"
echo '{"players":2,"stack":10,"pushFold":1,"rakePct":0,"threads":2,"maxIters":3000000}' > pf10.json
./pfref 10 60 > pf10_ref.txt 2> pf10_ref.log; grep -E "evaluator|reference" pf10_ref.log | tee -a $S; ./pre solve pf10.json pf10.sol > /dev/null 2>&1; ./pre dump pf10.sol > pf10.jsonl; python3 -I $ROOT/tools/pfcompare.py pf10_ref.txt pf10.jsonl | tee -a $S
say "4. The same with a 0.25 bb ante from each player"
echo '{"players":2,"stack":10,"pushFold":1,"rakePct":0,"anteType":1,"ante":0.25,"threads":2,"maxIters":3000000}' > pf10a.json
./pfref 9.75 60 0.25 > pf10a_ref.txt 2> pf10a_ref.log; grep reference pf10a_ref.log | tee -a $S; ./pre solve pf10a.json pf10a.sol > /dev/null 2>&1; ./pre dump pf10a.sol > pf10a.jsonl; python3 -I $ROOT/tools/pfcompare.py pf10a_ref.txt pf10a.jsonl | tee -a $S
say "5. Three players, stacks 15 / 8 / 12, big blind ante, side pots, against the second solver"
echo '{"players":3,"stacks":[15,8,12],"pushFold":1,"rakePct":0,"anteType":2,"ante":1,"threads":2,"maxIters":4000000}' > pf3.json
./csref pf3.json 6 > pf3_ref.jsonl; ./pre solve pf3.json pf3.sol > /dev/null 2>&1; ./pre dump pf3.sol > pf3.jsonl; python3 -I $ROOT/tools/refcompare.py pf3_ref.jsonl pf3.jsonl | tee -a $S
say "6. The same game with a 3 bb squid penalty (SB already has one)"
echo '{"players":3,"stacks":[15,8,12],"pushFold":1,"rakePct":0,"anteType":2,"ante":1,"squid":{"value":3,"have":[0,1,0]},"threads":2,"maxIters":4000000}' > pf3sq.json
./csref pf3sq.json 6 > pf3sq_ref.jsonl; ./pre solve pf3sq.json pf3sq.sol > /dev/null 2>&1; ./pre dump pf3sq.sol > pf3sq.jsonl; python3 -I $ROOT/tools/refcompare.py pf3sq_ref.jsonl pf3sq.jsonl | tee -a $S
say "6b. Squid, new setting: a split pot gives no squid (same game as 6)"
echo '{"players":3,"stacks":[15,8,12],"pushFold":1,"rakePct":0,"anteType":2,"ante":1,"squidGame":{"value":3,"have":[0,1,0]},"threads":2,"maxIters":4000000}' > pf3sq2.json
./csref pf3sq2.json 6 > pf3sq2_ref.jsonl; ./pre solve pf3sq2.json pf3sq2.sol > /dev/null 2>&1; ./pre dump pf3sq2.sol > pf3sq2.jsonl; python3 -I $ROOT/tools/refcompare.py pf3sq2_ref.jsonl pf3sq2.jsonl | tee -a $S
say "6c. Progressive squid: 4 players, 6 squids, no cap, rising payout, 4 bb; BTN holds 1 and BB holds 2 (spots after an action nobody takes are not meaningful)"
echo '{"players":4,"stacks":[20,14,9,25],"pushFold":1,"rakePct":0,"squidGame":{"value":4,"have":[0,1,0,2],"total":6,"cap":0,"rising":1},"threads":2,"maxIters":6000000}' > pf4prog.json
./csref pf4prog.json 6 > pf4prog_ref.jsonl; ./pre solve pf4prog.json pf4prog.sol > /dev/null 2>&1; ./pre dump pf4prog.sol > pf4prog.jsonl; python3 -I $ROOT/tools/refcompare.py pf4prog_ref.jsonl pf4prog.jsonl | tee -a $S
say "7. Stop and resume"
echo '{"players":3,"stack":50,"threads":2,"maxIters":60000}' > r1.json; echo '{"players":3,"stack":50,"threads":2,"maxIters":120000}' > r2.json
./pre solve r1.json r.sol > /dev/null 2>&1; A=$(./pre show r.sol 0 | head -1); ./pre solve r2.json r.sol --resume > r2.log 2>&1; B=$(./pre show r.sol 0 | head -1); say "   after first run: $A; after resume: $B"; grep -c "resumed at" r2.log | sed 's/^/   resume message lines: /' | tee -a $S
say "8. Six-max 100 bb against the Monker 2.5x pack ($DEALS hands dealt, Standard detail)"
echo "{\"players\":6,\"stack\":100,\"limpMode\":0,\"coldCallMask\":8,\"rakePct\":5,\"rakeCap\":0.6,\"flopTurnGroups\":12,\"riverGroups\":20,\"strongSplit\":3,\"threads\":2,\"maxIters\":$DEALS}" > m6.json
./pre solve m6.json m6.sol > m6.log 2>&1; tail -1 m6.log | cut -c1-60 | sed 's/^/   run: /' | tee -a $S; ./pre dump m6.sol 12 > m6.jsonl; MINP=0.004 python3 -I $ROOT/tools/compare.py "$M" m6.jsonl > m6_compare.txt; grep -E "^\(open|^F +HJ|^FF +CO|^FFF +BTN|^FFFF +SB|^FFFFR +BB|^FFFRF +BB|^FFRFF +BB|^RFFFF +BB|^R +HJ|^RFF +BTN|^FFFR +SB|^RFFFFR +UTG|^FFFRFR|spots compared|^line" m6_compare.txt | tee -a $S
say "9. Antes widen ranges: the same game with a 1 bb big blind ante, and with a 0.25 bb ante from everyone ($((DEALS/2)) hands each)"
echo "{\"players\":6,\"stack\":100,\"limpMode\":0,\"coldCallMask\":8,\"anteType\":2,\"ante\":1,\"flopTurnGroups\":12,\"riverGroups\":20,\"strongSplit\":3,\"threads\":2,\"maxIters\":$((DEALS/2))}" > m6bba.json
echo "{\"players\":6,\"stack\":100,\"limpMode\":0,\"coldCallMask\":8,\"anteType\":1,\"ante\":0.25,\"flopTurnGroups\":12,\"riverGroups\":20,\"strongSplit\":3,\"threads\":2,\"maxIters\":$((DEALS/2))}" > m6ante.json
./pre solve m6bba.json m6bba.sol > /dev/null 2>&1; ./pre dump m6bba.sol 5 > m6bba.jsonl; ./pre solve m6ante.json m6ante.sol > /dev/null 2>&1; ./pre dump m6ante.sol 5 > m6ante.jsonl
python3 -I $ROOT/tools/rfi.py "no ante=m6.jsonl" "BB ante 1bb=m6bba.jsonl" "0.25bb ante each=m6ante.jsonl" | tee -a $S
say "10. Threading: checkpoints, counters, continue (4 workers); memory limit; the same under ThreadSanitizer"
$CXX $ROOT/test/thread_stress.cpp -o st || exit 1; $CXX $ROOT/test/memlimit_check.cpp -o ml || exit 1; g++ -O2 -g -fsanitize=thread -std=c++17 -pthread -Wno-array-bounds $ROOT/test/thread_stress.cpp -o st_tsan || exit 1
./st 4 4 | sed 's/^/   /' | tee -a $S; ./st 4 4 0.2 | sed 's/^/   /' | tee -a $S; ./ml | sed 's/^/   /' | tee -a $S
./st_tsan 4 15 > tsan.log 2>&1; say "   ThreadSanitizer reports: $(grep -c 'WARNING: ThreadSanitizer' tsan.log) ($(tail -1 tsan.log))"
say "11. Tournament prizes (ICM)"
$CXX $ROOT/test/icm_ref.cpp -o icmref || exit 1
./pre icmtest | sed 's/^/   /' | tee -a $S; ./pre icmtest numbers > icm_a.txt; ./icmref numbers > icm_b.txt; cmp -s icm_a.txt icm_b.txt && say "   prize shares for five fixed tables: the engine and the reference program print the same numbers (first: $(head -1 icm_a.txt))" || say "   PRIZE SHARES DIFFER between the engine and the reference program"
say "   heads-up 10 bb, prizes 65/35 (must match the chip game: two players left always split the same way)"
echo '{"players":2,"stack":10,"pushFold":1,"rakePct":0,"icm":{"payouts":[65,35]},"threads":2,"maxIters":3000000}' > ih2.json; ./pre solve ih2.json ih2.sol > /dev/null 2>&1; ./pre dump ih2.sol > ih2.jsonl; python3 -I $ROOT/tools/pfcompare.py pf10_ref.txt ih2.jsonl | sed 's/^/   /' | tee -a $S
say "   three players 15 / 8 / 12, winner takes all (must match game 5 solved for chips)"
echo '{"players":3,"stacks":[15,8,12],"pushFold":1,"rakePct":0,"anteType":2,"ante":1,"icm":{"payouts":[100]},"threads":2,"maxIters":4000000}' > iw3.json; ./pre solve iw3.json iw3.sol > /dev/null 2>&1; ./pre dump iw3.sol > iw3.jsonl; python3 -I $ROOT/tools/refcompare.py pf3.jsonl iw3.jsonl | tail -2 | sed 's/^/   /' | tee -a $S
say "   three players 15 / 8 / 12, big blind ante, prizes 50/30/20, against the reference solver"
echo '{"players":3,"stacks":[15,8,12],"pushFold":1,"rakePct":0,"anteType":2,"ante":1,"icm":{"payouts":[50,30,20]},"threads":2,"maxIters":12000000}' > i3.json; ./icmref i3.json 20 > i3_ref.jsonl; ./pre solve i3.json i3.sol > /dev/null 2>&1; ./pre dump i3.sol > i3.jsonl; python3 -I $ROOT/tools/refcompare.py i3_ref.jsonl i3.jsonl | tee -a $S
say "   bubble: four players 9 / 6 / 20 / 12, big blind ante, three places paid 50/30/20, against the reference solver"
echo '{"players":4,"stacks":[9,6,20,12],"pushFold":1,"rakePct":0,"anteType":2,"ante":1,"icm":{"payouts":[50,30,20]},"threads":2,"maxIters":12000000}' > i4.json; ./icmref i4.json 20 > i4_ref.jsonl; ./pre solve i4.json i4.sol > /dev/null 2>&1; ./pre dump i4.sol > i4.jsonl; python3 -I $ROOT/tools/refcompare.py i4_ref.jsonl i4.jsonl | tee -a $S
say "12. Tournament prizes with raise trees"
say "   three players 30 / 16 / 22, two open sizes, 3-bets, limps and all-ins, prizes 50/30/20, no betting after the flop, against the reference solver"
echo '{"players":3,"stacks":[30,16,22],"anteType":2,"ante":1,"rakePct":0,"limpMode":1,"openSizes":[2,2.5],"threeBetIPs":[2.5],"threeBetOOPs":[3],"jamBelow":40,"icm":{"payouts":[50,30,20]},"checkDown":1,"threads":2,"maxIters":24000000}' > m3.json; ./icmref m3.json 80 > m3_ref.jsonl; ./pre solve m3.json m3.sol > /dev/null 2>&1; ./pre dump m3.sol > m3.jsonl; python3 -I $ROOT/tools/refcompare.py m3_ref.jsonl m3.jsonl | tee -a $S
say "   the same table with the postflop model: winner takes all against the chip game (500,000 hands each, one core)"
B='"players":3,"stacks":[30,16,22],"anteType":2,"ante":1,"rakePct":0,"limpMode":1,"openSizes":[2,2.5],"threeBetIPs":[2.5],"threeBetOOPs":[3],"jamBelow":40,"threads":1,"maxIters":500000,"seed":5'
echo "{$B}" > v3c.json; echo "{$B,\"icm\":{\"payouts\":[100]}}" > v3w.json; ./pre solve v3c.json v3c.sol > /dev/null 2>&1; ./pre solve v3w.json v3w.sol > /dev/null 2>&1; ./pre dump v3c.sol > v3c.jsonl; ./pre dump v3w.sol > v3w.jsonl; python3 -I $ROOT/tools/refcompare.py v3c.jsonl v3w.jsonl | awk 'NR<=6 || /weighted/' | tee -a $S
say "13. Knockout bounties (same reference solver, with its own bounty code)"
say "   three players 15 / 8 / 12, prizes 50/30/20, knockout 10 on every head"
echo '{"players":3,"stacks":[15,8,12],"pushFold":1,"rakePct":0,"anteType":2,"ante":1,"icm":{"payouts":[50,30,20]},"bounty":{"type":"ko","head":10},"threads":2,"maxIters":12000000}' > k3.json; ./icmref k3.json 20 > k3_ref.jsonl; ./pre solve k3.json k3.sol > /dev/null 2>&1; ./pre dump k3.sol > k3.jsonl; python3 -I $ROOT/tools/refcompare.py k3_ref.jsonl k3.jsonl | tee -a $S
say "   bubble: four players 9 / 6 / 20 / 12, prizes 50/30/20, progressive knockout with heads 8 / 20 / 5 / 12"
echo '{"players":4,"stacks":[9,6,20,12],"pushFold":1,"rakePct":0,"anteType":2,"ante":1,"icm":{"payouts":[50,30,20]},"bounty":{"type":"pko","heads":[8,20,5,12],"cashShare":0.5},"threads":2,"maxIters":12000000}' > p4.json; ./icmref p4.json 20 > p4_ref.jsonl; ./pre solve p4.json p4.sol > /dev/null 2>&1; ./pre dump p4.sol > p4.jsonl; python3 -I $ROOT/tools/refcompare.py p4_ref.jsonl p4.jsonl | tee -a $S
say "   three players 15 / 8 / 12, prizes 50/30/20, mystery bounty with envelopes 5 x 6, 20 x 2, 100 x 1"
echo '{"players":3,"stacks":[15,8,12],"pushFold":1,"rakePct":0,"anteType":2,"ante":1,"icm":{"payouts":[50,30,20]},"bounty":{"type":"mystery","envelopes":[[5,6],[20,2],[100,1]],"live":1},"threads":2,"maxIters":12000000}' > y3.json; ./icmref y3.json 20 > y3_ref.jsonl; ./pre solve y3.json y3.sol > /dev/null 2>&1; ./pre dump y3.sol > y3.jsonl; python3 -I $ROOT/tools/refcompare.py y3_ref.jsonl y3.jsonl | tee -a $S
say "   how much the knockout changes play: plain prizes against knockout 10 per head (both from the reference solver)"
python3 -I $ROOT/tools/refcompare.py i3_ref.jsonl k3_ref.jsonl | tail -2 | sed 's/^/   /' | tee -a $S
say "14. Looking one hand ahead (test/fgs_check.cpp)"
$CXX $ROOT/test/fgs_check.cpp -o fgscheck || exit 1
echo '{"players":3,"stacks":[15,8,12],"pushFold":1,"rakePct":0,"anteType":2,"ante":1,"icm":{"payouts":[50,30,20]},"threads":2}' > f3.json; ./fgscheck f3.json 2000000 | sed 's/^/   /' | tee -a $S
say "   the same table solved with plain prizes (first) and one hand ahead (second): how much looking ahead changes play"
sed 's/"threads"/"fgs":1,"maxIters":12000000,"threads"/' f3.json > f3f.json; ./pre solve f3f.json f3f.sol > /dev/null 2>&1; ./pre dump f3f.sol > f3f.jsonl; python3 -I $ROOT/tools/refcompare.py i3.jsonl f3f.jsonl | tee -a $S
say "done"
