#pragma once

#include <iosfwd>
#include <string>
#include <string_view>

#include "config.hpp"
#include "forecaster.hpp"
#include "pattern_stack.hpp"

namespace sf {

/// Interactive command loop. Reads one command per line from `in` and writes
/// results to `out`; user errors are reported and never end the session.
///
/// Every successful parameter change pushes the previous ForecastParams onto
/// a PatternStack, and `undo` pops it back: O(1) rollback, arbitrarily deep.
class Repl {
 public:
  /// `echo_commands` re-prints each command after the prompt, which keeps
  /// transcripts readable when input is piped rather than typed.
  Repl(Forecaster& forecaster, ForecastParams initial, std::istream& in, std::ostream& out,
       bool echo_commands = false);

  /// Runs until `quit` or end of input.
  void run();

  /// Executes one command line. Returns false when the session should end.
  bool execute(std::string_view line);

  [[nodiscard]] const ForecastParams& params() const noexcept { return params_; }
  [[nodiscard]] std::size_t undo_depth() const noexcept { return history_.size(); }

  [[nodiscard]] static std::string_view help_text() noexcept;

 private:
  void dispatch(std::string_view command, std::string_view arguments, bool& keep_running);
  /// Validates and applies a parameter change, recording the old value for undo.
  void apply(ForecastParams changed);
  void set_parameter(std::string_view key, std::string_view value);
  void undo();
  void scan(std::string_view arguments);
  void regime(std::string_view arguments);

  Forecaster& forecaster_;
  ForecastParams params_;
  PatternStack<ForecastParams> history_;
  std::istream& in_;
  std::ostream& out_;
  bool echo_commands_;
};

}  // namespace sf
