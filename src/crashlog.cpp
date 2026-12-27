#include "crashlog.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <csignal>
#include <exception>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#include <cxxabi.h>
#include <direct.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <execinfo.h>
#endif
#endif

extern int SCRIPT_MODE;

/* What a log needs is kept in plain fixed buffers as the game goes along: once
 * something has crashed, neither the Game nor the heap can be trusted.
 */
namespace {

const int KEYS = 80, MESSAGES = 30, FRAMES = 48;
const int FREEZE_SECONDS = 30, MAX_FREEZES = 5;

char VERSION_TEXT[64] = "", LOG_DIR[400] = "crashlogs", LOG_PATH[500] = "";
long key_ring[KEYS];
int keys_seen = 0;
char message_ring[MESSAGES][240];
int messages_seen = 0;
char state_text[2][1200];
volatile int state_now = 0;
char what_text[400] = "";
volatile long beats = 0;
volatile bool idle = false;

void write_keys(FILE* f)
{
  fprintf(f, "\nLast keys (oldest first):\n ");
  for (int i = (keys_seen > KEYS ? keys_seen - KEYS : 0); i < keys_seen; i++) {
    long k = key_ring[i % KEYS];
    if (k > ' ' && k < 127) fprintf(f, " %c", (char)k);
    else if (k == ' ') fprintf(f, " Space");
    else if (k == '\n' || k == '\r') fprintf(f, " Enter");
    else if (k == 27) fprintf(f, " Esc");
    else if (k == '\t') fprintf(f, " Tab");
    else fprintf(f, " [%ld]", k);
  }
  fprintf(f, "\n");
}

void write_game(FILE* f)
{
  fprintf(f, "\nThe game at the start of that turn:\n%s\n",
          state_text[state_now][0] ? state_text[state_now] : "  no game in progress");
  write_keys(f);
  fprintf(f, "\nLast messages (oldest first):\n");
  for (int i = (messages_seen > MESSAGES ? messages_seen - MESSAGES : 0); i < messages_seen; i++) {
    fprintf(f, "  %s\n", message_ring[i % MESSAGES]);
  }
  fflush(f);
}

FILE* open_log(const char* kind)
{
#ifdef _WIN32
  _mkdir(LOG_DIR);
#else
  mkdir(LOG_DIR, 0755);
#endif
  char when[40] = "";
  time_t now = time(NULL);
  strftime(when, sizeof(when), "%Y-%m-%d-%H%M%S", localtime(&now));
  snprintf(LOG_PATH, sizeof(LOG_PATH), "%s/%s-%s.txt", LOG_DIR, kind, when);
  return fopen(LOG_PATH, "w");
}

#ifdef _WIN32

HANDLE main_thread = NULL, crash_event = NULL, done_event = NULL;
volatile LONG crashed = 0;
volatile bool log_written = false;
DWORD crash_code = 0;
void* crash_address = NULL;
ULONG_PTR crash_target = 0;
bool have_target = false;
DWORD64 crash_frames[FRAMES];
int num_crash_frames = 0;

// The return addresses from a stopped place in the code up to main()
int walk_stack(CONTEXT c, DWORD64* out)
{
  int n = 0;
  while (n < FRAMES && c.Rip) {
    out[n++] = c.Rip;
    DWORD64 base = 0;
    PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(c.Rip, &base, NULL);
    if (!fn) {                       // no unwind data: a leaf, or a jump to nowhere
      if (IsBadReadPtr((void*)c.Rsp, 8)) break;
      c.Rip = *(DWORD64*)c.Rsp;
      c.Rsp += 8;
    } else {
      void* handler = NULL;
      DWORD64 frame = 0;
      RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, fn, &c, &handler, &frame, NULL);
    }
  }
  return n;
}

const char* code_name(DWORD code)
{
  switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:      return "access violation";
    case EXCEPTION_STACK_OVERFLOW:        return "stack overflow";
    case EXCEPTION_ILLEGAL_INSTRUCTION:   return "illegal instruction";
    case EXCEPTION_INT_DIVIDE_BY_ZERO:    return "divide by zero";
    case EXCEPTION_IN_PAGE_ERROR:         return "in-page error";
    case 0xC0000374:                      return "heap corruption";
    case 0:                               return "the program gave up (abort)";
    default:                              return "exception";
  }
}

// Function names come out of the exe's own symbol table (it isn't stripped)
struct Symbols
{
  const unsigned char* file;
  DWORD size, count, sections_at, num_sections, stamp;
  const IMAGE_SYMBOL* table;
  const char* strings;

  Symbols() : file(NULL), size(0), count(0), sections_at(0), num_sections(0), stamp(0),
              table(NULL), strings(NULL)
  {
    char path[MAX_PATH];
    if (!GetModuleFileNameA(NULL, path, MAX_PATH)) return;
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    size = GetFileSize(h, NULL);
    HANDLE m = CreateFileMappingA(h, NULL, PAGE_READONLY, 0, 0, NULL);
    if (!m) return;
    file = (const unsigned char*)MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0);
    if (!file) return;
    DWORD pe = ((const IMAGE_DOS_HEADER*)file)->e_lfanew;
    const IMAGE_FILE_HEADER* head = (const IMAGE_FILE_HEADER*)(file + pe + 4);
    stamp = head->TimeDateStamp;
    num_sections = head->NumberOfSections;
    sections_at = pe + 4 + sizeof(IMAGE_FILE_HEADER) + head->SizeOfOptionalHeader;
    DWORD at = head->PointerToSymbolTable;
    if (!at || at + (DWORD64)head->NumberOfSymbols * IMAGE_SIZEOF_SYMBOL >= size) return;
    count = head->NumberOfSymbols;
    table = (const IMAGE_SYMBOL*)(file + at);
    strings = (const char*)(file + at + count * IMAGE_SIZEOF_SYMBOL);
  }

// The function holding this offset into the program, and how far into it
  bool name(DWORD rva, char* out, int len, DWORD &into) const
  {
    if (!table) return false;
    const IMAGE_SECTION_HEADER* sec = (const IMAGE_SECTION_HEADER*)(file + sections_at);
    const IMAGE_SYMBOL* best = NULL;
    DWORD best_at = 0;
    for (DWORD i = 0; i < count; i += 1 + table[i].NumberOfAuxSymbols) {
      const IMAGE_SYMBOL &s = table[i];
      if (s.SectionNumber < 1 || s.SectionNumber > (int)num_sections || s.Type != 0x20) continue;
      DWORD at = sec[s.SectionNumber - 1].VirtualAddress + s.Value;
      if (at <= rva && (!best || at > best_at)) {
        best = &s;
        best_at = at;
      }
    }
    if (!best) return false;
    if (best->N.Name.Short) snprintf(out, len, "%.8s", (const char*)best->N.ShortName);
    else snprintf(out, len, "%s", strings + best->N.Name.Long);
    into = rva - best_at;
    return true;
  }
};

void write_frames(FILE* f, const DWORD64* frames, int n)
{
  Symbols sym;
  DWORD64 base = (DWORD64)GetModuleHandle(NULL);
  DWORD image = ((IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew))->OptionalHeader.SizeOfImage;
  DWORD64 prefers = 0x140000000ULL;
  if (sym.file) {
    const IMAGE_NT_HEADERS* nt = (const IMAGE_NT_HEADERS*)
        (sym.file + ((const IMAGE_DOS_HEADER*)sym.file)->e_lfanew);
    prefers = nt->OptionalHeader.ImageBase;
  }
  fprintf(f, "\nBuild %08lx.  Where it was (innermost first; tools/crashlog.ps1 adds files and lines):\n",
          (unsigned long)sym.stamp);
// First without touching the heap, in case that's what broke; then readable names
  for (int i = 0; i < n; i++) {
    if (frames[i] >= base && frames[i] < base + image) {
      fprintf(f, "  @%llx\n", (unsigned long long)(frames[i] - base + prefers - (i ? 1 : 0)));
    }
  }
  fflush(f);
  fprintf(f, "\n");
  for (int i = 0; i < n; i++) {
    char nm[1000];
    DWORD into = 0;
    if (frames[i] < base || frames[i] >= base + image) {
      HMODULE mod = NULL;
      char path[MAX_PATH] = "?";
      if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                             GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                             (LPCSTR)frames[i], &mod)) {
        GetModuleFileNameA(mod, path, MAX_PATH);
      }
      const char* leaf = strrchr(path, '\\');
      fprintf(f, "  %2d  (%s)\n", i, leaf ? leaf + 1 : path);
    } else if (sym.name((DWORD)(frames[i] - base) - (i ? 1 : 0), nm, sizeof(nm), into)) {
      int bad = 0;
      char* plain = abi::__cxa_demangle(nm, NULL, NULL, &bad);
      fprintf(f, "  %2d  %s +0x%lx\n", i, (plain && !bad) ? plain : nm, (unsigned long)into);
      free(plain);
    } else {
      fprintf(f, "  %2d  ?\n", i);
    }
    fflush(f);
  }
}

void write_crash()
{
  FILE* f = open_log("crash");
  if (!f) return;
  fprintf(f, "%s crashed: %s", VERSION_TEXT, code_name(crash_code));
  if (crash_code) fprintf(f, " (0x%08lx)", (unsigned long)crash_code);
  if (have_target) fprintf(f, " at address 0x%llx", (unsigned long long)crash_target);
  if (what_text[0]) fprintf(f, "\n%s", what_text);
  fprintf(f, "\n");
  write_game(f);
  write_frames(f, crash_frames, num_crash_frames);
  fclose(f);
}

// Called with the main thread's place in the code caught while it ran
void write_freeze()
{
  CONTEXT c;
  memset(&c, 0, sizeof(c));
  c.ContextFlags = CONTEXT_FULL;
  static DWORD64 frames[FRAMES];
  int n = 0;
  if (SuspendThread(main_thread) == (DWORD)-1) return;
  if (GetThreadContext(main_thread, &c)) n = walk_stack(c, frames);
  ResumeThread(main_thread);
  FILE* f = open_log("freeze");
  if (!f) return;
  fprintf(f, "%s stopped answering for %d seconds\n", VERSION_TEXT, FREEZE_SECONDS);
  write_game(f);
  write_frames(f, frames, n);
  fclose(f);
}

// Its own thread, so a crash that used up the stack can still be written down
DWORD WINAPI watch(LPVOID)
{
  long last = beats;
  int still = 0, freezes = 0;
  while (true) {
    if (WaitForSingleObject(crash_event, 1000) == WAIT_OBJECT_0) {
      write_crash();
      log_written = true;
      if (!SCRIPT_MODE && LOG_PATH[0]) {
        char text[700];
        snprintf(text, sizeof(text), "Snakeskin has crashed.\n\nA crash log was saved to\n%s", LOG_PATH);
        MessageBoxA(NULL, text, "Snakeskin", MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
      }
      SetEvent(done_event);
      return 0;
    }
    if (idle || beats != last) {
      last = beats;
      still = 0;
    } else if (++still == FREEZE_SECONDS && freezes < MAX_FREEZES) {
      freezes++;
      write_freeze();
    }
  }
}

void report(CONTEXT* c)
{
  if (InterlockedExchange(&crashed, 1)) {       // a second crash while writing the first
    if (GetCurrentThreadId() != GetThreadId(main_thread)) return;
    WaitForSingleObject(done_event, 15000);
    return;
  }
  num_crash_frames = walk_stack(*c, crash_frames);
  SetEvent(crash_event);
  if (WaitForSingleObject(done_event, 15000) != WAIT_OBJECT_0 && log_written) {
    WaitForSingleObject(done_event, INFINITE);  // the message box is still up
  }
}

LONG WINAPI on_exception(EXCEPTION_POINTERS* e)
{
  DWORD code = e->ExceptionRecord->ExceptionCode;
  if ((code & 0x20FFFFFF) == 0x20474343) {      // a C++ throw nobody caught: on to on_terminate
    return EXCEPTION_CONTINUE_EXECUTION;
  }
  crash_code = code;
  crash_address = e->ExceptionRecord->ExceptionAddress;
  if (code == EXCEPTION_ACCESS_VIOLATION && e->ExceptionRecord->NumberParameters >= 2) {
    crash_target = e->ExceptionRecord->ExceptionInformation[1];
    have_target = true;
  }
  report(e->ContextRecord);
  return EXCEPTION_EXECUTE_HANDLER;
}

void report_here()
{
  static CONTEXT c;
  RtlCaptureContext(&c);
  report(&c);
}

#else   // Linux (nothing on the web build: it has no signals to catch)

void write_signal(const char* what)
{
  FILE* f = open_log("crash");
  if (!f) return;
  fprintf(f, "%s crashed: %s\n%s\n", VERSION_TEXT, what, what_text);
  write_game(f);
#ifdef __GLIBC__
  void* frames[FRAMES];
  int n = backtrace(frames, FRAMES);
  fprintf(f, "\nWhere it was (innermost first):\n");
  fflush(f);
  backtrace_symbols_fd(frames, n, fileno(f));
#endif
  fclose(f);
}

void report_here() { write_signal("the program gave up (abort)"); }

void on_signal(int sig)
{
  signal(sig, SIG_DFL);
  write_signal(sig == SIGSEGV ? "segmentation fault" : sig == SIGFPE ? "arithmetic error" :
               "illegal instruction");
  raise(sig);
}

#endif

void on_abort(int)
{
  signal(SIGABRT, SIG_DFL);
  report_here();
  _exit(3);
}

void on_terminate()
{
  std::exception_ptr p = std::current_exception();
  if (p) {
    try {
      std::rethrow_exception(p);
    } catch (std::exception &e) {
      snprintf(what_text, sizeof(what_text), "Uncaught exception: %s", e.what());
    } catch (...) {
      snprintf(what_text, sizeof(what_text), "Uncaught exception");
    }
  }
  abort();
}

} // namespace

void crashlog_start(const std::string &version, const std::string &dir)
{
  snprintf(VERSION_TEXT, sizeof(VERSION_TEXT), "%s", version.c_str());
  snprintf(LOG_DIR, sizeof(LOG_DIR), "%s", dir.c_str());
#ifdef _WIN32
  DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &main_thread,
                  0, FALSE, DUPLICATE_SAME_ACCESS);
  crash_event = CreateEvent(NULL, TRUE, FALSE, NULL);
  done_event = CreateEvent(NULL, TRUE, FALSE, NULL);
  ULONG spare = 64 * 1024;                      // stack left to report an overflow with
  SetThreadStackGuarantee(&spare);
  CreateThread(NULL, 0, watch, NULL, 0, NULL);
  SetUnhandledExceptionFilter(on_exception);
#elif !defined(__EMSCRIPTEN__)
  signal(SIGSEGV, on_signal);
  signal(SIGFPE, on_signal);
  signal(SIGILL, on_signal);
#endif
#ifndef __EMSCRIPTEN__
  signal(SIGABRT, on_abort);
  std::set_terminate(on_terminate);
#endif
}

void crashlog_beat() { beats = beats + 1; }

void crashlog_idle(bool waiting)
{
  idle = waiting;
  crashlog_beat();
}

void crashlog_key(long ch)
{
  key_ring[keys_seen % KEYS] = ch;
  if (++keys_seen >= KEYS * 1000) keys_seen = KEYS;   // (a multiple of KEYS: the ring stays put)
}

void crashlog_message(const char* text)
{
  char* out = message_ring[messages_seen % MESSAGES];
  size_t n = 0;
  for (const char* c = text; *c && n + 1 < sizeof(message_ring[0]); c++) {
    if (!strncmp(c, "<c=", 3)) {                // leave out the colour tags
      const char* end = strchr(c, '>');
      if (end) { c = end; continue; }
    }
    out[n++] = *c;
  }
  out[n] = 0;
  if (++messages_seen >= MESSAGES * 1000) messages_seen = MESSAGES;
}

void crashlog_state(const std::string &text)
{
  int next = 1 - state_now;
  snprintf(state_text[next], sizeof(state_text[0]), "%s", text.c_str());
  state_now = next;
}

namespace {
volatile int sink = 0;
int __attribute__((noinline)) dig_deep(int n)
{
  volatile char room[4000];
  room[n % 4000] = (char)n;
  return dig_deep(n + 1) + room[n % 4000];
}
}

void crashlog_test(const std::string &kind)
{
  if (kind == "null") {
    int* volatile p = NULL;
    *p = 1;
  } else if (kind == "abort") {
    abort();
  } else if (kind == "throw") {
    throw std::runtime_error("a test");
  } else if (kind == "overflow") {
    sink = dig_deep(1);
  } else if (kind == "freeze") {                      // 40 seconds, then carries on
    for (time_t end = time(NULL) + 40; time(NULL) < end; ) sink = sink + 1;
  }
}
