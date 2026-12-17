PREFLOP SOLVER - desktop app (v1.5)
===================================

A preflop solver for 2 to 9 players with antes, straddles, uneven stacks,
side pots and rake. It works out opening, calling, 3-bet, 4-bet and all-in
ranges for every seat, and shows them as 13x13 charts with the EV of each
action.

New in v1.5: look one hand ahead (Future Game)
----------------------------------------------
- Under Tournament, Prizes: tick "Look one hand ahead". Plain prize values (ICM) treat the chips a hand leaves
  as if the tournament stopped there. With the box ticked the next hand is played first: the blinds move on one
  seat and are posted again, every seat plays push-or-fold at its equilibrium, and only then are the chips turned
  into prize money. A seat about to post the big blind is worth less than its chips say, so it shoves wider now.
- How it runs: every way this hand can end is one "future table". Each is solved once before the main solve
  starts (200,000 hands to solve it and 200,000 to value it). The Solve tab counts them off.
- It needs a tree that ends before the flop: "Push or fold only", or "No betting, check it down". With flop
  betting the box is ignored and the Setup tab says so.
- Time: 3 players push or fold is 21 future tables, about a minute on 2 cores. 6 players is about 1,200 tables
  and 9 players about 1,500; the Setup tab shows the count and a rough time for your core count before you start.
  Trees with more than 8,000 endings are refused.
- It looks one hand ahead, not more. The future hand is always push-or-fold and is valued with plain prizes.
  A seat that goes out moves the big blind on to the next seat still in.
- Works with satellites and bounties. EV is still counted from the plain prize value of the starting stacks.
- With the box off, everything is as in v1.4.
The top of the page should say "v1.5". source\TEST_RESULTS.txt section 14 has the checks.

New in v1.4: satellites and bounties
------------------------------------
- Satellites: under Tournament, type how many seats are to be won in "Satellite: seats to be won". It fills that many
  equal prizes. There is a quick start too (Satellite, 6 left, 3 seats).
- Bounties: a new Bounties box under Tournament, with three kinds.
  Knockout: type the bounty on each head (one number for everyone, or one per seat). Busting a seat pays all of it.
  Progressive: the same, plus the share paid out (50% unless you change it). The rest moves onto the winner's head.
  Mystery: type the envelopes still in the pool as value x count (50 x 12, 200 x 3, 1000 x 1). A knockout is worth
  the average envelope. Untick "Bounties are live now" for the stage before the bounties start.
- Use the same money units for bounties as for the prizes (both in dollars, or both in buy-ins).
- How bounties are valued: a seat's worth is its prize share (ICM) plus its share of the bounty money. Bounty money
  not paid in the hand is split in proportion to chips, the usual simple model. A bounty goes to whoever wins the
  busted seat's last chips; hands that tie share it. Nobody wins a bounty unless they had the seat covered.
- Limits: as before, the seats at the table are every player left. In a progressive knockout, who carries which
  head after the hand is not tracked beyond the total, and the winner keeping their own bounty is not modelled.
- With bounties, EV and the seat percentages are in percent of the prize and bounty money together.
- Games without bounties are valued exactly as in v1.3 (cash games give the same files byte for byte; tournament
  solves differ from run to run by a fraction of a percent, as they did before).
- Bounty solves run about 30% slower than the same table without bounties.
source\TEST_RESULTS.txt section 13 has the checks.

New in v1.3: tournaments (ICM), squid games, charts
--------------------------------------------------
- Squid and stand-up games, vanilla and progressive, with whole sets solved one after another, and a Charts tab.
  Both have their own sections below. Squid games are set up under Cash game, in the Rake box.
- Setup starts with a switch: Cash game or Tournament. Each has its own quick starts.
- The table is drawn on the Setup tab. Type each seat's stack on its seat.
- Tournament: type the prizes, first place first (50, 30, 20), or press one of the prize buttons.
  Every hand is then valued by prize money instead of chips (ICM), so ranges tighten near the bubble.
  Each seat shows the share of the prize pool its stack is worth before the hand.
- Raises: up to 3 open sizes and up to 3 three-bet sizes at once (type "2, 2.5"), plus limps, calls, 4-bets
  and all-in. "Open all-in up to" and "Re-raise all-in up to" set the biggest stack that is offered a shove.
  "Push or fold only" still gives the plain shove charts. Several sizes work in cash games too.
- After the flop: the solver plays the rest of the hand with its simplified model (Quick, Standard, Detailed),
  or pick "No betting, check it down" for the way HRC's basic mode values a call.
- Results: the table shows the line of play, stacks and bets. "Every spot" lists each decision that comes up,
  most frequent first, with a bar of what the seat does there; click one to jump to it.
  Point at a hand for the EV of every action and how much better it is than folding.
- With prizes, EV is in percent of the prize pool: +1.000 means the seat's share grew by one percent of the pool.
- The seats at the table count as every player left in the tournament (final table, sit and go, last table
  of a satellite). Players at other tables are not modelled yet.
- A seat that loses all its chips is out. Two seats out in the same hand: the bigger starting stack finishes higher.
- No rake in tournaments. Games set up the way v1.2 allowed give exactly the same answers as v1.2.
source\TEST_RESULTS.txt sections 11 and 12 have the checks.

New in v1.2
-----------
- Faster with many cores when the tree is small: push or fold went from 79,500 to 116,700 hands a
  second on a 20-core laptop. Six-max cash is unchanged (about 25,000); there the laptop is the limit.
- Results with one core are exactly the same as v1.1. Solves saved by v1 and v1.1 open in v1.2.
THREADING.txt has the measurements. The top of the page should say "v1.2".

New in v1.1
-----------
- "Continue" now works after a solve has run out its time by itself.
  In v1 it did nothing until you pressed Stop first.
- Push or fold games no longer build or load the hand strength tables and
  deal about twice as fast. Their results are unchanged.
- Several workers no longer overwrite each other's work, and the file saved
  every 10 minutes is now one exact moment of the solve.
- The memory limit is kept exactly.
- Solves saved by v1 open in v1.1.
THREADING.txt has the details and the test results. The top of the page
should say "v1.1".

Start it
--------
1. Unzip to a normal folder (for example Documents\PreflopSolver).
2. Double-click PreflopSolver.exe.
   A black window opens and your browser opens the solver.
   If the browser does not open by itself, type the address shown in the
   black window (http://localhost:8778/) into Chrome or Edge.
3. Keep the black window open while a solve runs. Close it to quit.

If Windows shows "Windows protected your PC", choose More info, then
Run anyway. If the program closes at once with an "illegal instruction"
error, use PreflopSolver_oldcpu.exe.

Your first solve
----------------
1. On the Setup tab pick a game at the top: 6-max cash, 6-max with ante,
   6-max straddle, Heads-up, 9-max, or Push or fold.
2. Change anything you want (stack, ante, rake, limps). You can leave the
   rest alone.
3. Pick how long to run and press Solve.
   The very first solve of a game with flops spends about a minute building
   hand strength tables. They are saved next to the program
   (preflop_tables.bin) and reused. Push or fold games do not need them.
4. The Solve tab shows progress. You can open the Results tab while it runs;
   the charts refresh by themselves and get better the longer it runs.

Leaving it overnight
--------------------
1. Setup tab: pick the game, choose "Run for: 8 hours" (or "Until I stop it").
2. Press Solve and leave the black window open. You can close the browser.
3. In Windows, stop the laptop from sleeping: Settings > System > Power >
   Screen and sleep > "When plugged in, put my device to sleep after: Never".
   Keep it plugged in.
4. The solve saves itself every 10 minutes and when it finishes. In the
   morning open http://localhost:8778/ again, or start the program and open
   the solve from the Saved tab.

Reading the results
-------------------
- The row of boxes at the top is the table. The seat with the yellow border
  acts next.
- The big coloured buttons are that seat's choices, with how often each is
  taken. Click one to follow that line. Click any step in the line above to
  go back to it.
- The chart shows every hand. Colours are the same as the buttons: blue fold,
  green call or limp, red raise, dark red all-in. A bar that is only part
  height means only part of that hand is still in the range at this point.
- Point at a hand to see how often it takes each action and the EV of each
  action in big blinds. EV counts from the start of the hand, so a blind
  that folds shows its lost blind (the big blind folding is -1).
- "EV" above the chart writes the best EV in each square.
- "Copy range" next to an action copies that range as text (AA,AKs:0.53,...)
  so you can paste it into the postflop solver, Pio or GTO+.

Setup options
-------------
Ante            None / every player pays / the big blind pays / the button
                pays. The size is in big blinds.
Straddle        The first seat posts 2 bb and acts last before the flop.
Different stack for each seat
                Open it to type a stack per seat. Short all-ins and side pots
                are handled exactly.
Rake            Percent of the pot with a cap in big blinds. "No rake if no
                flop" is the usual cash rule.
Limps           Off / small blind only / everyone.
Who can call a raise
                "Everyone", or "Button and blinds" (the tree most preflop
                packs use; much smaller and faster).
Most callers of one raise
                Caps how many seats may call the same raise. Lower = smaller
                tree. The big blind can always call.
Raise sizes     Open, 3-bet and 4-bet sizes. They start at the sizes of your
                Monker 2.5x pack.
Detail after the flop
                How finely hands are grouped when the solver plays the rest
                of the hand. Quick is fastest. Detailed needs a longer run.
Cores, memory   Defaults use all cores and 60% of memory.

The line under the Solve button says how big the tree is. If it says the tree
is too big, lower "Most callers of one raise", pick "Button and blinds", or
turn limps off.

How long to run
---------------
Each hand dealt improves every seat. On a 2-core test machine a 6-max tree
like the Monker pack reached stable ranges in about 10 minutes (4.5 million
hands). Your laptop has about ten times the cores. As a guide:
  6-max, Button and blinds can call      10 to 20 minutes
  6-max, everyone can call               1 to 2 hours
  6-max with limps for everyone, 9-max   overnight
"Left to gain" on the Solve tab is what one seat could still win by changing
single decisions, in big blinds per 100 hands. It falls as the solve runs.
Under about 0.3 the charts have stopped moving much.

What it is and is not
---------------------
- Preflop: every decision is solved for all 169 starting hands.
- After the flop the solver plays the hand out with a simplified model: hands
  are sorted into strength groups, and each seat can check, bet, call, raise
  or fold on every street. This is the same kind of shortcut MonkerSolver
  uses. It is there to put a fair value on seeing a flop. The app shows
  preflop ranges only; use the postflop solver for flop, turn and river.
- Three or more players: nobody can compute a true exploitability number for
  multiway pots. "Left to gain" is the honest substitute.
- See ACCURACY.txt for how it compares with your Monker pack and with
  independent checks.

Squid and stand-up games
------------------------
Setup tab, Cash game, "Squid or stand-up game" (in the Rake box).

- Penalty: bb per squid, or type the dollars per squid and the big blind in
  dollars and it fills the bb in.
- Vanilla: one squid each. Mark the seats that already have one. The last
  player without a squid pays the penalty to every other player.
- Progressive: set how many squids are in a round, the most one player can
  hold (0 = no limit), how many the first pot is worth, and whether every
  squid pays the same or each extra squid in a stack pays more (1, 3, 6,
  10...). Type how many squids each seat holds. When the squids are gone,
  every player with none pays every holder.
- A pot won when everyone folds earns the squid (win and show). A split pot
  gives nobody the squid unless you tick the box.
- Entering a penalty switches limps on for every seat and the open size
  from 2.5x to 2x (both can be changed back). "Allow all-in as a
  raise size" adds a shove next to every normal raise, which these games
  need at 100 bb.
- Solve a whole set (vanilla): pick how many players are still without a
  squid and press "Solve the set". It solves every way the squids can sit,
  one after another, each for the time under "Run for", and saves each under
  its own name. The page starts each next solve, so leave the page open. If
  you press Stop, the set pauses; "Carry on with the set" moves to the next
  one.

Charts tab
----------
Shows one chart at a time from the solve that is loaded. Pick your seat, the
situation (first in, facing a raise, facing a limp, you raised and face a
3-bet, you limped and face a raise) and who the other player is. "Save these
charts as a file" writes one page with every chart in it that opens anywhere,
phone included.
Situations also include "Facing a raise and a call" and "Facing two limps",
where you pick both other players.

While a solve is running the program asks Windows not to go to sleep (the
screen may still turn off). Sleep is allowed again when the solve ends.

Server batch (Linux): tools/squid_batch.py solves every state of a vanilla
squid game, several solves side by side, and writes one chart browser page
per squid size ("Squid 5 bb charts.html"): tap the seats that already have a
squid, then pick seat and situation. Example, 6-max, three squid sizes:
  python3 tools/squid_batch.py run --squid 3 5 10 --hands 200000000 --jobs 12 --threads 4 --out results
Run the same command again to carry on a stopped batch. "pre charts file.sol"
writes one solve's chart data.

What it assumes: later pots in the round are valued as equally likely to go
to any player who can still take a squid. See ACCURACY.txt, "Squid".

Files
-----
PreflopSolver.exe          the app
PreflopSolver_oldcpu.exe   the same for older processors
solves\                    your saved solves (made on first run)
preflop_tables.bin         hand strength tables (made on first run, about 65 MB)
source\                    all the code, tests and tools
