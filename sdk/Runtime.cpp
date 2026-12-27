#include "Call.h"

#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>

namespace cpm {
const CpmHost* host = nullptr;
}
using cpm::host;

namespace {

// Small allocations come from pools, because a book parser makes many thousands of them.
// Each is preceded by its size in 8-byte words; a large one by its Block, which ends in 0 instead.
struct Block {
  Block* previous;
  Block* next;
  size_t bytes;
  size_t zero;
};
static_assert(sizeof(Block) % 8 == 0);
constexpr size_t MAX_SMALL = 256;
constexpr size_t POOL_BYTES = 8192;

jmp_buf* callExit = nullptr;  // of the innermost guarded call
CpmStatus exitStatus = CPM_OK;
bool broken = false;
Block* blocks = nullptr;
size_t* freeSmall[MAX_SMALL / 8 + 2];  // by size in 8-byte words

[[noreturn]] void leave(CpmStatus status) {
  exitStatus = status;
  if (!callExit) {
    while (true) {
    }
  }
  longjmp(*callExit, 1);
}

#ifdef CPM_OWN_HEAP
uint8_t* pool = nullptr;
size_t poolLeft = 0;

void* allocateLarge(size_t bytes) {
  if (bytes > SIZE_MAX - sizeof(Block)) cpm::fail(CPM_NO_MEMORY, "allocation size");
  auto* block = static_cast<Block*>(host->alloc(sizeof(Block) + bytes));
  if (!block) {
    cpm::logf("out of memory for %u bytes", static_cast<unsigned>(bytes));
    leave(CPM_NO_MEMORY);
  }
  *block = {nullptr, blocks, bytes, 0};
  if (blocks) blocks->previous = block;
  blocks = block;
  return block + 1;
}

void* allocate(size_t bytes) {
  if (bytes > MAX_SMALL) return allocateLarge(bytes);
  if (bytes < sizeof(size_t*)) bytes = sizeof(size_t*);  // room for the link in the free list
  const size_t slot = (bytes + sizeof(size_t) + 7) / 8;
  if (size_t* item = freeSmall[slot]) {
    freeSmall[slot] = *reinterpret_cast<size_t**>(item);
    return item;
  }
  if (poolLeft < slot * 8) {
    pool = static_cast<uint8_t*>(allocateLarge(POOL_BYTES)) + 8 - sizeof(size_t);  // results aligned like large ones
    poolLeft = POOL_BYTES - 8;
  }
  auto* item = reinterpret_cast<size_t*>(pool);
  pool += slot * 8;
  poolLeft -= slot * 8;
  *item = slot;
  return item + 1;
}

// How much fits into an allocation.
size_t allocatedBytes(const void* pointer) {
  const size_t slot = static_cast<const size_t*>(pointer)[-1];
  return slot ? slot * 8 - sizeof(size_t) : (static_cast<const Block*>(pointer) - 1)->bytes;
}
#endif

void release(void* pointer) {
  if (!pointer) return;
  if (const size_t slot = static_cast<size_t*>(pointer)[-1]) {
    *static_cast<size_t**>(pointer) = freeSmall[slot];
    freeSmall[slot] = static_cast<size_t*>(pointer);
    return;
  }
  Block* block = static_cast<Block*>(pointer) - 1;
  if (block->previous) {
    block->previous->next = block->next;
  } else {
    blocks = block->next;
  }
  if (block->next) block->next->previous = block->previous;
  host->release(block);
}

}  // namespace

#ifdef CPM_DEVICE
extern "C" void (*__init_array_start[])(void);
extern "C" void (*__init_array_end[])(void);
#endif

namespace cpm {

bool start(const CpmHost* hostApi) {
  if (hostApi->abiVersion != CPM_INTERFACE_VERSION) return false;
  host = hostApi;
#ifdef CPM_DEVICE
  for (auto init = __init_array_start; init != __init_array_end; ++init) (*init)();
#endif
  return true;
}

CpmStatus guard(CpmStatus (*call)(void* context), void* context) {
  if (broken) return CPM_DAMAGED;
  jmp_buf exit;
  jmp_buf* const outer = callExit;
  callExit = &exit;
  CpmStatus status;
  if (setjmp(exit) == 0) {
    status = call(context);
  } else {
    status = exitStatus;
    broken = true;
  }
  callExit = outer;
  return status;
}

void releaseEverything() {
  while (blocks) release(blocks + 1);
}

void fail(CpmStatus status, const char* reason) {
  host->log(reason);
  leave(status);
}

void poll() {
  if (host->shouldStop(host->ctx)) fail(CPM_STOPPED, "stopped by the firmware");
}

void logf(const char* format, ...) {
  char message[160];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  host->log(message);
}

void Text::addNumber(uint32_t value) {
  char digits[12];
  snprintf(digits, sizeof(digits), "%lu", static_cast<unsigned long>(value));
  add(digits);
}

void Text::addUtf8(uint32_t cp) {
  const bool allowed = cp == '\t' || cp == '\n' || cp == '\r' || (cp >= 0x20 && cp < 0xD800) ||
                       (cp >= 0xE000 && cp < 0xFFFE) || (cp >= 0x10000 && cp <= 0x10FFFF);
  if (!allowed) cp = 0xFFFD;
  if (cp < 0x80) {
    add(static_cast<char>(cp));
  } else if (cp < 0x800) {
    add(static_cast<char>(0xC0 | cp >> 6));
    add(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    add(static_cast<char>(0xE0 | cp >> 12));
    add(static_cast<char>(0x80 | (cp >> 6 & 0x3F)));
    add(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    add(static_cast<char>(0xF0 | cp >> 18));
    add(static_cast<char>(0x80 | (cp >> 12 & 0x3F)));
    add(static_cast<char>(0x80 | (cp >> 6 & 0x3F)));
    add(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

void cleanUtf8(const char* text, size_t bytes, Text& out) {
  out.reserve(out.size + bytes + 1);
  const auto* at = reinterpret_cast<const uint8_t*>(text);
  const auto* end = at + bytes;
  if (bytes >= 3 && at[0] == 0xEF && at[1] == 0xBB && at[2] == 0xBF) at += 3;
  while (at < end) {
    const uint8_t lead = *at++;
    if (lead < 0x80) {
      out.add(static_cast<char>(lead < 0x20 && lead != '\t' && lead != '\n' && lead != '\r' ? ' ' : lead));
      continue;
    }
    const int extra = lead >= 0xF0 && lead < 0xF5 ? 3 : lead >= 0xE0 && lead < 0xF0 ? 2 : lead >= 0xC2 && lead < 0xE0;
    uint32_t cp = lead & (0x3F >> extra);
    int got = 0;
    while (got < extra && at + got < end && (at[got] & 0xC0) == 0x80) cp = cp << 6 | (at[got++] & 0x3F);
    const bool valid = extra > 0 && got == extra && cp >= (extra == 1 ? 0x80u : extra == 2 ? 0x800u : 0x10000u);
    out.addUtf8(valid ? cp : 0xFFFD);
    at += got;
  }
}

char* copyText(const char* text, size_t bytes) {
  auto* copy = static_cast<char*>(malloc(bytes + 1));
  memcpy(copy, text, bytes);
  copy[bytes] = '\0';
  return copy;
}

}  // namespace cpm

extern "C" {

#ifdef CPM_OWN_HEAP
// The module's own C library allocates through these.
void* malloc(size_t bytes) { return allocate(bytes); }
void free(void* pointer) { release(pointer); }
void* calloc(size_t count, size_t bytes) {
  size_t total;
  if (__builtin_mul_overflow(count, bytes, &total)) cpm::fail(CPM_NO_MEMORY, "allocation size");
  return memset(allocate(total), 0, total);
}
void* realloc(void* pointer, size_t bytes) {
  if (!pointer) return allocate(bytes);
  const size_t old = allocatedBytes(pointer);
  if (bytes <= old && bytes >= old / 2) return pointer;
  void* moved = allocate(bytes);
  memcpy(moved, pointer, old < bytes ? old : bytes);
  release(pointer);
  return moved;
}
void abort(void) { cpm::fail(CPM_DAMAGED, "aborted"); }
#endif
}
