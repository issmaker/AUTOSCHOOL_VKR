// параметры для разработки действуют при проверке, в выпуске курсант входит в свою учётную запись
#pragma once
#include "CoreMinimal.h"
#include "Misc/CommandLine.h"

inline const TCHAR* SchoolDevelopmentCommandLine()
{
#if UE_BUILD_SHIPPING
    return TEXT("");
#else
    return FCommandLine::Get();
#endif
}
