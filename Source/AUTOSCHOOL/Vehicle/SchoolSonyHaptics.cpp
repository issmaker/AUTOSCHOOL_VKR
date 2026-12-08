// передаём геймпаду команды вибрации и сопротивления курков

#include "Vehicle/SchoolSonyHaptics.h"
#include "HAL/PlatformTime.h"

namespace
{
// формат сообщений взят из драйвера Sony для Linux, смещения эффектов из SDL
// для зон курков использован TriggerEffectGenerator автора Nielk1 под лицензией MIT
void EncodeTrigger(uint8* D, int32 Start, int32 Level, bool bGas, uint8 PulseHz)
{
    FMemory::Memzero(D, 11);
    Level = FMath::Clamp(Level, 0, 3);
    Start = FMath::Clamp(Start, 0, 9);
    if (!Level)
    {
        D[0] = 0x05;
        return;
    }
    uint16 Zones = 0;
    uint32 Force = 0;
    for (int32 I = Start; I < 10; ++I)
    {
        Zones |= uint16(1u << I);
        int32 ZoneLevel = (bGas && Level == 2 && I < 6) ? 1 : Level;
        if (PulseHz)
            ZoneLevel = Level + (bGas ? 1 : 2);
        Force |= uint32(ZoneLevel - 1) << (3 * I);
    }
    // курок пульсирует сам пока действует команда
    D[0] = PulseHz ? 0x26 : 0x21;
    D[1] = uint8(Zones);
    D[2] = uint8(Zones >> 8);
    for (int32 J = 0; J < 4; ++J)
        D[3 + J] = uint8(Force >> (8 * J));
    D[9] = PulseHz;
}

uint32 CrcStep(uint32 C, uint8 V)
{
    C ^= V;
    for (int32 I = 0; I < 8; ++I)
        C = (C >> 1) ^ ((C & 1) ? 0xedb88320u : 0u);
    return C;
}

uint32 MakePacket(uint8* B, uint8 Seq, uint8 Low, uint8 High, int32 L2, int32 R2,
                  bool bABSPulse = false, bool bTractionPulse = false)
{
    FMemory::Memzero(B, 78);
    B[0] = 0x31;
    B[1] = (Seq & 15) << 4;
    B[2] = 0x10;
    B[3] = 0x0f;
    B[5] = FMath::Min<uint8>(High, 65);
    B[6] = FMath::Min<uint8>(Low, 65);
    EncodeTrigger(B + 13, 3, R2, true, bTractionPulse ? 10 : 0);
    EncodeTrigger(B + 24, 2, L2, false, bABSPulse ? 15 : 0);
    uint32 CRC = CrcStep(0xffffffffu, 0xa2);
    for (int32 I = 0; I < 74; ++I)
        CRC = CrcStep(CRC, B[I]);
    CRC = ~CRC;
    for (int32 I = 0; I < 4; ++I)
        B[74 + I] = uint8(CRC >> (8 * I));
    return CRC;
}
}

bool FSchoolSonyHaptics::PacketSelfTest()
{
    uint8 B[78];
    const bool bOldModes = MakePacket(B, 0, 0, 0, 0, 0) == 0x87bff09fu &&
                           MakePacket(B, 7, 40, 25, 3, 1) == 0x3f6aa4a6u;
    MakePacket(B, 0, 0, 0, 2, 2, true, false);
    const bool bBrakeOnly = B[24] == 0x26 && B[25] == 0xfc && B[26] == 0x03 && B[33] == 15 &&
                            B[13] == 0x21 && B[22] == 0;
    MakePacket(B, 0, 0, 0, 2, 2, false, true);
    const bool bGasOnly = B[13] == 0x26 && B[14] == 0xf8 && B[15] == 0x03 && B[22] == 10 &&
                          B[24] == 0x21 && B[33] == 0;
    MakePacket(B, 0, 0, 0, 0, 0, true, true);
    return bOldModes && bBrakeOnly && bGasOnly && B[13] == 0x05 && B[24] == 0x05;
}

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"

namespace
{
struct FOutput
{
    FString Path;
    int32 Size = 0;
    bool bUSB = false, bPending = false, bActive = false;
    HANDLE Dev = INVALID_HANDLE_VALUE, Event = nullptr;
    OVERLAPPED Op{};
    uint8 Packet[547]{};
    uint8 Seq = 0;
    double LastSend = -100, LastOpen = -100, QueuedAt = -100;
    uint8 LastLow = 0, LastHigh = 0;
    int32 LastL2 = 0, LastR2 = 0;
    bool bLastABSPulse = false, bLastTractionPulse = false;
    FSchoolHapticStatus Status;

    void Drop()
    {
        if (Dev != INVALID_HANDLE_VALUE)
        {
            if (bPending)
            {
                CancelIoEx(Dev, &Op);
                DWORD Done = 0;
                GetOverlappedResult(Dev, &Op, &Done, TRUE);
            }
            CloseHandle(Dev);
            Dev = INVALID_HANDLE_VALUE;
        }
        if (Event)
        {
            CloseHandle(Event);
            Event = nullptr;
        }
        bPending = bActive = false;
    }

    void Fail(DWORD Err)
    {
        ++Status.Failures;
        Status.LastError = Err;
        if (Status.Failures == 1 || Status.Failures % 30 == 0)
            UE_LOG(LogTemp, Warning, TEXT("SCHOOL_HID_WRITE_ERROR code=%u failures=%d"), Err,
                   Status.Failures);
        Drop();
        LastOpen = FPlatformTime::Seconds();
    }

    bool Open()
    {
        if (Dev != INVALID_HANDLE_VALUE)
            return true;
        if (Path.IsEmpty() || Size < 1 || Size > 547 || !(bUSB ? Size >= 63 : Size >= 78) ||
            !FSchoolSonyHaptics::PacketSelfTest())
            return false;
        const double Now = FPlatformTime::Seconds();
        if (Now - LastOpen < .75)
            return false;
        LastOpen = Now;
        Dev = CreateFileW(*Path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                          FILE_FLAG_OVERLAPPED, nullptr);
        if (Dev == INVALID_HANDLE_VALUE)
        {
            Fail(GetLastError());
            return false;
        }
        Event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!Event)
        {
            Fail(GetLastError());
            return false;
        }
        UE_LOG(LogTemp, Display, TEXT("SCHOOL_HID_OUTPUT_OPEN transport=%s size=%d"),
               bUSB ? TEXT("USB") : TEXT("BT"), Size);
        return true;
    }

    bool Acknowledge(DWORD Done)
    {
        bPending = false;
        if (Done != DWORD(Size))
        {
            Fail(ERROR_WRITE_FAULT);
            return false;
        }
        if (++Status.CompletedWrites == 1)
            UE_LOG(LogTemp, Display, TEXT("SCHOOL_HID_OUTPUT_OK bytes=%u"), Done);
        Status.LastError = 0;
        bActive = true;
        return true;
    }

    bool Complete(bool Wait)
    {
        if (!bPending)
            return true;
        DWORD Done = 0;
        if (Wait && WaitForSingleObject(Event, 100) != WAIT_OBJECT_0)
        {
            Fail(ERROR_TIMEOUT);
            return false;
        }
        if (GetOverlappedResult(Dev, &Op, &Done, FALSE))
            return Acknowledge(Done);
        DWORD Err = GetLastError();
        if (Err == ERROR_IO_INCOMPLETE)
        {
            if (FPlatformTime::Seconds() - QueuedAt > .25)
            {
                Fail(ERROR_TIMEOUT);
            }
            return false;
        }
        Fail(Err);
        return false;
    }

    bool Send(uint8 Low, uint8 High, int32 L2, int32 R2, bool Wait,
              bool bABSPulse = false, bool bTractionPulse = false)
    {
        if (!Open())
            return false;
        if (!Complete(Wait))
            return false;
        if (Dev == INVALID_HANDLE_VALUE)
            return false;
        FMemory::Memzero(Packet, sizeof(Packet));
        if (bUSB)
        {
            uint8 BT[78];
            MakePacket(BT, 0, Low, High, L2, R2, bABSPulse, bTractionPulse);
            Packet[0] = 0x02;
            FMemory::Memcpy(Packet + 1, BT + 3, 47);
        }
        else
            MakePacket(Packet, Seq++, Low, High, L2, R2, bABSPulse, bTractionPulse);
        ResetEvent(Event);
        Op = {};
        Op.hEvent = Event;
        DWORD Done = 0;
        if (WriteFile(Dev, Packet, DWORD(Size), &Done, &Op))
            return Acknowledge(Done);
        const DWORD Err = GetLastError();
        if (Err != ERROR_IO_PENDING)
        {
            Fail(Err);
            return false;
        }
        bPending = true;
        QueuedAt = FPlatformTime::Seconds();
        return Wait ? Complete(true) : true;
    }

    void Stop()
    {
        if (Dev != INVALID_HANDLE_VALUE)
        {
            // перед закрытием устройства обнуляем оба мотора и сопротивление курков
            if (Complete(true) && Dev != INVALID_HANDLE_VALUE)
                Send(0, 0, 0, 0, true);
        }
        Drop();
        Seq = 0;
        LastSend = LastOpen = -100;
        LastLow = LastHigh = 0;
        LastL2 = LastR2 = 0;
        bLastABSPulse = bLastTractionPulse = false;
    }
};

FOutput& Output()
{
    static FOutput* State = new FOutput();
    return *State;
}
}

void FSchoolSonyHaptics::SetDevice(const FString& Path, int32 Size, bool USB)
{
    auto& S = Output();
    if (S.Path != Path || S.Size != Size || S.bUSB != USB)
    {
        S.Stop();
        S.Path = Path;
        S.Size = Size;
        S.bUSB = USB;
        S.Status = FSchoolHapticStatus();
    }
}

bool FSchoolSonyHaptics::Update(float Low, float High, int32 L2, int32 R2,
                                bool bABSPulse, bool bTractionPulse)
{
    auto& S = Output();
    Low = FMath::Clamp(Low, 0.f, .25f);
    High = FMath::Clamp(High, 0.f, .25f);
    L2 = FMath::Clamp(L2, 0, 3);
    R2 = FMath::Clamp(R2, 0, 3);
    bABSPulse &= L2 > 0;
    bTractionPulse &= R2 > 0;
    const bool Active = Low > .001f || High > .001f || L2 > 0 || R2 > 0;
    if (!Active)
    {
        if (S.Dev != INVALID_HANDLE_VALUE)
            S.Stop();
        return false;
    }
    if (!S.Complete(false))
        return S.bActive;
    const double Now = FPlatformTime::Seconds();
    const uint8 L = uint8(Low * 255.f), H = uint8(High * 255.f);
    const bool Changed = L != S.LastLow || H != S.LastHigh || L2 != S.LastL2 || R2 != S.LastR2 ||
                         bABSPulse != S.bLastABSPulse || bTractionPulse != S.bLastTractionPulse;
    const bool Edge = (L == 0 && H == 0) != (S.LastLow == 0 && S.LastHigh == 0);
    const bool bPulseStopped = (S.bLastABSPulse && !bABSPulse) || (S.bLastTractionPulse && !bTractionPulse);

    // повторяем команду через равные интервалы, после ошибки подключаем геймпад снова
    if (!Changed && S.bActive && Now - S.LastSend < .40)
        return true;
    if (!Edge && !bPulseStopped && Now - S.LastSend < .035)
        return S.bActive;
    if (S.Send(L, H, L2, R2, false, bABSPulse, bTractionPulse))
    {
        S.LastSend = Now;
        S.LastLow = L;
        S.LastHigh = H;
        S.LastL2 = L2;
        S.LastR2 = R2;
        S.bLastABSPulse = bABSPulse;
        S.bLastTractionPulse = bTractionPulse;
    }
    return S.bActive;
}

FSchoolHapticStatus FSchoolSonyHaptics::GetStatus()
{
    auto& S = Output();
    auto R = S.Status;
    R.Configured = !S.Path.IsEmpty();
    R.USB = S.bUSB;
    R.Pending = S.bPending;
    R.Open = S.Dev != INVALID_HANDLE_VALUE;
    return R;
}

void FSchoolSonyHaptics::Reset()
{
    auto& S = Output();
    S.Stop();
    S.Path.Reset();
    S.Size = 0;
    S.bUSB = false;
}

#include "Windows/HideWindowsPlatformTypes.h"
#else
void FSchoolSonyHaptics::SetDevice(const FString&, int32, bool)
{
}

bool FSchoolSonyHaptics::Update(float, float, int32, int32, bool, bool)
{
    return false;
}

FSchoolHapticStatus FSchoolSonyHaptics::GetStatus()
{
    return {};
}

void FSchoolSonyHaptics::Reset()
{
}
#endif
