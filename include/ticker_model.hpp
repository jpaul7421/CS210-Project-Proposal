#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "config.hpp"
#include "dyn_array.hpp"
#include "features.hpp"
#include "pattern_encoder.hpp"
#include "pattern_hash_map.hpp"
#include "peer_model.hpp"
#include "regime_bst.hpp"
#include "signal_max_heap.hpp"
#include "universe.hpp"

namespace sf {

/// Scorecard for one way of making directional calls out of sample.
struct WalkForwardStats {
  std::size_t calls = 0;
  std::size_t hits = 0;
  double signed_return_sum = 0.0;

  /// `call` is +1 (long) or -1 (short); `realized` is the forward return.
  void add(int call, double realized) noexcept;
  [[nodiscard]] double hit_rate() const noexcept;
  [[nodiscard]] double mean_signed_return() const noexcept;
};

struct WalkForwardReport {
  std::string oos_start;        ///< First out-of-sample trading date.
  std::size_t oos_bars = 0;     ///< Out-of-sample bars whose outcome has matured.
  WalkForwardStats pattern_only;
  WalkForwardStats with_peers;  ///< Same calls after adding the peer boost.
  WalkForwardStats always_long; ///< Benchmark on the same bars.
};

/// Everything known about one bar at its close.
struct BarSnapshot {
  std::size_t index = 0;
  Candle candle;
  BarFeatures features;
  DynArray<Signature> signatures;
};

/// The numeric core of a signal: the pattern's mean is shrunk toward the
/// ticker's baseline with `prior_strength` pseudo-observations, the peer
/// boost is added, and conviction is |forecast| measured in standard errors.
struct Score {
  double forecast = 0.0;
  double conviction = 0.0;
};

[[nodiscard]] Score score_pattern(const PatternStats& pattern, const PatternStats& baseline,
                                  double peer_boost, double prior_strength) noexcept;

[[nodiscard]] Signal make_signal(std::string_view ticker, std::string_view signature,
                                 const PatternStats& pattern, const PatternStats& baseline,
                                 double peer_boost, double prior_strength);

/// Per-ticker pattern model for one forecast horizon, trained in a single
/// chronological pass with no look-ahead:
///
///   for each bar t (walking the CandleList):
///     1. the setup from bar t - h matures - its outcome close[t]/close[t-h]-1
///        is now known - and is recorded in the PatternHashMap (per
///        signature) and both RegimeBSTs (by volatility and by volume);
///     2. bar t is encoded into signatures and, if t is out of sample, a call
///        is made from the statistics as they stand, to be scored at t + h;
///     3. the new setup joins a length-h deque of pending setups.
///
/// The last bar's setup never matures; it is the "live" one being forecast.
class TickerModel {
 public:
  /// `oos_start_date`: first date scored out of sample (empty = derive from
  /// `config.train_fraction` of this ticker's own bars). `panel` and
  /// `walk_forward_peers` may be null, which disables the with-peers track.
  /// Throws std::runtime_error if the series is too short to train on.
  TickerModel(const TickerSeries& series, std::size_t ticker_index, int horizon,
              std::size_t min_matches, const EngineConfig& config,
              std::string_view oos_start_date, const ReturnPanel* panel,
              const PeerModel* walk_forward_peers);

  [[nodiscard]] const std::string& ticker() const noexcept { return series_->ticker; }
  [[nodiscard]] const CandleList& bars() const noexcept { return series_->bars; }
  [[nodiscard]] int horizon() const noexcept { return horizon_; }
  [[nodiscard]] std::size_t min_matches() const noexcept { return min_matches_; }

  [[nodiscard]] const PatternHashMap& patterns() const noexcept { return patterns_; }
  [[nodiscard]] const PatternStats& baseline() const noexcept { return baseline_; }
  [[nodiscard]] const RegimeBST& volatility_index() const noexcept { return volatility_index_; }
  [[nodiscard]] const RegimeBST& volume_index() const noexcept { return volume_index_; }
  [[nodiscard]] const BarSnapshot& latest() const noexcept { return latest_; }
  [[nodiscard]] const WalkForwardReport& walk_forward() const noexcept { return walk_forward_; }

 private:
  struct PendingSetup {
    CandleList::ConstIterator bar;
    std::size_t index = 0;
    BarFeatures features;
    DynArray<Signature> signatures;
    bool out_of_sample = false;
    int pattern_call = 0;  // 0 = no eligible signature at the time
    int peer_call = 0;
  };

  void train(std::string_view oos_start_date, const ReturnPanel* panel,
             const PeerModel* walk_forward_peers);
  void settle(const PendingSetup& setup);
  [[nodiscard]] int best_call(const DynArray<Signature>& signatures, double peer_boost) const;

  const TickerSeries* series_;
  std::size_t ticker_index_;
  int horizon_;
  std::size_t min_matches_;
  EngineConfig config_;

  PatternHashMap patterns_;
  PatternStats baseline_;
  RegimeBST volatility_index_;
  RegimeBST volume_index_;
  BarSnapshot latest_;
  WalkForwardReport walk_forward_;
};

}  // namespace sf
