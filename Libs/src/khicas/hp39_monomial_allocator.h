// HP39, C++11: complete specialization for a program-defined value type.
// The vector itself, its iterators and the growth/exception machinery stay STL.
// Include before the first vector<monomial<gen>> declaration, in every TU.
#ifndef HP39_MONOMIAL_ALLOCATOR_H
#define HP39_MONOMIAL_ALLOCATOR_H
#include <memory>
#include <new>
#include <utility>
namespace giac {
  class gen;
  template<class T> class monomial;
  typedef monomial<gen> hp39_mono;
  hp39_mono * hp39_mono_allocate(std::size_t n);
  void hp39_mono_deallocate(hp39_mono *p,std::size_t n) noexcept;
  std::size_t hp39_mono_max() noexcept;
}

namespace std {
  template<> class allocator<giac::hp39_mono> {
  public:
    typedef giac::hp39_mono value_type;
    typedef size_t size_type;
    typedef ptrdiff_t difference_type;
    typedef value_type *pointer;
    typedef const value_type *const_pointer;
    typedef value_type &reference;
    typedef const value_type &const_reference;
    typedef true_type propagate_on_container_move_assignment;
    typedef true_type is_always_equal;
    template<class U> struct rebind { typedef allocator<U> other; };
    allocator() noexcept {}
    allocator(const allocator &) noexcept = default;
    allocator &operator=(const allocator &) noexcept = default;
    template<class U> allocator(const allocator<U> &) noexcept {}
    pointer address(reference x) const noexcept { return std::addressof(x); }
    const_pointer address(const_reference x) const noexcept { return std::addressof(x); }
    size_type max_size() const noexcept { return giac::hp39_mono_max(); }
    pointer allocate(size_type n,const void * = nullptr) {
      return giac::hp39_mono_allocate(n);
    }
    void deallocate(pointer p,size_type n) noexcept { giac::hp39_mono_deallocate(p,n); }
    template<class U,class... Args> void construct(U *p,Args&&... args)
      noexcept(is_nothrow_constructible<U,Args...>::value) {
      ::new(static_cast<void *>(p)) U(std::forward<Args>(args)...);
    }
    template<class U> void destroy(U *p) noexcept(is_nothrow_destructible<U>::value) {
      p->~U();
    }
  };
}
#endif
