// Function table of a book-format module (abi/BookModuleAbi.h), on top of the format's CpmFormat.
#include "Call.h"

using cpm::guarded;

namespace {

CpmSource bookSource{};
CpmStore bookStore{};
bool hasStore = false;
const CpmWriter* writer = nullptr;
char outBuffer[4096];
size_t outSize = 0;
bool outStopped = false;

void flushOutput() {
  const size_t bytes = outSize;
  outSize = 0;
  if (bytes && !outStopped) outStopped = !writer->write(writer->ctx, outBuffer, bytes);
}

CpmStatus moduleOpen(const CpmSource* source, const CpmStore* store) {
  bookSource = *source;
  hasStore = store != nullptr;
  if (store) bookStore = *store;
  return guarded([] { return cpmFormat.open(); });
}

CpmStatus moduleDescribe(const CpmBookSink* sink) {
  if (!cpmFormat.describe) return CPM_UNSUPPORTED;
  return guarded([sink] { return cpmFormat.describe(*sink); });
}

CpmStatus moduleReadItem(const char* href, const CpmWriter* out) {
  if (!cpmFormat.readItem) return CPM_UNSUPPORTED;
  writer = out;
  outSize = 0;
  outStopped = false;
  return guarded([href] {
    const CpmStatus status = cpmFormat.readItem(href);
    if (status == CPM_OK) flushOutput();
    return status;
  });
}

CpmStatus modulePageCount(uint32_t* count) {
  if (!cpmFormat.pageCount) return CPM_UNSUPPORTED;
  return guarded([count] { return cpmFormat.pageCount(*count); });
}

CpmStatus modulePageInfo(uint32_t page, CpmPageInfo* info) {
  if (!cpmFormat.pageInfo) return CPM_UNSUPPORTED;
  return guarded([page, info] { return cpmFormat.pageInfo(page, *info); });
}

CpmStatus moduleRenderPage(const CpmPageRequest* request) {
  if (!cpmFormat.renderPage) return CPM_UNSUPPORTED;
  return guarded([request] { return cpmFormat.renderPage(*request); });
}

CpmStatus moduleFindLink(uint32_t page, float x, float y, uint32_t* target) {
  if (!cpmFormat.findLink) return CPM_UNSUPPORTED;
  return guarded([=] { return cpmFormat.findLink(page, x, y, *target); });
}

const CpmModule moduleTable = {CPM_ABI_VERSION, moduleOpen,     moduleDescribe,
                               moduleReadItem,  modulePageCount, modulePageInfo,
                               moduleRenderPage, moduleFindLink, cpm::releaseEverything};

}  // namespace

namespace cpm {

const CpmSource& source() { return bookSource; }
const CpmStore* store() { return hasStore ? &bookStore : nullptr; }

bool stopped() { return outStopped; }

void readSource(uint32_t offset, void* out, uint32_t bytes) {
  poll();
  if (offset > bookSource.size || bytes > bookSource.size - offset) fail(CPM_DAMAGED, "read past the end of the file");
  auto* target = static_cast<uint8_t*>(out);
  while (bytes) {
    const int32_t got = bookSource.readAt(bookSource.ctx, offset, target, bytes);
    if (got <= 0) fail(CPM_IO_ERROR, "read error");
    offset += got;
    target += got;
    bytes -= got;
  }
}

void put(const char* data, size_t bytes) {
  while (bytes) {
    const size_t part = bytes < sizeof(outBuffer) - outSize ? bytes : sizeof(outBuffer) - outSize;
    memcpy(outBuffer + outSize, data, part);
    outSize += part;
    data += part;
    bytes -= part;
    if (outSize == sizeof(outBuffer)) flushOutput();
  }
}

void putEscaped(const char* text, size_t bytes) {
  for (size_t i = 0; i < bytes; i++) {
    switch (text[i]) {
      case '&':
        put("&amp;");
        break;
      case '<':
        put("&lt;");
        break;
      case '>':
        put("&gt;");
        break;
      case '"':
        put("&quot;");
        break;
      default:
        put(text + i, 1);
    }
  }
}

}  // namespace cpm

extern "C" __attribute__((used, visibility("default"), section(".text.cpmEntry")))
const CpmModule* cpmEntry(const CpmHost* hostApi) {
  return cpm::start(hostApi) ? &moduleTable : nullptr;
}
