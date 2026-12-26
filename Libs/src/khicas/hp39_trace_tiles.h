// Sparse numeric workspace; no Giac gen, geometry, drawing, solver or globals.
// Grid dimensions are the same as the caller's bounded field (including borders).
#ifndef HP39_TRACE_TILES_H
#define HP39_TRACE_TILES_H
#include <new>
#include <vector>
#include <cstddef>
namespace hp39_trace {
struct Origin { double x, y, dx, dy; };
class Tiles {
  enum { shift=3, width=1<<shift, mask=width-1 };
  struct Tile { Origin p[width]; };
  size_t cols_;
  std::vector<Tile*> tiles_;
  Tiles(const Tiles&)=delete;
  Tiles& operator=(const Tiles&)=delete;
public:
  Tiles(size_t rows,size_t cols):cols_(cols),tiles_((rows*cols+mask)>>shift,nullptr) {}
  ~Tiles() { for (auto *t:tiles_) delete t; }
  bool put(size_t i,size_t j,const Origin& v) {
    const size_t k=i*cols_+j;
    Tile*& p=tiles_[k>>shift];
    if (!p && !(p=new(std::nothrow) Tile())) return false;
    p->p[k&mask]=v; return true;
  }
  Origin get(size_t i,size_t j) const {
    const size_t k=i*cols_+j;
    const Tile *p=tiles_[k>>shift];
    // Singular-point halo may have been marked visited without an origin:
    // the dense baseline exposes four zero-initialized values in that case.
    return p ? p->p[k&mask] : Origin{};
  }
};
}
#endif
