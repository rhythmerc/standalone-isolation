#pragma once

// The levels the debug panel can begin (tools/recomp/runtime/jump.c): the starts the game's developers left in each, by their names in its scripts.

#include <string>

namespace iso {

struct LevelStart { const char *shown, *level, *start; }; // level: its folder in Production, too
inline constexpr LevelStart kLevelStarts[] = {
    {"1.1 Torrens", "BSP_Torrens", "M01_FromCryoBed"}, {"4.1 Airport", "HAB_Airport", "M4Pt01_FromExterior"}, {"6.2 Tech hub", "TECH_Hub", "M06Pt02_FromTransitTunnel"},
    {"7.1 Comms", "TECH_Comms", "M07Pt01_FromTechHub"}, {"7.2 Tech hub", "TECH_Hub", "M07Pt02_FromComms"}, {"9.1 Science", "SCI_Hub", "M09Pt01_FromTechHub"},
    {"9.2 Hospital, up", "SCI_HospitalUpper", "M09Pt02_FromSciHub"}, {"10.1 Hospital, low", "SCI_HospitalLower", "M10Pt01_FromHospitalUpper"}, {"11.1 Android lab", "SCI_AndroidLab", "M11_Pt01_FromHospitalLower"},
    {"12.1 Science", "SCI_Hub", "M12Pt01_From_M11"}, {"12.3 Shops", "HAB_ShoppingCentre", "M12Pt03_FromTrans"}, {"13.1 LV-426", "BSP_LV426_PT01", "M13Pt01_FromHabitation"},
    {"13.2 LV-426", "BSP_LV426_PT02", "M13Pt02_FromEngineering"}, {"14.1 Shops", "HAB_ShoppingCentre", "M14Pt01_MlHQ_Surveillance"}, {"14.2 Tech hub", "TECH_Hub", "M14Pt02_FromShoppingCentre"},
    {"14.3 Research", "TECH_RnD", "M14Pt03_Lobby"}, {"14.4 Hazard lab", "TECH_RnD_HzdLab", "M14Pt04_FromRnD"}, {"16.1 Airport", "HAB_Airport", "M16Pt01_FromSpaceEjectLab"},
    {"16.2 Shops", "HAB_ShoppingCentre", "M16Pt02_FromAirport"}, {"21.1 Science", "SCI_Hub", "M21Pt01_FromShoppingCentre"}, {"21.2 Android lab", "SCI_AndroidLab", "M21_Pt02_FromSciHub"},
    {"22.1 Apollo", "TECH_MuthrCore", "M22Pt01_FromScience"}, {"25.1 Reactor", "ENG_ReactorCore", "M25Pt01_FromReactorCore"}, {"25.2 Nest", "ENG_Alien_Nest", "M25Pt02_FromReactorCore"},
    {"25.3 Reactor", "ENG_ReactorCore", "M25Pt03_FromAlienNest"}, {"27.1 Science", "SCI_Hub", "M27Pt01_FromReactor"}, {"27.2 Hospital, low", "SCI_HospitalLower", "M27Pt02_FromSCI_Hub"},
    {"27.3 Solace", "Solace", "M27Pt03"}, {"29.4 Tech hub", "TECH_Hub", "M29Pt04_FromReactor"}, {"30.1 Comms", "TECH_Comms", "M30_Pt01_FromAnesidora"},
    {"32.1 Penthouse", "HAB_CorporatePent", "M32Pt01_FromComms"}, {"32.2 Airport", "HAB_Airport", "M32Pt02_FromHabitation"}, {"33.1 Tow platform", "ENG_TowPlatform", "M33Pt01_FromHabAirport"},
    {"34.1 Torrens", "BSP_Torrens", "EPILOGUE_FromAirlock"},
    {"Dev room", "BSP_Torens", "Dev_Room"}, // (made by tools/devroom from the player's copy; under a name that the game's list of levels has, and no level of its own)
    {"Dev room, vanilla", "BSP_Torens", "!Dev_Room"}, // (the same, with the game's own ways to use things in place of ours)
};

} // namespace iso
