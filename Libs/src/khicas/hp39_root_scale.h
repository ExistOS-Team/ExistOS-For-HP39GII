// A finite nonzero scalar is a unit in the real numbers. For a pure
// residual, c*F(x)=0 has exactly the zeros of F(x), in the same order.
// Remove the scalar before *any* endpoint epsilon test or sampling. This
// also avoids product underflow that can synthesize sign changes. The
// tree is never rewritten; the returned subtree is borrowed from input.
namespace hp39_root_scale {
  template<class T,class Ops> const T &strip(const T &input,const Ops &ops) {
    const T *current=&input;
    for (unsigned depth=0;depth<8;++depth) {
      const T *a=0,*b=0;
      if (!ops.pair(*current,a,b)) break;
      if (ops.unit(*a)) current=b;
      else if (ops.unit(*b)) current=a;
      else break;
    }
    if (current==&input || !ops.pure(*current)) return input;
    return *current;
  }
}
