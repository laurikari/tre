#ifdef HAVE_CONFIG_H
#include <config.h>
#endif /* HAVE_CONFIG_H */

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef USE_SYSTEM_REGEX
# include <regex.h>
# ifndef REG_BASIC
#  define REG_BASIC 0
# endif
# ifndef REG_OK
#  define REG_OK 0
# endif
#else
# include "tre-internal.h"
# define regcomp tre_regcomp
# define regexec tre_regexec
# define regfree tre_regfree
#endif

#ifndef ASAN
# if defined(__SANITIZE_ADDRESS__)
#  define ASAN 1
# elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#   define ASAN 1
#  endif
# endif
#endif

#define MIN_SHIFT 2
#ifdef ASAN
# define MAX_SHIFT 24
#else
# define MAX_SHIFT 32
#endif

static int ntests, nok;

static void ok(void) { fputc('+', stderr); ntests++; nok++; }
static void notok(void) { fputc('-', stderr); ntests++; }
static void done(void) { fputc('\n', stderr); exit(nok == ntests ? 0 : 1); }
#define check(expr) do { ((expr) ? ok() : notok()); } while (0)

/*
 * These tests exercise TRE_MAX_RE / TRE_MAX_STRING and allocate large
 * amounts of memory.  They will most likely not run on a 32-bit system.
 */
static void
limits(void)
{
  regmatch_t pm[9];
  regex_t preg;
  size_t npm = sizeof(pm) / sizeof(pm[0]);
  size_t size;
  char *buf;
  int error, expect, shift;

  if ((size = 1ULL << MAX_SHIFT) == 0 || (buf = malloc(size + 1)) == NULL) {
    notok();
  } else {
    memset(buf, 'a', size);
    buf[size] = '\0';
    for (shift = MIN_SHIFT; shift <= MAX_SHIFT; shift++) {
      fprintf(stderr, "%d", shift);
      if ((size = 1ULL << shift) == 0) {
	notok();
	continue;
      }
      buf[0] = buf[size - 1] = 'x';
      buf[size] = '\0';

#ifdef USE_SYSTEM_REGEX
      expect = REG_OK;
#else
      /* expected outcome of regcomp() for a regex this size */
      expect = size <= TRE_MAX_RE ? REG_OK : REG_ESPACE;
#endif

      /* compile a BRE size characters long */
      error = regcomp(&preg, buf, REG_BASIC);
      if (error != expect) {
	notok();
      } else if (error == REG_OK) {
	ok();
	regfree(&preg);
      } else {
	ok();
      }

      /* compile an ERE size characters long */
      error = regcomp(&preg, buf, REG_EXTENDED);
      if (error != expect) {
	notok();
      } else if (error == REG_OK) {
	ok();
	regfree(&preg);
      } else {
	ok();
      }

#ifdef USE_SYSTEM_REGEX
      expect = REG_OK;
#else
      /* expected outcome of regexec() for a string this size */
      expect = size <= TRE_MAX_STRING ? REG_OK : REG_NOMATCH;
#endif

      /* match a BRE with a string size characters long */
      error = regcomp(&preg, "x\\(aa*\\)x", REG_BASIC);
      if (error == REG_OK) {
	ok();
	error = regexec(&preg, buf, npm, pm, 0);
	if (error != expect) {
	  notok();
	} else if (error == REG_OK) {
	  ok();
	  check(pm[0].rm_so == 0 && (size_t)pm[0].rm_eo == size);
	  check(pm[1].rm_so == 1 && (size_t)pm[1].rm_eo == size - 1);
	} else {
	  ok();
	}
	regfree(&preg);
      } else {
	notok();
      }

      /* match an ERE with a string size characters long */
      error = regcomp(&preg, "x(a+)x", REG_EXTENDED);
      if (error == REG_OK) {
	ok();
	error = regexec(&preg, buf, npm, pm, 0);
	if (error != expect) {
	  notok();
	} else if (error == REG_OK) {
	  ok();
	  check(pm[0].rm_so == 0 && (size_t)pm[0].rm_eo == size);
	  check(pm[1].rm_so == 1 && (size_t)pm[1].rm_eo == size - 1);
	} else {
	  ok();
	}
	regfree(&preg);
      } else {
	notok();
      }

      /* undo our changes to the buffer */
      buf[0] = buf[size - 1] = buf[size] = 'a';
      fflush(stderr);
    }
    free(buf);
  }
}

/*
 * These tests exercise TRE_MAX_POS / TRE_MAX_TRANS and don't interact
 * well with the various memory tricks which retest plays.
 */
static void
extras(void)
{
  static const struct {
    const char *regex;
    int result;
  } testcases[] = {
    { "(a*){13}", REG_OK },
    { "((a*){13}){13}", REG_OK },
    { "(((a*){13}){13}){13}", REG_OK },
    { "((((a*){13}){13}){13}){13}", REG_ESPACE },
#ifndef ASAN
    { "(((((a*){13}){13}){13}){13}){13}", REG_ESPACE },
#endif
  };
  regex_t preg;
  int error;

  fputc('X', stderr);
  for (unsigned int i = 0; i < sizeof(testcases) / sizeof(testcases[0]); i++)
    {
      error = regcomp(&preg, testcases[i].regex, REG_EXTENDED);
      check(error == testcases[i].result);
      if (error == REG_OK)
	regfree(&preg);
    }
}

#ifndef USE_SYSTEM_REGEX
/* Supply a single character of the requested width. */
static int
get_char(tre_char_t *c, unsigned int *pos_add, void *context)
{
  unsigned int *width = context;

  *pos_add = *width;
  *width = 0;
  *c = *pos_add ? 'x' : '\0';
  return *pos_add == 0;
}

static void
offset_limits(void)
{
  unsigned int width;
  tre_str_source source = { get_char, NULL, NULL, &width };
  regmatch_t pm;
  regex_t preg;
  int error;

  /* The last representable offset is valid.  A character that would
     take us past it must not contribute to a match. */
  error = regcomp(&preg, "x*", REG_EXTENDED);
  check(error == REG_OK);
  if (error == REG_OK)
    {
      width = TRE_MAX_STRING;
      check(tre_reguexec(&preg, &source, 1, &pm, 0) == REG_OK
	    && pm.rm_so == 0 && pm.rm_eo == TRE_MAX_STRING);
      width = TRE_MAX_STRING + 1U;
      check(tre_reguexec(&preg, &source, 1, &pm, 0) == REG_OK
	    && pm.rm_so == 0 && pm.rm_eo == 0);
      regfree(&preg);
    }

  /* Negating the full character range leaves no character to match. */
#ifdef TRE_WCHAR
  const wchar_t pattern[] = { '[', '^', 0, '-', TRE_CHAR_MAX, ']' };
  error = tre_regwncomp(&preg, pattern, elementsof(pattern), REG_EXTENDED);
#else
  const char pattern[] = "[^\0-\xff]";
  error = tre_regncomp(&preg, pattern, sizeof(pattern) - 1, REG_EXTENDED);
#endif
  check(error == REG_OK);
  if (error == REG_OK)
    {
      check(regexec(&preg, "x", 1, &pm, 0) == REG_NOMATCH);
      regfree(&preg);
    }
}
#endif

int
main(void)
{
#ifndef USE_SYSTEM_REGEX
  offset_limits();
#endif
  limits();
  extras();
  done();
}
