#include <common.hxx>
#ifdef ASI_OVERLAY
#include <Commctrl.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <Xinput.h>
#include "OverlayInput.hpp"
#include <overlay/OverlayD3D11.hpp>
#include <overlay/OverlayD3D9.hpp>

#include <overlay/DebugPage.hpp>
#include <optional>

import natives;
import common;
import settings;

// In-game settings overlay (Ctrl+F10), Debug builds only. The native Fusion Fix menu remains the
// game's menu. This independent adapter owns the hotkey and blocks the game's input at its API boundaries.
namespace MP3Overlay
{
    namespace
    {
        asi_overlay::D3D11Overlay dx11;
        asi_overlay::D3D9Overlay dx9;
        std::atomic<asi_overlay::Overlay*> current{ &dx11 };

        asi_overlay::Overlay& ActiveOverlay() { return *current.load(); }
        HMODULE host = nullptr;
        HWND attachedWindow = nullptr;
        const unsigned int* gameLanguage = nullptr;
        constexpr const char* languages[] = { "en", "fr", "de", "it", "es", "ja", "ru", "pt-BR", "pl", "ko" };
        constexpr UINT_PTR subclassId = 0x46464F56;
        std::recursive_mutex inputMutex;
        // Device implementations can share methods. Hook each implementation
        // once and retain its trampoline; never alter or retain a COM object's vtable.
        std::map<void*, SafetyHookInline> createDeviceHooks, stateHooks, dataHooks;
        std::set<void*> mice;
        bool bufferedMouse = false;
        using CreateDI = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
        CreateDI createDI = nullptr;
        using GetPad = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
        std::atomic<GetPad> getPad = nullptr;
        std::atomic<DWORD> activePad = 0;
        void FeedPad(const XINPUT_GAMEPAD& pad);
        decltype(&GetProcAddress) resolveProc = GetProcAddress;
        decltype(&GetKeyboardState) keyboardState = GetKeyboardState;
        decltype(&GetKeyState) keyState = GetKeyState;
        decltype(&GetAsyncKeyState) asyncKeyState = GetAsyncKeyState;
        decltype(&SetCursorPos) cursorPosition = SetCursorPos;
        decltype(&ClipCursor) cursorClip = ClipCursor;

        using Flight = asi_debug::FreeCamera;
        using Point = asi_debug::Vector;
        std::mutex moveMutex;
        std::optional<Point> playerPosition, destination;
        std::atomic<bool> offline = false;
        std::atomic<float> scale = 1, requestedScale = -1;
        enum class Action { None, Heal, Ammo, Immune, Vulnerable, Weather };
        std::atomic<Action> pending = Action::None;
        std::atomic<int> health = 0, ammo = 0;
        std::atomic<bool> invincible = false;
        int level = -1;
        std::string levelName;

        void ApplyView(SafetyHookContext& regs)
        {
            if (!offline)
                return;
            // Redirect only the main viewport's argument. The director keeps its frame.
            alignas(16) static thread_local float copy[32];
            auto& frame = *reinterpret_cast<float**>(regs.esp);
            auto eye = *reinterpret_cast<Point*>(frame + 16);
            auto forward = *reinterpret_cast<Point*>(frame + 8);
            Point up{ 0, 0, 1 };
            float fov = frame[20];
            using Clock = std::chrono::steady_clock;
            static thread_local auto previous = Clock::now();
            auto now = Clock::now();
            float dt = std::chrono::duration<float>(now - previous).count();
            previous = now;
            if (!Flight::Update(ActiveOverlay().IsOpen() ? 0.0f : dt, eye, forward, up, &fov))
                return;
            memcpy(copy, frame, sizeof(copy));
            *reinterpret_cast<Point*>(copy + 4) = forward.Cross(up);
            *reinterpret_cast<Point*>(copy + 8) = forward;
            *reinterpret_cast<Point*>(copy + 12) = up;
            *reinterpret_cast<Point*>(copy + 16) = eye;
            copy[20] = std::clamp(fov, 1.0f, 130.0f);
            frame = copy;
        }

        void UpdatePlayer()
        {
            offline = !Natives::NetworkIsGameInProgress();
            if (!offline || !Natives::DoesMainPlayerExist() || Natives::IsTransitionMoviePlaying() ||
                !Natives::IsScreenFadedIn() || !Natives::IsPlayerControlOn(Natives::GetPlayerId()))
            {
                if (!offline)
                    Flight::Set(false);
                pending = Action::None;
                requestedScale = -1;
                std::lock_guard lock(moveMutex);
                playerPosition.reset();
                destination.reset();
                return;
            }

            auto player = Natives::GetPlayerId();
            auto ped = Natives::GetPlayerPed(player);
            std::optional<Point> current, move;
            if (ped && !Natives::IsPedDead(ped) && Natives::IsPedOnFoot(ped) &&
                !Natives::IsPedInCover(ped) && !Natives::GetIsPlayerShootDodging(player) &&
                !Natives::GetIsPlayerInBulletTime(player))
            {
                auto p = Natives::GetPedCoords(ped);
                current = Point{ p.fX, p.fY, p.fZ };
            }
            {
                std::lock_guard lock(moveMutex);
                playerPosition = current;
                move = std::exchange(destination, std::nullopt);
            }
            // Keep moves local to the loaded scene.
            if (current && move && (*move - *current).Length() <= 30.0f)
                Natives::SetPedCoordsNoOffset(ped, move->x, move->y, move->z);

            auto action = pending.exchange(Action::None);
            auto speed = requestedScale.exchange(-1);
            if (!ped || Natives::IsPedDead(ped))
                return;
            if (speed > 0)
                Natives::SetTimeScale(speed);
            scale = Natives::GetTimeScale();
            int maximum = Natives::GetPedMaxHealth(ped);
            health = maximum > 0 ? int(std::lround(100.0 * Natives::GetPedHealth(ped) / maximum)) : 0;
            auto index = Natives::GetIndexOfCurrentLevel();
            if (level != index)
            {
                Flight::Set(false);
                level = index;
                // The script wrapper expects a VM string. Read its level table directly.
                static auto lookup = hook::pattern("51 A1 ? ? ? ? 50 B9 ? ? ? ? E8 ? ? ? ? 8B 4C 24 08 51 8D 54 24 04 89 44 24 04 8B 44 24 10 52 50").get_first<uint8_t>();
                static auto table = *reinterpret_cast<void**>(lookup + 8);
                static auto getName = reinterpret_cast<const char* (__thiscall*)(void*, int)>(lookup + 17 + *reinterpret_cast<int32_t*>(lookup + 13));
                auto name = getName(table, **reinterpret_cast<int**>(lookup + 2));
                std::lock_guard lock(moveMutex);
                levelName = name ? name : "";
            }
            auto weapon = Natives::GetWeaponFromHand(ped, 0, FALSE);
            auto type = weapon && Natives::GetDoesWeaponExist(weapon) ? Natives::GetWeaponType(weapon) : 0;
            ammo = type ? Natives::GetAmmoInPedWeapon(ped, type) : 0;
            switch (action)
            {
                case Action::Heal:
                    Natives::SetPedHealth(ped, Natives::GetPedMaxHealth(ped), FALSE);
                    break;
                case Action::Ammo:
                    if (type)
                        Natives::SetPedAmmo(ped, type, 200);
                    break;
                case Action::Immune:
                case Action::Vulnerable:
                    invincible = action == Action::Immune;
                    Natives::SetPlayerInvincible(player, invincible.load());
                    break;
                case Action::Weather:
                    Natives::SetRandomWeatherType();
                    break;
                default:
                    break;
            }
        }

        void PlayerMenu(asi_overlay::OverlayUI& ui)
        {
            auto button = [&](const char* label, Action action)
            {
                if (ui.Button(label, nullptr, "Apply"))
                    pending = action;
            };
            if (ui.Section("Player"))
            {
                ui.Value("Health", std::to_string(health.load()) + "%");
                ui.Value("Ammo", std::to_string(ammo.load()) + " rounds");
                button("Restore health", Action::Heal);
                button("Refill ammo", Action::Ammo);
                bool enabled = invincible.load();
                if (ui.Toggle("Invincibility", enabled))
                    pending = enabled ? Action::Immune : Action::Vulnerable;
            }
            if (ui.Section("Level"))
            {
                std::string name;
                {
                    std::lock_guard lock(moveMutex);
                    name = levelName;
                }
                ui.Value("Level", name.empty() ? "Other" : name);
                button("Random weather", Action::Weather);
            }
        }

        void* Method(void* object, size_t slot) { return (*static_cast<void***>(object))[slot]; }

        HRESULT WINAPI DeviceState(IDirectInputDevice8W* device, DWORD size, void* data)
        {
            std::lock_guard lock(inputMutex);
            auto& hook = stateHooks.at(Method(device, 9));
            auto result = hook.stdcall<HRESULT>(device, size, data);
            if (SUCCEEDED(result) && data && Flight::Active() && !ActiveOverlay().IsOpen() && (size == sizeof(DIMOUSESTATE) || size == sizeof(DIMOUSESTATE2)))
            {
                auto mouse = static_cast<const DIMOUSESTATE*>(data);
                Flight::AddMouse(mouse->lX, mouse->lY);
            }
            // The game reads the mouse exclusively: window messages carry no clicks, so feed the overlay here.
            if (SUCCEEDED(result) && data && ActiveOverlay().IsOpen() && (size == sizeof(DIMOUSESTATE) || size == sizeof(DIMOUSESTATE2)))
            {
                auto mouse = static_cast<const DIMOUSESTATE*>(data);
                for (int i = 0; i < 3; ++i) ActiveOverlay().MouseButton(i, (mouse->rgbButtons[i] & 0x80) != 0);
                if (!bufferedMouse) ActiveOverlay().MouseWheel(float(mouse->lZ) / WHEEL_DELTA);
            }
            if (SUCCEEDED(result) && data && BlocksInput() && (size == 256 || size == sizeof(DIMOUSESTATE) || size == sizeof(DIMOUSESTATE2))) memset(data, 0, size);
            return result;
        }

        HRESULT WINAPI DeviceData(IDirectInputDevice8W* device, DWORD size, DIDEVICEOBJECTDATA* data, DWORD* count, DWORD flags)
        {
            std::lock_guard lock(inputMutex);
            if (BlocksInput()) flags &= ~DIGDD_PEEK;
            auto result = dataHooks.at(Method(device, 10)).stdcall<HRESULT>(device, size, data, count, flags);
            if (SUCCEEDED(result) && data && count && ActiveOverlay().IsOpen() && mice.contains(device))
            {
                bufferedMouse = true;
                for (DWORD i = 0; i < *count; ++i)
                {
                    auto& event = *reinterpret_cast<const DIDEVICEOBJECTDATA*>(reinterpret_cast<const char*>(data) + i * size);
                    if (event.dwOfs >= DIMOFS_BUTTON0 && event.dwOfs <= DIMOFS_BUTTON2) ActiveOverlay().MouseButton(int(event.dwOfs - DIMOFS_BUTTON0), (event.dwData & 0x80) != 0);
                    else if (event.dwOfs == DIMOFS_Z) ActiveOverlay().MouseWheel(float(LONG(event.dwData)) / WHEEL_DELTA);
                }
            }
            // Drain the original queue while open, so closing cannot replay clicks.
            if (SUCCEEDED(result) && count && BlocksInput()) *count = 0;
            return result;
        }

        HRESULT WINAPI CreateDevice(IDirectInput8W* input, REFGUID guid, IDirectInputDevice8W** device, IUnknown* outer)
        {
            std::lock_guard lock(inputMutex);
            // REFGUID must stay a pointer: the variadic trampoline call copies arguments by value.
            auto result = createDeviceHooks.at(Method(input, 3)).stdcall<HRESULT>(input, &guid, device, outer);
            if (SUCCEEDED(result) && device && *device)
            {
                // XInput handles pads. Keyboard and relative mouse packets have a
                // zero neutral state, unlike absolute DirectInput joystick axes.
                if (guid == GUID_SysKeyboard || guid == GUID_SysMouse)
                {
                    if (guid == GUID_SysMouse) mice.insert(*device);
                    auto state = Method(*device, 9), data = Method(*device, 10);
                    if (!stateHooks.contains(state)) stateHooks.emplace(state, safetyhook::create_inline(state, DeviceState));
                    if (!dataHooks.contains(data)) dataHooks.emplace(data, safetyhook::create_inline(data, DeviceData));
                }
            }
            return result;
        }

        HRESULT WINAPI DirectInputCreate(HINSTANCE instance, DWORD version, REFIID iid, void** input, IUnknown* outer)
        {
            auto result = createDI(instance, version, iid, input, outer);
            if (SUCCEEDED(result) && input && *input)
            {
                std::lock_guard lock(inputMutex);
                auto method = Method(*input, 3);
                if (!createDeviceHooks.contains(method)) createDeviceHooks.emplace(method, safetyhook::create_inline(method, CreateDevice));
            }
            return result;
        }

        DWORD WINAPI PadState(DWORD index, XINPUT_STATE* state)
        {
            auto original = getPad.load();
            auto result = original ? original(index, state) : ERROR_DEVICE_NOT_CONNECTED;
            if (result == ERROR_SUCCESS && state && index == activePad) FeedPad(state->Gamepad);
            if (result == ERROR_SUCCESS && state && BlocksInput()) state->Gamepad = {};
            return result;
        }

        FARPROC WINAPI ResolveProc(HMODULE module, LPCSTR name)
        {
            auto proc = resolveProc(module, name);
            if (reinterpret_cast<uintptr_t>(name) > 0xFFFF && strcmp(name, "XInputGetState") == 0 && proc)
            {
                getPad = reinterpret_cast<GetPad>(proc);
                return reinterpret_cast<FARPROC>(PadState);
            }
            return proc;
        }

        BOOL WINAPI KeyboardState(PBYTE keys)
        {
            auto result = keyboardState(keys);
            if (result && BlocksInput()) memset(keys, 0, 256);
            return result;
        }
        SHORT WINAPI KeyState(int key) { return BlocksInput() ? 0 : keyState(key); }
        SHORT WINAPI AsyncKeyState(int key) { return BlocksInput() ? 0 : asyncKeyState(key); }
        BOOL WINAPI CursorPosition(int x, int y) { return BlocksInput() ? TRUE : cursorPosition(x, y); }
        // The game clips to its whole window; Fusion Fix keeps the cursor in the client area itself (MAIN.ConfineCursor)
        BOOL WINAPI CursorClip(const RECT* rect) { return BlocksInput() || rect ? TRUE : cursorClip(rect); }

        LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR)
        {
            LRESULT result = 0;
            if (message == WM_KEYUP || message == WM_SYSKEYUP)
                Flight::Message(message, wp, lp);
            if (ActiveOverlay().Message(hwnd, message, wp, lp, result)) return result;
            if (message != WM_INPUT && Flight::Message(message, wp, lp)) return 0;
            if (message == WM_NCDESTROY)
            {
                ActiveOverlay().SetOpen(false);
                RemoveWindowSubclass(hwnd, WindowProc, subclassId);
                attachedWindow = nullptr;
            }
            return DefSubclassProc(hwnd, message, wp, lp);
        }

        void FeedPad(const XINPUT_GAMEPAD& pad)
        {
            auto b = pad.wButtons;
            uint16_t mapped = 0;
            const WORD from[] = { XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_START, XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_RIGHT,
                XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER,
                XINPUT_GAMEPAD_Y, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_X };
            const uint16_t to[] = { 1, 8, 0x10, 0x20, 0x40, 0x80, 0x400, 0x800, 0x1000, 0x2000, 0x4000, 0x8000 };
            for (size_t i = 0; i < std::size(from); ++i) if (b & from[i]) mapped |= to[i];
            if ((mapped & 9) == 9) mapped &= ~9;
            ActiveOverlay().Gamepad(mapped, int8_t(pad.sThumbLX / 256), int8_t(-int(pad.sThumbLY) / 258));
        }

        void PollPad()
        {
            auto original = getPad.load();
            if (!original)
            {
                if (auto module = GetModuleHandleW(L"xinput1_3.dll"))
                    getPad = original = reinterpret_cast<GetPad>(GetProcAddress(module, "XInputGetState"));
            }
            XINPUT_STATE state{};
            if (original) for (DWORD i = 0; i < 4; ++i) if (original(i, &state) == ERROR_SUCCESS) { activePad = i; break; }
            FeedPad(state.Gamepad);
        }
    }

    bool BlocksInput() { return ActiveOverlay().BlocksInput() || Flight::BlocksGameInput(); }

    void AttachWindow(HWND window)
    {
        Flight::window = window;
        if (window && attachedWindow != window && SetWindowSubclass(window, WindowProc, subclassId, 0)) attachedWindow = window;
    }

    void Present(IDXGISwapChain* swapchain)
    {
        if (!swapchain) return;
        if (current.exchange(&dx11) != &dx11)
            dx9.ShutdownRenderer();
        ActiveOverlay().fallbackLanguage = languages[gameLanguage && *gameLanguage < std::size(languages) ? *gameLanguage : 0];
        // D3D10 swapchains are intentionally unsupported. Release any previous
        // DX11 context when switching away so its input cannot remain captured.
        ID3D11Device* device = nullptr;
        if (FAILED(swapchain->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&device)))) { dx11.ShutdownRenderer(); return; }
        device->Release();
        PollPad();
        dx11.Present(swapchain, host);
    }

    void Present9(IDirect3DDevice9* device)
    {
        if (current.exchange(&dx9) != &dx9)
            dx11.ShutdownRenderer();
        dx9.fallbackLanguage = languages[gameLanguage && *gameLanguage < std::size(languages) ? *gameLanguage : 0];
        PollPad();
        dx9.Present(device, host);
    }

    void BeforeReset() { dx9.BeforeReset(); }

    void Shutdown()
    {
        dx9.ShutdownRenderer();
        dx11.ShutdownRenderer();
        if (attachedWindow) RemoveWindowSubclass(attachedWindow, WindowProc, subclassId);
    }

    class Adapter
    {
    public:
        Adapter()
        {
            FusionFix::onInitEvent() += []
            {
                Flight::UseOwnMouse();
                FusionFix::onGameProcessEvent() += UpdatePlayer;
                static auto view = safetyhook::create_mid(hook::pattern("56 8B CB 89 83 A0 05 00 00 E8 ? ? ? ? B0 01 5F 5E 5B 8B E5 5D C2 0C 00").get_first(9), ApplyView);
                asi_debug::Menu::SetSpeed({ [] { return scale.load(); }, [](float value) { requestedScale = value; }, 0.1f });
                asi_overlay::Overlay::AddPage("Debug", "Player and level", PlayerMenu, -90);
                asi_debug::Menu::SetTeleport({
                    [](Point& point)
                    {
                        std::lock_guard lock(moveMutex);
                        if (!playerPosition) return false;
                        point = *playerPosition;
                        return true;
                    },
                    [](const Point& point)
                    {
                        std::lock_guard lock(moveMutex);
                        if (playerPosition) destination = point;
                    }
                });
                asi_debug::AddMenuPage();
                GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<LPCWSTR>(&Present), &host);
                gameLanguage = *hook::get_pattern<const unsigned int*>("A1 ? ? ? ? 83 F8 09 77 43 FF 24 85 ? ? ? ? B8 ? ? ? ? C3 B8", 1);
                auto originals = IATHook::Replace(GetModuleHandleW(nullptr), "DINPUT8.DLL", std::forward_as_tuple("DirectInput8Create", DirectInputCreate));
                if (originals.contains("DirectInput8Create")) createDI = reinterpret_cast<CreateDI>(originals.at("DirectInput8Create").get());
                // Input devices may predate the callback that initializes the fix.
                // Probe the system implementations as well as intercepting future
                // game devices. No acquisition or cooperative-mode changes needed.
                if (createDI)
                {
                    IDirectInput8W* probe = nullptr;
                    if (SUCCEEDED(DirectInputCreate(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W,
                        reinterpret_cast<void**>(&probe), nullptr)))
                    {
                        for (const auto& guid : { GUID_SysKeyboard, GUID_SysMouse })
                        {
                            IDirectInputDevice8W* device = nullptr;
                            if (SUCCEEDED(probe->CreateDevice(guid, &device, nullptr))) device->Release();
                        }
                        probe->Release();
                    }
                }
                auto kernel = IATHook::Replace(GetModuleHandleW(nullptr), "KERNEL32.DLL", std::forward_as_tuple("GetProcAddress", ResolveProc));
                if (kernel.contains("GetProcAddress")) resolveProc = reinterpret_cast<decltype(resolveProc)>(kernel.at("GetProcAddress").get());
                auto user = IATHook::Replace(GetModuleHandleW(nullptr), "USER32.DLL",
                    std::forward_as_tuple("GetKeyboardState", KeyboardState), std::forward_as_tuple("GetKeyState", KeyState),
                    std::forward_as_tuple("GetAsyncKeyState", AsyncKeyState), std::forward_as_tuple("SetCursorPos", CursorPosition),
                    std::forward_as_tuple("ClipCursor", CursorClip));
                auto retain = [&](const char* name, auto& original)
                {
                    if (user.contains(name)) original = reinterpret_cast<std::remove_reference_t<decltype(original)>>(user.at(name).get());
                };
                retain("GetKeyboardState", keyboardState); retain("GetKeyState", keyState);
                retain("GetAsyncKeyState", asyncKeyState); retain("SetCursorPos", cursorPosition); retain("ClipCursor", cursorClip);
            };
        }
    } adapter;
}
#endif
