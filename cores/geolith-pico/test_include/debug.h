#ifndef GEO_TEST_DEBUG_H
#define GEO_TEST_DEBUG_H
#include <stdlib.h>
#define INFO 0
#define dputc(level,c) ((void)(c))
#define dputs(level,s) ((void)(s))
#define panic(...) abort()
#endif
