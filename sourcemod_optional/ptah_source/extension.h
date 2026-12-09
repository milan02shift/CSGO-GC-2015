/**
 * PTaH 2015 - minimal extension (ClientConnectPre hook for CS:GO 1.35.1.6). GPL.
 * Upstream PTaH (c) Phoenix / komashchenko. 2015 port: mln&Clody.
 */
#ifndef _INCLUDE_PTAH2015_EXTENSION_H_
#define _INCLUDE_PTAH2015_EXTENSION_H_

#include "smsdk_ext.h"
#include <ISDKTools.h>

#ifdef PLATFORM_WINDOWS
#define WIN_LINUX(win, linux) win
#else
#define WIN_LINUX(win, linux) linux
#endif

// Call a vtable variadic member (used for CBaseServer::RejectConnection).
template <typename T, typename ...Args, typename ...Va>
constexpr T CallVFMTFunc(size_t index, void* pThis, Args... args, const char* fmt, Va... va) noexcept
{
	return reinterpret_cast<T(__cdecl*)(void*, Args..., const char*, ...)>(reinterpret_cast<void***>(pThis)[0][index])(pThis, args..., fmt, va...);
}

class PTaH : public SDKExtension
{
public:
	virtual bool SDK_OnLoad(char* error, size_t maxlength, bool late);
	virtual void SDK_OnUnload();
	virtual void SDK_OnAllLoaded();
#if defined SMEXT_CONF_METAMOD
	virtual bool SDK_OnMetamodLoad(ISmmAPI* ismm, char* error, size_t maxlength, bool late);
#endif
};

extern IGameConfig* g_pGameConf;
extern ISDKTools*   sdktools;
extern void*        iserver;   // IServer* (CBaseServer*), kept as void* - we only hook its vtable

#endif // _INCLUDE_PTAH2015_EXTENSION_H_
