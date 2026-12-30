#include "memory/Packed.h"

#include "main.h"
#include "memory/Mpu.h"
#include "memory/PackedForm.h"
#include "memory/SdramHeap.h"

// The linker's: where it is unpacked to (ITCM's code first, then RAM_D1's tables), where those go, and the end of the
// image, where tools/pack_image.py puts the packed form.
extern "C" uint8_t _siitcm[], _epacked[], _copied_on[], _packed_code[], _sdata[], _edata[];
extern "C" uint32_t _sitcm[], _eitcm[], _stables[], _etables[], _sd1code[], _ed1code[], _sd2code[], _ed2code[],
    _sd3code[], _ed3code[];
extern "C" const uint8_t _sidata[];
extern "C" void (*_slate[])(), (*_elate[])();

namespace memory {

void unpack() {
    const uint8_t* const form = _sidata + (_edata - _sdata);
    const uint32_t bytes = (uint32_t)(_epacked - _siitcm);
    const uint32_t code = (uint32_t)(uintptr_t)_packed_code;
    // Its model, 57 KB, lies in ITCM and 96 KB more in RAM_D1: where the sound's code goes afterwards, so nothing runs
    // there yet.
    static_assert(sizeof(packed::Model) <= 64 * 1024 - 0x100 && sizeof(packed::Second) <= 96 * 1024,
                  "ITCMRAM, and the ASSERT for .d1code, in the linker script");
    void *const first = _sitcm, *const second = _sd1code;
    packed::Reader(*(packed::Model*)first, *(packed::Second*)second, form + sizeof(uint32_t))
        .read(_siitcm, bytes, code);
    packed::turnCode(_siitcm, code, -1);
    if (packed::checksum(_siitcm, bytes) != *(const uint32_t*)form) Error_Handler();
    const uint32_t* from = (const uint32_t*)_siitcm;
    for (uint32_t* to = _sitcm; to < _eitcm;) *to++ = *from++;
    for (uint32_t* to = _stables; to < _etables;) *to++ = *from++;
    for (uint32_t* to = _sd1code; to < _ed1code;) *to++ = *from++;
    for (uint32_t* to = _sd2code; to < _ed2code;) *to++ = *from++;   // none, in a build with the debug mailbox
    for (uint32_t* to = _sd3code; to < _ed3code;) *to++ = *from++;
    mpuSealPacked();   // its barriers also separate the copy from the first call of it
}

void makeLate() {
    for (void (**make)() = _slate; make < _elate; ++make) (*make)();
}

size_t packedGiven() { return (size_t)_copied_on / kGivenStep * kGivenStep; }

}   // namespace memory
