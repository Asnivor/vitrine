/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Vitrine contributors */

/* What Vitrine sets in sljit. Its memory comes from devices/cpu/recompiler, so that nothing is allocated while a machine
   runs, and so does the memory that the code goes to, which may be mapped twice: once to write, once to run. */

#ifndef VITRINE_SLJIT_CONFIG_PRE_H
#define VITRINE_SLJIT_CONFIG_PRE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif
void* vitrine_sljit_malloc(size_t size, void* allocator_data);
void vitrine_sljit_free(void* memory, void* allocator_data);
#ifdef __cplusplus
}
#endif

#define SLJIT_MALLOC(size, allocator_data) vitrine_sljit_malloc((size), (allocator_data))
#define SLJIT_FREE(memory, allocator_data) vitrine_sljit_free((memory), (allocator_data))

#define SLJIT_UTIL_STACK 0
#define SLJIT_VERBOSE 0
#define SLJIT_EXECUTABLE_ALLOCATOR 0
/* Only for the distance between the two mappings: with the line above, sljit's own allocator isn't in. */
#define SLJIT_PROT_EXECUTABLE_ALLOCATOR 1
#define SLJIT_WX_EXECUTABLE_ALLOCATOR 0
#define SLJIT_MALLOC_EXEC(size, data) NULL
#define SLJIT_FREE_EXEC(memory, data)

#endif
