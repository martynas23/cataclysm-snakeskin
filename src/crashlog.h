#ifndef _CRASHLOG_H_
#define _CRASHLOG_H_

#include <string>

/* Snakeskin: crash logs (crashlog.cpp).  A crash, or a freeze of 30 seconds,
 * writes crashlogs/<crash|freeze>-<date>-<time>.txt: what went wrong, where in
 * the code, the game as it stood at the start of the turn, the last messages
 * and the last keys.
 */
void crashlog_start(const std::string &version, const std::string &dir);
void crashlog_beat();                          // the game is getting on with it
void crashlog_idle(bool waiting);              // waiting for a key is no freeze
void crashlog_key(long ch);
void crashlog_message(const char* text);
void crashlog_state(const std::string &text);  // the game as it stands
void crashlog_test(const std::string &kind);   // test runs: {crash:null} etc.

#endif
