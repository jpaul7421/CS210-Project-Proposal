#include "report.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <ostream>
#include <stdexcept>
#include <string>

#include "binary_heap.hpp"

namespace sf {

namespace {

constexpr std::size_t kRuleWidth = 96;

std::string rule(char fill = '-') { return std::string(kRuleWidth, fill); }

/// 0.0123 -> "+1.23"
std::string signed_percent(double fraction, int decimals = 2) {
  return std::format("{:+.{}f}", fraction * 100.0, decimals);
}

std::string percent(double fraction, int decimals = 1) {
  return std::format("{:.{}f}", fraction * 100.0, decimals);
}

/// 0.713 -> "71st"
std::string ordinal_percentile(double fraction) {
  const int value = static_cast<int>(std::lround(std::clamp(fraction, 0.0, 1.0) * 100.0));
  const int last_two = value % 100;
  const char* suffix = "th";
  if (last_two < 11 || last_two > 13) {
    switch (value % 10) {
      case 1: suffix = "st"; break;
      case 2: suffix = "nd"; break;
      case 3: suffix = "rd"; break;
      default: break;
    }
  }
  return std::format("{}{}", value, suffix);
}

const char* call_name(int direction) {
  return direction > 0 ? "LONG" : (direction < 0 ? "SHORT" : "FLAT");
}

std::string path_text(const LeadLagGraph& graph, const DynArray<std::size_t>& path) {
  std::string out;
  for (std::size_t i = 0; i < path.size(); ++i) {
    if (i > 0) out += " -> ";
    out += graph.name(path[i]);
  }
  return out;
}

std::string summary_text(const RegimeSummary& summary) {
  if (summary.count == 0) return "no setups";
  return std::format("{:>4} setups | win {:>5}% | avg {:>6}% | best {:>6}% | worst {:>6}%",
                     summary.count, percent(summary.win_rate()),
                     signed_percent(summary.mean_return), signed_percent(summary.best),
                     signed_percent(summary.worst));
}

void print_walk_forward_block(std::ostream& out, std::string_view ticker,
                              const WalkForwardReport& wf, int horizon) {
  out << std::format(
      " Walk-forward check for {} (out of sample from {}, {} matured bars, +{}d calls)\n", ticker,
      wf.oos_start.empty() ? "n/a" : wf.oos_start, wf.oos_bars, horizon);
  if (wf.pattern_only.calls == 0) {
    out << "   no out-of-sample calls yet (signatures have too little history)\n";
    return;
  }
  const auto line = [&](std::string_view label, const WalkForwardStats& stats) {
    out << std::format("   {:<16} {:>4} calls | hit rate {:>5}% | avg signed return {:>6}%\n", label,
                       stats.calls, percent(stats.hit_rate()),
                       signed_percent(stats.mean_signed_return()));
  };
  line("pattern only", wf.pattern_only);
  line("pattern + peers", wf.with_peers);
  line("always long", wf.always_long);
}

void print_peer_parts(std::ostream& out, const LeadLagGraph& graph, const PeerBoost& boost) {
  for (const PeerContribution& part : boost.parts) {
    out << std::format("   {:<24} lag {}d | strength {:+.2f} | leader move {:>6}% | boost {:>6}%\n",
                       path_text(graph, part.path), part.lag_days, part.strength,
                       signed_percent(part.leader_move), signed_percent(part.contribution));
  }
}

}  // namespace

void print_signal_table(std::ostream& out, const DynArray<Signal>& signals, bool with_ticker) {
  std::size_t width = 24;
  for (const Signal& signal : signals) width = std::max(width, signal.signature.size());

  const std::string ticker_header = with_ticker ? std::format("{:<6} ", "Ticker") : "";
  const std::string header =
      std::format("  {:>2}  {}{:<{}}  {:>1}  {:>7}  {:>6}  {:>8}  {:>7}  {:>7}  {:>5}  {}", "#",
                  ticker_header, "Signal", width, "k", "Matches", "Win %", "ExpRet %", "Peer %",
                  "Fcst %", "Conv", "Call");
  const std::string line(header.size(), '-');
  out << line << '\n' << header << '\n' << line << '\n';

  std::size_t rank = 0;
  for (const Signal& signal : signals) {
    const std::string ticker = with_ticker ? std::format("{:<6} ", signal.ticker) : "";
    out << std::format("  {:>2}  {}{:<{}}  {:>1}  {:>7}  {:>6}  {:>8}  {:>7}  {:>7}  {:>5.2f}  {}\n",
                       ++rank, ticker, signal.signature, width, signal.candles, signal.matches,
                       percent(signal.win_rate), signed_percent(signal.expected_return),
                       signed_percent(signal.peer_boost), signed_percent(signal.forecast),
                       signal.conviction, call_name(signal.direction()));
  }
  out << line << '\n';
}

void print_forecast(std::ostream& out, Forecaster& forecaster, const ForecastParams& params) {
  const ForecastReport report = forecaster.forecast(params);
  const BarFeatures& f = report.features;
  const Universe& universe = forecaster.universe();

  std::string tickers;
  for (std::size_t i = 0; i < universe.size(); ++i) {
    if (i > 0) tickers += ' ';
    tickers += universe.at(i).ticker;
  }

  out << rule('=') << '\n'
      << std::format(" signal-forecaster | {} | horizon +{}d | as of {} | close {:.2f}\n",
                     params.ticker, params.horizon, report.as_of, report.last_close)
      << rule('=') << '\n';
  out << std::format(" Universe   {}  ({} bars for {}, {} .. {})\n", tickers, report.bars,
                     params.ticker, report.first_date, report.as_of);
  out << std::format(" Regime     realized vol {}% ({} pct) | volume {:.2f}x avg ({} pct)\n",
                     percent(f.realized_vol), ordinal_percentile(report.volatility_percentile),
                     f.volume_ratio, ordinal_percentile(report.volume_percentile));

  std::string breakout;
  if (f.high_span > 1) breakout = std::format(" | {}-bar high", f.high_span);
  if (f.low_span > 1) breakout = std::format(" | {}-bar low", f.low_span);
  out << std::format(" Levels     support {:.2f} | resistance {:.2f} ({}-bar window){}\n", f.support,
                     f.resistance, forecaster.config().features.window, breakout);
  out << std::format(" Baseline   {} setups | win {}% | avg {}% per {}d\n", report.baseline_count,
                     percent(report.baseline_win_rate), signed_percent(report.baseline_mean),
                     params.horizon);
  out << std::format(" Similar vol ({}% .. {}%): {} setups | win {}% | avg {}%\n",
                     percent(report.band_low), percent(report.band_high),
                     report.similar_volatility.count, percent(report.similar_volatility.win_rate()),
                     signed_percent(report.similar_volatility.mean_return));

  out << std::format("\n Top-{} signals active on {} (ranked by conviction)\n", params.top_k,
                     report.as_of);
  if (report.signals.empty()) {
    out << std::format("   none: no active signature has {} or more historical matches\n",
                       params.min_matches);
  } else {
    print_signal_table(out, report.signals, false);
  }
  out << std::format("   {} active signatures, {} skipped with fewer than {} matches\n",
                     report.active_signatures, report.thin_signatures, params.min_matches);

  out << std::format("\n Peer-graph boost for {}: {}% over +{}d\n", params.ticker,
                     signed_percent(report.peer_boost.total), params.horizon);
  if (report.peer_boost.parts.empty()) {
    out << "   no ticker leads it strongly enough\n";
  } else {
    print_peer_parts(out, forecaster.peers().graph(), report.peer_boost);
  }

  out << '\n';
  print_walk_forward_block(out, params.ticker, report.walk_forward, params.horizon);
  out << rule('=') << '\n';
}

void print_universe_scan(std::ostream& out, Forecaster& forecaster, const ForecastParams& params) {
  const DynArray<Signal> signals = forecaster.scan_universe(params);
  out << std::format(" Universe scan: top-{} active signals over +{}d (min {} matches)\n",
                     params.top_k, params.horizon, params.min_matches);
  if (signals.empty()) {
    out << "   none: no active signature has enough historical matches\n";
    return;
  }
  print_signal_table(out, signals, true);
}

void print_regime(std::ostream& out, Forecaster& forecaster, const ForecastParams& params,
                  RegimeAxis axis, const std::optional<RegimeRange>& range) {
  const TickerModel& model = forecaster.model(params);
  const bool is_vol = axis == RegimeAxis::Volatility;
  const RegimeBST& tree = is_vol ? model.volatility_index() : model.volume_index();
  // Volatility is stored as a fraction but shown (and typed) in percent.
  const double scale = is_vol ? 100.0 : 1.0;
  const char* unit = is_vol ? "%" : "x";
  const auto shown = [&](double key) { return std::format("{:.2f}{}", key * scale, unit); };

  out << std::format(" {} regime index for {} (+{}d outcomes): {} setups, tree height {}\n",
                     is_vol ? "Volatility" : "Volume", params.ticker, params.horizon, tree.size(),
                     tree.height());
  if (tree.empty()) {
    out << "   no matured setups yet\n";
    return;
  }

  const double current =
      is_vol ? model.latest().features.realized_vol : model.latest().features.volume_ratio;
  out << std::format("   now: {} = {} percentile of history ({} .. {})\n", shown(current),
                     ordinal_percentile(tree.percentile(current)), shown(*tree.min_key()),
                     shown(*tree.max_key()));

  // Quartile buckets: boundaries by rank (select), contents by range query.
  out << "   by quartile:\n";
  const std::size_t n = tree.size();
  double low = *tree.min_key();
  for (int quartile = 1; quartile <= 4; ++quartile) {
    const bool last = quartile == 4;
    const double boundary =
        last ? *tree.max_key() : tree.select(n * static_cast<std::size_t>(quartile) / 4)->key;
    // Upper bounds are exclusive except for the last bucket.
    const double high =
        last ? boundary : std::nextafter(boundary, -std::numeric_limits<double>::infinity());
    out << std::format("     Q{} {:>8} .. {:<8} {}\n", quartile, shown(low), shown(boundary),
                       summary_text(tree.summarize(low, high)));
    low = boundary;
  }

  double query_low = 0.0;
  double query_high = 0.0;
  if (range) {
    if (!(range->low <= range->high)) throw std::invalid_argument("regime range: LO must be <= HI");
    query_low = range->low / scale;
    query_high = range->high / scale;
  } else {
    const double band = forecaster.config().regime_band;
    query_low = current * (1.0 - band);
    query_high = current * (1.0 + band);
  }
  out << std::format("   range query {} .. {}{}:\n     {}\n", shown(query_low), shown(query_high),
                     range ? "" : " (around now)",
                     summary_text(tree.summarize(query_low, query_high)));
}

void print_peers(std::ostream& out, Forecaster& forecaster, const ForecastParams& params) {
  const TickerModel& model = forecaster.model(params);
  const PeerModel& peers = forecaster.peers();
  const LeadLagGraph& graph = peers.graph();
  const PeerConfig& config = forecaster.config().peers;

  out << std::format(
      " Lead-lag graph: {} tickers, {} edges (lags 1-{}d, |corr| >= {:.1f} standard errors, "
      "{} aligned days)\n",
      graph.node_count(), graph.edge_count(), config.max_lag, config.significance_z,
      peers.fit_rows());

  // List edges strongest first by draining a max-heap.
  struct EdgeRow {
    std::size_t from;
    LeadLagEdge edge;
  };
  struct Stronger {
    bool operator()(const EdgeRow& a, const EdgeRow& b) const noexcept {
      return std::fabs(a.edge.correlation) > std::fabs(b.edge.correlation);
    }
  };
  BinaryHeap<EdgeRow, Stronger> edges;
  for (std::size_t from = 0; from < graph.node_count(); ++from) {
    for (const LeadLagEdge& edge : graph.edges_from(from)) edges.push(EdgeRow{from, edge});
  }
  if (edges.empty()) out << "   (no edges)\n";
  while (!edges.empty()) {
    const EdgeRow row = edges.pop();
    out << std::format("   {:<5} -> {:<5} lag {}d | corr {:+.2f} | beta {:+.2f}\n",
                       graph.name(row.from), graph.name(row.edge.to), row.edge.lag_days,
                       row.edge.correlation, row.edge.beta);
  }

  const std::optional<std::size_t> node = graph.find(params.ticker);
  if (!node) return;

  const PeerBoost boost = forecaster.live_boost(model);
  out << std::format("\n Who {} follows (Dijkstra strongest paths, up to {} hops):\n", params.ticker,
                     config.max_hops);
  if (boost.parts.empty()) {
    out << "   nobody\n";
  } else {
    print_peer_parts(out, graph, boost);
  }
  out << std::format("   => peer boost {}% over +{}d\n", signed_percent(boost.total),
                     params.horizon);

  out << std::format("\n Who {} leads (BFS tiers):\n", params.ticker);
  const DynArray<int> hops = graph.bfs_hops(*node);
  int deepest = 0;
  for (const int h : hops) deepest = std::max(deepest, h);
  if (deepest == 0) out << "   nobody\n";
  for (int tier = 1; tier <= deepest; ++tier) {
    std::string names;
    for (std::size_t i = 0; i < hops.size(); ++i) {
      if (hops[i] != tier) continue;
      if (!names.empty()) names += ", ";
      names += graph.name(i);
    }
    out << std::format("   hop {}: {}\n", tier, names);
  }
}

void print_pattern(std::ostream& out, Forecaster& forecaster, const ForecastParams& params,
                   std::string_view signature) {
  const TickerModel& model = forecaster.model(params);
  const PatternStats* stats = model.patterns().find(signature);
  if (stats == nullptr) {
    out << std::format(" {} has no matured occurrence of '{}' at +{}d\n", params.ticker, signature,
                       params.horizon);
    return;
  }
  const Score score =
      score_pattern(*stats, model.baseline(), 0.0, forecaster.config().prior_strength);
  out << std::format(" {} on {} (+{}d): {}-candle signature\n", signature, params.ticker,
                     params.horizon, stats->candles());
  out << std::format("   matches {} | win {}% | expected {}% | stdev {}% | best {}% | worst {}%\n",
                     stats->count(), percent(stats->win_rate()), signed_percent(stats->mean()),
                     percent(stats->stddev(), 2), signed_percent(stats->best()),
                     signed_percent(stats->worst()));
  out << std::format("   shrunk forecast {}% | conviction {:.2f} | baseline {}%\n",
                     signed_percent(score.forecast), score.conviction,
                     signed_percent(model.baseline().mean()));

  const DynArray<Occurrence>& occurrences = stats->occurrences();
  const std::size_t shown = std::min<std::size_t>(5, occurrences.size());
  out << std::format("   last {} occurrences:\n", shown);
  for (std::size_t i = occurrences.size() - shown; i < occurrences.size(); ++i) {
    out << std::format("     {}  bar {:>4}  {:>7}%\n", occurrences[i].date,
                       occurrences[i].bar_index, signed_percent(occurrences[i].forward_return));
  }
}

void print_top_patterns(std::ostream& out, Forecaster& forecaster, const ForecastParams& params,
                        std::size_t count) {
  const TickerModel& model = forecaster.model(params);
  const DynArray<Signal> signals = forecaster.top_patterns(params, count);
  const PatternHashMap& patterns = model.patterns();
  out << std::format(
      " Top-{} historical signatures for {} (+{}d, min {} matches, no peer boost)\n", count,
      params.ticker, params.horizon, params.min_matches);
  out << std::format(
      "   hash table: {} signatures in {} buckets (load {:.2f}, longest chain {})\n",
      patterns.size(), patterns.bucket_count(), patterns.load_factor(),
      patterns.max_chain_length());
  if (signals.empty()) {
    out << "   none with enough matches\n";
    return;
  }
  print_signal_table(out, signals, false);
}

void print_walk_forward(std::ostream& out, Forecaster& forecaster, const ForecastParams& params) {
  const TickerModel& model = forecaster.model(params);
  print_walk_forward_block(out, params.ticker, model.walk_forward(), params.horizon);
}

void print_params(std::ostream& out, const ForecastParams& params) {
  out << std::format(" ticker={} horizon={} top-k={} min-matches={}\n", params.ticker,
                     params.horizon, params.top_k, params.min_matches);
}

}  // namespace sf
