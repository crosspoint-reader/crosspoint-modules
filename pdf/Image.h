#pragma once

#include "Canvas.h"
#include "Color.h"

namespace pdf {

// What an image dictionary says, from an XObject or an inline image.
struct ImageInfo {
  int width = 0;
  int height = 0;
  int bits = 8;
  bool stencil = false;  // painted with the fill color
  const ColorSpace* space = nullptr;
  float decode[8] = {};
  bool hasDecode = false;
  const FaxOptions* fax = nullptr;  // of an inline image
};

// Part of an image, in pixels of its reduced size.
struct Window {
  int left = 0, top = 0, right = 0, bottom = 0;

  int width() const { return right - left; }
  int height() const { return bottom - top; }
};

// An image reduced to about the size it is shown at.
struct Raster {
  int width = 0;  // of the whole image
  int height = 0;
  Window window;             // the part that `gray` and `alpha` hold
  uint8_t* gray = nullptr;   // for a stencil: coverage
  uint8_t* alpha = nullptr;  // null when opaque; the same size as `gray`
};

// The part of a width x height image that is inside the clip when `matrix` places it: all of it when turned,
// an empty window when nothing is inside.
Window visiblePart(const Matrix& matrix, const Clip& clip, int width, int height);
// `object` is the image XObject, or missing for an inline image. `out` says which size and window are wanted. When
// the source is smaller, both come out smaller. Closes `data`: PDFio reads one stream at a time.
bool decodeImage(const ImageInfo& info, const OpenedStream& data, Value object, Raster& out);
// Shows only the parts that `mask` covers. Takes over the mask.
void applyAlpha(Raster& raster, Raster& mask);
void releaseRaster(Raster& raster);

// Draws the unit square of `matrix`.
void drawRaster(const Raster& raster, bool stencil, const Matrix& matrix, const Clip& clip, const Paint& paint);

}  // namespace pdf
