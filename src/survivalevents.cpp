#include "survivalevents.h"

namespace gameevents {

// Class name, the stand-in game's constructor (TestHost), [destructor instead, log label].
const Watch kSurvivalEvents[kKindCount] = {
    {"MeditationStartEvent", "SurvivalTest_MeditationStartCtor"},
    {"MeditationEndEvent", "SurvivalTest_MeditationEndCtor"},
    {"PlayerDeathEvent", "SurvivalTest_PlayerDeathCtor"},
    {"DesynchronizationEvent", "SurvivalTest_DesyncCtor"},
    {"OnEnterMenuEvent", "SurvivalTest_MenuEnterCtor"},
    {"OnExitMenuEvent", "SurvivalTest_MenuExitCtor"},
    {"OnEnteredMainMenuEvent", "SurvivalTest_MainMenuEnteredCtor"},
    {"OnExitedMainMenuEvent", "SurvivalTest_MainMenuExitedCtor"},
    {"ReturnToTitleScreenEvent", "SurvivalTest_ReturnToTitleCtor"},
    {"PageOpenedEvent", "SurvivalTest_PageOpenedCtor"},
    {"PageClosedEvent", "SurvivalTest_PageClosedCtor"},
    {"AsyncActivityPauseMenuEvent", "SurvivalTest_PauseMenuActivityCtor"},
    {"ExitedUIMenuEvent", "SurvivalTest_ExitedUIMenuCtor"},
    {"BladePage", "SurvivalTest_EscPageCtor", false, "BladePage (Esc menu) built"},
    {"BladePage", "SurvivalTest_EscPageDtor", true, "BladePage (Esc menu) deleted"},
    {"EnterShopMenuEvent", "SurvivalTest_ShopEnterCtor"},
    {"ExitShopMenuEvent", "SurvivalTest_ShopExitCtor"},
    {"StartLoadingEvent", "SurvivalTest_LoadStartCtor"},
    {"EndLoadingEvent", "SurvivalTest_LoadEndCtor"},
    {"FastTravelDoneEvent", "SurvivalTest_FastTravelDoneCtor"},
    {"TeleportCompletedEvent", "SurvivalTest_TeleportDoneCtor"},
    {"PlayerSpawnEvent", "SurvivalTest_PlayerSpawnCtor"},
    {"DisplayLoadingIconEvent", "SurvivalTest_LoadIconShownCtor"},
    {"BlockLoadingIconEvent", "SurvivalTest_LoadIconBlockedCtor"},
    {"WorldTransitionEndEvent", "SurvivalTest_WorldTransitionEndCtor"},
};

}  // namespace gameevents
