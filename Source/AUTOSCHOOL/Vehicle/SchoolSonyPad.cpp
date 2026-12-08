// читаем данные геймпада и восстанавливаем оборванную связь

#include "Vehicle/SchoolSonyPad.h"
#include "Vehicle/SchoolSonyHaptics.h"
#include "HAL/PlatformTime.h"
#include "Async/Async.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <hidsdi.h>
#include <hidpi.h>
#include <Xinput.h>

namespace
{
// запрос калибровки и сопряжения включает подробные сообщения по беспроводной связи
uint32 RequestEnhancedReports(FString Path, int32 Size)
{
    if (Size < 41 || Size > 4096)
        return ERROR_INVALID_PARAMETER;
    HANDLE H = CreateFileW(*Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    if (H == INVALID_HANDLE_VALUE)
        H = CreateFileW(*Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0,
                        nullptr);
    if (H == INVALID_HANDLE_VALUE)
        return GetLastError();
    TArray<uint8> B;
    B.SetNumZeroed(Size);
    B[0] = 0x09;
    bool OK = HidD_GetFeature(H, B.GetData(), B.Num()) != 0;
    FMemory::Memzero(B.GetData(), B.Num());
    B[0] = 0x05;
    const bool Calibration = HidD_GetFeature(H, B.GetData(), B.Num()) != 0;
    OK = OK || Calibration;
    const DWORD Error = OK ? 0 : GetLastError();
    CloseHandle(H);
    return Error;
}

struct FReader
{
    HANDLE Device = INVALID_HANDLE_VALUE, Event = nullptr;
    OVERLAPPED Op{};
    PHIDP_PREPARSED_DATA Preparsed = nullptr;
    TArray<uint8> Buffer;
    bool bPending = false;
    double LastScan = -100, LastData = -100;
    FSchoolSonyFrame State;
    FString DevicePath;
    int32 OutputReportSize = 0, FeatureReportSize = 0, ReportID = 0, Attempts = 0;
    double LastFeature = -100;
    TFuture<uint32> FeatureTask;

    void EnableEnhanced(double Now)
    {
        if (FeatureTask.IsValid())
        {
            if (!FeatureTask.IsReady())
                return;
            const uint32 Error = FeatureTask.Get();
            FeatureTask = TFuture<uint32>();
            UE_LOG(LogTemp, Display, TEXT("SCHOOL_HID_FEATURE result=%u attempt=%d"), Error, Attempts);
        }
        if (Device == INVALID_HANDLE_VALUE || Buffer.Num() == 64 || ReportID == 0x31 ||
            !FSchoolSonyPad::IsForeground())
            return;
        if (Now - LastFeature < 2.0 || FeatureReportSize < 41)
            return;
        LastFeature = Now;
        ++Attempts;
        const FString Path = DevicePath;
        const int32 Size = FeatureReportSize;
        FeatureTask =
            Async(EAsyncExecution::ThreadPool, [Path, Size]() { return RequestEnhancedReports(Path, Size); });
    }

    ~FReader()
    {
        Close();
    }

    void Close()
    {
        FSchoolSonyHaptics::Reset();
        DevicePath.Reset();
        OutputReportSize = FeatureReportSize = ReportID = 0;
        LastFeature = -100;
        if (Device != INVALID_HANDLE_VALUE)
        {
            if (bPending)
            {
                CancelIoEx(Device, &Op);
                DWORD Done = 0;
                GetOverlappedResult(Device, &Op, &Done, TRUE);
            }
            CloseHandle(Device);
            Device = INVALID_HANDLE_VALUE;
        }
        if (Event)
        {
            CloseHandle(Event);
            Event = nullptr;
        }
        if (Preparsed)
        {
            HidD_FreePreparsedData(Preparsed);
            Preparsed = nullptr;
        }
        bPending = false;
        State = FSchoolSonyFrame();
        LastData = -100;
    }

    bool HasXInput()
    {
        using FGet = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
        static HMODULE Module = LoadLibraryW(L"xinput1_4.dll");
        static FGet Get = Module ? reinterpret_cast<FGet>(GetProcAddress(Module, "XInputGetState")) : nullptr;
        if (!Get)
            return false;
        XINPUT_STATE S{};
        for (DWORD I = 0; I < 4; ++I)
            if (Get(I, &S) == ERROR_SUCCESS)
                return true;
        return false;
    }

    void Open()
    {
        UINT Count = 0;
        if (GetRawInputDeviceList(nullptr, &Count, sizeof(RAWINPUTDEVICELIST)) == (UINT)-1 || Count == 0)
            return;
        TArray<RAWINPUTDEVICELIST> List;
        List.SetNum(Count);
        if (GetRawInputDeviceList(List.GetData(), &Count, sizeof(RAWINPUTDEVICELIST)) == (UINT)-1)
            return;
        for (const auto& Entry : List)
        {
            if (Entry.dwType != RIM_TYPEHID)
                continue;
            RID_DEVICE_INFO Info{};
            Info.cbSize = sizeof(Info);
            UINT Sz = sizeof(Info);
            if (GetRawInputDeviceInfoW(Entry.hDevice, RIDI_DEVICEINFO, &Info, &Sz) == (UINT)-1)
                continue;
            if (Info.hid.dwVendorId != 0x054c ||
                (Info.hid.dwProductId != 0x0ce6 && Info.hid.dwProductId != 0x0df2) ||
                Info.hid.usUsagePage != 1 || Info.hid.usUsage != 5)
                continue;
            UINT N = 0;
            GetRawInputDeviceInfoW(Entry.hDevice, RIDI_DEVICENAME, nullptr, &N);
            if (!N)
                continue;
            TArray<WCHAR> Name;
            Name.SetNumZeroed(N + 1);
            if (GetRawInputDeviceInfoW(Entry.hDevice, RIDI_DEVICENAME, Name.GetData(), &N) == (UINT)-1)
                continue;
            Device = CreateFileW(Name.GetData(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                 OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
            if (Device == INVALID_HANDLE_VALUE)
                continue;
            HIDP_CAPS Caps{};
            if (!HidD_GetPreparsedData(Device, &Preparsed) ||
                HidP_GetCaps(Preparsed, &Caps) != HIDP_STATUS_SUCCESS || Caps.InputReportByteLength < 10 ||
                Caps.InputReportByteLength > 512)
            {
                Close();
                continue;
            }
            DevicePath = FString(Name.GetData());
            OutputReportSize = Caps.OutputReportByteLength;
            FeatureReportSize = Caps.FeatureReportByteLength;
            Buffer.SetNumZeroed(Caps.InputReportByteLength);
            Event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            if (!Event)
            {
                Close();
                continue;
            }
            LastData = FPlatformTime::Seconds();
            UE_LOG(LogTemp, Display, TEXT("SchoolSonyPad: native Sony DualSense HID opened, report size %d"),
                   Buffer.Num());
            return;
        }
    }

    static float Stick(uint8 V)
    {
        float X = FMath::Clamp((float(V) - 127.5f) / 127.5f, -1.f, 1.f);
        const float D = 0.12f;
        return FMath::Abs(X) <= D ? 0.f : FMath::Sign(X) * (FMath::Abs(X) - D) / (1.f - D);
    }

    void Parse(DWORD N)
    {
        if (N < 10)
            return;
        const auto* B = Buffer.GetData();

        // в сообщении с кодом 0x31 пропускаем первые два байта
        int Offset = -1, Button = -1, Trigger = -1;
        if (B[0] == 0x31 && N >= 12)
        {
            Offset = 2;
            Trigger = 6;
            Button = 9;
            FSchoolSonyHaptics::SetDevice(DevicePath, OutputReportSize, false);
        }
        // читаем полное сообщение по кабелю или короткое по беспроводной связи
        else if (B[0] == 1 && Buffer.Num() == 64)
        {
            Offset = 1;
            Trigger = 5;
            Button = 8;
            FSchoolSonyHaptics::SetDevice(DevicePath, OutputReportSize, true);
        }
        else if (B[0] == 1 && N >= 10)
        {
            Offset = 1;
            Trigger = 8;
            Button = 5;
        }
        if (Offset < 0 || Button + 2 >= int(N) || Trigger + 1 >= int(N))
            return;
        if (ReportID != B[0])
        {
            if (ReportID == 0x31 && B[0] == 1 && Buffer.Num() != 64)
                FSchoolSonyHaptics::Reset();
            ReportID = B[0];
            UE_LOG(LogTemp, Display, TEXT("SCHOOL_HID_REPORT id=0x%02x input=%d output=%d"), ReportID,
                   Buffer.Num(), OutputReportSize);
        }
        State.bConnected = true;
        State.Steer = Stick(B[Offset]);
        State.LookX = Stick(B[Offset + 2]);
        State.LookY = Stick(B[Offset + 3]);
        State.Brake = B[Trigger] / 255.f;
        State.Gas = B[Trigger + 1] / 255.f;
        const uint8 Face = B[Button] & 240, Shoulders = B[Button + 1], Extra = B[Button + 2];
        State.PressedFace |= Face & ~State.Face;
        State.PressedShoulders |= Shoulders & ~State.Shoulders;
        State.PressedExtra |= Extra & ~State.Extra;
        State.Hat = B[Button] & 15;
        State.Face = Face;
        State.Shoulders = Shoulders;
        State.Extra = Extra;
        LastData = FPlatformTime::Seconds();
    }

    FSchoolSonyFrame Poll()
    {
        const double Now = FPlatformTime::Seconds();
        if (Now - LastScan > 2.0)
        {
            LastScan = Now;
            if (Device == INVALID_HANDLE_VALUE)
                Open();
        }
        State.PressedFace = State.PressedShoulders = State.PressedExtra = 0;
        if (Device == INVALID_HANDLE_VALUE)
            return State;
        for (int I = 0; I < 32; ++I)
        {
            DWORD Done = 0;
            if (bPending)
            {
                if (!GetOverlappedResult(Device, &Op, &Done, FALSE))
                {
                    if (GetLastError() == ERROR_IO_INCOMPLETE)
                        break;
                    Close();
                    break;
                }
                bPending = false;
                Parse(Done);
            }
            if (Device == INVALID_HANDLE_VALUE)
                break;
            ResetEvent(Event);
            Op = {};
            Op.hEvent = Event;
            if (ReadFile(Device, Buffer.GetData(), Buffer.Num(), &Done, &Op))
            {
                Parse(Done);
                continue;
            }
            if (GetLastError() == ERROR_IO_PENDING)
            {
                bPending = true;
                break;
            }
            Close();
            break;
        }
        if (Now - LastData > 1.0)
            Close();
        EnableEnhanced(FPlatformTime::Seconds());
        return State;
    }
};

FReader Reader;
}

bool FSchoolSonyPad::IsForeground()
{
    DWORD Pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &Pid);
    return Pid == GetCurrentProcessId();
}

#include "Windows/HideWindowsPlatformTypes.h"

FSchoolSonyFrame FSchoolSonyPad::Poll()
{
    return Reader.Poll();
}

void FSchoolSonyPad::Close()
{
    Reader.Close();
}

int32 FSchoolSonyPad::ReportId()
{
    return Reader.ReportID;
}

int32 FSchoolSonyPad::FeatureAttempts()
{
    return Reader.Attempts;
}
#else
FSchoolSonyFrame FSchoolSonyPad::Poll()
{
    return {};
}

void FSchoolSonyPad::Close()
{
}

int32 FSchoolSonyPad::ReportId()
{
    return 0;
}

int32 FSchoolSonyPad::FeatureAttempts()
{
    return 0;
}

bool FSchoolSonyPad::IsForeground()
{
    return true;
}
#endif
