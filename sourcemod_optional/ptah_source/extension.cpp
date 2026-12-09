/**
 * PTaH 2015 - minimal extension (ClientConnectPre hook) for CS:GO 1.35.1.6 (Dec 2015). GPL.
 * Upstream PTaH (c) Phoenix / komashchenko. 2015 port: mln&Clody.
 *
 * Provides the PTaH() / PTaH_Version() natives and the PTaH_ClientConnectPre forward, by hooking
 * CBaseServer::ConnectClient (manual SourceHook on the IServer vtable) and rejecting via
 * CBaseServer::RejectConnection. accountID is read from the CSteamID in hashedCDkey when authProtocol == 3.
 *
 * The Dec-2015 engine's ConnectClient has the same 13 params as modern CS:GO (ns_address, split-screen
 * vector, CrossPlayPlatform_t, encryption key) and the same vtable indices (ConnectClient 55 / RejectConnection
 * 53, linux). We declare those params as plain int / pointer / bool: references become pointers and the enum
 * is int-sized, so the ABI matches and we avoid pulling the heavy (protobuf) SDK headers.
 *
 * Only PTaH_ClientConnectPre is implemented (what CSGOServerFix 2015 / BanId needs). The forward is ET_Hook:
 * return Plugin_Handled / Plugin_Stop to reject the client; Plugin_Continue / Plugin_Changed let him in.
 * IP and name are passed empty in this build (not needed by BanId).
 */
#include "extension.h"
#include <stdio.h>
#include <stdint.h>

// --- PTaH_HookEvent values (must match PTaH.inc) ---
enum PTaH_HookEvent
{
	PTaH_ClientConnectPre = 22,
	PTaH_ClientConnectPost = 23
};

PTaH g_PTaH;
SMEXT_LINK(&g_PTaH);

IGameConfig* g_pGameConf = NULL;
ISDKTools*   sdktools = NULL;
void*        iserver = NULL;

static IChangeableForward* g_pConnectPreFwd = NULL;
static bool g_bHooked = false;
static int  g_iConnectOffset = -1;
static int  g_iRejectOffset = -1;

// Manual hook on CBaseServer::ConnectClient. Plain param types - ABI matches the real signature.
SH_DECL_MANUALHOOK13(PTaH_ConnectClient, 55, 0, 0, void*, const void*, int, int, int, const char*, const char*, const char*, int, void*, bool, int, const unsigned char*, int);

class CConnectHook
{
public:
	void* Handler(const void* adr, int protocol, int challenge, int authProtocol,
	              const char* name, const char* password, const char* hashedCDkey, int cdKeyLen,
	              void* splitScreenClients, bool isClientLowViolence, int clientPlatform,
	              const unsigned char* pbEncryptionKey, int nEncryptionKeyIndex);
};
static CConnectHook g_ConnectHook;

void* CConnectHook::Handler(const void* adr, int protocol, int challenge, int authProtocol,
                            const char* name, const char* password, const char* hashedCDkey, int cdKeyLen,
                            void* splitScreenClients, bool isClientLowViolence, int clientPlatform,
                            const unsigned char* pbEncryptionKey, int nEncryptionKeyIndex)
{
	if (authProtocol == 3 && cdKeyLen >= (int)sizeof(uint64_t) && g_pConnectPreFwd && g_pConnectPreFwd->GetFunctionCount())
	{
		cell_t res = Pl_Continue;
		char rejectReason[255]; rejectReason[0] = '\0';
		char passwordCopy[128];
		snprintf(passwordCopy, sizeof(passwordCopy), "%s", password ? password : "");

		unsigned int accountId = *reinterpret_cast<const unsigned int*>(hashedCDkey);  // CSteamID low 32 bits

		g_pConnectPreFwd->PushCell((cell_t)accountId);
		g_pConnectPreFwd->PushString("");                                // IP (not provided in this build)
		g_pConnectPreFwd->PushString(name ? name : "");
		g_pConnectPreFwd->PushStringEx(passwordCopy, sizeof(passwordCopy), SM_PARAM_STRING_UTF8 | SM_PARAM_STRING_COPY, SM_PARAM_COPYBACK);
		g_pConnectPreFwd->PushStringEx(rejectReason, sizeof(rejectReason), SM_PARAM_STRING_UTF8 | SM_PARAM_STRING_COPY, SM_PARAM_COPYBACK);
		g_pConnectPreFwd->Execute(&res);

		if (res >= Pl_Handled)   // Plugin_Handled / Plugin_Stop = reject
		{
			if (g_iRejectOffset != -1 && iserver)
				CallVFMTFunc<void, const void*>(g_iRejectOffset, iserver, adr, "%s", rejectReason);

			RETURN_META_VALUE(MRES_SUPERCEDE, NULL);
		}
	}

	RETURN_META_VALUE(MRES_IGNORED, NULL);
}

// ------------------------------------------------------------------ natives

static cell_t Native_PTaHVersion(IPluginContext* pContext, const cell_t* params)
{
	if (params[2] != 0)
		pContext->StringToLocal(params[1], params[2], SMEXT_CONF_VERSION);

	return PTaH_VERSION;
}

static cell_t Native_PTaH(IPluginContext* pContext, const cell_t* params)
{
	IPluginFunction* pFunction = pContext->GetFunctionById(static_cast<funcid_t>(params[3]));
	if (!pFunction)
		return pContext->ThrowNativeError("Invalid funcid");

	int event = params[1];
	bool bHook = params[2] != 0;

	if (event != PTaH_ClientConnectPre)
		return pContext->ThrowNativeError("PTaH 2015 only implements PTaH_ClientConnectPre (got %d)", event);

	if (bHook)
	{
		if (!iserver)
			return pContext->ThrowNativeError("IServer not available - cannot hook ConnectClient");

		if (!g_pConnectPreFwd)
			g_pConnectPreFwd = forwards->CreateForwardEx(NULL, ET_Hook, 5, NULL, Param_Cell, Param_String, Param_String, Param_String, Param_String);

		if (!g_pConnectPreFwd->AddFunction(pFunction))
			return 0;

		if (!g_bHooked)
		{
			SH_MANUALHOOK_RECONFIGURE(PTaH_ConnectClient, g_iConnectOffset, 0, 0);
			SH_ADD_MANUALHOOK(PTaH_ConnectClient, iserver, SH_MEMBER(&g_ConnectHook, &CConnectHook::Handler), false);
			g_bHooked = true;
		}
		return 1;
	}
	else
	{
		if (g_pConnectPreFwd)
		{
			g_pConnectPreFwd->RemoveFunction(pFunction);
			if (g_pConnectPreFwd->GetFunctionCount() == 0 && g_bHooked)
			{
				SH_REMOVE_MANUALHOOK(PTaH_ConnectClient, iserver, SH_MEMBER(&g_ConnectHook, &CConnectHook::Handler), false);
				g_bHooked = false;
			}
		}
		return 1;
	}
}

const sp_nativeinfo_t g_ExtNatives[] =
{
	{"PTaH",         Native_PTaH},
	{"PTaH_Version", Native_PTaHVersion},
	{NULL, NULL}
};

// ------------------------------------------------------------------ SDKExtension

bool PTaH::SDK_OnLoad(char* error, size_t maxlength, bool late)
{
	char conf_error[255] = "";
	if (!gameconfs->LoadGameConfigFile("PTaH.games", &g_pGameConf, conf_error, sizeof(conf_error)))
	{
		snprintf(error, maxlength, "Could not read PTaH.games: %s", conf_error);
		return false;
	}

	sharesys->AddDependency(myself, "sdktools.ext", true, true);
	sharesys->AddNatives(myself, g_ExtNatives);
	sharesys->RegisterLibrary(myself, "PTaH");
	return true;
}

void PTaH::SDK_OnAllLoaded()
{
	SM_GET_LATE_IFACE(SDKTOOLS, sdktools);

	if (sdktools)
		iserver = reinterpret_cast<void*>(sdktools->GetIServer());

	if (!iserver)
		smutils->LogError(myself, "GetIServer() returned null - PTaH_ClientConnectPre will not work.");

	if (!g_pGameConf->GetOffset("CBaseServer::ConnectClient", &g_iConnectOffset))
		smutils->LogError(myself, "Missing offset CBaseServer::ConnectClient in PTaH.games.");

	if (!g_pGameConf->GetOffset("CBaseServer::RejectConnection", &g_iRejectOffset))
		smutils->LogError(myself, "Missing offset CBaseServer::RejectConnection in PTaH.games.");
}

void PTaH::SDK_OnUnload()
{
	if (g_bHooked && iserver)
	{
		SH_REMOVE_MANUALHOOK(PTaH_ConnectClient, iserver, SH_MEMBER(&g_ConnectHook, &CConnectHook::Handler), false);
		g_bHooked = false;
	}
	if (g_pConnectPreFwd)
	{
		forwards->ReleaseForward(g_pConnectPreFwd);
		g_pConnectPreFwd = NULL;
	}
	if (g_pGameConf)
	{
		gameconfs->CloseGameConfigFile(g_pGameConf);
		g_pGameConf = NULL;
	}
}

#if defined SMEXT_CONF_METAMOD
bool PTaH::SDK_OnMetamodLoad(ISmmAPI* ismm, char* error, size_t maxlength, bool late)
{
	return true;
}
#endif
