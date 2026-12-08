#pragma once

#include "CoreMinimal.h"

enum class ESchoolHomeItem : int32
{
    Lessons, FreePractice, Progress, History, Settings, Controls, Exit, Count
};

namespace SchoolMainMenu
{
    constexpr int32 Count = static_cast<int32>(ESchoolHomeItem::Count);

    inline int32 Move(int32 Index, bool Up, bool Down, bool Left, bool Right)
    {
        if (Up != Down)
        {
            const int32 Column = Index % 2;
            const int32 Rows = (Count + 1 - Column) / 2;
            Index = Column + 2 * ((Index / 2 + (Down ? 1 : Rows - 1)) % Rows);
        }
        if (Left != Right && (Index ^ 1) < Count)
            Index ^= 1;
        return Index;
    }
}
