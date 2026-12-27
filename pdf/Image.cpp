#include "Image.h"

#include <math.h>

#include "Bilevel.h"
#include "Jpeg.h"

namespace pdf {
namespace {

using cpm::Vec;

constexpr int MAX_SIDE = 1 << 15;

// Averages source rows into a window of a smaller image.
class Reducer {
 public:
  Reducer(int sourceWidth, int sourceHeight, const Raster& target)
      : sourceWidth(sourceWidth),
        sourceHeight(sourceHeight),
        width(target.width),
        height(target.height),
        window(target.window),
        row(window.top) {
    out = static_cast<uint8_t*>(calloc(window.height(), window.width()));
    sums = static_cast<uint32_t*>(calloc(width, sizeof(uint32_t)));
    columnEnds = static_cast<int*>(malloc((width + 1) * sizeof(int)));
    for (int i = 0; i <= width; i++) columnEnds[i] = static_cast<int>(int64_t{i} * sourceWidth / width);
  }
  // The caller owns the result. Missing rows are white.
  uint8_t* finish() {
    if (rows) flush();
    if (row < window.bottom) memset(outRow(), 255, static_cast<size_t>(window.bottom - row) * window.width());
    free(sums);
    free(columnEnds);
    free(columnOfWord);
    return out;
  }
  // The source rows that the window needs. Others may be left out with skipRow().
  bool needsRow() const { return row < window.bottom && sourceRow >= sourceStart(window.top); }
  void skipRow() { ++sourceRow; }

  void addRow(const uint8_t* grays) {
    if (!needsRow()) return skipRow();
    if (width == sourceWidth && height == sourceHeight) {
      memcpy(outRow(), grays + window.left, window.width());
      ++row;
      return skipRow();
    }
    int x = columnEnds[window.left];
    for (int i = window.left; i < window.right; i++) {
      const int end = columnEnds[i + 1];
      uint32_t sum = 0;
      for (; x < end; x++) sum += grays[x];
      sums[i] += sum;
    }
    nextRow();
  }
  // A row of a Bitmap. Not to be mixed with addRow().
  void addBits(const uint32_t* bits) {
    if (!needsRow()) return skipRow();
    if (!columnOfWord) findColumns();
    const int start = columnEnds[window.left];
    const int end = columnEnds[window.right];
    for (int word = start >> 5; word * 32 < end; word++) {
      if (!bits[word]) continue;  // most of a page is white
      uint32_t left = __builtin_bswap32(bits[word]);
      int x = word * 32;
      int i = columnOfWord[word];
      if (x < start) {
        left <<= start - x;
        x = start;
        i = window.left;
      }
      for (; left && i < window.right; i++) {
        const int count = columnEnds[i + 1] - x;
        if (count >= 32) {
          sums[i] += ones(left);
          break;
        }
        sums[i] += ones(left & ~(UINT32_MAX >> count));
        left <<= count;
        x += count;
      }
    }
    nextRow();
  }

 private:
  static uint32_t ones(uint32_t bits) {
#ifdef __riscv_zbb
    return __builtin_popcount(bits);
#else
    static constexpr uint8_t COUNTS[16] = {0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4};
    uint32_t count = 0;
    for (; bits; bits <<= 4) count += COUNTS[bits >> 28];  // usually only a few of the top bits are in use
    return count;
#endif
  }
  uint8_t* outRow() { return out + static_cast<size_t>(row - window.top) * window.width(); }
  int sourceStart(int targetRow) const { return static_cast<int>(int64_t{targetRow} * sourceHeight / height); }
  // For each word of a row the column that its first pixel belongs to.
  void findColumns() {
    const int words = (sourceWidth + 31) / 32;
    columnOfWord = static_cast<int*>(malloc((words + 1) * sizeof(int)));
    for (int word = 0, i = 0; word <= words; word++) {
      while (i < width && columnEnds[i + 1] <= word * 32) ++i;
      columnOfWord[word] = i;
    }
  }
  void nextRow() {
    ++rows;
    ++sourceRow;
    if (sourceRow >= sourceStart(row + 1)) flush();
  }
  void flush() {
    uint8_t* target = outRow() - window.left;
    for (int i = window.left; i < window.right; i++) {
      const uint32_t pixels = (columnEnds[i + 1] - columnEnds[i]) * rows;
      if (columnOfWord) {
        target[i] = !sums[i] ? 255 : ((pixels - sums[i]) * 255 + pixels / 2) / pixels;
      } else {
        target[i] = pixels ? (sums[i] + pixels / 2) / pixels : 0;
      }
      sums[i] = 0;
    }
    rows = 0;
    ++row;
  }

  int sourceWidth, sourceHeight, width, height;
  Window window;
  int row;
  int sourceRow = 0;
  int rows = 0;
  uint8_t* out;
  uint32_t* sums;               // of the grays, or the number of black pixels
  int* columnEnds;              // of the column before, so there is one more
  int* columnOfWord = nullptr;  // for bits only
};

// Samples to gray.
class Converter {
 public:
  explicit Converter(const ImageInfo& info) : info(info), components(info.space->components) {
    if (!components || components > 8) components = 1;
    for (int c = 0; c < components && c < 4; c++) {
      info.space->defaultDecode(c, info.bits, low[c], high[c]);
      if (info.hasDecode) {
        low[c] = info.decode[c * 2];
        high[c] = info.decode[c * 2 + 1];
      }
    }
    const int levels = info.bits >= 8 ? 256 : 1 << info.bits;
    if (components == 1) {
      for (int i = 0; i < levels; i++) {
        const float value = low[0] + (high[0] - low[0]) * i / (levels - 1);
        table[i] = static_cast<uint8_t>(info.space->gray(&value) * 255 + 0.5f);
      }
    }
    direct = info.space->kind == ColorSpace::Kind::Rgb && !info.hasDecode && info.bits == 8;
  }
  size_t rowBytes() const { return (static_cast<size_t>(info.width) * components * info.bits + 7) / 8; }

  void convert(const uint8_t* samples, uint8_t* grays) const {
    if (components == 1) {
      if (info.bits == 8) {
        for (int x = 0; x < info.width; x++) grays[x] = table[samples[x]];
      } else if (info.bits == 16) {
        for (int x = 0; x < info.width; x++) grays[x] = table[samples[x * 2]];
      } else {
        const int mask = (1 << info.bits) - 1;
        for (int x = 0, bit = 0; x < info.width; x++, bit += info.bits) {
          grays[x] = table[samples[bit >> 3] >> (8 - info.bits - (bit & 7)) & mask];
        }
      }
      return;
    }
    if (direct) {
      for (int x = 0; x < info.width; x++, samples += 3) {
        grays[x] = (samples[0] * 77 + samples[1] * 150 + samples[2] * 29) >> 8;
      }
      return;
    }
    const int levels = info.bits >= 8 ? 255 : (1 << info.bits) - 1;
    for (int x = 0; x < info.width; x++) {
      float color[8] = {};
      for (int c = 0; c < components; c++) {
        const size_t bit = (static_cast<size_t>(x) * components + c) * info.bits;
        const int sample =
            info.bits >= 8 ? samples[bit >> 3] : samples[bit >> 3] >> (8 - info.bits - (bit & 7)) & levels;
        color[c] = c < 4 ? low[c] + (high[c] - low[c]) * sample / levels : sample / static_cast<float>(levels);
      }
      grays[x] = static_cast<uint8_t>(info.space->gray(color) * 255 + 0.5f);
    }
  }
  uint8_t mapGray(uint8_t value) const { return components == 1 && info.bits == 8 ? table[value] : value; }

 private:
  const ImageInfo& info;
  int components;
  bool direct = false;
  float low[4] = {};
  float high[4] = {1, 1, 1, 1};
  uint8_t table[256] = {};
};

// The last scans, so that measuring, drawing and scrolling a page decode them once.
struct CachedBitmap {
  pdfio_obj_t* object;
  Bitmap bitmap;
};
constexpr size_t MAX_CACHED = 4;
constexpr size_t MAX_CACHE_BYTES = 3 * 1024 * 1024;  // a single larger one is kept as well
CachedBitmap cached[MAX_CACHED];
size_t cachedCount = 0;
size_t cachedBytes = 0;

void makeRoom(int width, int height) {
  const size_t bytes = static_cast<size_t>((width + 31) / 32 * 4) * height;
  if (cachedCount == MAX_CACHED || cachedBytes + bytes > MAX_CACHE_BYTES) {
    while (cachedCount) releaseBitmap(cached[--cachedCount].bitmap);
    cachedBytes = 0;
  }
  cachedBytes += bytes;
}

struct JpegToGray {
  const ImageInfo* image;
  const Converter* table;  // for one part
  Reducer* reducer;
  uint8_t* grays;
  int width;
  int parts;
  bool converted;  // the first three parts are luma and color differences
};

void jpegRowToGray(void* user, const uint8_t* const* part) {
  const auto& state = *static_cast<const JpegToGray*>(user);
  uint8_t* grays = state.grays;
  if (state.parts == 1) {  // or only the luma of a color image
    for (int x = 0; x < state.width; x++) grays[x] = state.table ? state.table->mapGray(part[0][x]) : part[0][x];
  } else if (state.parts == 3) {
    for (int x = 0; x < state.width; x++) grays[x] = (part[0][x] * 77 + part[1][x] * 150 + part[2][x] * 29) >> 8;
  } else {
    // Four inks; Decode turns them around for all parts or none. The luma already is what the first three leave.
    const bool inverted = state.image->hasDecode && state.image->decode[0] > state.image->decode[1];
    for (int x = 0; x < state.width; x++) {
      int light = state.converted ? part[0][x] : 255 - ((part[0][x] * 77 + part[1][x] * 150 + part[2][x] * 29) >> 8);
      int black = part[3][x];
      if (inverted) {
        light = 255 - light;
        black = 255 - black;
      }
      grays[x] = light * (255 - black) / 255;
    }
  }
  state.reducer->addRow(grays);
}

// For a source that is smaller than was thought. The window keeps its place in the image.
void limitSize(Raster& out, int width, int height) {
  const auto shrink = [](int& size, int limit, int& from, int& to) {
    if (size <= limit) return;
    from = static_cast<int>(int64_t{from} * limit / size);
    to = static_cast<int>((int64_t{to} * limit + size - 1) / size);
    size = limit;
  };
  shrink(out.width, width, out.window.left, out.window.right);
  shrink(out.height, height, out.window.top, out.window.bottom);
}

void jpegToGray(const ImageInfo& image, const JpegInfo& info, const Vec<uint8_t>& data, Raster& out) {
  const bool eighth =
      mustReduceJpeg(info) || (int64_t{out.width} * 8 <= info.width && int64_t{out.height} * 8 <= info.height);
  const int sourceWidth = eighth ? (info.width + 7) / 8 : info.width;
  const int sourceHeight = eighth ? (info.height + 7) / 8 : info.height;
  limitSize(out, sourceWidth, sourceHeight);
  Reducer reducer(sourceWidth, sourceHeight, out);
  const Converter converter(image);
  JpegToGray state;
  state.image = &image;
  state.table = info.parts == 1 && image.space->components == 1 ? &converter : nullptr;
  state.reducer = &reducer;
  state.grays = static_cast<uint8_t*>(malloc(sourceWidth));
  state.width = sourceWidth;
  // Without Adobe's marker three parts are luma and color differences, four are plain inks.
  state.converted = info.adobeTransform >= 0 ? info.adobeTransform != 0 : info.parts == 3;
  state.parts = info.parts == 3 && state.converted ? 1 : info.parts;
  decodeJpeg(data, state.parts, eighth, jpegRowToGray, &state);
  free(state.grays);
  out.gray = reducer.finish();
}

const Bitmap* decodeBilevel(const ImageInfo& info, const OpenedStream& data, Value object, bool& blackIs1) {
  blackIs1 = data.codec == Codec::Fax && (info.fax ? info.fax->blackIs1 : data.parameters["BlackIs1"].boolean());
  for (size_t i = 0; i < cachedCount; i++) {
    if (object.object() && cached[i].object == object.object()) return &cached[i].bitmap;
  }
  Bitmap bitmap;
  if (data.codec == Codec::Fax) {
    const FaxOptions options = info.fax ? *info.fax : faxOptions(data.parameters);
    makeRoom(options.columns, info.height);
    bitmap = createBitmap(options.columns, info.height);
    decodeFax(data.data, options, bitmap);
  } else {
    Vec<uint8_t> bytes;
    Vec<uint8_t> globals;
    readAll(data.data, bytes);
    data.data->close();
    if (const Value shared = data.parameters["JBIG2Globals"]) loadStream(shared, globals);
    makeRoom(info.width, info.height);
    bitmap = createBitmap(info.width, info.height);
    decodeJbig2(globals.data, globals.size, bytes.data, bytes.size, bitmap);
    bytes.release();
    globals.release();
  }
  cached[cachedCount] = {object.object(), bitmap};
  return &cached[cachedCount++].bitmap;
}

}  // namespace

void releaseRaster(Raster& raster) {
  free(raster.gray);
  free(raster.alpha);
  raster = {};
}

void applyAlpha(Raster& raster, Raster& mask) {
  // Both hold all of their image. They get the larger size, so that a small image under a fine mask keeps the mask's
  // detail.
  const int width = raster.width > mask.width ? raster.width : mask.width;
  const int height = raster.height > mask.height ? raster.height : mask.height;
  const auto resize = [&](Raster& from) {
    if (from.width == width && from.height == height) return from.gray;
    auto* out = static_cast<uint8_t*>(malloc(static_cast<size_t>(width) * height));
    for (int y = 0; y < height; y++) {
      const uint8_t* row = from.gray + static_cast<size_t>(int64_t{y} * from.height / height) * from.width;
      for (int x = 0; x < width; x++) out[static_cast<size_t>(y) * width + x] = row[int64_t{x} * from.width / width];
    }
    free(from.gray);
    return out;
  };
  raster.gray = resize(raster);
  raster.alpha = resize(mask);
  raster.width = width;
  raster.height = height;
  raster.window = {0, 0, width, height};
  mask = {};
}

bool decodeImage(const ImageInfo& given, const OpenedStream& data, Value object, Raster& out) {
  ImageInfo info = given;
  if (!data.data) return false;
  if (data.codec == Codec::Unsupported) cpm::logf("PDF image with an unsupported codec");
  if (data.codec == Codec::Unsupported || info.width < 1 || info.height < 1 || info.width > MAX_SIDE ||
      info.height > MAX_SIDE) {
    data.data->close();
    return false;
  }
  if (info.stencil) info.bits = 1;
  Vec<uint8_t> jpeg;
  JpegInfo header;
  if (data.codec == Codec::Jpeg) {
    readAll(data.data, jpeg);
    data.data->close();
    if (!readJpegInfo(jpeg, header)) {
      jpeg.release();
      return false;
    }
    info.width = header.width;
    info.height = header.height;
    info.bits = 8;
  }
  limitSize(out, info.width, info.height);  // the header of a JPEG can say something else

  if (data.codec == Codec::Fax || data.codec == Codec::Jbig2) {
    bool blackIs1;
    const Bitmap* bitmap = decodeBilevel(info, data, object, blackIs1);
    data.data->close();
    Reducer reducer(bitmap->width, bitmap->height, out);
    for (int y = 0; y < bitmap->height; y++) reducer.addBits(reinterpret_cast<const uint32_t*>(bitmap->row(y)));
    out.gray = reducer.finish();
    // The samples may stand for other shades, or for the holes of a stencil.
    info.bits = 1;
    const float black = blackIs1 ? 1 : 0;
    float grays[2];
    for (int i = 0; i < 2; i++) {
      const float sample = i ? 1 - black : black;
      float value = sample;
      if (!info.stencil) info.space->defaultDecode(0, 1, value, grays[1]);
      if (!info.stencil) value += sample * (grays[1] - value);
      if (info.hasDecode) value = info.decode[0] + sample * (info.decode[1] - info.decode[0]);
      grays[i] = info.stencil ? 1 - value : info.space->gray(&value);
    }
    if (grays[0] != 0 || grays[1] != 1) {
      const size_t count = static_cast<size_t>(out.window.width()) * out.window.height();
      for (size_t i = 0; i < count; i++) {
        out.gray[i] = static_cast<uint8_t>((grays[0] + (grays[1] - grays[0]) * out.gray[i] / 255) * 255 + 0.5f);
      }
    }
    return true;
  }

  if (data.codec == Codec::Jpeg) {
    jpegToGray(info, header, jpeg, out);
    jpeg.release();
    return out.gray != nullptr;
  }

  if (info.bits != 1 && info.bits != 2 && info.bits != 4 && info.bits != 8 && info.bits != 16) {
    data.data->close();
    return false;
  }
  if (info.stencil) {
    info.space = deviceSpace(1);
    const bool inverted = info.hasDecode && info.decode[0] > info.decode[1];
    info.hasDecode = true;  // coverage: a 0 sample paints
    info.decode[0] = inverted ? 0 : 1;
    info.decode[1] = inverted ? 1 : 0;
  }
  const Converter converter(info);
  Reducer reducer(info.width, info.height, out);
  auto* samples = static_cast<uint8_t*>(malloc(converter.rowBytes()));
  auto* grays = static_cast<uint8_t*>(malloc(info.width));
  for (int y = 0; y < info.height; y++) {
    cpm::poll();
    const size_t got = data.data->read(samples, converter.rowBytes());
    if (!reducer.needsRow()) {
      reducer.skipRow();
      continue;
    }
    if (!got) memset(grays, info.stencil ? 0 : 255, info.width);
    if (got) {
      memset(samples + got, 0, converter.rowBytes() - got);
      converter.convert(samples, grays);
    }
    reducer.addRow(grays);
  }
  data.data->close();
  free(samples);
  free(grays);
  out.gray = reducer.finish();
  return true;
}

namespace {

// Where an image lands on the canvas.
struct Placement {
  bool upright;
  int left, top, right, bottom;  // pixels

  explicit Placement(const Matrix& matrix) : upright(fabsf(matrix.b) < 0.01f && fabsf(matrix.c) < 0.01f) {
    float x1 = 1e9f, y1 = 1e9f, x2 = -1e9f, y2 = -1e9f;
    for (int corner = 0; corner < 4; corner++) {
      float x, y;
      matrix.apply(corner & 1, corner >> 1, x, y);
      x1 = fminf(x1, x);
      x2 = fmaxf(x2, x);
      y1 = fminf(y1, y);
      y2 = fmaxf(y2, y);
    }
    // Whole pixels, so that a page cut into strips has no gaps.
    const auto limit = [](float value) { return static_cast<int>(floorf(fminf(fmaxf(value, -30000), 30000) + 0.5f)); };
    left = limit(x1);
    top = limit(y1);
    right = limit(x2);
    bottom = limit(y2);
    if (right == left) ++right;
    if (bottom == top) ++bottom;
  }
  // Upright images only: the image pixel at a place on the canvas. Coordinates and sizes keep this within 32 bits.
  int column(int x, int width, bool mirrored) const {
    const int at = static_cast<uint32_t>(x - left) * width / (right - left);
    return mirrored ? width - 1 - at : at;
  }
  int row(int y, int height, bool mirrored) const {
    const int at = static_cast<uint32_t>(y - top) * height / (bottom - top);
    return mirrored ? height - 1 - at : at;
  }
};

}  // namespace

Window visiblePart(const Matrix& matrix, const Clip& clip, int width, int height) {
  const Placement place(matrix);
  const int left = place.left < clip.left ? clip.left : place.left;
  const int top = place.top < clip.top ? clip.top : place.top;
  const int right = place.right > clip.right ? clip.right : place.right;
  const int bottom = place.bottom > clip.bottom ? clip.bottom : place.bottom;
  if (left >= right || top >= bottom) return {};
  if (!place.upright) return {0, 0, width, height};
  int x1 = place.column(left, width, matrix.a < 0), x2 = place.column(right - 1, width, matrix.a < 0);
  int y1 = place.row(top, height, matrix.d >= 0), y2 = place.row(bottom - 1, height, matrix.d >= 0);
  return {x1 < x2 ? x1 : x2, y1 < y2 ? y1 : y2, (x1 > x2 ? x1 : x2) + 1, (y1 > y2 ? y1 : y2) + 1};
}

void drawRaster(const Raster& raster, bool stencil, const Matrix& matrix, const Clip& clip, const Paint& paint) {
  constexpr int CHUNK = 256;
  uint8_t coverage[CHUNK];
  uint8_t grays[CHUNK];
  const Placement place(matrix);
  Matrix inverse;
  if (!place.upright && !matrix.invert(inverse)) return;
  const bool opaque = !stencil && !raster.alpha;
  const Window& window = raster.window;
  const int left = place.left < clip.left ? clip.left : place.left;
  const int right = place.right > clip.right ? clip.right : place.right;
  if (left >= right) return;
  int* columns = nullptr;  // of an upright image, in its window
  if (place.upright) {
    columns = static_cast<int*>(malloc((right - left) * sizeof(int)));
    for (int x = left; x < right; x++) {
      columns[x - left] = place.column(x, raster.width, matrix.a < 0) - window.left;
    }
  }

  for (int y = place.top < clip.top ? clip.top : place.top; y < place.bottom && y < clip.bottom; y++) {
    size_t line = 0;  // where the image row starts
    if (columns) line = static_cast<size_t>(place.row(y, raster.height, matrix.d >= 0) - window.top) * window.width();
    for (int x = left; x < right; x += CHUNK) {
      const int count = right - x < CHUNK ? right - x : CHUNK;
      if (columns && opaque) {
        for (int i = 0; i < count; i++) grays[i] = raster.gray[line + columns[x - left + i]];
        canvas::blendRow(x, y, count, nullptr, grays, clip, paint);
        continue;
      }
      for (int i = 0; i < count; i++) {
        size_t at;
        if (columns) {
          at = line + columns[x - left + i];
        } else {
          float u, v;
          inverse.apply(x + i + 0.5f, y + 0.5f, u, v);
          if (!(u >= 0 && u < 1 && v >= 0 && v < 1)) {
            coverage[i] = 0;
            grays[i] = 0;
            continue;
          }
          int row = static_cast<int>((1 - v) * raster.height);
          if (row >= raster.height) row = raster.height - 1;
          at = static_cast<size_t>(row) * raster.width + static_cast<int>(u * raster.width);
        }
        coverage[i] = stencil ? raster.gray[at] : raster.alpha ? raster.alpha[at] : 255;
        grays[i] = raster.gray[at];
      }
      canvas::blendRow(x, y, count, coverage, stencil ? nullptr : grays, clip, paint);
    }
  }
  free(columns);
}

}  // namespace pdf
