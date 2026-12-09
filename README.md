# csgo_gc for CS:GO 2015 (1.35.1.6)

Play the **December 2015 CS:GO** (version 1.35.1.6) again - with a full inventory, case opening, stickers,
music kits, and your skins visible to other players on community servers.

This is a build of [csgo_gc](https://github.com/mikkokko/csgo_gc) (offline Game Coordinator by Mikko Kokko and Theeto)
made to work with the 2015 game and its 2015 dedicated server. The normal csgo_gc is for the 2023 CS:GO; the 2015
game and server need the changes listed below, so use this build for 2015 only.

**Discord** (players, servers, help, news about this build): https://discord.gg/CzQxYFKKBD

| Folder | What |
|---|---|
| `client/` | `csgo.exe` + `csgo_gc/` for the Windows game |
| `server_linux/` | `srcds_linux` + `csgo_gc/` for the Linux dedicated server |
| `sourcemod_optional/` | optional SourceMod plugin + PTaH extension for the 2015 server ([own README](sourcemod_optional/README.md)) |
| `Download CSGO 2015.bat` | downloads the 2015 game from Steam for you (open source, read it first) |
| `tools/` | inventory generators + Linux build script |
| `src/` | full source of this build |

---

## 1. Get the 2015 game

You need CS:GO / CS2 in your Steam library (app 730, free). All files come from Steam itself, nothing from this repo
replaces game content.

| What | Steam console command |
|---|---|
| Game content (maps, models, sounds) - Windows + Linux, needed by the game AND the server | `download_depot 730 731 899345656560393047` |
| Windows game files (`csgo.exe`, `bin\`) | `download_depot 730 732 1269160134356424675` |
| Dedicated server files - Windows + Linux | `download_depot 740 740 5557356376235422033` |

### Easy way: `Download CSGO 2015.bat`
Double click it. It is a normal text file (BAT + PowerShell in one) - right click -> **Edit** shows all of the code,
please read it before you run it. What it does:
1. finds your Steam folder (registry);
2. opens the Steam console and types the two game commands (731 + 732) into it for you (clipboard + Ctrl+V + Enter,
   only into the Steam window). If that does not work it copies the command and asks you to paste it yourself;
3. reads the Steam log until both downloads are complete (about 12 GB on disk);
4. merges both depots into `<Steam>\steamapps\common\Counter-Strike Global Offensive 2015` and writes
   `steam_appid.txt` (730);
5. sound fix: newer CS:GO saved `snd_mixahead "0.025"` in your `config.cfg`. The 2015 game mixes sound on the main
   thread, so that value crackles. It is set to `0.1` (the 2015 default) - only values below 0.05 are changed.

### By hand (if you don't want to run a script)
1. Open the Steam console: press Win+R, type `steam://open/console`, Enter.
2. Type the two game commands (731 and 732) from the table, one at a time.
3. When Steam says `Depot download complete`, the files are in `<Steam>\steamapps\content\app_730\depot_731` and
   `...\depot_732`. Copy both into ONE new folder (e.g. `Counter-Strike Global Offensive 2015`).
4. Optional: in the game console type `snd_mixahead 0.1` once (sound fix above).

### Dedicated server files
Linux (tested on Ubuntu 26.04, anonymous login works):
```
dpkg --add-architecture i386 && apt update && apt install lib32gcc-s1 lib32stdc++6
./steamcmd.sh +login anonymous +download_depot 740 740 5557356376235422033 +quit
./steamcmd.sh +login anonymous +download_depot 730 731 899345656560393047 +quit
```
The files land in `<steamcmd>/linux32/steamapps/content/app_730/depot_731` and `.../app_740/depot_740`.
Copy **731 first, then 740** into one server folder (no file is in both). Result: `steam.inf` PatchVersion
1.35.1.6, ServerVersion 254.

---

## 2. Install the game client (Windows)
1. Back up the original `csgo.exe` of the 2015 folder.
2. Copy `client\csgo.exe` and the whole `client\csgo_gc\` folder into the 2015 game folder.
3. Start Steam, then start `csgo.exe`.

Undo: put the original `csgo.exe` back and delete the `csgo_gc` folder.

What you get:
- **Inventory** `csgo_gc\inventory.txt`, 1963 items, made from the 2015 game's own `items_game.txt`: every knife,
  every gun / knife skin the 2015 game knows (Factory New, wear 0.000), every case, sticker capsule and souvenir
  package that can be opened + its key, every sticker, music kit, coin / pin and a name tag.
- **Nothing is used up**: `config.txt` `"destroy_used_items" "0"` - open the same case again and again, put the
  same sticker on as many guns as you want, one of each is enough.
- Rank, level, commends, country: see the comments in `csgo_gc\config.txt`.
- Listen server (Play -> offline with bots / your own game) works, your skins included.
- The sound fix of the .bat is also built into this `csgo.exe` (checked at every start).
- The game always restarts itself with `-insecure` (no VAC module). It can not join VAC-secured servers.

Make your own inventory: `python -I tools\gen_inventory2015.py "<2015 folder>\csgo\scripts\items\items_game.txt" inventory.txt`
(`--stattrak` = all guns StatTrak, `--no-cases` = without cases / keys).

### Why StatTrak is off
On every StatTrak kill the game walks its whole item list once per item (N x N). The 2023 csgo_gc avoids that
with Storage Units, but CS:GO 2015 has no Storage Units (they came in 2019). Without StatTrak there is no item
update on a kill, so no freeze. With `--stattrak` and ~2000 items expect a short freeze on every StatTrak kill.

---

## 3. Install the Linux dedicated server
In the server folder (where `srcds_run` is):
1. Back up the stock `srcds_linux` (6791 bytes).
2. Copy `server_linux/srcds_linux` over it (`chmod 755`, owned by the server user) and the `server_linux/csgo_gc/`
   folder next to it.
3. Do NOT replace `bin/steamclient.so` (a current one there crashes the 2015 server).
4. Add `sv_tags csgo_gc` to `csgo/cfg/server.cfg` (see "Server list" below).
5. Start:
   ```
   bash ./srcds_run -game csgo -console -usercon -insecure -port 27015 +game_type 0 +game_mode 1 \
       +mapgroup mg_active +map de_dust2 +sv_setsteamaccount <GSLT> -net_port_try 1
   ```
   The console shows `[GC] ServerGC spawned`.

Needs **glibc 2.38 or newer** (built on Ubuntu 24.04: Ubuntu 24.04+, Debian 13+). Undo: stock `srcds_linux` back,
delete `csgo_gc/` and the `sv_tags` line.

### Things the 2015 server itself needs (with or without csgo_gc)
- **GSLT**: without a Game Server Login Token (Steam -> Manage Game Servers, **App ID 730**) the 2015 engine
  accepts only LAN players ("Cannot direct-connect to community CS:GO Server").
- **`bash ./srcds_run`**: the script uses `pushd`, and `/bin/sh` on Ubuntu/Debian is dash.
- **New distros** (tested on Ubuntu 26.04): the 2015 server crashed at start with
  `CApplicationManager::GetMountVolume: invalid index`. Fix: copy steamcmd's `linux32/steamclient.so` to
  `~/.steam/sdk32/steamclient.so` of the user that runs the server (it is loaded first). Again after a big steamcmd
  update if Steam login breaks.
- **No bots**: `Error parsing BotProfile.db - unknown attribute 'Rank'` at map start and `bot_add` adds nobody
  (depot 731 and 740 don't agree). Removing the 8 `Rank` lines from `csgo/botprofile.db` fixes it.
- **Players without a lobby**: the 2015 client waits for a Valve GC answer that never comes, and the server can get
  stuck in "Server only accepting connections from game lobby". csgo_gc clients answer that GC question
  themselves; for everybody else use the optional SourceMod part (section 6).

### Server list
`csgo_gc\config.txt` `"show_csgo_gc_servers_only" "1"` = the game's server browser shows only servers with the tag
`csgo_gc`. The 2015 engine answers server queries itself with its own tags, so put `sv_tags csgo_gc` in
`server.cfg`, else csgo_gc players don't see the server in Favorites / History. `connect ip:port` in the console
always works. Whether the server shows in the INTERNET tab was not verified.

---

## 4. How it works
- csgo_gc replaces the game's launcher (`csgo.exe` / `srcds_linux`). It loads the game as usual and redirects all
  Game Coordinator messages to a GC inside the game process: inventory, equipping, case opening, stickers,
  name tags, music kits, rank / level. Nothing goes to Valve.
- On a server every csgo_gc player sends his inventory (and every change) to the server; the server tells the game
  which skins, knife, stickers, name tags, music kit and StatTrak each player has, so **everybody
  sees everybody's skins**. Players without csgo_gc can join too; they play with default weapons.
- **Why the 2015 build talks over the old Steam P2P**: the 2015 dedicated server loads its own 2015
  `bin/steamclient.so`: newest interface SteamClient017 and no SteamNetworkingMessages, which the normal csgo_gc
  uses between client and server. A current `steamclient.so` in `bin/` is not a way out - it crashes the 2015
  server at "Initializing Steam libraries". So in this build client and server send the GC messages over the old
  Steam P2P (`SteamNetworking005`, channel 7, reliable), which exists in the 2015 steamclient AND in current Steam,
  and the server falls back to SteamClient017 / SteamUser018 / SteamGameServer012 (only interface functions that
  are the same in the old and new Steam are used). **Client and server must both be this 2015 build** - the
  normal csgo_gc speaks the other protocol.
- Every other change against upstream csgo_gc: always `-insecure`, funchook pinned, web inventory editor off,
  the sound fix, the server inventory (section 5), and the 2015 game's rank types only (no Wingman / Danger Zone,
  they don't exist in 2015).

---

## 5. Server inventory (`"inventory_mode" "1"`, new, optional)
Default is `"inventory_mode" "0"` in `server_linux/csgo_gc/config.txt` = every player brings his own csgo_gc
inventory (sections above). With `"1"` the **server** keeps every player's inventory instead:
- one file per player: `csgo_gc/players/<SteamID64>.txt`; a new player starts with only the default items;
- while he is on the server every player has **every key** (unlimited) and **one name tag** (unlimited) - these can
  not be deleted or traded;
- **end of the match**: every player gets random cases and stickers (default 2 + 2), and random player(s) get a
  skin from the map's collection or a souvenir package of that map (Cannot Be Traded / Not Marketable);
  souvenir packages open without a key;
- players can delete their own items (not the keys / name tag); no market, no money; `max_items` 1000
  (a full inventory gets no drops);
- ESC -> Inventory also works while alive and in competitive (`inventory_in_game`, the 2015 game normally blocks it);
- after leaving the server the game shows the player's own csgo_gc inventory again;
- trading between players: not done yet.

All numbers are in `csgo_gc/server_inventory.txt` (comments inside). Make it again from the game's
`items_game.txt`: `python -I tools/gen_server_inventory2015.py <items_game.txt> server_inventory.txt`.

Tested in game on a Linux test server: inventory shown, ESC inventory in competitive, end-of-match drops (cases,
stickers, souvenir package, collection skin), case opening (keys stay), equipping, own inventory back after
leaving; the server never crashed. Not tested yet: deleting, name tag, stickers on / scrape, trade up, StatTrak
in mode 1.

---

## 6. SourceMod part (optional)
Not needed for csgo_gc itself. Recommended for a public 2015 server - it lets players **without** csgo_gc join
(no lobby / no Valve GC needed) and keeps the server from getting stuck "only accepting connections from game
lobby". Details, files and install: [sourcemod_optional/README.md](sourcemod_optional/README.md).

Tested and made for exactly these builds (Linux):
- Metamod:Source 1.10.7-git951: https://www.metamodsource.net/mmsdrop/1.10/ -> `mmsource-1.10.7-git951-linux.tar.gz`
- SourceMod 1.7.2-git5208: https://www.sourcemod.net/smdrop/1.7/ -> `sourcemod-1.7.2-git5208-linux.tar.gz`

---

## Tested
- Linux dedicated server on the internet (Ubuntu 26.04, GSLT, with the SourceMod part): a player with this client
  joined from outside, `[GC] ServerGC: received socache` over P2P.
- Linux test server (WSL Ubuntu 24.04): equipped skins seen in game (e.g. "★ Karambit | Fade"), server inventory
  (section 5). The public `src/` + `tools/build_linux.sh` build the same `srcds_linux`.
- Windows game: GC welcome, 1963 items, case opening keeps case + key, sticker apply keeps the sticker,
  listen server with skins, sound fix.
- Windows dedicated server: csgo_gc builds `srcds.exe` too, but the 2015 Windows server was NOT tested, so it is
  not in this release.

## Known issues
- During testing the 2015 game crashed three times on one PC (4K screen): once in the graphics driver, once in the
  old server browser window, once in the material system. Cause not found yet.
- Server INTERNET tab listing not verified (Favorites / History / `connect` work).

## Build
- Windows: Visual Studio 2022, CMake, [vcpkg](https://github.com/microsoft/vcpkg), 32-bit:
  ```
  cmake -B build -S src -A Win32 -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake -DVCPKG_TARGET_TRIPLET=x86-windows-static
  cmake --build build --config Release
  ```
- Linux server: `bash tools/build_linux.sh` as root on Ubuntu 24.04 (WSL works) -> `build_linux/release/srcds_linux`.

## Community
Discord - find players and 2015 servers, ask for help, report problems: https://discord.gg/CzQxYFKKBD

## Credits and license
- [csgo_gc](https://github.com/mikkokko/csgo_gc) - Mikko Kokko, Theeto. BSD-2-Clause, see `LICENSE`.
- 2015 build (P2P transport, server inventory, sound fix, generators): mln&Clody.
- SourceMod part: GPL-3.0, credits in its README.
- Not affiliated with or endorsed by Valve. Counter-Strike and CS:GO are trademarks of Valve Corporation.
