# Cross-device BLE GATT evidence, part 3: Android companion-app teardown

This is an APK-teardown pass. Parts 1 and 2 left several pendants marked "unknown / insufficient
evidence" because they publish no GATT documentation and no BLE SDK. The best remaining source is
each device's own Android companion app, which has to speak the device's real GATT protocol. This
file decompiles those apps and resolves, as far as static analysis allows, the single decisive
question from part 1: does the device's BLE GATT link require LE Secure Connections pairing or
bonding (which blocks a GATT-proxy man-in-the-middle), or is it an open, un-bonded GATT that any
client can connect to, discover, and subscribe to (which is in scope)?

**Static-only.** Every finding below comes from decompiling and reading the shipped APKs. No app was
installed, launched, or executed, and no device was present. Where an app is compiled to a form that
hides its call graph (Hermes bytecode, heavy obfuscation), I say so and lower the confidence rather
than guess.

Compiled 2026-12-08. Method: `apkeep` to fetch from APKPure, `jadx` for Java/Kotlin, `apktool` for
the manifest, and `strings` plus regex over the React Native bundle. Relative paths below are inside
each app's decompiled tree.

## Summary table

| App (package) | Framework | BLE library | GATT UUIDs found? | Link bonded / encrypted? | App-layer payload crypto? | Audio transport | Verdict | Confidence |
|---|---|---|---|---|---|---|---|---|
| Fieldy / Compass (`com.compasswearable`) | React Native (Hermes) | react-native-ble-manager | Yes (custom `82a48422-...` service + battery + ESP32 sample UUID) | No bonding/encryption found; cannot be fully excluded under Hermes | Inconclusive (one CryptoJS ref, not tied to audio) | Live notify (Opus, realtime waveform) | In scope (open GATT) | Medium |
| Deepting / iFLYTEK P1 (`com.deeptingai.android`) | Native Android (Kotlin/Java) | `android.bluetooth.*` direct | Yes (custom `001120a0-...` service, chars a2/a3/a4) | No, open GATT: `connectGatt(..., TRANSPORT_LE)`, no bond calls at all | No crypto in the BLE path (AES/RSA is networking/Wi-Fi) | Live notify (Opus 16k mono) | In scope (open GATT) | High |
| Senstone (`com.senstone`) | Native Android (Kotlin/Java) | RxAndroidBle2 (Polidea) | Yes (TI `F000AFC1/AFC2/AFC3` service + TI OAD) | No bonding: RxBleConnection, no bond APIs | Yes: audio packets AES-ECB, key fetched over the same BLE link | Notify stream of recorded clips (start/end metadata) | In scope for the link; payload AES-ECB (key recoverable over BLE) | High |
| Bee (`com.bee.android`) | Not obtained | n/a | n/a | n/a | n/a | n/a | Unknown: APK not downloadable | n/a |

"In scope" means an unencrypted, un-bonded GATT that is man-in-the-middle-able under the part 1
threat model. App-layer payload crypto is a separate layer from BLE bonding and is noted separately.

---

## 1. Fieldy / Compass (`com.compasswearable`)

**What it is.** The Field Labs Inc companion app. The package name (`com.compasswearable`), the
`compassproduction` build string and dozens of `compass-*` strings confirm part 1's note that Fieldy
was formerly "Compass AI".

**Framework and BLE library.** React Native. The JavaScript ships as a single Hermes bytecode bundle
at `base/assets/index.android.bundle` (8.2 MB, Hermes magic `c6 1f bc 03`). The BLE library is
**react-native-ble-manager**: the bundle's string table carries the module binding `BleManager` and
its companion event emitters `BleCharacteristicsEventsEmitter`, `BleEventType`, `BleScanPhyMode`.

**Manifest permissions** (`apktool-base/AndroidManifest.xml`): `BLUETOOTH`, `BLUETOOTH_ADMIN`,
`BLUETOOTH_SCAN`, `BLUETOOTH_CONNECT`, `ACCESS_FINE_LOCATION`, `ACCESS_COARSE_LOCATION`,
`ACCESS_BACKGROUND_LOCATION`, `RECORD_AUDIO`, `FOREGROUND_SERVICE_CONNECTED_DEVICE`, plus a
`CompassBluetoothForegroundN[otification]` foreground service. This is the standard always-connected
BLE-wearable permission set, including the location permissions that classic BLE scanning needs.

**GATT UUIDs** (regex over the Hermes bundle). The custom service is
`82a48422-3ca9-4156-ae67-4170f58666e0` with sequential characteristics
`...e1`, `...e2`, `...e3`, `...e4`. The app also references the standard Battery Service
(`0000180f-...`) and Battery Level (`00002a19-...`), and, tellingly, the canonical Arduino/ESP32
BLE-server example service UUID `4fafc201-1fb5-459e-8fcc-c5c9c331914b`. That sample UUID is the one
copied from the standard ESP32 "BLE_server" sketch, whose example characteristics are created with no
security or encryption permissions, i.e. an open GATT by default. The device advertises as
`compass-XXXXX` (sample string `compass-89e5c`, alongside `AdvertisingName`/`localName`), which is
how the app scan-filters for it.

**Audio transport and codec.** Live stream, not file sync. The bundle carries `opus`, `SampleRate`,
`8000`, `startRecording`, `RealtimeWaveform` and `pcm` worklet strings. A realtime waveform fed by an
Opus stream is a live notify characteristic, as on Omi.

**The decisive question.** Hermes compiles the JavaScript to bytecode, so the string table survives
but the call graph does not. react-native-ble-manager's binding exposes `createBond` / `removeBond`
as part of its API surface whether or not the app ever calls them, and each appears exactly once in
the bundle (the binding itself). I therefore **cannot definitively prove the app never bonds**. What
I can say: there is no bonding-driven connect pattern in evidence, the device uses the ESP32 sample
service UUID whose default firmware exposes an open GATT, and the standard react-native-ble-manager
flow is `connect()` then `startNotification()` with no bond step. One `CryptoJS` reference exists but
cannot be tied to the audio bytes. On balance Fieldy reads as an open-GATT live-audio pendant, which
matches the class, but the Hermes compile stops me calling it High.

**Verdict: in scope (open GATT). Confidence medium** (Hermes hides the call graph; bonding not
provably excluded, but every recoverable indicator points to an open link).

---

## 2. Deepting / iFLYTEK AI Recorder P1 (`com.deeptingai.android`)

**What it is.** The companion app for the iFLYTEK "P1 / P1 Pro" AI recorder (internal vendor tag
"jz"). Pure native Android (Kotlin/Java, no `.so`, no Flutter/RN), so jadx recovers readable code.

**BLE library.** `android.bluetooth.*` used directly (22 references to `BluetoothGattCallback`, plus
`BluetoothGatt`, `BluetoothManager`, `BluetoothAdapter`). There are two transports, a legacy one in
`h6/b.java` and the current `V2BleTransport` in `p9/h.java`.

**GATT UUIDs** (`p9/h.java`, lines 33 to 36):

```
public static final UUID M = UUID.fromString("001120a0-2233-4455-6677-889912345678"); // service
public static final UUID N = UUID.fromString("001120a2-2233-4455-6677-889912345678"); // characteristic
public static final UUID O = UUID.fromString("001120a3-2233-4455-6677-889912345678"); // characteristic
public static final UUID P = UUID.fromString("001120a4-2233-4455-6677-889912345678"); // characteristic
```

A custom service with sequential proprietary characteristics and a standard CCCD descriptor
(`00002902-...`). The device protocol is framed by
`com/deeptingai/android/basehardware/jz/protocol/JzProtocol.java`.

**The decisive question: open GATT.** The connect call in `p9/h.java` line 618 is:

```
BluetoothGatt bluetoothGattConnectGatt = remoteDevice.connectGatt(this.f19464a, false, this.G, 2);
```

The `2` is `BluetoothDevice.TRANSPORT_LE`, `autoConnect` is `false`. Across the whole decompiled
tree there is **no `createBond`, no `getBondState`, no `BOND_*` constant, and no
`BluetoothDevice.setPin`** (the five `setPin` grep hits are all `setPinnedTime` / `setPindex`,
unrelated). Notifications are enabled the plain way (`p9/h.java` lines 371 to 374):

```
if (!bluetoothGatt.setCharacteristicNotification(bluetoothGattCharacteristic, true) ...)
    byte[] bArr = z10 ? ENABLE_INDICATION_VALUE : ENABLE_NOTIFICATION_VALUE;
```

So the app connects over LE, discovers the custom service and subscribes to notifications, with no
link-layer pairing or bonding.

**App-layer crypto.** None on the BLE path. `JzProtocol.java` contains no cipher (its only crypto
token is the string key `KEY_WIFIENCRYPTION = "encryption"`, which is Wi-Fi provisioning, the device
is also a Wi-Fi uploader). The large AES/RSA counts elsewhere in the APK are the networking stack
(OkHttp/Retrofit), not the BLE frames: no file under `p9/`, `f6/`, `com/deeptingai/hardware/` or the
`jz` protocol imports `javax.crypto`.

**Audio transport and codec.** Live notify stream, Opus 16k mono. `f6/o.java` logs:

```
[BLE_TRACE] JzDeviceManager: AUDIO notify onCharacteristicChanged, data=<n> bytes
... "registerAudioNotify" ... "AUDIO notify registered successfully"
```

and `com/deeptingai/hardware/v2/recording/V2RecordingCodec.java` enforces
`OPUS_16K_MONO` with the message `"V2 realtime requires Opus 16k mono and realtime_enabled"`.

**Verdict: in scope (open GATT). Confidence high.** Readable native code shows an LE connect with no
bonding and a plaintext Opus notify stream.

---

## 3. Senstone (`com.senstone`)

**What it is.** An older tap-to-record voice pendant. Native Android (Kotlin/Java, no `.so`). The
GATT UUIDs show it is built on a Texas Instruments CC254x BLE chip.

**BLE library.** RxAndroidBle2 (Polidea), `com.polidea.rxandroidble2.*` (RxBleClient,
RxBleConnection, scan and connection internals). The app's own code is obfuscated into single-letter
packages, but its BLE service classes keep readable names under `com/senstone/data/`.

**GATT UUIDs** (`com/senstone/data/BleDeviceCommandsService.java`):

```
INPUT_CHARACTERISTIC  = F000AFC2-0451-4000-B000-000000000000
OUTPUT_CHARACTERISTIC = F000AFC1-0451-4000-B000-000000000000
```

plus `F000AFC3-...` and the TI OAD firmware-update characteristics `F000FFC1/FFC2-...` in
`BleFirmwareUpdaterServiceV2.java`, and battery `00002a19-...`. The `F000xxxx-0451-4000-B000-...`
range is the Texas Instruments BLE base UUID (SensorTag / serial-port / OAD style), which confirms a
CC254x device.

**The decisive question: open GATT.** RxAndroidBle's `RxBleConnection` does not pair or bond unless
the app explicitly drives it, and it does not here. There is **no `createBond`, `getBondState`,
`BOND_*`, `bondingRequired`, `ensureBond` or `BondingObserver`** anywhere (the five `setPin` hits are
Jetpack Compose `setPinsCount` and a Google Calendar `EntryPoint.setPin`, not BLE). Notifications are
set up through the library (`bleGateway.setupNotification(...)`, 79 references). So the link is an
open, un-bonded GATT.

**App-layer payload crypto: yes, and this is the nuance for Senstone.** Unlike the others, Senstone
encrypts the audio payload above the BLE layer. `com/senstone/data/SenstoneAudioPackageDecryptor.java`:

```
private static final String CHIPPER_TRANSFORMATION = "AES/ECB/NoPadding";
private static final String SECRET_ALGORITHM = "AES";
private byte[] cipherKey;
...
Observable<byte[]> audioKeyObservable = audioCryptoKeyService.getAudioKeyObservable();
```

The key is not pre-shared: `com/senstone/data/BleAudioCryptoKeyService.java` has a `requestKey`
method and pushes the result to subscribers (`audioKeySubject.onNext(it)`), i.e. the AES key is
**fetched from the device over the same BLE link**. `BleAudioReceiverService.java` wires the
`AudioPackageDecryptor` to `observeAudioData` / `onNewBatchReceived`. So the audio bytes on the wire
are AES-ECB ciphertext, but a man-in-the-middle sitting on the open GATT also sees the key exchange
and can recover the key. AES-ECB with no padding also leaks structure (identical plaintext blocks map
to identical ciphertext). This is weaker than Plaud-style E2EE, where the key never crosses the BLE
link.

**Audio transport.** A notify stream of recorded clips: `BleAudioReceiverService` has
`onReceiveAudioStartMetadata`, `onReceiveAudioEndMetadata`, `onNewBatchReceived(batchData)` and an
`isTransferring` flag, so each tap-to-record note is streamed as a delimited batch rather than a
continuous always-on feed.

**Verdict: in scope for the BLE link (open, un-bonded GATT); audio payload is app-layer AES-ECB with
a key that transits the same link. Confidence high** for the link posture; the payload crypto raises
the work for an attacker but does not rely on BLE bonding and the key is recoverable over BLE.

---

## 4. Bee (`com.bee.android`), not resolved

I could not obtain the APK for static analysis. `apkeep` lists the package on APKPure but returns an
empty version and no file, and the app is absent from F-Droid and offers no historical versions on
Huawei AppGallery (all checked 2026-12-08). Without the binary there is no companion-app evidence to
add, so Bee stays at part 1's "unknown / insufficient evidence". It would need a Google Play
credentialed pull or a device-side APK extraction, neither of which is a static web download.

---

## Bottom line

The teardown resolves two of part 1's unknowns and strengthens a third. Deepting (iFLYTEK P1) is an
open-GATT, plaintext Opus notify stream, confirmed in readable native code, and is clearly in scope.
Fieldy reads as the same open-GATT live-audio class, but it is React Native compiled to Hermes, so I
cannot prove bonding is absent and I hold it at medium confidence rather than high. Senstone's BLE
link is also open and un-bonded, but its audio payload is AES-ECB encrypted with a key fetched over
that same open link, so the link is man-in-the-middle-able while the payload needs the sniffed key to
decode. Bee remains unresolved because its APK is not downloadable from any static source.

Across the three apps I could read, every one connects to an open, un-bonded GATT and none drives LE
Secure Connections pairing or bonding. That is further evidence for part 1's thesis that unencrypted,
no-bonding BLE GATT is the default design for this product class rather than a single vendor's
mistake. The only variation is whether a vendor bolts application-layer crypto on top (Senstone does,
weakly; Deepting and Fieldy do not appear to on the BLE path), and that choice is independent of the
missing BLE bonding that the part 1 attack actually turns on.
