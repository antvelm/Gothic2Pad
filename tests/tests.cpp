#include "../src/pad.h"
#include <cstdio>
#define CHECK(x) do { if (!(x)) { std::printf("Failed line %d: %s\n",__LINE__,#x); return 1; } } while (0)

int main() {
    pad::Settings s;
    char config[MAX_PATH]{};
    CHECK(GetFullPathNameA("Gothic2Pad.ini",MAX_PATH,config,nullptr));
    for (int i = 0; i < pad::Count; ++i)
        CHECK(GetPrivateProfileIntA("Keys",pad::names[i],0,config) == s.key[i]);
    CHECK(int(GetPrivateProfileIntA("Pad","Slot",0,config)) == -1);
    for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
        XINPUT_STATE state{};
        if (XInputGetState(i,&state) == ERROR_SUCCESS)
            std::printf("XInput slot %lu available\n",i);
    }
    XINPUT_GAMEPAD p{};
    pad::Chords chords;
    auto read = [&]() { return pad::map(s,p,chords); };
    auto only = [&](WORD buttons, BYTE code) {
        p.wButtons = buttons;
        pad::Keys expected{};
        if (code) expected[code] = 128;
        return read() == expected;
    };
    CHECK(only(XINPUT_GAMEPAD_A,DIK_RETURN));
    CHECK(only(XINPUT_GAMEPAD_RIGHT_SHOULDER,DIK_LCONTROL));
    CHECK(only(XINPUT_GAMEPAD_DPAD_LEFT,DIK_1));
    CHECK(only(XINPUT_GAMEPAD_DPAD_RIGHT,DIK_2));
    CHECK(only(XINPUT_GAMEPAD_DPAD_DOWN,DIK_DOWN));
    CHECK(only(XINPUT_GAMEPAD_DPAD_UP,DIK_UP));
    for (int i = 0; i < 150; ++i) CHECK(only(XINPUT_GAMEPAD_X,DIK_SPACE));
    CHECK(only(0,0));
    constexpr WORD lb = XINPUT_GAMEPAD_LEFT_SHOULDER;
    CHECK(only(lb,DIK_LSHIFT));
    CHECK(only(lb | XINPUT_GAMEPAD_DPAD_LEFT,DIK_LEFT));
    CHECK(only(XINPUT_GAMEPAD_DPAD_LEFT,DIK_LEFT));
    CHECK(only(0,0));
    CHECK(only(lb | XINPUT_GAMEPAD_DPAD_RIGHT,DIK_RIGHT));
    CHECK(only(lb,0));
    CHECK(only(lb | XINPUT_GAMEPAD_X,DIK_N));
    CHECK(only(lb | XINPUT_GAMEPAD_Y,DIK_B));
    CHECK(only(XINPUT_GAMEPAD_Y,DIK_B));
    CHECK(only(0,0));
    CHECK(only(XINPUT_GAMEPAD_Y,DIK_LALT));
    CHECK(only(0,0));
    p.sThumbLX = 4000;
    CHECK(read() == pad::Keys{});
    p.sThumbLX = -30000;
    p.sThumbLY = 30000;
    auto keys = read();
    CHECK(keys[DIK_A] && keys[DIK_UP] && !keys[DIK_LEFT]);
    p.bLeftTrigger = 255;
    keys = read();
    CHECK(keys[DIK_LCONTROL] && keys[DIK_UP] && keys[DIK_LEFT] && !keys[DIK_A]);
    p = {};
    p.wButtons = XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_DPAD_UP;
    keys = read();
    CHECK(keys[DIK_M] && !keys[DIK_UP] && !keys[DIK_LSHIFT]);
    p = {};
    p.bRightTrigger = 255;
    pad::Events e;
    DIDEVICEOBJECTDATA data[8]{};
    e.update(read(), 1);
    CHECK(e.read(nullptr,8,true) == 2);
    CHECK(e.read(data,1,false) == 1 && data[0].dwOfs == DIK_LCONTROL);
    e.update(read(), 2);
    CHECK(e.read(data,8,false) == 1 && data[0].dwOfs == DIK_UP);
    e.update({},3);
    CHECK(e.read(data,8,false) == 2 && !data[0].dwData && data[1].dwOfs == DIK_LCONTROL);
    e.physical[DIK_UP] = 128;
    e.update(read(), 4);
    CHECK(e.count == 1);
    p = {};
    p.sThumbRX = 32767;
    for (int fps : {30,60,144,240}) {
        pad::Camera cam;
        int total = 0;
        for (int i = 0; i < fps; ++i) total += cam.step(s,p,1./fps).x;
        CHECK(std::abs(total - s.speedX) <= 1);
        CHECK(cam.step(s,{},1).x == 0);
    }

    // Exercise the same export and COM interfaces as the 32-bit game.
    auto dll = LoadLibraryW(L"dinput.dll");
    CHECK(dll);
    auto create = reinterpret_cast<decltype(&DirectInputCreateEx)>(GetProcAddress(dll,"DirectInputCreateEx"));
    CHECK(create);
    IDirectInput7A* di = nullptr;
    CHECK(SUCCEEDED(create(GetModuleHandleW(nullptr),0x0700,IID_IDirectInput7A,(void**)&di,nullptr)));
    IDirectInputDeviceA* kbd = nullptr;
    CHECK(SUCCEEDED(di->CreateDevice(GUID_SysKeyboard,&kbd,nullptr)));
    IDirectInputDevice7A* seven = nullptr;
    CHECK(SUCCEEDED(kbd->QueryInterface(IID_IDirectInputDevice7A,(void**)&seven)));
    seven->Release();
    kbd->Release();
    CHECK(SUCCEEDED(di->CreateDeviceEx(GUID_SysMouse,IID_IDirectInputDevice7A,(void**)&seven,nullptr)));
    seven->Release();
    di->Release();
    std::puts("Mapping, buffered events, camera and DirectInput COM tests passed");
}
