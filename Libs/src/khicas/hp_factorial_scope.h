// GPL-3.0-or-later
#pragma once

namespace giac {
class context;
class gen;

#ifdef HP39
// The old nominal 2*254 decimal digits are at most 1688 bits. Round
// 2*log2(10) upwards to 1701/256. Bound the coefficient, not n^k.
inline unsigned hp39CombinationBits(int n){
  const unsigned budget=n<0 || n>254 ? 254u : unsigned(n);
  return (budget*1701u+255u)>>8;
}
#endif

// One scoped arithmetic limit for an actual Calc evaluation. The firmware
// leases a single CAS worker stack; its UI never touches this pointer.
// No context layout change, no persisted state, and no source-text scan.
class HpFactorialScope {
#ifdef HP39
  static HpFactorialScope *active_;
  const context *const owner_;
  HpFactorialScope *const previous_;
  enum Issue : unsigned char { None, Factorial, Combination, Special, NumericRange, Memory, Power, Series, SeriesTree } issue_;
  // Same worker lifetime. Reuse padding; never retain a copied CAS value.
  bool stored_,seriesUsed_;
  unsigned refusals_;
public:
  explicit HpFactorialScope(const context *owner);
  ~HpFactorialScope();
  HpFactorialScope(const HpFactorialScope &)=delete;
  HpFactorialScope &operator=(const HpFactorialScope &)=delete;
  bool exceeded() const { return issue_!=None; }
  bool combination() const { return issue_==Combination; }
  bool special() const { return issue_==Special; }
  bool numericRange() const { return issue_==NumericRange; }
  bool series() const { return issue_==Series; }
  // Only the final expression or the RHS about to be stored is bounded.
  // A large private intermediate can still yield an ordinary projection.
  bool seriesTree() const { return issue_==SeriesTree; }
  bool usedSeries() const { return seriesUsed_; }
  static bool rejectSeriesTree(const gen &rhs,const context *ctx);
  static bool activeSeries(const context *ctx){ return tracks(ctx) && active_->seriesUsed_; }
  static bool rejectSeriesSize(unsigned cost,const context *ctx);
  static void usedSeries(const context *ctx){
    if (tracks(ctx)) active_->seriesUsed_=true;
  }
  bool memory() const { return issue_==Memory; }
  // Backend arithmetic does not have a Giac context argument. Only the
  // leased worker owns an active scope. Count each failed RHS so a
  // swallowed low-level error cannot silently commit a user assignment.
  static void noteMemory(){
    if (!active_) return;
    ++active_->refusals_;
    if (!active_->exceeded()) active_->issue_=Memory;
  }
  bool power() const { return issue_==Power; }
  static void notePower(){
    if (!active_) return;
    ++active_->refusals_;
    if (!active_->exceeded()) active_->issue_=Power;
  }
  // Snapshot around one user assignment RHS. Internal CAS restores made
  // through sto() are not transactions and must remain possible.
  static unsigned refusals(){ return active_ ? active_->refusals_ : 0u; }
  static void note(const context *ctx,bool combination=false);
  static void stored(const context *destination);
  static bool tracks(const context *ctx);
  // A vector argument may alias a saved matrix or list, including in a call.
  static void changedShared(const context *ctx){ if (tracks(ctx)) active_->stored_=true; }
  bool bindingChanged() const { return stored_; }
  static void noteSpecial(const context *ctx){
    // Reuse note's owner check and refusal counter. Preserve any earlier
    // issue, even if several operations contributed to the same result.
    const bool fresh=active_ && !active_->exceeded();
    note(ctx);
    if (fresh && active_->issue_==Factorial) active_->issue_=Special;
  }
  static void noteRange(const context *ctx){
    const bool fresh=active_ && !active_->exceeded();
    note(ctx);
    if (fresh && active_->issue_==Factorial) active_->issue_=NumericRange;
  }
  static void noteSeries(const context *ctx){
    const bool fresh=active_ && !active_->exceeded();
    note(ctx);
    if (fresh && active_->issue_==Factorial) active_->issue_=Series;
  }
#else
public:
  explicit HpFactorialScope(const context *) {}
  bool bindingChanged() const { return false; }
  static void stored(const context *) {}
  static bool tracks(const context *) { return false; }
  bool exceeded() const { return false; }
  bool combination() const { return false; }
  bool special() const { return false; }
  bool numericRange() const { return false; }
  bool series() const { return false; }
  bool seriesTree() const { return false; }
  bool usedSeries() const { return false; }
  static bool rejectSeriesTree(const gen &,const context *){ return false; }
  static bool activeSeries(const context *){ return false; }
  static bool rejectSeriesSize(unsigned,const context *){ return false; }
  bool memory() const { return false; }
  static void noteMemory(){}
  bool power() const { return false; }
  static void notePower(){}
  static unsigned refusals(){ return 0u; }
#endif
};
} // namespace giac
