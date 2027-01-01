#include "drawn.h"
#include <cstdio>

/* Snakeskin: fetching one file from the web, for drawn.cpp.  Windows does it itself (WinINet);
 * elsewhere the curl program does, and without one the game just keeps its own tiles.
 */

const size_t MOST = 16 << 20;

#if defined(_WIN32)

#include <windows.h>
#include <wininet.h>

int web_get(const std::string &url, std::string &etag, std::string &body)
{
  DWORD status = 0, size = sizeof(status), wait = 15000;
  HINTERNET net = InternetOpenA("Snakeskin", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
  if (!net) return 0;
  InternetSetOptionA(net, INTERNET_OPTION_CONNECT_TIMEOUT, &wait, sizeof(wait));
  InternetSetOptionA(net, INTERNET_OPTION_RECEIVE_TIMEOUT, &wait, sizeof(wait));
  std::string ask = etag.empty() ? "" : "If-None-Match: " + etag + "\r\n";
  HINTERNET page = InternetOpenUrlA(net, url.c_str(), ask.empty() ? NULL : ask.c_str(), (DWORD)ask.size(),
                                    INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_NO_COOKIES |
                                    INTERNET_FLAG_NO_UI, 0);
  if (page) {
    HttpQueryInfoA(page, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &size, NULL);
    char buf[16384];
    DWORD n = sizeof(buf);
    if (status == 200) {
      etag = HttpQueryInfoA(page, HTTP_QUERY_ETAG, buf, &n, NULL) ? std::string(buf, n) : "";
      BOOL ok;
      while ((ok = InternetReadFile(page, buf, sizeof(buf), &n)) && n > 0 && body.size() < MOST) body.append(buf, n);
      if (!ok || n > 0) status = 0;
    }
    InternetCloseHandle(page);
  }
  InternetCloseHandle(net);
  return status;
}

#elif defined(__EMSCRIPTEN__)

int web_get(const std::string &, std::string &, std::string &)
{
  return 0;
}

#else

#include <cstdlib>
#include <strings.h>

// Only what's in addresses and etags reaches the shell
static bool plain(const std::string &s)
{
  return s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:/._-\"") == std::string::npos;
}

int web_get(const std::string &url, std::string &etag, std::string &body)
{
  if (!plain(url) || !plain(etag)) return 0;
  std::string cmd = "curl -s -i --suppress-connect-headers --max-time 30 -A Snakeskin ";
  if (!etag.empty()) cmd += "-H 'If-None-Match: " + etag + "' ";
  FILE* p = popen((cmd + "'" + url + "' 2>/dev/null").c_str(), "r");
  if (!p) return 0;
  std::string all;
  char buf[16384];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), p)) > 0 && all.size() < MOST) all.append(buf, n);
  size_t end = all.find("\r\n\r\n"), word = all.find(' ');
  if (pclose(p) != 0 || end == std::string::npos || word > end) return 0;
  int status = atoi(all.c_str() + word);
  if (status != 200) return status;
  etag.clear();
  for (size_t at = all.find("\r\n"); at < end; at = all.find("\r\n", at + 2)) {
    if (strncasecmp(all.c_str() + at + 2, "etag:", 5) != 0) continue;
    size_t from = all.find_first_not_of(" ", at + 7);
    etag = all.substr(from, all.find("\r\n", from) - from);
  }
  body = all.substr(end + 4);
  return status;
}

#endif
