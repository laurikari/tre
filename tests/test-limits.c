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

#ifndef USE_SYSTEM_REGEX
      if (shift == MAX_SHIFT && size > TRE_MAX_STRING)
	{
	  /* An explicit length above INT_MAX must still find an early match. */
	  buf[0] = '\0';
	  buf[1] = 'x';
	  error = regcomp(&preg, "x", REG_EXTENDED);
	  check(error == REG_OK);
	  if (error == REG_OK)
	    {
	      check(tre_regnexec(&preg, buf, size, 1, pm, 0) == REG_OK
		    && pm[0].rm_so == 1 && pm[0].rm_eo == 2);
	      regfree(&preg);
	    }
	  buf[1] = 'a';
	}
#endif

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
typedef struct {
  unsigned int widths[3];
  unsigned int index;
  int compares;
} backref_source;

static int
backref_get_char(tre_char_t *c, unsigned int *pos_add, void *context)
{
  backref_source *source = context;

  *c = source->index < 3 ? 'x' : '\0';
  *pos_add = source->index < 3 ? source->widths[source->index] : 0;
  source->index++;
  return *c == '\0';
}

static void
backref_rewind(size_t pos, void *context)
{
  backref_source *source = context;
  size_t offset = 0;

  source->index = 0;
  while (source->index < 3 && offset < pos)
    offset += source->widths[source->index++];
}

static int
backref_compare(size_t pos1, size_t pos2, size_t len, void *context)
{
  backref_source *source = context;

  source->compares++;
  return pos1 != source->widths[0]
    || pos2 != (size_t)source->widths[0] + source->widths[1]
    || len != source->widths[1];
}

typedef struct {
  unsigned int first, second, index;
  int have_second;
} lookahead_source;

static int
lookahead_get_char(tre_char_t *c, unsigned int *pos_add, void *context)
{
  lookahead_source *source = context;

  *c = source->index == 0 ? 'x'
    : source->index == 1 && source->have_second ? 'y' : '\0';
  *pos_add = source->index == 0 ? source->first
    : source->index == 1 && source->have_second ? source->second : 0;
  source->index++;
  return *c == '\0';
}

static void
lookahead_rewind(size_t pos, void *context)
{
  lookahead_source *source = context;

  source->index = pos == 0 ? 0 : pos == source->first ? 1 : 2;
}

static int
lookahead_compare(size_t pos1, size_t pos2, size_t len, void *context)
{
  (void)pos1;
  (void)pos2;
  (void)len;
  (void)context;
  return 1;
}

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
#ifdef TRE_APPROX
      width = TRE_MAX_STRING;
      check(tre_reguexec(&preg, &source, 1, &pm, REG_APPROX_MATCHER)
	    == REG_OK && pm.rm_so == 0 && pm.rm_eo == TRE_MAX_STRING);
      width = TRE_MAX_STRING + 1U;
      check(tre_reguexec(&preg, &source, 1, &pm, REG_APPROX_MATCHER)
	    == REG_OK && pm.rm_so == 0 && pm.rm_eo == 0);
#endif
      regfree(&preg);
    }

  /* The back reference may end at the last representable offset, but
     must be rejected before comparing when it would pass that offset. */
  error = regcomp(&preg, "^x(x)\\1", REG_EXTENDED);
  check(error == REG_OK);
  if (error == REG_OK)
    {
      backref_source state = { { 1, (TRE_MAX_STRING - 1U) / 2U,
				      (TRE_MAX_STRING - 1U) / 2U }, 0, 0 };
      tre_str_source backref = { backref_get_char, backref_rewind,
				 backref_compare, &state };

      check(tre_reguexec(&preg, &backref, 1, &pm, 0) == REG_OK
	    && pm.rm_so == 0 && pm.rm_eo == TRE_MAX_STRING
	    && state.compares == 1);
      state.widths[0] = 2;
      state.widths[2] = 1;
      state.index = 0;
      state.compares = 0;
      check(tre_reguexec(&preg, &backref, 1, &pm, 0) == REG_NOMATCH
	    && state.compares == 0);
      state.widths[0] = 1;
      state.widths[1] = 1;
      state.widths[2] = TRE_MAX_STRING;
      state.index = 0;
      state.compares = 0;
      check(tre_reguexec(&preg, &backref, 1, &pm, 0) == REG_NOMATCH
	    && state.compares == 1);
      regfree(&preg);
    }

  /* An exhausted alternative must not hide a saved alternative. */
  error = regcomp(&preg, "a|x", REG_EXTENDED);
  check(error == REG_OK);
  if (error == REG_OK)
    {
      backref_source state = { { TRE_MAX_STRING, 1, 0 }, 0, 0 };
      tre_str_source input = { backref_get_char, backref_rewind,
			       backref_compare, &state };

      check(tre_reguexec(&preg, &input, 1, &pm,
			 REG_BACKTRACKING_MATCHER) == REG_OK
	    && pm.rm_so == 0 && pm.rm_eo == TRE_MAX_STRING);
      state.widths[0] = 1;
      state.widths[1] = TRE_MAX_STRING;
      state.index = 0;
      check(tre_reguexec(&preg, &input, 1, &pm,
			 REG_BACKTRACKING_MATCHER) == REG_OK
	    && pm.rm_so == 0 && pm.rm_eo == 1);
      regfree(&preg);
    }

  /* An over-limit lookahead is still a real character for assertions. */
  error = regcomp(&preg, "^x$", REG_EXTENDED);
  check(error == REG_OK);
  if (error == REG_OK)
    {
      lookahead_source state = { 1, TRE_MAX_STRING, 0, 1 };
      tre_str_source input = { lookahead_get_char, lookahead_rewind,
			       lookahead_compare, &state };

      check(tre_reguexec(&preg, &input, 1, &pm, 0) == REG_NOMATCH);
      state.index = 0;
      check(tre_reguexec(&preg, &input, 1, &pm,
			 REG_BACKTRACKING_MATCHER) == REG_NOMATCH);
      state.first = TRE_MAX_STRING;
      state.second = 1;
      state.index = 0;
      check(tre_reguexec(&preg, &input, 1, &pm, 0) == REG_NOMATCH);
      state.index = 0;
      check(tre_reguexec(&preg, &input, 1, &pm,
			 REG_BACKTRACKING_MATCHER) == REG_NOMATCH);
      state.have_second = 0;
      state.index = 0;
      check(tre_reguexec(&preg, &input, 1, &pm, 0) == REG_OK
	    && pm.rm_so == 0 && pm.rm_eo == TRE_MAX_STRING);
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
