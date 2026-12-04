#ifndef PS1_TEST_DEBUG_H
#define PS1_TEST_DEBUG_H
#include <stdio.h>
#include <stdlib.h>
#define INFO 1
static inline void dputc(int level,char c) { (void)level;(void)c; }
#define panic(...) do { fprintf(stderr,__VA_ARGS__); abort(); } while(0)
#endif
