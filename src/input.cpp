#include "pad.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>

// This library is loaded by the game's DirectInput 7 import. Delegate device
// ownership and the actual hardware to Windows.
#pragma comment(linker, "/EXPORT:DirectInputCreateEx=_CreateForGame@20")

namespace {
std::wstring besideGame(const wchar_t* name) {
    wchar_t file[MAX_PATH]{};
    GetModuleFileNameW(nullptr, file, MAX_PATH);
    std::wstring path(file);
    return path.substr(0, path.find_last_of(L'\\') + 1) + name;
}

void logLine(const char* line, bool reset = false) {
    FILE* f = nullptr;
    if (!_wfopen_s(&f, besideGame(L"Gothic2Pad.log").c_str(), reset ? L"w" : L"a")) {
        std::fprintf(f, "%s\n", line);
        std::fclose(f);
    }
}

pad::Settings loadSettings() {
    pad::Settings s;
    auto file = besideGame(L"Gothic2Pad.ini");
    auto read = [&](const char* name, int fallback, int low, int high, const wchar_t* section = L"Pad") {
        std::wstring key(name, name + std::strlen(name));
        int v = GetPrivateProfileIntW(section, key.c_str(), fallback, file.c_str());
        return std::clamp(v, low, high);
    };
    s.enabled = read("Enabled", 1, 0, 1) != 0;
    s.centerWindow = read("CenterWindow", 0, 0, 1) != 0;
    s.slot = read("Slot", -1, -1, 3);
    s.move = read("MoveDeadzone", 24, 0, 95) / 100.;
    s.look = read("LookDeadzone", 18, 0, 95) / 100.;
    s.trigger = read("Trigger", 15, 1, 100) / 100.;
    s.speedX = read("LookX", s.speedX, 0, 15000);
    s.speedY = read("LookY", s.speedY, 0, 15000);
    s.invert = read("InvertY", 0, 0, 1) != 0;
    for (int i = 0; i < pad::Count; ++i)
        s.key[i] = static_cast<BYTE>(read(pad::names[i], s.key[i], 0, 255, L"Keys"));
    return s;
}

const pad::Settings& settings() {
    static const auto cfg = loadSettings();
    return cfg;
}

XINPUT_GAMEPAD sample() {
    static int slot = -1;
    static ULONGLONG nextScan = 0;
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    if (pid != GetCurrentProcessId()) return {};
    XINPUT_STATE state{};
    if (slot >= 0) {
        if (XInputGetState(slot, &state) == ERROR_SUCCESS) return state.Gamepad;
        slot = -1;
        logLine("Controller disconnected");
    }
    const auto now = GetTickCount64();
    if (now >= nextScan) {
        nextScan = now + 750;
        for (int i = 0; i < XUSER_MAX_COUNT; ++i) {
            if (settings().slot >= 0 && i != settings().slot) continue;
            if (XInputGetState(i, &state) == ERROR_SUCCESS) {
                slot = i;
                logLine("Controller connected");
                return state.Gamepad;
            }
        }
    }
    return {};
}

bool supportedDevice(REFIID iid) {
    return iid == IID_IDirectInputDeviceA || iid == IID_IDirectInputDevice2A ||
           iid == IID_IDirectInputDevice7A;
}

#define DELEGATE(method, args, values) HRESULT STDMETHODCALLTYPE method args override { return real->method values; }

class Device final : public IDirectInputDevice7A {
    IDirectInputDevice7A* real;
    std::atomic<ULONG> refs{1};
    bool keyboard;
    bool reportedState = false, reportedData = false;
    pad::Events events;
    pad::Chords chords;
    pad::Camera camera;
    LARGE_INTEGER last{}, frequency{};
    HWND gameWindow = nullptr;
    ULONGLONG nextCheck = 0;
    RECT previous{};
    bool positioned = false;

    void centerOnce() {
        if (positioned || !settings().centerWindow || !IsWindowVisible(gameWindow) ||
            IsIconic(gameWindow) || IsZoomed(gameWindow)) return;
        const auto style = GetWindowLongW(gameWindow,GWL_STYLE);
        if ((style & WS_CAPTION) != WS_CAPTION || (style & WS_CHILD)) return;
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        RECT bounds{};
        if (!GetWindowRect(gameWindow,&bounds) ||
            !GetMonitorInfoW(MonitorFromWindow(gameWindow,MONITOR_DEFAULTTONEAREST),&info)) return;
        const auto& work = info.rcWork;
        int dx = (work.right-work.left) - (bounds.right-bounds.left);
        int dy = (work.bottom-work.top) - (bounds.bottom-bounds.top);
        if (dx < 0 || dy < 0) return;
        positioned = true;
        SetWindowPos(gameWindow,nullptr,work.left+dx/2,work.top+dy/2,0,0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    // Help diagnose window / focus issues with legacy renderers. Only inspect
    // the window that the game supplied to DirectInput for this device.
    void reportWindow() {
        if (!keyboard || !gameWindow) return;
        const auto now = GetTickCount64();
        if (now < nextCheck) return;
        nextCheck = now + 2000;
        centerOnce();
        RECT area{};
        POINT corner{};
        if (!GetClientRect(gameWindow,&area) || !ClientToScreen(gameWindow,&corner)) return;
        OffsetRect(&area,corner.x,corner.y);
        if (EqualRect(&area,&previous)) return;
        previous = area;
        char line[128];
        sprintf_s(line,"Game client %ldx%ld at (%ld,%ld)",area.right-area.left,
                  area.bottom-area.top,area.left,area.top);
        logLine(line);
    }

    POINT motion() {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        double dt = last.QuadPart ? double(now.QuadPart - last.QuadPart) / frequency.QuadPart : 1./60;
        last = now;
        return camera.step(settings(), sample(), dt);
    }
public:
    Device(IDirectInputDevice7A* device, bool keys) : real(device), keyboard(keys) {
        QueryPerformanceFrequency(&frequency);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (!supportedDevice(iid) && iid != IID_IUnknown) return real->QueryInterface(iid,out);
        *out = this;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG left = --refs;
        if (!left) { real->Release(); delete this; }
        return left;
    }
    HRESULT STDMETHODCALLTYPE Unacquire() override {
        events = {};
        chords = {};
        last = {};
        camera = {};
        return real->Unacquire();
    }
    HRESULT STDMETHODCALLTYPE GetDeviceState(DWORD bytes, void* out) override {
        reportWindow();
        HRESULT hr = real->GetDeviceState(bytes,out);
        if (FAILED(hr) || !out) return hr;
        if (!reportedState) {
            logLine(keyboard ? "Keyboard state" : "Mouse state");
            reportedState = true;
        }
        if (keyboard && bytes == 256) {
            auto k = pad::map(settings(), sample(), chords);
            for (size_t i = 0; i < k.size(); ++i) static_cast<BYTE*>(out)[i] |= k[i];
        } else if (!keyboard && (bytes == sizeof(DIMOUSESTATE) || bytes == sizeof(DIMOUSESTATE2))) {
            auto d = motion();
            auto m = static_cast<DIMOUSESTATE*>(out);
            m->lX += d.x;
            m->lY += d.y;
        }
        return hr;
    }
    HRESULT STDMETHODCALLTYPE GetDeviceData(DWORD size, DIDEVICEOBJECTDATA* out, DWORD* count, DWORD flags) override {
        reportWindow();
        if (!count || size != sizeof(DIDEVICEOBJECTDATA))
            return real->GetDeviceData(size,out,count,flags);
        const DWORD limit = *count;
        const bool peek = (flags & DIGDD_PEEK) != 0;
        HRESULT hr = real->GetDeviceData(size,out,count,flags);
        if (FAILED(hr)) return hr;
        if (!reportedData) {
            logLine(keyboard ? "Keyboard buffered" : "Mouse buffered");
            reportedData = true;
        }
        if (!out && !peek) {
            events = {};
            last = {};
            return hr;
        }
        if (out && keyboard) {
            // A physical release must not cancel an action still held on the pad.
            for (DWORD i = 0; i < *count; ++i) {
                const auto k = out[i].dwOfs;
                if (k >= 256) continue;
                if (!peek) events.physical[k] = BYTE(out[i].dwData & 0x80);
                out[i].dwData |= events.virtualKeys[k];
            }
        }
        const DWORD now = GetTickCount();
        if (keyboard) events.update(pad::map(settings(), sample(), chords), now);
        else if (!events.count) {
            auto d = motion();
            if (d.x) events.append(DIMOFS_X, DWORD(d.x), now);
            if (d.y) events.append(DIMOFS_Y, DWORD(d.y), now);
        }
        if (*count < limit)
            *count += events.read(out ? out + *count : nullptr, limit - *count, peek);
        return hr;
    }
    DELEGATE(GetCapabilities,(DIDEVCAPS* a),(a))
    DELEGATE(EnumObjects,(LPDIENUMDEVICEOBJECTSCALLBACKA a,void* b,DWORD c),(a,b,c))
    DELEGATE(GetProperty,(REFGUID a,DIPROPHEADER* b),(a,b))
    DELEGATE(SetProperty,(REFGUID a,LPCDIPROPHEADER b),(a,b))
    DELEGATE(Acquire,(),())
    DELEGATE(SetDataFormat,(LPCDIDATAFORMAT a),(a))
    DELEGATE(SetEventNotification,(HANDLE a),(a))
    HRESULT STDMETHODCALLTYPE SetCooperativeLevel(HWND window, DWORD flags) override {
        HRESULT hr = real->SetCooperativeLevel(window,flags);
        if (SUCCEEDED(hr)) gameWindow = window;
        return hr;
    }
    DELEGATE(GetObjectInfo,(DIDEVICEOBJECTINSTANCEA* a,DWORD b,DWORD c),(a,b,c))
    DELEGATE(GetDeviceInfo,(DIDEVICEINSTANCEA* a),(a))
    DELEGATE(RunControlPanel,(HWND a,DWORD b),(a,b))
    DELEGATE(Initialize,(HINSTANCE a,DWORD b,REFGUID c),(a,b,c))
    DELEGATE(CreateEffect,(REFGUID a,LPCDIEFFECT b,IDirectInputEffect** c,IUnknown* d),(a,b,c,d))
    DELEGATE(EnumEffects,(LPDIENUMEFFECTSCALLBACKA a,void* b,DWORD c),(a,b,c))
    DELEGATE(GetEffectInfo,(DIEFFECTINFOA* a,REFGUID b),(a,b))
    DELEGATE(GetForceFeedbackState,(DWORD* a),(a))
    DELEGATE(SendForceFeedbackCommand,(DWORD a),(a))
    DELEGATE(EnumCreatedEffectObjects,(LPDIENUMCREATEDEFFECTOBJECTSCALLBACK a,void* b,DWORD c),(a,b,c))
    DELEGATE(Escape,(DIEFFESCAPE* a),(a))
    DELEGATE(Poll,(),())
    DELEGATE(SendDeviceData,(DWORD a,LPCDIDEVICEOBJECTDATA b,DWORD* c,DWORD d),(a,b,c,d))
    DELEGATE(EnumEffectsInFile,(LPCSTR a,LPDIENUMEFFECTSINFILECALLBACK b,void* c,DWORD d),(a,b,c,d))
    DELEGATE(WriteEffectToFile,(LPCSTR a,DWORD b,DIFILEEFFECT* c,DWORD d),(a,b,c,d))
};

class Input final : public IDirectInput7A {
    IDirectInput7A* real;
    std::atomic<ULONG> refs{1};
public:
    explicit Input(IDirectInput7A* input) : real(input) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (iid != IID_IUnknown && iid != IID_IDirectInputA &&
            iid != IID_IDirectInput2A && iid != IID_IDirectInput7A)
            return real->QueryInterface(iid,out);
        *out = this;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG left = --refs;
        if (!left) { real->Release(); delete this; }
        return left;
    }
    HRESULT STDMETHODCALLTYPE CreateDevice(REFGUID guid, IDirectInputDeviceA** out, IUnknown* outer) override {
        return CreateDeviceEx(guid, IID_IDirectInputDeviceA, reinterpret_cast<void**>(out), outer);
    }
    HRESULT STDMETHODCALLTYPE CreateDeviceEx(REFGUID guid, REFIID iid, void** out, IUnknown* outer) override {
        if (outer || !out || !supportedDevice(iid) || (guid != GUID_SysKeyboard && guid != GUID_SysMouse))
            return real->CreateDeviceEx(guid,iid,out,outer);
        IDirectInputDevice7A* dev = nullptr;
        HRESULT hr = real->CreateDeviceEx(guid,IID_IDirectInputDevice7A,reinterpret_cast<void**>(&dev),nullptr);
        if (FAILED(hr)) return real->CreateDeviceEx(guid,iid,out,outer);
        *out = new Device(dev, guid == GUID_SysKeyboard);
        logLine(guid == GUID_SysKeyboard ? "Keyboard ready" : "Mouse ready");
        return hr;
    }
    DELEGATE(EnumDevices,(DWORD a,LPDIENUMDEVICESCALLBACKA b,void* c,DWORD d),(a,b,c,d))
    DELEGATE(GetDeviceStatus,(REFGUID a),(a))
    DELEGATE(RunControlPanel,(HWND a,DWORD b),(a,b))
    DELEGATE(Initialize,(HINSTANCE a,DWORD b),(a,b))
    DELEGATE(FindDevice,(REFGUID a,LPCSTR b,GUID* c),(a,b,c))
};
#undef DELEGATE

auto systemInput() {
    wchar_t dir[MAX_PATH]{};
    const UINT n = GetSystemDirectoryW(dir, MAX_PATH);
    if (!n || n >= MAX_PATH) return decltype(&DirectInputCreateEx){};
    HMODULE dll = LoadLibraryW((std::wstring(dir) + L"\\dinput.dll").c_str());
    return reinterpret_cast<decltype(&DirectInputCreateEx)>(dll ? GetProcAddress(dll,"DirectInputCreateEx") : nullptr);
}
} // namespace

extern "C" HRESULT WINAPI CreateForGame(HINSTANCE instance, DWORD version, REFIID iid,
                                       void** out, IUnknown* outer) {
    static const auto create = systemInput();
    if (!create) return DIERR_GENERIC;
    HRESULT hr = create(instance,version,iid,out,outer);
    if (SUCCEEDED(hr) && iid == IID_IDirectInput7A && !outer && settings().enabled) {
        *out = new Input(static_cast<IDirectInput7A*>(*out));
        logLine("Gothic2Pad - DirectInput 7", true);
    }
    return hr;
}
