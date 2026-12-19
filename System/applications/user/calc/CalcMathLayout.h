#pragma once

// Coordinates grow down. The axis crosses + and the fraction rule at
// three pixels above the text baseline at both sizes. Text cells are
// half-open [top,bottom); glyph strokes use inclusive raster bounds.
namespace calc_math_layout {
constexpr int axisFromBaseline=3, scriptGap=1, numeratorGap=2, denominatorGap=3;
constexpr int cellHeight(bool small) { return small ? 8 : 12; }
constexpr int baselineFromTop(bool small) { return small ? 6 : 9; }
constexpr int cellDrop(bool small) { return cellHeight(small)-baselineFromTop(small); }
constexpr int axisFromCellBottom(bool small) { return cellDrop(small)+axisFromBaseline; }
// Editing only: a byte offset after a hidden closer must not coincide
// with the last child. Sized like the normal space before a differential.
constexpr int virtualCloseGap(bool small) { return small ? 2 : 3; }
constexpr int subscriptDrop(bool small) { return small ? 2 : 3; }
constexpr int binomialUpperBottom(int axis) { return axis-1; }
constexpr int binomialLowerTop(int axis) { return axis+2; }
constexpr int bigWidth(bool small) { return small ? 9 : 11; }
constexpr int bigHeight(bool small) { return small ? 10 : 13; }
constexpr int maximum(int a,int b) { return a>b ? a : b; }
constexpr int minimum(int a,int b) { return a<b ? a : b; }
struct RasterSpan { int top, bottom; }; // inclusive
inline RasterSpan bigOperator(int axis,bool small) {
    const int h=bigHeight(small), top=axis-h/2;
    return {top,top+h-1};
}
inline RasterSpan integral(int axis,bool small,int bodyAboveAxis,int bodyBelowAxis) {
    // Grow around the mathematical axis, never around the limits or the
    // whole equation rectangle. A bounded reach keeps hooks readable even
    // when a bound/body contains stacked fractions or multiple operators.
    const int half=maximum(small ? 6 : 8, minimum(12,maximum(bodyAboveAxis,bodyBelowAxis)));
    return {axis-half,axis+half};
}
inline int upperScriptTop(RasterSpan sign,int axis,int height) {
    return minimum(sign.top,axis-scriptGap-height);
}
inline int lowerScriptBottom(RasterSpan sign,int axis,int height) {
    return maximum(sign.bottom+1,axis+scriptGap+height);
}
}
