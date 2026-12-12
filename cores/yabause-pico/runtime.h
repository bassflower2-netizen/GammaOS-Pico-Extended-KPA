/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_RUNTIME_H
#define PICO_SATURN_RUNTIME_H
#include <stddef.h>
void *__wrap_memcpy(void *,const void *,size_t);
void *__wrap_memmove(void *,const void *,size_t);
void *__wrap_memset(void *,int,size_t);
int __wrap_memcmp(const void *,const void *,size_t);
size_t __wrap_strlen(const char *);
int __wrap_strcmp(const char *,const char *);
char *__wrap_strcpy(char *,const char *);
char *__wrap_strncpy(char *,const char *,size_t);
char *__wrap_strcat(char *,const char *);
/* INT_MIN has no representable absolute value; fail before signed overflow. */
int __wrap_abs(int);
/* Preserve compiler fortification: overflow cannot return or copy partial data. */
void *__wrap___memcpy_chk(void *,const void *,size_t,size_t);
char *__wrap___strcpy_chk(char *,const char *,size_t);
#endif
