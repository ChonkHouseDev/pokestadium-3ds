// Direcciones del juego que la pantalla de abajo lee (en el 3DS: blob_info.h, generado del bloque aparte)
#pragma once
extern "C" {
extern char D_84390010[], gPsBatTick[], gPsBatTick2[], gPsBatOn[], gCurrentGameState[], gPsProfPortrait[], gPsProfName[], gPsJpSnd[],
    gPsAtkStart[], gPsHpBar[], gPsSel[], gPsSel2[], D_800AE540[], gPsChalEnd[];
}
#define PS_BLOBA(s) ((u32)(uintptr_t)(s))
#define BLOB_BASE 0x10000000u
#define BLOB_SIZE 0x40000000u
#define BLOB_BATTLE_MON PS_BLOBA(D_84390010)
#define BLOB_BAT_TICK PS_BLOBA(gPsBatTick)
#define BLOB_BAT_TICK2 PS_BLOBA(gPsBatTick2)
#define BLOB_BAT_ON PS_BLOBA(gPsBatOn)
#define BLOB_GAME_STATE PS_BLOBA(gCurrentGameState)
#define BLOB_PROF_PORTRAIT PS_BLOBA(gPsProfPortrait)
#define BLOB_PROF_NAME PS_BLOBA(gPsProfName)
#define BLOB_JP_SFX PS_BLOBA(gPsJpSnd)
#define BLOB_ATK_START PS_BLOBA(gPsAtkStart)
#define BLOB_HPBAR PS_BLOBA(gPsHpBar)
#define BLOB_SEL PS_BLOBA(gPsSel)
#define BLOB_SEL2 PS_BLOBA(gPsSel2)
#define BLOB_AE540 PS_BLOBA(D_800AE540)
#define BLOB_CHAL_END PS_BLOBA(gPsChalEnd)
