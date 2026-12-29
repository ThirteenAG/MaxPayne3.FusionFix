module;

#include <common.hxx>
#ifdef ASI_OVERLAY
#include <optional>
#include <overlay/Overlay.hpp>
#include <overlay/DebugPage.hpp>
#endif

export module debugmenu;

import common;
import natives;
import overlay;

#ifdef ASI_OVERLAY
// Free camera (Ctrl+B) and the overlay's Debug menu page, Debug builds only
namespace DebugMenu
{
    namespace
    {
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
            if (!Flight::Update(Overlay::IsOpen() ? 0.0f : dt, eye, forward, up, &fov))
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

        class Init
        {
        public:
            Init()
            {
                FusionFix::onInitEvent() += []
                {
                    FusionFix::onGameProcessEvent() += UpdatePlayer;
                    // Anti-aliasing redirects the same call during startup, so this hook goes on top of it afterwards
                    FusionFix::onGameProcessEvent() += []
                    {
                        static auto view = safetyhook::create_mid(hook::pattern("56 8B CB 89 83 A0 05 00 00 E8 ? ? ? ? B0 01 5F 5E 5B 8B E5 5D C2 0C 00").get_first(9), ApplyView);
                    };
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
                };
            }
        } init;
    }
}
#endif
