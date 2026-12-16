/* Shim C11 <stdalign.h> untuk GCC 4.6.3 (GCCE Symbian), yang belum punya header ini. */
#ifndef NPSX_STDALIGN_H
#define NPSX_STDALIGN_H
#ifndef alignas
#define alignas(x) __attribute__((aligned(x)))
#endif
#ifndef alignof
#define alignof(x) __alignof__(x)
#endif
#define __alignas_is_defined 1
#define __alignof_is_defined 1
#endif
