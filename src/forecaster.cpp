#include "forecaster.hpp"

#include <algorithm>
#include <format>
#include <stdexcept>

namespace sf {

namespace {

std::size_t cutoff_row_for(const ReturnPanel& panel, double train_fraction) {
  if (panel.rows() == 0) return 0;
  const auto row = static_cast<std::size_t>(train_fraction * static_cast<double>(panel.rows()));
  return std::min(row, panel.rows() - 1);
}

}  // namespace

Forecaster::Forecaster(Universe universe, const EngineConfig& config)
    : universe_(std::move(universe)),
      config_(config),
      panel_(universe_),
      cutoff_row_(cutoff_row_for(panel_, config_.train_fraction)),
      live_peers_(universe_, panel_, panel_.rows(), config_.peers),
      train_peers_(universe_, panel_, cutoff_row_, config_.peers) {
  if (universe_.size() == 0) throw std::invalid_argument("Forecaster: the universe is empty");
  if (!(config_.train_fraction > 0.0 && config_.train_fraction < 1.0)) {
    throw std::invalid_argument("EngineConfig: train_fraction must be between 0 and 1");
  }
  for (std::size_t i = 0; i < universe_.size(); ++i) models_.emplace_back(nullptr);
}

std::string Forecaster::default_ticker() const {
  return universe_.index_of("NVDA") ? std::string("NVDA") : universe_.at(0).ticker;
}

void Forecaster::validate(const ForecastParams& params) const {
  require_ticker(params.ticker);
  if (params.horizon < 1 || params.horizon > kMaxHorizon) {
    throw std::invalid_argument(std::format("horizon must be between 1 and {} days", kMaxHorizon));
  }
  if (params.top_k == 0) throw std::invalid_argument("top-k must be at least 1");
  if (params.min_matches == 0) throw std::invalid_argument("min-matches must be at least 1");
}

std::size_t Forecaster::require_ticker(const std::string& ticker) const {
  if (const auto index = universe_.index_of(ticker)) return *index;
  std::string known;
  for (std::size_t i = 0; i < universe_.size(); ++i) {
    if (i > 0) known += ", ";
    known += universe_.at(i).ticker;
  }
  throw std::invalid_argument(std::format("unknown ticker '{}' (loaded: {})", ticker, known));
}

const TickerModel& Forecaster::model(const ForecastParams& params) {
  validate(params);
  return model_for(require_ticker(params.ticker), params);
}

const TickerModel& Forecaster::model_for(std::size_t ticker_index, const ForecastParams& params) {
  // Outcomes depend on the horizon and the walk-forward calls on min_matches,
  // so changing either invalidates every cached model.
  if (params.horizon != cached_horizon_ || params.min_matches != cached_min_matches_) {
    for (std::unique_ptr<TickerModel>& cached : models_) cached.reset();
    cached_horizon_ = params.horizon;
    cached_min_matches_ = params.min_matches;
  }
  std::unique_ptr<TickerModel>& slot = models_[ticker_index];
  if (!slot) {
    const std::string_view oos_start =
        panel_.rows() > 0 ? std::string_view(panel_.date(cutoff_row_)) : std::string_view();
    slot = std::make_unique<TickerModel>(universe_.at(ticker_index), ticker_index, params.horizon,
                                         params.min_matches, config_, oos_start, &panel_,
                                         &train_peers_);
  }
  return *slot;
}

PeerBoost Forecaster::live_boost(const TickerModel& model) const {
  const auto ticker_index = universe_.index_of(model.ticker());
  const auto row = panel_.row_of(model.latest().candle.date);
  if (!ticker_index || !row) return {};
  return live_peers_.boost(*ticker_index, *row, model.horizon());
}

void Forecaster::collect_active(const TickerModel& model, double peer_boost,
                                const ForecastParams& params, SignalMaxHeap& heap,
                                std::size_t* active, std::size_t* thin) const {
  for (const Signature& signature : model.latest().signatures) {
    if (active != nullptr) ++*active;
    const PatternStats* stats = model.patterns().find(signature.text);
    if (stats == nullptr || stats->count() < params.min_matches) {
      if (thin != nullptr) ++*thin;
      continue;
    }
    heap.push(make_signal(model.ticker(), signature.text, *stats, model.baseline(), peer_boost,
                          config_.prior_strength));
  }
}

ForecastReport Forecaster::forecast(const ForecastParams& params) {
  const TickerModel& trained = model(params);
  const BarSnapshot& latest = trained.latest();

  ForecastReport report;
  report.params = params;
  report.first_date = trained.bars().front().date;
  report.as_of = latest.candle.date;
  report.last_close = latest.candle.close;
  report.bars = trained.bars().size();
  report.features = latest.features;

  const double vol = latest.features.realized_vol;
  report.volatility_percentile = trained.volatility_index().percentile(vol);
  report.volume_percentile = trained.volume_index().percentile(latest.features.volume_ratio);
  report.band_low = vol * (1.0 - config_.regime_band);
  report.band_high = vol * (1.0 + config_.regime_band);
  report.similar_volatility = trained.volatility_index().summarize(report.band_low, report.band_high);

  report.baseline_count = trained.baseline().count();
  report.baseline_win_rate = trained.baseline().win_rate();
  report.baseline_mean = trained.baseline().mean();

  report.peer_boost = live_boost(trained);

  SignalMaxHeap heap;
  collect_active(trained, report.peer_boost.total, params, heap, &report.active_signatures,
                 &report.thin_signatures);
  report.signals = heap.take_top(params.top_k);
  report.walk_forward = trained.walk_forward();
  return report;
}

DynArray<Signal> Forecaster::scan_universe(const ForecastParams& params) {
  validate(params);
  SignalMaxHeap heap;
  for (std::size_t i = 0; i < universe_.size(); ++i) {
    const TickerModel& trained = model_for(i, params);
    collect_active(trained, live_boost(trained).total, params, heap, nullptr, nullptr);
  }
  return heap.take_top(params.top_k);
}

DynArray<Signal> Forecaster::top_patterns(const ForecastParams& params, std::size_t count) {
  const TickerModel& trained = model(params);
  DynArray<Signal> candidates;
  trained.patterns().for_each([&](const std::string& signature, const PatternStats& stats) {
    if (stats.count() < params.min_matches) return;
    candidates.push_back(make_signal(trained.ticker(), signature, stats, trained.baseline(), 0.0,
                                     config_.prior_strength));
  });
  SignalMaxHeap heap(std::move(candidates));  // O(n) heapify
  return heap.take_top(count);
}

}  // namespace sf
