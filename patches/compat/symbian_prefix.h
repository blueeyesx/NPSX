/* Header yang di-force-include ke semua kompilasi C/C++ (mengganti -include gcce.h langsung).
   File assembler (.S) juga memakai CFLAGS, jadi bagian C harus dilewati di sana. */
#ifndef __ASSEMBLER__
#include <gcce/gcce.h>
#endif
