#pragma once

#include <cstddef>
#include <iosfwd>
#include <optional>
#include <string_view>

#include "config.hpp"
#include "dyn_array.hpp"
#include "forecaster.hpp"
#include "signal_max_heap.hpp"

namespace sf {

/// Which regime index a `regime` query runs against.
enum class RegimeAxis { Volatility, Volume };

/// A user-supplied [low, high] range for a regime query, in display units
/// (annualised vol in percent, or volume as a multiple of its average).
struct RegimeRange {
  double low = 0.0;
  double high = 0.0;
};

/// Text renderers for the CLI. Each writes a self-contained block to `out`
/// and may throw std::invalid_argument for bad parameters.

/// Full single-ticker forecast: context, ranked signal table, peer boost and
/// walk-forward scorecard.
void print_forecast(std::ostream& out, Forecaster& forecaster, const ForecastParams& params);

/// Top-k active signals across the whole universe.
void print_universe_scan(std::ostream& out, Forecaster& forecaster, const ForecastParams& params);

/// Ranked signal table. `with_ticker` adds a ticker column.
void print_signal_table(std::ostream& out, const DynArray<Signal>& signals, bool with_ticker);

/// Regime percentile, quartile breakdown and a range query on one axis.
void print_regime(std::ostream& out, Forecaster& forecaster, const ForecastParams& params,
                  RegimeAxis axis, const std::optional<RegimeRange>& range);

/// Lead-lag graph, who the ticker follows (Dijkstra) and leads (BFS).
void print_peers(std::ostream& out, Forecaster& forecaster, const ForecastParams& params);

/// Statistics and most recent matches of one signature.
void print_pattern(std::ostream& out, Forecaster& forecaster, const ForecastParams& params,
                   std::string_view signature);

/// The ticker's best signatures over all history.
void print_top_patterns(std::ostream& out, Forecaster& forecaster, const ForecastParams& params,
                        std::size_t count);

/// Walk-forward out-of-sample scorecard.
void print_walk_forward(std::ostream& out, Forecaster& forecaster, const ForecastParams& params);

void print_params(std::ostream& out, const ForecastParams& params);

}  // namespace sf
