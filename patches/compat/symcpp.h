/* Pengganti <symcpp.h> milik Symbian SDK untuk build static core.
   Header asli mendeklarasikan operator new/delete dan bentrok (linkage C vs C++)
   saat dipakai dengan g++ 4.6.3 Sourcery. Kode core tidak memakai operator itu. */
#ifndef NPSX_SYMCPP_H
#define NPSX_SYMCPP_H
#endif
