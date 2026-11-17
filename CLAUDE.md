# CLAUDE.md

signal-forecaster: a C++20 CLI that forecasts short-horizon returns from
candlestick-pattern history and cross-ticker lead-lag, built on five
hand-written data structures (CS 210 project). User-facing documentation and
the proposal summary are in `README.md`.

## Commands

```bash
make            # sanitized ./signal-forecaster (ASan + UBSan, -Werror)
make test       # build + run tests/test_all.cpp under ASan/UBSan/LSan
make check      # test + sample forecast + scripted REPL session, all sanitized
make release    # optimised ./signal-forecaster-release
make data       # regenerate data/*.csv (deterministic; output must not change)
make clean
```

```bash
./signal-forecaster --ticker NVDA --horizon 5 --top-k 5
```

```bash
printf 'scan all\nregime\npeers AMD\nset horizon 3\nundo\nquit\n' | ./signal-forecaster -i
```

Tests read `data/` relative to the working directory, so run them from the repo
root (or set `SF_DATA_DIR`). There is no way to run a single test; the whole
suite takes about a second.

Compiler flags are fixed in the `Makefile`:
`-std=c++20 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined`.
A change is not done until `make test` and `make check` are clean.

## Layout

```
include/   headers; templates are header-only
src/       one .cpp per non-template header, plus main.cpp
tests/     test_all.cpp (framework + all tests in one file)
tools/     generate_data.cpp (writes data/)
data/      AAPL AMD MSFT NVDA SPY .csv, 500 rows each, simulated
```

### Data structures (the graded part)

| Structure | File | Notes |
| --- | --- | --- |
| `DynArray<T>` | `dyn_array.hpp` | Growable array on raw storage; the stand-in for `std::vector` |
| `CandleList` | `candle_list.hpp/.cpp` | Doubly linked list of bars; optional `max_size` evicts the oldest; `forward_return(it, h)` |
| `SlidingWindowDeque<T>` | `sliding_window_deque.hpp` | Ring-buffer deque; `window` > 0 makes pushes evict. Same header: `RollingExtremum` (monotonic deque), `RollingStat` |
| `PatternStack<T>`, `SwingTracker` | `pattern_stack.hpp` | Stack; monotonic-stack span / breakout detector |
| `ChainedHashMap<V>` | `hash_map.hpp` | String keys, separate chaining, FNV-1a, doubles at load 0.75; nodes never move |
| `PatternHashMap`, `PatternStats` | `pattern_hash_map.hpp/.cpp` | Signature → occurrences + win rate / mean / stdev |
| `RegimeBST` | `regime_bst.hpp/.cpp` | AVL tree with subtree sizes; duplicates allowed; range, rank, select |
| `BinaryHeap<T, Outranks>` | `binary_heap.hpp` | Shared by `SignalMaxHeap` and Dijkstra |
| `SignalMaxHeap`, `Signal` | `signal_max_heap.hpp/.cpp` | Ranks signals by conviction |
| `LeadLagGraph`, `PathTree` | `lead_lag_graph.hpp/.cpp` | Adjacency lists; `bfs_hops`, `strongest_paths` (Dijkstra on −ln\|corr\|) |

### Application

| File | Role |
| --- | --- |
| `config.hpp` | All tunables: `FeatureConfig`, `EncoderConfig`, `PeerConfig`, `EngineConfig`, `ForecastParams` |
| `csv_loader` | Strict CSV parsing; `CsvError` carries `file:line` |
| `universe` | `Universe` (tickers) and `ReturnPanel` (returns on dates all tickers share) |
| `features` | `FeatureEngine`: streaming per-bar context (ATR, volume ratio, realised vol, support/resistance, swing spans) |
| `pattern_encoder` | Candles + features → signatures at k = 1, 2, 3 |
| `ticker_model` | `TickerModel`: single-pass walk-forward training; `score_pattern` |
| `peer_model` | `PeerModel`: fits the graph, computes the peer boost |
| `forecaster` | `Forecaster`: facade; owns universe, panel, peer models, model cache |
| `report` | All text rendering |
| `repl` | Interactive loop; `set` pushes old params on a `PatternStack`, `undo` pops |
| `cli`, `main` | Flag parsing, exit codes (0 ok, 1 runtime error, 2 usage error) |

## Rules to keep

- **No STL containers in the data structures.** `include/` and the structure
  `.cpp` files use `DynArray` and each other, never `std::vector`, `std::list`,
  `std::deque`, `std::stack`, `std::map`, `std::unordered_map` or
  `std::priority_queue`. `std::string`, `std::optional`, `<algorithm>` min/max
  and smart pointers are fine. Tests may use STL containers as reference models.
- **No look-ahead.** In `TickerModel::train` a setup is recorded only in
  `settle`, when the bar `horizon` sessions later has arrived, and that happens
  before the current bar is scored. Features use the windows as they stood
  before the current bar. The walk-forward peer model is fitted on rows before
  the out-of-sample cutoff. `ticker_model_longer_history_only_adds_outcomes`
  guards this; keep it passing.
- **Signature text is an interface.** Tests, the REPL `pattern` command and the
  README refer to names like `BULL_ENGULF_VOL_SPIKE`. Multi-candle sequences use
  direction only (`UP`, `DN`, `DOJI`) on purpose, to keep keys populated.
- **`data/` is generated.** Change `tools/generate_data.cpp`, run `make data`,
  and commit the CSVs with it. Tests assert on the bundled data (500 bars, last
  date 2026-11-13, the four planted lead-lag edges), so a generator change may
  need test updates. The data is simulated; never describe results on it as
  evidence about real markets.
- Errors the user can cause throw `std::invalid_argument` (bad parameters) or
  `std::runtime_error` / `CsvError` (bad data); the REPL reports them and keeps
  going. Container misuse throws `std::out_of_range`.
- Style: 2-space indent, 100-column lines, `snake_case` functions and
  variables, `PascalCase` types, trailing underscore on members, everything in
  namespace `sf`.
