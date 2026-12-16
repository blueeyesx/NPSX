// Stub unwinder untuk core PCSX-ReARMed (statis).
// libsupc++.a (eh_personality.o) ikut ter-link karena core punya objek C++, tetapi simbol
// _Unwind_* tidak tersedia di import library Symbian pada link GCCE. Core dikompilasi tanpa
// penggunaan exception secara nyata, jadi fungsi ini tidak pernah dipanggil saat runtime.
extern "C" {

typedef unsigned int unwind_ptr_t;
struct NpsxUnwindContext;
struct NpsxUnwindException;

unwind_ptr_t _Unwind_GetDataRelBase(NpsxUnwindContext*)  { return 0; }
unwind_ptr_t _Unwind_GetTextRelBase(NpsxUnwindContext*)  { return 0; }
unwind_ptr_t _Unwind_GetRegionStart(NpsxUnwindContext*)  { return 0; }
void*        _Unwind_GetLanguageSpecificData(NpsxUnwindContext*) { return 0; }
int          __gnu_unwind_frame(NpsxUnwindException*, NpsxUnwindContext*) { return 9; } // _URC_FAILURE

}
