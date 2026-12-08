// The x87 control word. The game computes on the x87 with whatever precision its thread
// was left at (Direct3D 9, under EfzRevival's DDRAW.dll, sets it to single), and the
// network match's other side computes the same: the mod's code may not change it. Each
// of its entries from the game keeps it and puts it back.
#ifndef CPUCOMBO_FPU_H
#define CPUCOMBO_FPU_H

namespace cpucombo {

inline unsigned short FpuControl()
{
    unsigned short cw;
#ifdef _MSC_VER
    __asm fnstcw cw
#else
    __asm__ __volatile__("fnstcw %0" : "=m"(cw));
#endif
    return cw;
}

inline void SetFpuControl(unsigned short cw)
{
#ifdef _MSC_VER
    __asm fldcw cw
#else
    __asm__ __volatile__("fldcw %0" : : "m"(cw));
#endif
}

// Keeps the control word of the scope's start and puts it back at its end.
class FpuKeep {
public:
    FpuKeep() : cw_(FpuControl()) {}
    ~FpuKeep()
    {
        if (FpuControl() != cw_)
            SetFpuControl(cw_);
    }

private:
    unsigned short cw_;
};

} // namespace cpucombo

#endif
