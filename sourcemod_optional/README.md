# CS:GO Server Fix 2015 + PTaH 2015 (optional)

SourceMod plugin + extension for the **CS:GO 2015 dedicated server** (1.35.1.6, Dec 2015, ServerVersion 254, **Linux**).
Not needed for csgo_gc; it makes a public 2015 server joinable for everybody.

Tested and made for exactly these builds (Linux):
- Metamod:Source **1.10.7-git951** - https://www.metamodsource.net/mmsdrop/1.10/ -> `mmsource-1.10.7-git951-linux.tar.gz`
- SourceMod **1.7.2-git5208** - https://www.sourcemod.net/smdrop/1.7/ -> `sourcemod-1.7.2-git5208-linux.tar.gz`

Newer SourceMod / Metamod builds were not tested with the 2015 server.

## What it does
| Part | ConVar (default) | What |
|---|---|---|
| **Direct Connect** | `sm_directconnect_enable` (1) | The 2015 server always answers a connect challenge with lobby id `ffffffffffffffff`. A 2015 client that sees a lobby id opens a matchmaking session and waits for the Valve GC to approve the server - that answer never comes any more, so the client hangs after `Server using '<none>' lobbies ...`. The patch makes the answer say lobby id 0: the client connects at once (like on LAN). |
| **No Lobby Reservation** | `sm_nolobbyreservation_enable` (1) | `CBaseServer::IsExclusiveToLobbyConnections()` always returns false, so a plain `connect` works and the server never stays stuck "only accepting connections from game lobby". |
| **BanId Fix** | `sm_banidfix_enable` (1) | Players on the engine `banid` list are rejected before they take a slot (no ghost players). Needs the **PTaH 2015** extension (included). Without it only this part turns itself off. |

- `sm_serverfix_status` (RCON flag) prints the state of every part.
- `sv_banned_from_server_message` = the text a banned player sees.
- The patches are memory patches of `engine.so`. The original bytes are checked before anything is written (a
  different binary = nothing written), the bytes are read back after the write, and unloading the plugin puts the
  original bytes back.

## Install
1. Extract Metamod:Source and SourceMod (links above) into the server's `csgo/` folder (`csgo/addons/...`).
2. Copy `addons/` and `cfg/` from here into `csgo/` too.
3. If you uploaded as root: `chown -R <server user> csgo/addons csgo/cfg/sourcemod` (SourceMod must be able to
   write its logs).
4. Restart the server and check:
   ```
   sm exts list            -> PTaH (1.1.4-2015)
   sm_serverfix_status     -> [ServerFix 2015] 1.1.0 (Linux)
                              No Lobby Reservation : enabled, patch APPLIED
                              Direct Connect       : enabled, patch APPLIED
                              BanId Fix            : enabled (PTaH ClientConnectPre hooked)
   ```

Files:
```
addons/sourcemod/plugins/csgo_server_fix_2015.smx
addons/sourcemod/scripting/csgo_server_fix_2015.sp
addons/sourcemod/scripting/include/PTaH.inc          (to compile the plugin)
addons/sourcemod/gamedata/csgo_server_fix_2015.games.txt
addons/sourcemod/gamedata/PTaH.games.txt
addons/sourcemod/extensions/ptah.ext.so
addons/sourcemod/extensions/ptah.autoload            (empty: loads PTaH at start - the plugin uses it as optional)
cfg/sourcemod/csgo_server_fix_2015.cfg
ptah_source/                                         (PTaH 2015 source + build.sh)
```

## PTaH 2015
A minimal port of [PTaH](https://github.com/komashchenko/PTaH) 1.1.4 for the 2015 engine: only the natives
`PTaH()` / `PTaH_Version()` and the forward `PTaH_ClientConnectPre` (what BanId Fix needs). It hooks
`CBaseServer::ConnectClient` (vtable 55) and rejects through `CBaseServer::RejectConnection` (53); the account id
comes from the client's Steam ID. The `ip` and `name` params of the forward are empty in this build. The econ /
item / voice hooks of the full PTaH are not ported.
Built 32-bit with `-static-libstdc++ -static-libgcc` (the 2015 server's own `libstdc++` is too old for a current g++).

## Tested (live 2015 server, Ubuntu 26.04, MM 1.10.7-git951 + SM 1.7.2-git5208)
- PTaH loads at start, `sm_serverfix_status` = all three parts as above, no SourceMod errors.
- Direct Connect: a game-style challenge from outside gets lobby id 0; a 2015 client joined right after
  (before the patch it hung after the challenge).
- Together with csgo_gc 2015 on the same server: no problems.

## Notes for SourceMod 1.7 on this game (for plugin authors)
- 2015 binaries have no exported symbols (empty `.dynsym`), so everything is a byte signature.
- SM 1.7's gamedata `"Keys"` section is flat - it does not read nested `"linux"` / `"windows"` blocks.
- `StoreToAddress` has 3 parameters (no `updateMemAccess`).
- `SetEntPropString(weapon, Prop_Send, "m_szCustomName", ...)` writes to the wrong place on this game and crashes
  the server later. Use `SetEntDataString(weapon, FindSendPropInfo("CBaseAttributableItem", "m_szCustomName"), text, 128, true)`.
- A FAILED SQL transaction (`SQL_ExecuteTransaction`) overflows a heap buffer in SM 1.7 and the server aborts
  later. Don't use SM transactions on 2015 servers.

## Compile
With the SourceMod 1.7.2 compiler (`addons/sourcemod/scripting/spcomp` of the SM 1.7.2 package):
```
spcomp csgo_server_fix_2015.sp -i<sourcemod 1.7 include> -o csgo_server_fix_2015.smx
```
PTaH: `bash ptah_source/build.sh` on Linux (clone list inside the script).

## Community
Discord (CS:GO 2015 players, servers, help): https://discord.gg/CzQxYFKKBD

## Credits and license
GPL-3.0 (see `LICENSE`).
- No Lobby Reservation idea + offsets: vanz.
- BanId Fix and PTaH: Phoenix (komashchenko).
- 2015 port, Direct Connect: mln&Clody.
