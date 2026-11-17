#pragma once

#include <cstddef>
#include <string>

namespace sf {

/// Look-back windows of the streaming feature engine.
struct FeatureConfig {
  std::size_t window = 20;      ///< Bars for average volume, realised vol, support/resistance.
  std::size_t atr_window = 14;  ///< Bars for the average true range.
};

/// Thresholds that discretise candles into signature tokens.
struct EncoderConfig {
  double doji_body_fraction = 0.10;  ///< |body| <= this share of the range -> DOJI.
  double long_wick_ratio = 2.0;      ///< Dominant wick >= this multiple of the body -> HAMMER / STAR.
  double short_wick_ratio = 0.5;     ///< ...while the opposite wick stays below this multiple.
  double big_body_atr = 1.0;         ///< |body| >= this multiple of ATR -> BIG_UP / BIG_DN.
  double volume_spike = 1.5;         ///< Volume >= this multiple of its average -> VOL_SPIKE.
  double volume_dry = 0.7;           ///< Volume <= this multiple of its average -> VOL_DRY.
  std::size_t breakout_span = 20;    ///< New high/low over more than this many bars -> BREAKOUT / BREAKDOWN.
};

/// How the lead-lag graph is estimated and used.
struct PeerConfig {
  int max_lag = 3;                ///< Largest lead (in sessions) tested per ticker pair.
  double min_abs_corr = 0.10;     ///< Edges weaker than this are never kept.
  double significance_z = 3.0;    ///< ...nor are edges under this many standard errors (1/sqrt(n)).
  int max_hops = 2;               ///< Longest propagation chain that may contribute a boost.
  std::size_t min_samples = 40;   ///< Fewest aligned observations needed to estimate an edge.
};

/// Engine-wide settings that stay fixed for a session.
struct EngineConfig {
  FeatureConfig features;
  EncoderConfig encoder;
  PeerConfig peers;
  double train_fraction = 0.6;  ///< Share of history before the out-of-sample walk-forward segment.
  double prior_strength = 8.0;  ///< Pseudo-observations pulling a pattern's mean toward the baseline.
  double regime_band = 0.20;    ///< "Similar volatility" = within +/- this fraction of the current level.
};

/// User-tunable forecast parameters (flags and REPL `set`; snapshots of this
/// struct are what `undo` rolls back).
struct ForecastParams {
  std::string ticker;
  int horizon = 5;              ///< Forecast horizon in trading days.
  std::size_t top_k = 5;        ///< Signals to show.
  std::size_t min_matches = 8;  ///< Fewest historical matches for a signature to be trusted.

  friend bool operator==(const ForecastParams&, const ForecastParams&) = default;
};

inline constexpr int kMaxHorizon = 60;

}  // namespace sf
