// Changing efz.exe's code and data in memory.
//
// Two kinds of change. Lasting ones, written once when the DLL loads, at sites whose
// bytes are first checked against the original's: a call redirected to one of the mod's
// functions (Redirect), a vtable slot (Slot). And swaps, written while the mod plans on
// copies of the fight and taken back after (Swap): each remembers the bytes that were
// there when it was put on, whoever wrote them, and writes them back.
#ifndef CPUCOMBO_PATCH_H
#define CPUCOMBO_PATCH_H

#include <stddef.h>
#include <stdint.h>
#include <vector>

namespace cpucombo {

// The n bytes at `at` are in memory (committed).
bool Readable(uintptr_t at, size_t n);
// The bytes at `at` are `bytes` (n of them).
bool Holds(uintptr_t at, const uint8_t* bytes, size_t n);
// Writes n bytes over code or read-only data (made writable for good: the swaps below
// write the same pages every frame).
bool Write(uintptr_t at, const void* bytes, size_t n);
// The `size` bytes at `at` (a call instruction, 5 or 6 bytes) become a direct call of
// `target`, padded with nops.
bool Redirect(uintptr_t at, size_t size, const void* target);
// The vtable slot at `slot` points at `target`; *old (when given) gets what it pointed at.
bool Slot(uintptr_t slot, const void* target, void** old);

class Swap {
public:
    // `ours` will go over the bytes at `at` while the swap is on.
    Swap(uintptr_t at, const std::vector<uint8_t>& ours) : at_(at), ours_(ours), saved_(ours.size()) {}
    // A jump to `target` (5 bytes).
    static Swap Jump(uintptr_t at, const void* target);
    // `ret` or `ret n`: the function returns at once.
    static Swap Return(uintptr_t at, int pop);

    void On();
    void Off();
    uintptr_t At() const { return at_; }

private:
    uintptr_t at_;
    std::vector<uint8_t> ours_, saved_;
    bool on_ = false;
};

} // namespace cpucombo

#endif
