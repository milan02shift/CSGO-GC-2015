/**
 * PTaH.inc - CS:GO 2015 (1.35.1.6) MINIMAL stand-in for the PTaH extension include.
 *
 * This is NOT the full PTaH 1.1.4 API. It declares only the hook API that the 2015 plugins
 * need right now (the ClientConnectPre hook, used by CS:GO Server Fix 2015 / BanId Fix).
 * It is written in SourceMod 1.7 (old) syntax so the 1.7.0 compiler on the 2015 server accepts it.
 *
 * The enum values (UnHook/Hook, PTaH_ClientConnectPre = 22 ...) mirror upstream PTaH so a full
 * PTaH 2015 extension built later can keep the same numbers. When the full PTaH 2015 ships its own
 * include, replace this file with it (this one only covers ClientConnectPre).
 *
 * Author of upstream PTaH: Phoenix (˜"Dr\\_API"˜), komashchenko. 2015 stand-in: mln&Clody.
 */
#if defined _PTaH_included
  #endinput
#endif
#define _PTaH_included

enum PTaH_HookType
{
	UnHook = 0,
	Hook
};

enum PTaH_HookEvent
{
	PTaH_GiveNamedItemPre = 10,
	PTaH_GiveNamedItemPost,
	PTaH_WeaponCanUsePre,
	PTaH_WeaponCanUsePost,
	PTaH_SetPlayerModelPre,
	PTaH_SetPlayerModelPost,
	PTaH_ClientVoiceToPre,
	PTaH_ClientVoiceToPost,
	PTaH_ConsolePrintPre,
	PTaH_ConsolePrintPost,
	PTaH_ExecuteStringCommandPre,
	PTaH_ExecuteStringCommandPost,
	PTaH_ClientConnectPre,			// = 22
	PTaH_ClientConnectPost,			// = 23
	PTaH_InventoryUpdatePost = 25
};

/**
 * ClientConnectPre callback.
 *
 * Called before the client is authorized on the server.
 *
 * @param iAccountID    Client Steam account ID (the Z*2+Y part of STEAM_1:Y:Z), 0 for a bot / no Steam.
 * @param sIP           Client IP address.
 * @param sName         Client nickname.
 * @param sPassword     Password the client supplied.
 * @param sRejectReason Reason to show when authorization is refused.
 *
 * @return              Plugin_Continue to allow, Plugin_Handled / Plugin_Stop to refuse,
 *                      Plugin_Changed to allow with a changed password / reason.
 */
functag public Action:PTaHCB(iAccountID, const String:sIP[], const String:sName[], String:sPassword[128], String:sRejectReason[255]);

/**
 * Gets the PTaH version as an int (e.g. 108 for "1.0.8").
 */
native PTaH_Version(String:sBuffer[] = "", iLen = 0);

/**
 * Enables / disables a PTaH hook.
 *
 * @param EventType     Event type.
 * @param HookType      Hook or UnHook.
 * @param Callback      Callback matching the event.
 * @return              True on success.
 * @error               Invalid PTaH_HookEvent type.
 */
native bool:PTaH(PTaH_HookEvent:EventType, PTaH_HookType:HookType, PTaHCB:Callback);

public Extension:__ext_PTaH =
{
	name = "PTaH",
	file = "ptah.ext",
#if defined AUTOLOAD_EXTENSIONS
	autoload = 1,
#else
	autoload = 0,
#endif
#if defined REQUIRE_EXTENSIONS
	required = 1,
#else
	required = 0,
#endif
};

#if !defined REQUIRE_EXTENSIONS
public __ext_PTaH_SetNTVOptional()
{
	MarkNativeAsOptional("PTaH");
	MarkNativeAsOptional("PTaH_Version");
}
#endif
