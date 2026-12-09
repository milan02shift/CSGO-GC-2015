/**
 * PTaH 2015 - minimal extension config.  GPL. Upstream PTaH (c) Phoenix / komashchenko. 2015: mln&Clody.
 */
#ifndef _INCLUDE_SOURCEMOD_EXTENSION_CONFIG_H_
#define _INCLUDE_SOURCEMOD_EXTENSION_CONFIG_H_

#define SMEXT_CONF_NAME			"PTaH"
#define SMEXT_CONF_DESCRIPTION	"P Tools and Hooks (2015 port: ClientConnectPre)"
#define SMEXT_CONF_VERSION		"1.1.4-2015"
#define PTaH_VERSION			101040
#define SMEXT_CONF_AUTHOR		"Phoenix (komashchenko); 2015 port: mln&Clody"
#define SMEXT_CONF_URL			"https://github.com/komashchenko/PTaH"
#define SMEXT_CONF_LOGTAG		"PTaH"
#define SMEXT_CONF_LICENSE		"GPL"
#define SMEXT_CONF_DATESTRING	__DATE__

#define SMEXT_LINK(name) SDKExtension *g_pExtensionIface = name;

#define SMEXT_CONF_METAMOD

/* Interfaces we use */
#define SMEXT_ENABLE_FORWARDSYS
#define SMEXT_ENABLE_GAMECONF
#define SMEXT_ENABLE_PLUGINSYS

#endif // _INCLUDE_SOURCEMOD_EXTENSION_CONFIG_H_
