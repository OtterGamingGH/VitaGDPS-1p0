# VitaGDPS-1p0

VitaGDPS-1p0 runs the original Android Geometry Dash 1.0 ARM library on PlayStation Vita and PS TV through a native loader. It uses the original game assets from your supported Android APK. The project is experimental, and community playtesting is ongoing.

- [Experimental prerelease](https://github.com/OtterGamingGH/VitaGDPS-1p0/releases/tag/VitaGDPS-1p0) contains the VPK, data setup ZIP, and SHA-256 checksums.
- [Level catalog](https://github.com/OtterGamingGH/VitaGDPS-1p0-LEVELDATA) documents online levels, creator credits, submissions, and compatibility.

| | |
| --- | --- |
| Game version | Geometry Dash 1.0 for Android |
| Vita title ID | `GDAS00001` |
| Game data | `ux0:data/vitagdps/` |
| Saves | `ux0:data/vitagdps/save/` |
| Downloading levels | Public GitHub catalog over HTTPS |

## Start here

1. Download the VPK and data setup ZIP from the prerelease. Extract the ZIP and use Python 3 to run the included data preparer with your supported Geometry Dash 1.0 APK.

   ```sh
   python3 prepare_data.py 'Geometry Dash 1.0.apk' ./vitagdps
   ```

2. Copy the resulting `vitagdps` folder into `ux0:data/` and install the VPK. Confirm that `ux0:data/vitagdps/game.apk` and `ux0:data/vitagdps/libgame.so` are present.
3. Set up `libshacccg.suprx` on your Vita or PS TV. In Vita3K, put it in the emulator’s `ur0/data/` and copy the game data into the emulator’s configured `ux0/data/vitagdps/`.
4. Launch the game and open **More Games** or **Editor → Search**. Choose **Most Recent**, or search for **Level Easy** (`261212001`). Open a result and select **Get It**.

Back up your save before upgrading. If you have data from a build that used `ux0:data/GD1/`, move it to `ux0:data/vitagdps/`. The data preparer checks the native library against the supported APK hash, preserves the APK for Cocos2d-x asset reads, and extracts assets for the audio adapter.

## Controls and features

- Moving either stick shows and moves the cursor in menus. Touching the front screen hides it. It stays hidden during active gameplay, where Cross jumps and Start pauses. Once paused, move either stick to use the cursor. Left stick is precise and right stick is fast. Cross clicks or drags in menus. Use Circle to go back.
- More Games opens the online level search. Email Support uses its original game behavior. In-app bug reporting and crash-report prompts have been removed.

- Cross or D-pad Up jumps. Holding both keeps the jump held until both are released.
- D-pad Left and Right use the original level selection arrows.
- L places a practice checkpoint and R removes the last one.
- Tap a name or search field to open the Vita IME. Confirm to replace the text, or cancel to keep the previous entry. Input is limited to printable ASCII and the game's own filters.
- The PSN name seeds a fresh profile only. Confirming a nickname saves the game manager immediately. The ID stays on the Vita.
- Share Level requires a personal GitHub token in `ux0:data/vitagdps/github-token.txt`. Regular players use classic tokens with only `public_repo`. The repository owner can use a fine-grained token restricted to the level catalog repository with Issues read and write access. Keep the token file private. The Vita posts an issue over HTTPS and SELECT shows the submission status. Valid player submissions publish automatically after validation. The owner can retry with `/publish`.
- The pause adapter keeps an existing paused track during the game's play, seek and resume sequence. The level indicator now refreshes while the page is moving.


## Compatibility fixes

- The editor color picker loads its existing sprites from the APK's asset root.
- The game's network check reads the Vita's connection state. The GitHub catalog supports search, downloads and submissions. Likes and difficulty votes open public issues using github-token.txt. The first validated download with a token asks whether to share this and future downloads publicly. Yes creates count-downloads.txt. No creates private-downloads.txt. Remove both files in ux0:data/vitagdps to choose again. Existing opt-ins remain valid. Successful downloads and accepted GitHub submissions are recorded once per level and action in ux0:data/vitagdps/level-activity.txt. Anonymous downloads stay local. Public counts are unique per GitHub account and update after GitHub Actions processes the issue. See [stats.json](https://github.com/OtterGamingGH/VitaGDPS-1p0-LEVELDATA/blob/main/levels/stats.json).
- Tap Rate in Options or use the icon garage's review prompt to unlock the Supporter icon locally. The port saves the award without contacting a store.

## Online play and troubleshooting

- **Downloads work anonymously.** The client reads the public catalog from GitHub. The older `cloud.txt` setting is ignored. Quick searches use the shared catalog, and an empty result may show the original connection error.
- **Playtesting conversions.** Geometry Dash 1.0 uses its original physics. The catalog dropped 54 levels made in later versions because a classic object set alone could leave jumps or ship sections tuned for newer physics. Community feedback on the remaining levels is welcome.
- **Report a problem.** Include your Vita or PS TV model, or your Vita3K build, along with the VPK version and steps to reproduce it. For a level issue, include the VitaGDPS ID and the percent or obstacle where it happens. Use the client’s Issues tab for loader problems and the catalog’s Issues tab for specific levels.
- **Save location.** Back up `ux0:data/vitagdps/save/` before reinstalling or moving data. The original Android encrypted save format is unsupported.

[Client issues](https://github.com/OtterGamingGH/VitaGDPS-1p0/issues) · [Catalog issues](https://github.com/OtterGamingGH/VitaGDPS-1p0-LEVELDATA/issues)

## Build

Use the VitaSDK nightly-softfp toolchain and matching packages. This build used sdk-vita_softfp-snapshot-20261123.969.1 with packages-snapshot-20261207.85.1. Install sdl2_mixer, opensles, libmathneon, vitaShaRK, SceShaccCgExt, taihen, glm, zlib, curl-mbedtls and their dependencies with vdpm. Kubridge is only needed for the older optional renderer. Point `VITASDK` at the SDK and add `$VITASDK/bin` to `PATH`.

```sh
cmake -S . -B build-vita -DCMAKE_BUILD_TYPE=Release
cmake --build build-vita
cmake -S . -B build-vita3k -DCMAKE_BUILD_TYPE=Release -DVITA3K_TEST=ON
cmake --build build-vita3k
```

The two targets share title ID `GDAS00001`. Both default to the VM-domain allocator, the soft-float GXM viewport call, and the same vitaGL options as the original Vita3K VPK that rendered on retail hardware. The compatibility build has no Kubridge dependency. For comparison, `-DGD1_COMPAT_RENDERER=OFF` on a hardware build selects the previous Kubridge loader and hard-float viewport wrapper. The Vita3K build exposes a smoke-test input endpoint. Write `tap 480 258` or `back` to `ux0:data/vitagdps/test-command` to inject input on the next polling interval. The test target can also take a guest framebuffer dump with `capture`. Prefer an emulator-window screenshot for graphics validation because guest framebuffer downloads depend on the emulator's renderer and surface-sync settings.

## Scope

The packaged Android compatibility files use a generic CPU and memory profile. The bundled urandom file is a synthetic fixture for the guest compatibility path. The loader uses its Vita networking stack for HTTPS.

The Android ad, billing, and analytics callbacks are disabled. The original HTTP worker is replaced by a background HTTPS client. The retail VPK has no file-based test input. The Vita build stores local save strings without Android's Java encryption. Existing Android encrypted saves are not supported. The audio adapter streams MP3 music through SDL2_mixer and loads the original Ogg effects. Per-effect pitch is currently ignored.

## Upstream

- [soloader-boilerplate](https://github.com/v-atamanenko/soloader-boilerplate) by Volodymyr Atamanenko. Base revision `0a382f0`.
- [so_util](https://github.com/Rinnegatamante/so_util) by TheFloW and contributors. Base revision `c473237`.
- [vitaGL](https://github.com/Rinnegatamante/vitaGL) by Rinnegatamante and contributors. Base revision `9c23758`.
- [FalsoJNI](https://github.com/v-atamanenko/FalsoJNI) by Volodymyr Atamanenko and contributors. Revision `083d5a0`.
- [FalsoNDK](https://github.com/elliencode/FalsoNDK) by Ellie J Turner and contributors. Revision `7dceb3b`. Included with the boilerplate. This APK uses Cocos2d-x JNI entry points, so the NativeActivity path is not linked.
- [SDL and SDL_mixer](https://github.com/libsdl-org/SDL_mixer) by the SDL contributors.

- [curl](https://curl.se/) and [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) for HTTPS. The included PEM trust bundle is a subset of Mozilla roots from Debian ca-certificates.

## Client test

With Node 22+, gcc, libcurl and zlib, run these from the source directory. Use a fresh temporary directory without credentials. The host test checks the token requirement, then fetches Level Easy from live GitHub. The review test runs a local copy of the publisher using simulated events. It makes no GitHub writes.

```sh
tmp=$(mktemp -d)
for t in activity counts client; do
  mkdir "$tmp/$t"
  gcc -D_GNU_SOURCE -DHOST_TEST '-DDATA_PATH="./"' source/diagnostics.c "tests/$t.c" -pthread -lcurl -lz -o "$tmp/$t/check"
  (cd "$tmp/$t" && ./check)
done
node tests/review.mjs /path/to/VitaGDPS-1p0-LEVELDATA /path/to/older-submission.txt
```

## Experimental local trophies

Existing saves work automatically. Keep CCGameManager.dat in ux0:data/vitagdps/save. When the game loads, the bridge checks all 25 earned achievements against the local trophy list and queues only missing unlocks. Leave the game running for the queue to finish. It checks again for late loads and resumes after a restart. Partial progress stays locked. No save rewriting or trophy database reset is required.

Install [NoTrpDrm](https://github.com/Rinnegatamante/NoTrpDrm) under `*main` and restart the console. Trophy support starts automatically. Press SELECT in the menu to check the initialization stage and error code. Create `ux0:data/vitagdps/disable-trophies.txt` to opt out. Only local integration has been tested. PSN sync is unsupported. The 320×176 banner combines the LiveArea background and startup logo. Artwork in extras/trophy-art supplies the 128×128 trophy icons. I Like Jumping, Creator and Supporter use their supplied WebP files. The 25 original achievement keys are preserved. RobTop Gamer unlocks by tapping More Games. The original achievement key and trophy ID are preserved. Install ImageMagick with JPEG, PNG and WebP support and run `python3 pack_trophies.py` before rebuilding if you change the artwork or trophies.json. Keep IDs stable for existing saves.

| ID | Achievement | Port tier |
| --- | --- | --- |
| 0 | Stereo Bump | Bronze |
| 1 | Stereo Madness! | Bronze |
| 2 | On my way | Bronze |
| 3 | Back On Track! | Bronze |
| 4 | Polarbear | Bronze |
| 5 | Polargeist! | Silver |
| 6 | Dehydrated | Bronze |
| 7 | Dry Out! | Silver |
| 8 | All your base... | Bronze |
| 9 | Base After Base! | Silver |
| 10 | Hold on | Silver |
| 11 | Cant Let Go! | Gold |
| 12 | Hop Hop... | Silver |
| 13 | Jumper! | Gold |
| 14 | Challenger | Bronze |
| 15 | Master | Gold |
| 16 | Supporter | Bronze |
| 17 | Bounce | Bronze |
| 18 | I like jumping | Silver |
| 19 | U can do it! | Bronze |
| 20 | Trial and error | Silver |
| 21 | Helper | Bronze |
| 22 | Guide | Bronze |
| 23 | Creator | Silver |
| 24 | RobTop Gamer | Bronze |

## Verification

Earlier Vita3K testing covered nickname persistence, trophy registration and simulated analog and Cross input. A local HTTPS copy showed the nine-level catalog and downloaded Back on Track v2. The two revised portal sections were tested separately using controlled launches. Physical hardware testing remains necessary.
Vita3K migration tests using synthetic save progress restored 25 of 25 trophies, awarded none on relaunch, skipped two 99% entries and retained the existing native unlock when upgrading the previous pack.

## Performance and scheduling

The game and graphics request CPU0, SDL mixing requests CPU1, and the save worker requests CPU2. Trophy and network workers try CPU3 and fall back to CPU2 if the system rejects the request. [CapUnlocker](https://github.com/GrapheneCt/CapUnlocker) is optional. If installed under `*KERNEL`, it can allow CPU3. The trophy worker logs the accepted CPU request when there are trophies left to earn. A value of -1 means the default scheduler is in use.

Game object access, input delivery, dialog rendering and save serialization stay on the game thread. The loader copies one save at a time for asynchronous disk replacement. Reads, subsequent writes, deactivation and normal game exit wait for pending writes. A forced shutdown may lose the latest pending update. Large saves over 4 MiB and allocation failures use synchronous writes.

Five effects are decoded at startup, using about 1.9 MiB. The supported ARM binary uses VFP hardware for single-precision addition, subtraction, multiplication and division. To compare with the original arithmetic, create an empty `ux0:data/vitagdps/disable-vfp.txt` and restart. Remove it to re-enable VFP. The VPK requires no new game data.
