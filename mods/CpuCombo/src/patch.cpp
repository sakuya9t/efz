#include "patch.h"

#include <string.h>
#include <windows.h>

namespace cpucombo {

namespace {

bool Writable(uintptr_t at, size_t n)
{
    DWORD old;
    return VirtualProtect((void*)at, n, PAGE_EXECUTE_READWRITE, &old) != 0;
}

void Copy(uintptr_t at, const void* bytes, size_t n)
{
    memcpy((void*)at, bytes, n);
    FlushInstructionCache(GetCurrentProcess(), (void*)at, n);
}

std::vector<uint8_t> Rel32(uint8_t opcode, uintptr_t at, const void* target)
{
    std::vector<uint8_t> code(5);
    code[0] = opcode;
    int32_t rel = (int32_t)((uintptr_t)target - (at + 5));
    memcpy(&code[1], &rel, 4);
    return code;
}

} // namespace

bool Readable(uintptr_t at, size_t n)
{
    MEMORY_BASIC_INFORMATION info;
    if (!VirtualQuery((void*)at, &info, sizeof(info)) || info.State != MEM_COMMIT ||
        (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
        return false;
    return at + n <= (uintptr_t)info.BaseAddress + info.RegionSize;
}

bool Holds(uintptr_t at, const uint8_t* bytes, size_t n)
{
    return Readable(at, n) && memcmp((const void*)at, bytes, n) == 0;
}

bool Write(uintptr_t at, const void* bytes, size_t n)
{
    if (!Writable(at, n))
        return false;
    Copy(at, bytes, n);
    return true;
}

bool Redirect(uintptr_t at, size_t size, const void* target)
{
    if (size < 5)
        return false;
    std::vector<uint8_t> code = Rel32(0xe8, at, target);
    code.resize(size, 0x90);
    return Write(at, code.data(), code.size());
}

bool Slot(uintptr_t slot, const void* target, void** old)
{
    if (old)
        *old = *(void**)slot;
    return Write(slot, &target, sizeof(target));
}

Swap Swap::Jump(uintptr_t at, const void* target)
{
    return Swap(at, Rel32(0xe9, at, target));
}

Swap Swap::Return(uintptr_t at, int pop)
{
    if (pop == 0)
        return Swap(at, std::vector<uint8_t>{0xc3});
    return Swap(at, std::vector<uint8_t>{0xc2, (uint8_t)(pop & 0xff), (uint8_t)(pop >> 8)});
}

void Swap::On()
{
    if (on_)
        return;
    if (!Writable(at_, ours_.size()))
        return;
    memcpy(saved_.data(), (const void*)at_, saved_.size());
    Copy(at_, ours_.data(), ours_.size());
    on_ = true;
}

void Swap::Off()
{
    if (!on_)
        return;
    Copy(at_, saved_.data(), saved_.size());
    on_ = false;
}

} // namespace cpucombo
