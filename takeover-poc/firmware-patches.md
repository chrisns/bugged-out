# ButteRFly firmware patches for the Seeed XIAO nRF52840 (UF2 route)

The board is already flashed with this firmware (it survives host reboots, being
in flash). These notes let it be rebuilt from scratch if needed.

Base: fork `AlxCzl/butterfly-xiaonrf` (ButteRFly for the XIAO), with submodules
`whad-lib` and `nanopb`. Built with ARM GNU toolchain 14.3.rel1 (darwin-arm64)
and nRF5 SDK 17.1.0. Enumerates as USB VID `0xC0FF` / PID `0xEEEE`
("WHAD ButteRFly dongle").

The fork links the app at `0x0` for an SWD flash. To flash via the stock
Adafruit UF2 bootloader (double-tap RESET -> `XIAO-SENSE` drive, UF2 family
`0xADA52840`) instead, four changes are needed. All keep the image strictly in
the application region (writes `0x1000`..`~0x28900`), so the MBR and bootloader
are never touched and a bad image is never a brick (double-tap recovers).

## 1. Linker: live in the application region above the MBR
`config/xiao-nrf52840/xiao-nrf52840.ld`, MEMORY block:

    FLASH (rx) : ORIGIN = 0x1000, LENGTH = 0xff000
    RAM (rwx)  : ORIGIN = 0x20000008, LENGTH = 0x3fff8

(was `ORIGIN = 0x0, LENGTH = 0x100000` / `RAM ORIGIN = 0x20000000`). Mirrors the
in-repo `mdk-dongle.ld` layout that ships as a `0xADA52840` UF2.

## 2. main: set VTOR to our own vector table
`src/main.cpp` - add `#include "nrf.h"` and, first line of `main()`, before any
interrupt is enabled:

    SCB->VTOR = 0x1000;

nRF5 SDK 17.1 never sets VTOR; relinked to 0x1000 the app must do it itself.

## 3. LFCLK on the internal RC (the XIAO has no 32.768kHz XTAL path)
`config/xiao-nrf52840/sdk_config.h` (watch for CRLF line endings; edit by line
number):

    line 95 : #define NRFX_CLOCK_CONFIG_LF_SRC 0
    line 699: #define CLOCK_CONFIG_LF_SRC 0

(both were `1` = XTAL). With XTAL the firmware hangs on the LFCLK busy-wait in
`serial.cpp` before USB init.

## 4. USB: enable directly, don't wait for a power event (UF2 handoff)
`src/serial.h`:

    #define USBD_POWER_DETECTION    false   // was true

On the UF2->app handoff VBUS is already live, so SDK 17.1's
`app_usbd_power_events_enable()` waits forever for a USBDETECTED edge that never
comes. `false` takes the `app_usbd_enable(); app_usbd_start();` path. This was
*the* fix that made USB enumerate.

Also hardened (optional but recommended) in `src/serial.cpp::init()`:
- bounded the LFCLK busy-wait with a `~2,000,000` spin timeout so a missing
  LFCLK can never hang the whole dongle;
- RGB stage markers for blind bring-up debugging (Red = entered serial init,
  Green = past LFCLK, Blue = USB enabled). Pins (active low): Red P0.26,
  Green P0.30, Blue P0.06.

## Build + flash
    # Makefile.posix is pointed at the toolchain by build.sh
    make PLATFORM=BOARD_XIAO_NRF52840 SDK_ROOT=<sdk> -j4
    python3 config/mdk-dongle/uf2conv.py build/nrf52840_xxaa.hex -c \
        -f 0xADA52840 -o build/butterfly-xiao-uf2.uf2
    # double-tap RESET, then:
    cp -X build/butterfly-xiao-uf2.uf2 /Volumes/XIAO-SENSE/ && sync

## 5. 2M-PHY attack mod (patch #5, applied)
The Omi upgrades its link to 2M PHY right after connecting, so the stock
ButteRFly (which sniffs/jams/hijacks at 1M) can't see an established Omi session.
The BLE controller already parses `LL_PHY_UPDATE_IND` and `applyPhyUpdate()`
switches to `BLE_2MBITS` when following from CONNECT_IND, but the cold
access-address scan and the attack radio configs are hardcoded to 1M.

Change in `src/controllers/blecontroller.cpp`: add a member `Phy attackPhy`
(declared in `blecontroller.h` after `controllerState`), default `BLE_2MBITS` in
the constructor, set to `BLE_1MBITS` in `connect()` (our own central role must
start at 1M). Then replace the hardcoded `setPhy(BLE_1MBITS)` with `this->attackPhy`
in: `setAccessAddressDiscoveryConfiguration`, `setReactiveJammerConfiguration`,
`setCrcRecoveryConfiguration`, and (as `accessAddress == 0x8e89bed6 ? BLE_1MBITS :
this->attackPhy`) in `setHardwareConfiguration`. Leave `setJammerConfiguration`
(CONNECT_REQ jam on advertising = 1M) and the `applyPhyUpdate` switch untouched.

Result when tested: the firmware still boots/enumerates and the central path
(`control`) is unchanged, BUT 2M access-address discovery from cold still finds
nothing (the AA-discovery heuristic needs 2M-specific preamble/timing work, not
just a PHY flip). So attacking an ALREADY-ESTABLISHED 2M session via recon is
still not working. Catching at CONNECT_IND (the firmware rides 1M->2M itself)
remains the route for hijack, but is timing-unreliable (see README).
