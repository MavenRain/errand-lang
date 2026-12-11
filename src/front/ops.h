#ifndef FRONT_OPS_H
#define FRONT_OPS_H

/* The shared op library for Bool, List, Text, Bytes, and Map ops (S6 U4).
   Both front/eval.c and the native runtime (U5 to U7) call these entries. */

#include "front/core.h"

/* Bool ops */
const Value *ops_bool_not(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_bool_and(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_bool_or(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_bool_eq(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_bool_if(Machine *m, const Value *const *a, uint32_t n);

/* List ops */
const Value *ops_list_len(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_list_append(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_list_get(Machine *m, const Value *const *a, uint32_t n);

/* Text and Bytes ops */
const Value *ops_text_len(Machine *m, Op op, const Value *const *a, uint32_t n);
const Value *ops_text_slice(Machine *m, Op op, const Value *const *a, uint32_t n);
const Value *ops_text_concat(Machine *m, Op op, const Value *const *a, uint32_t n);
const Value *ops_text_test(Machine *m, Op op, const Value *const *a, uint32_t n);
const Value *ops_text_bytes(Machine *m, Op op, const Value *const *a, uint32_t n);
const Value *ops_bytes_dot_i16(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_text_map(Machine *m, Op op, const Value *const *a, uint32_t n);
const Value *ops_text_find(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_text_replace(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_text_split(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_text_lines(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_text_join(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_int_to_text(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_text_to_int(Machine *m, const Value *const *a, uint32_t n);

/* Map ops (KMap and GMap) */
const Value *ops_kmap_get(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_kmap_set(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_map_insert(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_map_delete(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_map_lookup(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_map_fold(Machine *m, const Value *const *a, uint32_t n);
const Value *ops_map_size(Machine *m, const Value *const *a, uint32_t n);

#endif
