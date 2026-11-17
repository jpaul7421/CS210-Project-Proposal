#include "repl.hpp"

#include <cctype>
#include <charconv>
#include <cmath>
#include <exception>
#include <format>
#include <istream>
#include <optional>
#include <ostream>
#include <stdexcept>

#include "dyn_array.hpp"
#include "report.hpp"

namespace sf {

namespace {

std::string_view trim(std::string_view text) noexcept {
  const auto is_space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
  while (!text.empty() && is_space(text.front())) text.remove_prefix(1);
  while (!text.empty() && is_space(text.back())) text.remove_suffix(1);
  return text;
}

/// Splits on runs of whitespace.
DynArray<std::string_view> split_words(std::string_view text) {
  DynArray<std::string_view> words;
  text = trim(text);
  while (!text.empty()) {
    std::size_t length = 0;
    while (length < text.size() && std::isspace(static_cast<unsigned char>(text[length])) == 0) {
      ++length;
    }
    words.push_back(text.substr(0, length));
    text = trim(text.substr(length));
  }
  return words;
}

std::string to_upper(std::string_view text) {
  std::string out(text);
  for (char& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return out;
}

std::string to_lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

template <typename Number>
std::optional<Number> parse_number(std::string_view text) noexcept {
  Number value{};
  const char* const last = text.data() + text.size();
  const auto [end, error] = std::from_chars(text.data(), last, value);
  if (text.empty() || error != std::errc() || end != last) return std::nullopt;
  return value;
}

std::size_t parse_count(std::string_view text, std::string_view what) {
  const std::optional<std::size_t> value = parse_number<std::size_t>(text);
  if (!value) {
    throw std::invalid_argument(std::format("{} must be a whole number, got '{}'", what, text));
  }
  return *value;
}

}  // namespace

Repl::Repl(Forecaster& forecaster, ForecastParams initial, std::istream& in, std::ostream& out,
           bool echo_commands)
    : forecaster_(forecaster),
      params_(std::move(initial)),
      in_(in),
      out_(out),
      echo_commands_(echo_commands) {
  forecaster_.validate(params_);
}

std::string_view Repl::help_text() noexcept {
  return " Commands\n"
         "   scan [TICKER|all]           forecast table for a ticker, or rank the whole universe\n"
         "   regime [vol|volume] [LO HI] regime percentile, quartiles and a range query\n"
         "                               (vol in annualised %, volume as a multiple of average)\n"
         "   peers [TICKER]              lead-lag graph, who the ticker follows and leads\n"
         "   patterns [N]                top-N historical signatures for the current ticker\n"
         "   pattern SIGNATURE           statistics and recent matches of one signature\n"
         "   backtest                    walk-forward out-of-sample scorecard\n"
         "   set KEY VALUE               KEY = ticker | horizon | top-k | min-matches\n"
         "   undo                        roll back the last parameter change\n"
         "   params                      show current parameters\n"
         "   help                        this text\n"
         "   quit                        leave\n";
}

void Repl::run() {
  out_ << " signal-forecaster interactive mode - type 'help' for commands\n";
  print_params(out_, params_);
  std::string line;
  for (;;) {
    out_ << "sf> " << std::flush;
    if (!std::getline(in_, line)) {
      out_ << '\n';
      return;
    }
    if (echo_commands_) out_ << line << '\n';
    if (!execute(line)) return;
  }
}

bool Repl::execute(std::string_view line) {
  line = trim(line);
  if (line.empty() || line.front() == '#') return true;

  const std::size_t gap = line.find_first_of(" \t");
  const std::string command = to_lower(line.substr(0, gap));
  const std::string_view arguments =
      gap == std::string_view::npos ? std::string_view() : trim(line.substr(gap));

  bool keep_running = true;
  try {
    dispatch(command, arguments, keep_running);
  } catch (const std::exception& error) {
    // Bad input is the user's to fix; the session carries on.
    out_ << " error: " << error.what() << '\n';
  }
  return keep_running;
}

void Repl::dispatch(std::string_view command, std::string_view arguments, bool& keep_running) {
  if (command == "quit" || command == "exit" || command == "q") {
    keep_running = false;
  } else if (command == "help" || command == "?") {
    out_ << help_text();
  } else if (command == "scan") {
    scan(arguments);
  } else if (command == "regime") {
    regime(arguments);
  } else if (command == "peers") {
    ForecastParams target = params_;
    if (!arguments.empty()) target.ticker = to_upper(arguments);
    print_peers(out_, forecaster_, target);
  } else if (command == "patterns") {
    const std::size_t count =
        arguments.empty() ? params_.top_k : parse_count(arguments, "patterns N");
    if (count == 0) throw std::invalid_argument("patterns N must be at least 1");
    print_top_patterns(out_, forecaster_, params_, count);
  } else if (command == "pattern") {
    if (arguments.empty()) throw std::invalid_argument("usage: pattern SIGNATURE");
    print_pattern(out_, forecaster_, params_, to_upper(arguments));
  } else if (command == "backtest") {
    print_walk_forward(out_, forecaster_, params_);
  } else if (command == "set") {
    const DynArray<std::string_view> words = split_words(arguments);
    if (words.size() != 2) throw std::invalid_argument("usage: set KEY VALUE");
    set_parameter(words[0], words[1]);
  } else if (command == "undo") {
    undo();
  } else if (command == "params" || command == "show") {
    print_params(out_, params_);
  } else {
    throw std::invalid_argument(
        std::format("unknown command '{}' (type 'help' for the list)", command));
  }
}

void Repl::apply(ForecastParams changed) {
  if (changed == params_) {
    out_ << " unchanged\n";
    return;
  }
  forecaster_.validate(changed);  // throws before anything is modified
  history_.push(std::move(params_));
  params_ = std::move(changed);
  print_params(out_, params_);
}

void Repl::set_parameter(std::string_view key, std::string_view value) {
  const std::string name = to_lower(key);
  ForecastParams changed = params_;
  if (name == "ticker") {
    changed.ticker = to_upper(value);
  } else if (name == "horizon") {
    const std::optional<int> horizon = parse_number<int>(value);
    if (!horizon) {
      throw std::invalid_argument(std::format("horizon must be a whole number, got '{}'", value));
    }
    changed.horizon = *horizon;
  } else if (name == "top-k" || name == "topk" || name == "top_k") {
    changed.top_k = parse_count(value, "top-k");
  } else if (name == "min-matches" || name == "minmatches" || name == "min_matches") {
    changed.min_matches = parse_count(value, "min-matches");
  } else {
    throw std::invalid_argument(
        std::format("unknown parameter '{}' (ticker, horizon, top-k, min-matches)", key));
  }
  apply(std::move(changed));
}

void Repl::undo() {
  if (history_.empty()) {
    out_ << " nothing to undo\n";
    return;
  }
  params_ = history_.pop();
  out_ << " restored:";
  print_params(out_, params_);
}

void Repl::scan(std::string_view arguments) {
  if (arguments.empty()) {
    print_forecast(out_, forecaster_, params_);
  } else if (to_lower(arguments) == "all") {
    print_universe_scan(out_, forecaster_, params_);
  } else {
    ForecastParams target = params_;
    target.ticker = to_upper(arguments);
    print_forecast(out_, forecaster_, target);
  }
}

void Repl::regime(std::string_view arguments) {
  DynArray<std::string_view> words = split_words(arguments);
  RegimeAxis axis = RegimeAxis::Volatility;
  std::size_t next = 0;
  if (!words.empty()) {
    const std::string first = to_lower(words[0]);
    if (first == "vol" || first == "volatility") {
      next = 1;
    } else if (first == "volume") {
      axis = RegimeAxis::Volume;
      next = 1;
    }
  }

  std::optional<RegimeRange> range;
  const std::size_t remaining = words.size() - next;
  if (remaining == 2) {
    const std::optional<double> low = parse_number<double>(words[next]);
    const std::optional<double> high = parse_number<double>(words[next + 1]);
    if (!low || !high || !std::isfinite(*low) || !std::isfinite(*high)) {
      throw std::invalid_argument("regime range: LO and HI must be numbers");
    }
    range = RegimeRange{*low, *high};
  } else if (remaining != 0) {
    throw std::invalid_argument("usage: regime [vol|volume] [LO HI]");
  }
  print_regime(out_, forecaster_, params_, axis, range);
}

}  // namespace sf
