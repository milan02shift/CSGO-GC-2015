/**
 * CS:GO Server Fix 2015 - for the CS:GO 2015 dedicated server (1.35.1.6, Dec 2015, Linux), SourceMod 1.7 (old syntax).
 * 2015 copy of CSGOServerFix (https://github.com/milan02shift/CSGO-Server-Fix) with only these parts:
 *
 *   1. No Lobby Reservation  (idea + offsets: vanz)                 sm_nolobbyreservation_enable
 *      engine.so CBaseServer::IsExclusiveToLobbyConnections() is forced to return false, so a client can join
 *      with a plain "connect" (no lobby / matchmaking reservation). Memory patch, Linux only.
 *   2. BanId Fix  (Phoenix / komashchenko, GPL; needs the PTaH extension)   sm_banidfix_enable
 *      banned players (engine "banid" list) are rejected before they get a slot. Needs the PTaH 2015 extension;
 *      without it this part stays OFF (sm_serverfix_status shows "PTaH extension not loaded").
 *   3. Direct Connect  (2015 only)   sm_directconnect_enable
 *      CBaseServer::ReplyChallenge() always writes lobby id 0xFFFFFFFFFFFFFFFF into the challenge answer. A 2015
 *      client that sees a non-zero lobby id does not send its connect packet; it opens a matchmaking session and
 *      waits for the Valve GC (ClientRequestJoinServerData) to approve the server - that 2015 GC answer never
 *      comes any more, so the client just hangs after "Server using '<none>' lobbies ...". The patch makes the
 *      server write lobby id 0: the client then sends its connect packet straight away (like on LAN).
 *      Memory patch, Linux only.
 *
 * Written in SourceMod 1.7 old syntax (no enum-struct / methodmap GameData / view_as): SM 1.7's StoreToAddress
 * has no updateMemAccess parameter.
 * The original engine bytes are verified before anything is written (wrong binary -> nothing written), the bytes
 * are read back after the write, an already-patched memory (plugin reload) is detected, and unload restores the
 * original. Status: sm_serverfix_status. Gamedata: gamedata/csgo_server_fix_2015.games.txt
 * Signatures/offsets verified on the 2015 server bin/engine.so (ServerVersion 254).
 */
#pragma semicolon 1

#include <sourcemod>
#include <sdktools>
#undef REQUIRE_EXTENSIONS
#include <PTaH>
#define REQUIRE_EXTENSIONS

#define PLUGIN_VERSION "1.1.0"
#define MAXPATCH 16

// memory patch parts
#define PART_NOLOBBY 0
#define PART_DIRECT  1
#define NUM_PARTS    2

public Plugin:myinfo =
{
	name        = "CS:GO Server Fix 2015",
	author      = "mln&Clody; No Lobby Reservation idea: vanz; BanId Fix: Phoenix (komashchenko)",
	description = "No Lobby Reservation + BanId Fix + Direct Connect for CS:GO 2015 (SM 1.7)",
	version     = PLUGIN_VERSION,
	url         = ""
};

new Handle:g_cvBanId   = INVALID_HANDLE;
new Handle:g_cvBanMsg  = INVALID_HANDLE;
new bool:g_bWindows;

// ---- memory patches (No Lobby Reservation, Direct Connect) ----
new Handle:g_cvPart[NUM_PARTS];
new bool:g_bReady[NUM_PARTS];
new String:g_sErr[NUM_PARTS][160];
new Address:g_PatchAddr[NUM_PARTS];
new g_iPatch[NUM_PARTS][MAXPATCH];   // bytes to write
new g_iCheck[NUM_PARTS][MAXPATCH];   // original bytes expected (-1 = wildcard)
new g_iOrig[NUM_PARTS][MAXPATCH];    // what we actually read, for restore
new g_iPatchLen[NUM_PARTS];
new bool:g_bApplied[NUM_PARTS];
new bool:g_bCanRestore[NUM_PARTS];

new String:g_sPartName[NUM_PARTS][] = { "No Lobby Reservation", "Direct Connect" };
new String:g_sPartPad[NUM_PARTS][]  = { "No Lobby Reservation", "Direct Connect      " };   // status column

// ---- BanId Fix (needs PTaH 2015) ----
new bool:g_bBanReady;
new String:g_sBanErr[160];
new Handle:g_hIsUserBanned = INVALID_HANDLE;
new bool:g_bBanHooked;

// =====================================================================================

public OnPluginStart()
{
	g_cvPart[PART_NOLOBBY] = CreateConVar("sm_nolobbyreservation_enable", "1", "1 = clients can join without a lobby / matchmaking reservation.", _, true, 0.0, true, 1.0);
	g_cvPart[PART_DIRECT]  = CreateConVar("sm_directconnect_enable", "1", "1 = challenge answer says lobby id 0, so CS:GO 2015 clients connect at once instead of waiting for the (gone) Valve GC.", _, true, 0.0, true, 1.0);
	g_cvBanId   = CreateConVar("sm_banidfix_enable", "1", "1 = banned players (banid list) are rejected before they get a slot (needs PTaH).", _, true, 0.0, true, 1.0);
	g_cvBanMsg  = CreateConVar("sv_banned_from_server_message", "#Valve_Reject_Banned_From_Server", "BanId Fix: message a banned player sees when he tries to join.");
	CreateConVar("sm_serverfix_version", PLUGIN_VERSION, "CS:GO Server Fix 2015 version", FCVAR_NOTIFY|FCVAR_DONTRECORD);

	for (new p = 0; p < NUM_PARTS; p++)
		HookConVarChange(g_cvPart[p], OnEnableChanged);
	AutoExecConfig(true, "csgo_server_fix_2015");

	RegAdminCmd("sm_serverfix_status", Cmd_Status, ADMFLAG_RCON, "CS:GO Server Fix 2015: state of every part");

	new Handle:gd = LoadGameConfigFile("csgo_server_fix_2015.games");
	if (gd == INVALID_HANDLE)
		SetFailState("Could not load gamedata/csgo_server_fix_2015.games.txt - nothing was patched.");

	new String:os[16];
	GameConfGetKeyValue(gd, "OS", os, sizeof(os));
	g_bWindows = StrEqual(os, "windows");

	LoadPatch(gd, PART_NOLOBBY, "CBaseServer::IsExclusiveToLobbyConnections", "CBaseServer::IsExclusiveToLobbyConnections_Patch");
	LoadPatch(gd, PART_DIRECT,  "CBaseServer::ReplyChallenge_LobbyId",        "CBaseServer::ReplyChallenge_LobbyId_Patch");
	SetupBanId(gd);
	CloseHandle(gd);

	for (new p = 0; p < NUM_PARTS; p++)
	{
		if (!g_bReady[p])
			LogMessage("%s: OFF - %s", g_sPartName[p], g_sErr[p]);
	}
	if (!g_bBanReady)
		LogMessage("BanId Fix: OFF - %s", g_sBanErr);

	ApplyAll();
}

public OnConfigsExecuted()
{
	ApplyAll();
}

public OnPluginEnd()
{
	for (new p = 0; p < NUM_PARTS; p++)
		RestorePatch(p);
	if (g_bBanHooked)
		PTaH(PTaH_ClientConnectPre, UnHook, ClientConnectPre);
}

public OnEnableChanged(Handle:cv, const String:oldValue[], const String:newValue[])
{
	ApplyAll();
}

// ===================================================================================== byte / memory helpers

ParseHexBytes(const String:text[], out[], maxlen, bool:allowWild)
{
	new String:parts[MAXPATCH + 1][8];
	new n = ExplodeString(text, " ", parts, sizeof(parts), sizeof(parts[]));
	new len = 0;
	for (new i = 0; i < n; i++)
	{
		TrimString(parts[i]);
		if (parts[i][0] == 0)
			continue;
		if (len >= maxlen)
			return -1;
		if (StrEqual(parts[i], "??"))
		{
			if (!allowWild)
				return -1;
			out[len++] = -1;
			continue;
		}
		new val;
		if (StringToIntEx(parts[i], val, 16) != strlen(parts[i]) || val < 0 || val > 0xFF)
			return -1;
		out[len++] = val;
	}
	return len;
}

ReadByte(Address:addr)
{
	return LoadFromAddress(addr, NumberType_Int8) & 0xFF;
}

WriteBytes(Address:addr, const bytes[], len)
{
	for (new b = 0; b < len; b++)
		StoreToAddress(Address:(_:addr + b), bytes[b], NumberType_Int8);
}

bool:VerifyBytes(Address:addr, const bytes[], len)
{
	for (new b = 0; b < len; b++)
	{
		if (ReadByte(Address:(_:addr + b)) != bytes[b])
			return false;
	}
	return true;
}

// ===================================================================================== memory patches

// gamedata: Addresses/Signatures <addrName>; Offsets <patchName>; Keys <patchName> (bytes) + <patchName>_Check
LoadPatch(Handle:gd, part, const String:addrName[], const String:patchName[])
{
	g_bReady[part] = false;
	if (g_bWindows)
	{
		strcopy(g_sErr[part], sizeof(g_sErr[]), "not available on Windows (this build is Linux only)");
		return;
	}

	new String:value[128], String:checkName[128];
	if (!GameConfGetKeyValue(gd, patchName, value, sizeof(value)))
	{
		strcopy(g_sErr[part], sizeof(g_sErr[]), "no linux patch in gamedata");
		return;
	}
	g_iPatchLen[part] = ParseHexBytes(value, g_iPatch[part], MAXPATCH, false);

	new checkLen = -1;
	Format(checkName, sizeof(checkName), "%s_Check", patchName);
	if (GameConfGetKeyValue(gd, checkName, value, sizeof(value)))
		checkLen = ParseHexBytes(value, g_iCheck[part], MAXPATCH, true);
	if (g_iPatchLen[part] <= 0 || checkLen != g_iPatchLen[part])
	{
		strcopy(g_sErr[part], sizeof(g_sErr[]), "bad gamedata for the patch bytes");
		return;
	}

	new Address:base = GameConfGetAddress(gd, addrName);
	if (base == Address_Null)
	{
		Format(g_sErr[part], sizeof(g_sErr[]), "signature %s not found (game updated?)", addrName);
		return;
	}
	new offset = GameConfGetOffset(gd, patchName);
	if (offset < 0)
	{
		strcopy(g_sErr[part], sizeof(g_sErr[]), "offset missing in gamedata");
		return;
	}
	g_PatchAddr[part] = Address:(_:base + offset);

	new len = g_iPatchLen[part];
	new bool:isOrig = true, bool:isPatched = true, bool:hasWild = false;
	for (new b = 0; b < len; b++)
	{
		new cur = ReadByte(Address:(_:g_PatchAddr[part] + b));
		g_iOrig[part][b] = cur;
		if (g_iCheck[part][b] == -1)
			hasWild = true;
		else if (cur != g_iCheck[part][b])
			isOrig = false;
		if (cur != g_iPatch[part][b])
			isPatched = false;
	}
	if (!isOrig && !isPatched)
	{
		strcopy(g_sErr[part], sizeof(g_sErr[]), "engine bytes do not match gamedata (game updated?) - nothing written");
		return;
	}

	g_bApplied[part] = false;
	g_bCanRestore[part] = true;
	if (isPatched && !isOrig)
	{
		g_bApplied[part] = true;              // memory already patched (plugin reload)
		if (hasWild)
			g_bCanRestore[part] = false;
		else
			for (new b = 0; b < len; b++)
				g_iOrig[part][b] = g_iCheck[part][b];
	}
	g_bReady[part] = true;
}

ApplyAll()
{
	for (new p = 0; p < NUM_PARTS; p++)
		ApplyPatch(p);
}

ApplyPatch(part)
{
	if (!g_bReady[part])
		return;
	if (GetConVarBool(g_cvPart[part]))
	{
		if (!g_bApplied[part])
		{
			WriteBytes(g_PatchAddr[part], g_iPatch[part], g_iPatchLen[part]);
			g_bApplied[part] = VerifyBytes(g_PatchAddr[part], g_iPatch[part], g_iPatchLen[part]);
			if (!g_bApplied[part])
				LogError("%s: writing the patch failed (memory not writable?)", g_sPartName[part]);
		}
	}
	else
	{
		RestorePatch(part);
	}
}

RestorePatch(part)
{
	if (!g_bReady[part] || !g_bApplied[part] || !g_bCanRestore[part])
		return;
	WriteBytes(g_PatchAddr[part], g_iOrig[part], g_iPatchLen[part]);
	g_bApplied[part] = !VerifyBytes(g_PatchAddr[part], g_iOrig[part], g_iPatchLen[part]);
}

// ===================================================================================== BanId Fix (needs PTaH 2015)

SetupBanId(Handle:gd)
{
	g_bBanReady = false;
	if (g_bWindows)
	{
		strcopy(g_sBanErr, sizeof(g_sBanErr), "not available on Windows (this build is Linux only)");
		return;
	}
	if (GetFeatureStatus(FeatureType_Native, "PTaH") != FeatureStatus_Available)
	{
		strcopy(g_sBanErr, sizeof(g_sBanErr), "PTaH extension not loaded");
		return;
	}

	StartPrepSDKCall(SDKCall_Static);
	PrepSDKCall_AddParameter(SDKType_String, SDKPass_Pointer);      // USERID_t (int[4]) passed as a pointer
	PrepSDKCall_SetReturnInfo(SDKType_Bool, SDKPass_Plain);
	if (!PrepSDKCall_SetFromConf(gd, SDKConf_Signature, "Filter_IsUserBanned") || (g_hIsUserBanned = EndPrepSDKCall()) == INVALID_HANDLE)
	{
		strcopy(g_sBanErr, sizeof(g_sBanErr), "signature Filter_IsUserBanned not found");
		return;
	}
	if (!PTaH(PTaH_ClientConnectPre, Hook, ClientConnectPre))
	{
		strcopy(g_sBanErr, sizeof(g_sBanErr), "could not hook PTaH_ClientConnectPre");
		return;
	}
	g_bBanHooked = true;
	g_bBanReady = true;
}

bool:IsAccountBanned(accountId)
{
	new id[4];
	id[0] = 1;                 // idtype = IDTYPE_STEAM
	id[1] = 1;                 // steamid.m_SteamInstanceID = 1 (short + padding)
	id[2] = accountId >>> 1;   // m_SteamLocalUserID.Split.Low32bits  (Z of STEAM_1:Y:Z)
	id[3] = accountId & 1;     // m_SteamLocalUserID.Split.High32bits (Y of STEAM_1:Y:Z)
	return SDKCall(g_hIsUserBanned, id);
}

public Action:ClientConnectPre(iAccountID, const String:sIP[], const String:sName[], String:sPassword[128], String:sRejectReason[255])
{
	if (iAccountID == 0 || !GetConVarBool(g_cvBanId) || !IsAccountBanned(iAccountID))
		return Plugin_Continue;
	GetConVarString(g_cvBanMsg, sRejectReason, 255);
	return Plugin_Handled;
}

// ===================================================================================== status

public Action:Cmd_Status(client, args)
{
	ReplyToCommand(client, "[ServerFix 2015] %s %s", PLUGIN_VERSION, g_bWindows ? "(Windows)" : "(Linux)");

	for (new p = 0; p < NUM_PARTS; p++)
	{
		if (!g_bReady[p])
			ReplyToCommand(client, "  %s : OFF (%s)", g_sPartPad[p], g_sErr[p]);
		else
			ReplyToCommand(client, "  %s : %s, patch %s", g_sPartPad[p], GetConVarBool(g_cvPart[p]) ? "enabled" : "disabled", g_bApplied[p] ? "APPLIED" : "not applied");
	}

	if (!g_bBanReady)
		ReplyToCommand(client, "  BanId Fix            : OFF (%s)", g_sBanErr);
	else
		ReplyToCommand(client, "  BanId Fix            : %s (PTaH ClientConnectPre hooked)", GetConVarBool(g_cvBanId) ? "enabled" : "disabled");

	return Plugin_Handled;
}
