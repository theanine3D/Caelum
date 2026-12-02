# Caelum modpacks

Open **Mods**, below Servers in the launcher. **Install New...** copies a verified ZIP
into `mods` next to Caelum. Installation does not automatically enable a pack;
use its Enable button. ZIPs placed in that folder directly are also listed.
Corrupt ZIPs or packs without valid root metadata show **Invalid** and cannot
be enabled. No archive contents are extracted to the filesystem.

Each ZIP must contain a root `mod.txt`, saved as UTF-8:

```ini
name=My texture and music pack
author=Example Author
website=https://example.com/
version=1.0
region=any
```

`name`, `author`, and `version` are required. `website` is optional; an
`http://` or `https://` address is shown as a link on the launcher's Mods page,
and clicking it opens the site in the default web browser. `region`
defaults to `any`; other values are `pal`, `usa`, and `japan`. A mismatching pack
is disabled for the selected disc, including its textures. Its saved preference
is retained for when the matching disc is selected again.

Example ZIP contents:

```text
mod.txt
character_textures.GVM
music/kenkyu_c.adx
texturepack/characters/tex1_128x128_00e114eb45398fde_14.png
texturepack/environment/tex1_128x128_08d779bb4e0904ac_14.dds
```

Outside `texturepack/`, files replace disc files by their basename, ignoring
ASCII case and directories. Rebuild whole archives such as AFS or GVM to replace
their contents. Enabled ZIPs are ordered by filename; the later pack wins a
collision. Within a pack, the last matching ZIP entry wins. Loose mod directories
from the earlier development overlay are no longer loaded; package them as ZIPs.

Files inside `texturepack/`, at any depth, use Dolphin's `tex1_` content-hash
convention. These hashes describe texture bytes, dimensions, palette and format;
they are not guest memory addresses. Identical texture content matches across
PAL/USA/Japan automatically. Differing regional artwork needs its own hashes or
a region-specific pack. Aurora handles PNG, DDS, mip sidecars, palette hashes
and hash wildcards using its existing streaming replacement system.

Enable preferences are local `<pack>.zip.enabled` sidecars in the mods folder.
Use `PSO_MODS` to choose another folder. ZIPs are retained as verified immutable
bytes for the run, so editing a ZIP takes effect on the next launch.

Supported archives: ordinary single-volume ZIP, stored or deflated, up to 1 GiB
compressed and 4 GiB expanded, at most 65,534 entries, 256 MiB per entry and 16 KiB
for metadata. ZIP64, encrypted entries, symlinks, traversal/absolute paths and
duplicate case-insensitive entry names are rejected. Verification checks local
headers, bounds, decompression and every entry's CRC.

## Online play

Local disc-file overrides are blocked before connecting and through already-open
virtual disc handles. Enabled `texturepack/` replacements remain available.
Choosing Online before any gameplay file of an enabled mod has been read (for
example right after starting the game) switches to online mode at once, without a
restart: the online scene then loads the disc's own files.
When an offline file mod has already been read, choosing Online asks first: a
window over the title explains that online mode needs the mods that can change
gameplay turned off, so the game restarts without them. OK cold-boots into an
online mode with local file overrides disabled from startup, returning to the
title; Cancel stays on the title, offline, with the mods. Choose Online again
after that restart. Selecting Offline in that clean online
mode cold-boots back to normal offline mod loading. A restart also clears any
server gameplay data already read when its session ends. This prevents gameplay
tables cached in guest memory from carrying between mod contexts.

Unmodified Newserv receives a conventional login with an ignored capability
marker, and no new client command is sent unless a server offers the mod protocol.
Teaserv can offer a required pack list. A required pack that is already in the
mods folder (the same SHA-256, under any file name, enabled or not) is used for
the session without asking. For packs not installed yet, Caelum asks in its own
in-game menu box (gamepad, keyboard or mouse; since 2026-11-17): Download /
Cancel, then the download progress with Cancel, verifies SHA-256 and ZIP
contents, and offers Retry / Cancel on failure; errors show there too (OK).
The game keeps running meanwhile and the login waits for the answer. Cancel
(or B) disconnects, saves and returns to the title. An older exe keeps the
native windows. Downloaded packs are installed under their SHA-256 filename, show
"Downloaded from a server" in Mods, and are used only for online sessions that
require them; they stay disabled for offline play unless you enable them there.
The server flow never changes offline enable preferences.

## Mod Testing mode

**Mods > Testing...** turns on Mod Testing mode (ini `[mods] testing=1`), for trying
new cards and other card changes made with the Caelum Modkit. It applies from the
next start of the game:

- The memory cards are a throwaway copy (`saves/mod_testing/card_a` and `card_b`,
  made again at every start): the game saves and reads its saves as usual, but
  nothing reaches the real save folders.
- There is no network: Online shows a notice instead, and the game makes no name
  lookups or connections.
- The first time the player is in the city in offline story mode, every card of the
  loaded card table (new cards from modpacks included) is added to the collection,
  up to the game's limit per card.

Turn it off again to save normally and play online.

## Teaserv configuration and protocol

Set `CAELUM_MODPACK_MANIFEST` to a UTF-8 manifest file. The default path is
`system/caelum-modpacks.txt`, relative to the server's working directory. With no
file, Teaserv offers an empty list. Use the same manifest on the login and game
server processes. The file begins with `CMOD1` on its own line, followed by
tab-separated lines:

```text
CMOD1
<64 lowercase SHA-256 hex characters><TAB><display name><TAB>https://host/pack.zip
```

Replace `<TAB>` with actual tabs. Get a ZIP's hash with PowerShell
`(Get-FileHash -Algorithm SHA256 -LiteralPath 'pack.zip').Hash.ToLowerInvariant()`.
HTTP and HTTPS are supported; TLS certificates are validated, and HTTPS cannot
redirect down to HTTP.

Share links of file hosts work as they are: paste the link from the host's Share
button. The file must be shared as "Anyone with the link". The server sends the
link unchanged; the client turns it into the host's direct download with
`direct_download_url` in the shared parser:

| Host | Links | Direct download |
| --- | --- | --- |
| Google Drive | `drive.google.com/file/d/<id>/view`, `open?id=`, `uc?id=`, `docs.google.com/uc?id=`, `drive.usercontent.google.com/download?id=` | `https://drive.usercontent.google.com/download?id=<id>&export=download&confirm=t` (`resourcekey` kept); Drive's "Virus scan warning" form is followed once if Drive still shows it |
| Dropbox | `www.dropbox.com/scl/fi/...`, `/s/...` | the same link with `dl=1` (`rlkey`, `st` kept) |
| OneDrive (personal) | `1drv.ms/...`, `onedrive.live.com/...` | `https://api.onedrive.com/v1.0/shares/u!<base64url of the link>/root/content` |
| OneDrive for Business / SharePoint | `<tenant>.sharepoint.com/:u:/...` | the link with `?download=1` |

Folder links (Drive folders, Dropbox `/scl/fo/` and `/sh/`, OneDrive `1drv.ms/f/`,
SharePoint `/:f:/`) and Google Docs links are refused when the list is read, on
the server before sending and on the client. A link that ends on a web page
(sign-in for a file that is not public, a host's download limit, Dropbox's
"Invalid Link" page, any other page) or that the host refuses fails with a
message saying so instead of a SHA-256 mismatch. Drive and Dropbox limit how
often a popular file can be downloaded, and since 2025 Microsoft refuses
anonymous API downloads of some personal OneDrive links (the client reports that
OneDrive refused the download). A busy server should host its packs on its own
web server. A list is limited to 32 unique packs and 30,000 wire bytes.

Linux: the client loads libcurl (`libcurl.so.4`) at run time for downloads and
shows its questions and download progress with zenity, or kdialog on KDE
(`CAELUM_DIALOG=zenity|kdialog|none` picks one). Without libcurl, server
downloads fail with a message to install it. Without either dialog tool, the
download question is declined and explained on stderr. kdialog shows no progress
window, so a kdialog-only system cannot cancel a running download.
Checks: `tools/mod_download_linux_check.py` (Linux/WSL) and
`pso_mod_download_check --links/--probe` (both systems).
The client also bounds downloads to 1 GiB and verifies the full server list
before publishing any session overrides. Interrupted downloads do not install
partial ZIPs. Server installs never create `.enabled` sidecars.

Wire extension, native authenticated Episode III sessions only:

* Login 9D/9E bytes at raw offsets `0x1A/0x1B`: `E3 02` advertises mods plus the
  existing extended media capability. `E3 01` remains media-only; stock zeroes
  advertise neither. Proxy and replay sessions never negotiate mods.
* Server command `F2`, flag `1`: manifest text, with ordinary PSO zero padding.
* Client command `F2`, flag `2`, empty payload: every pack verified and activated.
* Client command `F2`, flag `3`, empty payload: decline/cancel/failure.
* Server modpacks only: client `F2` flag `4` (key request) and server `F2` flag `5`
  (signed, wrapped pack keys), before flag 2/3. See "Server modpacks" below.
* Teaserv holds normal login completion until the acknowledgment. It disconnects
  on cancellation or unexpected commands while waiting, and allows 30 minutes
  for the prompt/download flow. No F2 command is sent to stock or media-only clients.

The shared parser is `caelum/shared/mod_protocol.hpp`, mirrored in Teaserv
as `src/Episode3/Modpacks.hh`. Keep these byte-for-byte synchronized.

Card mods: while a listed pack adds new cards, Teaserv keeps Caelum clients and
stock Episode III clients apart (games, battle tables, spectator teams,
tournaments, card trades; lobbies stay shared). It checks each pack's card table
against its stock card list, reading the packs from its `system/caelum-modpacks/`
folder; a listed pack missing there counts as adding cards. Packs without new
cards (art, models, text, stats) keep cross-play. Details: Teaserv
`docs/CAELUM_MODPACKS.md`, "Card mods and stock clients".

## Server modpacks

A modpack creator can turn a pack into a **server modpack**: it works only on
the server(s) it was made for, and never offline. Design, wire format and limits:
`pso_ep3_server_modpacks.md` (project root).

* The pack is encrypted (each file separately, file names hidden). Only its
  server holds the key; it sends the key during the login handshake, encrypted to
  a one-time key of the client and signed with the server's identity. The pack
  names the servers allowed to unlock it, so a copied ZIP, or a leaked key, does
  not work on another server.
* Caelum keeps the key in memory for that session only; going offline wipes it.
  The Mods page lists server modpacks in their own **Server Modpacks** section
  (with the server they were used on) with only a **Remove** button. They cannot
  be enabled offline, and Mod Testing mode never loads them.
* This stops copying the ZIP; it cannot stop someone who modifies or debugs the
  game to extract decrypted files from memory.

Making one in the Modkit (0.7.29): Modpack Settings > Server keys (the server's public
key), then Build Modpack, which also writes `<name>_server.zip` and shows the key
line. Or by hand with `caelum_pack_tool` (build with `tools\build_gfx.bat caelum_pack_tool`;
on Linux see `tools/mod_download_linux_check.py`):

```text
caelum_pack_tool identity-show <server identity file>          (the server admin gives you this public key)
caelum_pack_tool seal <plain.zip> <server.zip> --server <public key>[,<public key>...]
caelum_pack_tool check <server.zip> <pack key>
```

`seal` prints the SHA-256 for the server's `caelum-modpacks.txt` and a
`<pack id> <pack key> <name>` line for its `caelum-server-keys.txt`. Keep that
line safe: without it the pack can never be unlocked again. Test the plain pack
with Test in Caelum before sealing it. Server side: Teaserv
`docs/CAELUM_MODPACKS.md`, "Server modpacks".

## Extra lobbies

A pack can add online lobbies after the 20 stock ones. It holds the lobby's
scene files and a root `caelum_lobbies.txt`, one lobby per line:

```text
# lobby number, scene stem, based-on lobby, teleporter name
20 map_cardlobby06 15 LOBBY-CARD06
```

* Lobby numbers run from 20 to 63. The number is also the lobby's place in the
  server's lobby list, so the server's numbers must match.
* The scene stem names `Scene/<stem>n.rel`, `c.rel`, `.gvm`, `.tam`, `s.gj`,
  `s.gvm` and `s.njm`. A copy of a card lobby's seven files is a valid start.
* The based-on lobby (0-19; 15-19 are the card lobbies) gives the object set
  (teleporters, counters, tables) when the pack has no `SET/<stem>o.dat`.
* The name is shown in the teleporter menu, after LOBBY-CARD05. The stock rows are
  upper case.

The lobbies appear only on a server that lists them. Teaserv reads
`system/caelum-lobbies.txt` (or the file named by `CAELUM_LOBBIES`), one
`<lobby number> <name>` per line, numbers from 20 without gaps:

```text
20 LOBBY-CARD06
```

Put the pack in the server's mod list (`system/caelum-modpacks.txt`) as well.
Teaserv lists the extra lobbies, and lets players join them, only after a
client has accepted that list (E3/02 + F2). Stock clients and other servers see
the usual 20 lobbies. A file-level problem in `caelum-lobbies.txt` is logged at
startup, and the server then runs without extra lobbies. Extra lobbies have
the fixed lobby IDs 0xCAE00000 + number, so game IDs are the same with or
without them.
