// Private to index.h, included inside namespace giac. GPL-3.0-or-later.
//
// Keep a shared index (including references and writes through aliases)
// rather than switching on the upstream tagged-pointer representation.
// The first three short degrees use the space beside an empty vector in
// one existing 24-byte Giac slot. Longer vectors follow ordinary STL
// semantics. There is no pointer into a vector after it has been moved.
class hp39_degrees {
  index_t full;
  deg_t local[3];
  unsigned short count;
  enum { capacity = 3, promoted = 4 };

  hp39_degrees(const hp39_degrees &) = delete;
  hp39_degrees & operator=(const hp39_degrees &) = delete;

public:
  hp39_degrees() : count(0) {}
  explicit hp39_degrees(size_t n) : count(0) {
    if (n<=capacity) {
      while (count<n) local[count++]=0;
    } else {
      full.resize(n);
      count=promoted;
    }
  }
  hp39_degrees(index_t::const_iterator first,index_t::const_iterator last)
    : count(0) {
    if (first==last) return;
    if (last-first<=capacity) {
      while (first!=last) local[count++]=*first++;
    } else {
      full.assign(first,last);
      count=promoted;
    }
  }
  explicit hp39_degrees(const index_t &v) : hp39_degrees(v.begin(),v.end()) {}

  // GNU libstdc++ index_t::iterator is a normal_iterator over a short*,
  // as in Giac's existing direct-index branch. No data inside the vector
  // object itself is accessed, reinterpreted or changed.
  index_t::iterator begin() {
    return count==promoted?full.begin():index_t::iterator(local);
  }
  index_t::iterator end() {
    return count==promoted?full.end():index_t::iterator(local+count);
  }
  index_t::reverse_iterator rbegin() { return index_t::reverse_iterator(end()); }
  index_t::reverse_iterator rend() { return index_t::reverse_iterator(begin()); }
  size_t size() const { return count==promoted?full.size():count; }

  // iref() has always produced a value copy, independent of the shared index.
  operator index_t() const {
    return count==promoted?index_t(full):index_t(local,local+count);
  }
  void clear() {
    if (count==promoted) full.clear();
    else count=0;
  }
  void reserve(size_t n) {
    if (count==promoted) { full.reserve(n); return; }
    if (n<=capacity) return;
    full.reserve(n);
    for (unsigned i=0;i<count;++i) full.push_back(local[i]);
    count=promoted;
  }
  void push_back(deg_t d) {
    if (count<capacity) { local[count++]=d; return; }
    if (count==capacity) reserve(2*capacity);
    full.push_back(d);
  }
};
