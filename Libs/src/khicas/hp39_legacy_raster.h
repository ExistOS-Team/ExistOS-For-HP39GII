// ExistOS normal-device port. This describes ONLY the legacy immediate pixel sink.
// Func and Surface draw on the native LCD path; Giac plot() returns data.
// A future real incremental sink must change this interface (and its tests) together.
#ifndef HP39_LEGACY_RASTER_H
#define HP39_LEGACY_RASTER_H
namespace hp39_legacy_raster {
  struct NullSink {
    static constexpr bool consumes_pixels = false;
    static void pixel(int, int, int) {}
    static void rectangle(int, int, int, int, int) {}
    static int sample(int,int) { return 0; }
  };
  using ActiveSink = NullSink;
}
#endif
