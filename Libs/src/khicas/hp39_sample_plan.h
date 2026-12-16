// Private scalar stack program for repeated numerical samples.
// T and the operation policy are injected so the control code can also be
// exercised with an independent host number type. GPL-3.0-or-later.
namespace hp39_samples {
  enum Op { variable,literal,unary,plus,product,power };
  template<class T> struct Plan {
    enum { max_code=24, max_stack=8 };
    struct Item { const T *data; Op kind; };
    Item code[max_code];
    T values[max_stack];
    unsigned count,used;
    void init() { count=used=0; }
    bool emit(Op op,const T *data=0) {
      if (count==max_code || ((op==literal || op==unary) && !data)) return false;
      if (op==variable || op==literal) {
        if (used==max_stack) return false;
        ++used;
      }
      else if (op==unary) { if (!used) return false; }
      else {
        if (used<2) return false;
        --used;
      }
      code[count++]=Item{data,op};
      return true;
    }
    // Construction fixes the stack effect and upper bound of every op.
    // Only successful, single-result plans are eligible for execution.
    template<class Ops> bool sample(const T &x,T &out,const Ops &ops) {
      if (used!=1 || !count || ops.stop()) return false;
      unsigned n=0;
      for (unsigned i=0;i<count;++i) {
        const Item &item=code[i];
        if (item.kind==variable) values[n++]=x;
        else if (item.kind==literal) values[n++]=*item.data;
        else if (item.kind==unary) {
          if (!ops.single(*item.data,values[n-1])) return false;
        }
        else {
          --n;
          if (!ops.binary(item.kind,values[n-1],values[n])) return false;
        }
      }
      out=values[0];
      return true;
    }
  };
}

