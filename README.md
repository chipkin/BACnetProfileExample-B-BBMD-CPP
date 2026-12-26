# BACnet B-BBMD (Broadcast Management Device) - C++ example

A minimal, copy-paste-friendly example showing how to implement the BACnet
**B-BBMD (Broadcast Management Device)** device profile in C++ using the
[CAS BACnet Stack](https://store.chipkin.com/services/stacks/bacnet-stack).
It listens on **BACnet/IP (UDP 47808)**, answers **ReadProperty** and
**WriteProperty** requests, is discoverable via **Who-Is / I-Am**, and - the
capability the profile exists for - forwards broadcasts between subnets as a
**BBMD**.

**[Download a prebuilt binary](https://github.com/chipkin/BACnetProfileExample-B-BBMD-CPP/releases)**
(Windows and Linux x64) - or build it yourself, see [Build](#build) below.

- **[TUTORIAL.md](TUTORIAL.md)** - how to extend this example, configure it for
  your site, and review it for conformance. Read it when you start turning this
  into your own device.
- **[docs/PICS.md](docs/PICS.md)** - the Protocol Implementation Conformance
  Statement: every object, every property, and who answers it.

> **Versions:** this document describes **example v1.4.0**, built and verified
> against **CAS BACnet Stack 6.4.0** (`6.x` @ `1cafa459b`), at
> **Protocol_Revision 30**, with the vendored `common/` helper at **v3.7.0**.
> Running the example prints all three - if what it prints disagrees with this
> line, trust the program and check `CHANGELOG.md`.

## What is the B-BBMD (Broadcast Management Device) profile?

**B-BBMD (BACnet Broadcast Management Device)**, defined in Annex L.7 of
ANSI/ASHRAE 135 (the Miscellaneous profiles), is a BACnet/IP device that
carries broadcasts between IP subnets. It answers **ReadProperty** and
**WriteProperty**, is found with **Who-Is** and **Who-Has**, and performs the
BBMD function (NM-BBMDC-B). It does not have to support COV, alarming,
scheduling or trending, and this example implements none of them.

BACnet/IP leans on broadcasts - Who-Is, I-Am, and Who-Has are all broadcast to
the local subnet. But **IP routers do not forward subnet broadcasts**, so a
plain BACnet/IP device can only ever discover devices on its *own* subnet. That
would make BACnet/IP useless across a real building network.

A **BBMD** fixes this. One BBMD sits on each subnet; they all know about each
other through a **Broadcast Distribution Table (BDT)**. When a BBMD sees a
local broadcast, it forwards it as a **unicast** to every other BBMD in its
BDT, and each of those re-broadcasts it onto its own subnet. The result is a
BACnet internetwork that behaves as though every device were on one wire.

A BBMD also keeps a **Foreign Device Table (FDT)** for remote devices that
register with it directly (`Register-Foreign-Device`) instead of sitting
behind a BBMD of their own - e.g. a laptop running a tool from another subnet.

**The BBMD function is the stack's job, not the application's.** You do not
write forwarding logic. You build the BDT (`BACnetStack_AddBDTEntry`), then
hand the port over (`BACnetStack_SetBBMD`). From then on the stack does the
Forwarded-NPDU work, answers Read-Broadcast-Distribution-Table /
Read-Foreign-Device-Table, and adds, ages out, and removes FDT entries as
foreign devices register and expire. `SetBBMD` also makes the port report
`BACnet_IP_Mode` = `bbmd` - which is how a client discovers that this port
performs the BBMD function - and turns on its BBMD table properties.

More: [the B-BBMD profile](https://bacnetstack.com/documentation/profiles/b-bbmd/) on
bacnetstack.com, and [all the profiles](https://bacnetstack.com/profiles/).
How BBMDs and foreign devices work with the stack:
[BBMD and foreign devices](https://bacnetstack.com/documentation/data-links/bacnet-ip/bbmd/).

## The device this example creates

```
Device 389020  "Chipkin Example B-BBMD"   (Vendor 389 - Chipkin Automation Systems)
    │
    ├── Analog Input 1        "Bronze"      Present_Value  21.5     (REAL, degrees Celsius; read-only)
    ├── Binary Input 1        "Emerald"     Present_Value  active   (0 = inactive / 1 = active; read-only)
    ├── Multi-State Input 1   "Hot Pink"    Present_Value  1        (state, 1..3; read-only)
    ├── Analog Output 1       "Chartreuse"  Present_Value  20.0     (REAL setpoint; WRITABLE, commandable)
    ├── Binary Output 1       "Fuchsia"     Present_Value  inactive (WRITABLE, commandable)
    ├── Multi-State Output 1  "Indigo"      Present_Value  1        (state, 1..3; WRITABLE, commandable)
    └── Network Port 1        "Vermilion"   the BACnet/IP port; BACnet_IP_Mode = bbmd (required on every device)
```

The six input and output objects are a small controller for the BBMD function
to run on; NM-BBMDC-B needs none of them. In [`main.cpp`](main.cpp) the BBMD
part is sections 2 (the `--bdt` command line), 6 (ReinitializeDevice) and 7
(`SetUpBbmd()`); sections 1, 3, 4 and 5 are the controller. Object names follow
this series' colour-naming convention.

The sensor values (Analog Input 21.5 degC and the rest) are a **simulation**:
fixed numbers standing in for real hardware. The BBMD function is not simulated
- it is the stack's real BBMD, proven by the [Wire Tests](#wire-tests).

## The scenario: broadcasts that cross subnets

What a B-BBMD is for: a broadcast sent on one IP subnet reaches the devices on
another. The peer BBMDs come from the command line: one
`--bdt <ip>[:<port>][/<mask>]` per peer (see
[Command-line options](#command-line-options)). With none, the device is a
BBMD with no peers - it still accepts foreign devices and passes their
broadcasts to its own subnet and to each other. A client can replace the table
at run time by writing the Network Port's `BBMD_Broadcast_Distribution_Table`
(Annex J.4.4) and sending ReinitializeDevice ACTIVATE_CHANGES (cl. 12.56.38),
and stop it accepting foreign devices the same way, by writing
`BBMD_Accept_FD_Registrations` FALSE (cl. 12.56.39).

The example has two run modes:

- **BBMD mode** (default): the Network Port reports `BACnet_IP_Mode` = `bbmd`, forwards
  broadcasts to the peers given with `--bdt`, and keeps a Foreign Device Table.
- **Plain device mode** (`--no-bbmd`): a plain BACnet/IP device. `BACnet_IP_Mode` is
  `normal` and every BBMD message is refused with the NAK Annex J requires of a non-BBMD.
  `--bdt` has no effect here, so combining the two is an error. Annex L.7.3
  requires a BBMD that also does other BACnet work to be able to be reconfigured
  as a non-BBMD.

### Two BBMDs on one host

Carrying a broadcast from one BBMD to another can be seen on a single machine.
Start two instances on different UDP ports, each listing the other as its peer:

```bash
./build/BACnetExampleBBBMD --port 47900 --deviceID 389021 --bdt 127.0.0.1:47901
./build/BACnetExampleBBBMD --port 47901 --deviceID 389022 --bdt 127.0.0.1:47900
```

Each start-up I-Am now appears twice: once on its own subnet, and once on the
other instance's console as a Forwarded-NPDU it received from its peer. Point a
client at one of them as a **foreign device** (Register-Foreign-Device), send a
Who-Is, and the I-Am from the *other* instance comes back through both BBMDs.

The peers are named at `127.0.0.1`, not the LAN address, so that the two
instances behave like BBMDs on **two different subnets** - the case BBMDs
exist for. Annex J.4.5 says a Forwarded-NPDU from a sender "on the same IP
subnet" was already heard by every device there, and the stack judges "same
subnet" from the sender's IP. Two instances on one machine share one IP, so
over the LAN address each would treat the other as a BBMD on its own subnet:
it still passes the other's broadcasts to its foreign devices (J.4.5), but
does not re-broadcast them locally. Over `127.0.0.1` the datagram arrives from
a different address, exactly as from a peer on another subnet, so the
two-hop local re-broadcast happens too. Naming the peers at the LAN address
also works - that is "two BBMDs on one subnet", and the Wire Tests check it.
On a real site, use each peer's own address.

More: [practical notes on BACnet/IP](https://bacnetstack.com/documentation/data-links/bacnet-ip/practical-notes/)
on bacnetstack.com.

## What this example supports

Annex L allows a **Miscellaneous** profile like B-BBMD to be **combined** with
one other family - a real product is often "B-BC + B-BBMD". This example
claims only B-BBMD, demonstrating the BBMD function on a small device.

### BIBBs (BACnet Interoperability Building Blocks)

B-BBMD requires five BIBBs; NM-BBMDC-B is the profile's defining one. This
example also supports one extra, DM-DCC-B, which B-BBMD does not require (Annex
L.7 gives it only to B-ACDC and B-ACCR).

| BIBB | Description | Supported |
|------|-------------|:---------:|
| [DS-RP-B](https://bacnetstack.com/documentation/bibbs/ds-rp-b/) | Data Sharing - ReadProperty - B | ✅ |
| [DS-WP-B](https://bacnetstack.com/documentation/bibbs/ds-wp-b/) | Data Sharing - WriteProperty - B | ✅ |
| [DM-DDB-B](https://bacnetstack.com/documentation/bibbs/dm-ddb-b/) | Device Management - Dynamic Device Binding - B | ✅ |
| [DM-DOB-B](https://bacnetstack.com/documentation/bibbs/dm-dob-b/) | Device Management - Dynamic Object Binding - B | ✅ |
| [NM-BBMDC-B](https://bacnetstack.com/documentation/bibbs/nm-bbmdc-b/) | Network Management - Broadcast Management Device Configuration - B | ✅ |
| [DM-DCC-B](https://bacnetstack.com/documentation/bibbs/dm-dcc-b/) | Device Management - DeviceCommunicationControl - B (extra, not required by B-BBMD) | ✅ |

**Deliberately NOT included** - a B-BBMD does not require them:
ReadPropertyMultiple, SubscribeCOV, alarms and events, scheduling, and
trending.

### Services (executed / B-side)

| Service | Notes |
|---------|-------|
| ReadProperty | Responds to property reads (DS-RP-B). |
| WriteProperty | Accepts writes to the three commandable outputs (DS-WP-B). |
| Who-Is / I-Am | Answers Who-Is with I-Am, and broadcasts an I-Am on start-up (DM-DDB-B). |
| Who-Has / I-Have | Answers Who-Has with I-Have (DM-DOB-B). |
| DeviceCommunicationControl | Stops/resumes communication, with an optional password (DM-DCC-B, extra). |
| ReinitializeDevice | ACTIVATE_CHANGES and WARMSTART only: what makes a written BDT or `BBMD_Accept_FD_Registrations` effective (cl. 12.56.38, 12.56.39). Other states are refused. Same optional password as DeviceCommunicationControl. |
| BBMD (Annex J BVLL: Forwarded-NPDU, Distribute-Broadcast-To-Network, Register-Foreign-Device, Read-BDT, Read-FDT, Delete-FDT-Entry; Write-BDT answered with NAK X'0010') | Handled entirely by the stack once the Network Port is handed over with `SetBBMD` (NM-BBMDC-B). The BDT is configured with `--bdt` at start-up, or by WriteProperty of `BBMD_Broadcast_Distribution_Table`. |

The DeviceCommunicationControl and ReinitializeDevice password is set with
`--dcc-password` (see Run): empty (accept any request) by default.

More: [DeviceCommunicationControl](https://bacnetstack.com/documentation/using-the-stack/device-communication-control/),
[ReinitializeDevice](https://bacnetstack.com/documentation/using-the-stack/reinitialize-device/)
and the [BBMD API](https://bacnetstack.com/documentation/api-reference/bbmd/)
on bacnetstack.com.

### Object types

| Object type | Instance | Name |
|-------------|:--------:|------|
| Device | 389020 | Chipkin Example B-BBMD |
| Analog Input | 1 | Bronze |
| Binary Input | 1 | Emerald |
| Multi-State Input | 1 | Hot Pink |
| Analog Output | 1 | Chartreuse |
| Binary Output | 1 | Fuchsia |
| Multi-State Output | 1 | Indigo |
| Network Port | 1 | Vermilion |

Every required property of every object, and who answers it, is in
[docs/PICS.md](docs/PICS.md).

## Requires the CAS BACnet Stack (licensed product)

This example **builds against the CAS BACnet Stack, which is a commercial
Chipkin product** - it is not free or open source, and there is no
public/trial build. The stack is referenced here as the **private** git
submodule `submodules/cas-bacnet-stack`; you can only fetch and build it once
you have a CAS BACnet Stack license and access to that repository.

**To get the CAS BACnet Stack (and access to build this example), contact
Chipkin:** <https://store.chipkin.com/services/stacks/bacnet-stack> or
sales@chipkin.com.

You do not need a stack licence to *read* this example, or to run a
[prebuilt release binary](https://github.com/chipkin/BACnetProfileExample-B-BBMD-CPP/releases).
The licence is what lets you *build* it - that is the part the stack submodule
gates.

## What's in this repository

This is a **self-contained** project. It ships:

- `main.cpp` - the example device.
- `common/` - the shared helper (UDP, callbacks, CLI, keyboard) vendored in.
- `CMakeLists.txt` - the build, the same on Windows, Linux, and macOS.
- `docs/PICS.md` - the conformance statement.
- `TODO.md` - known gaps and what is not implemented on purpose.
- `tests/` - the [Wire Tests](#wire-tests), and `wiretest/`, the shared Python
  harness they are written against (vendored, like `common/`).
- `submodules/cas-bacnet-stack/` - the **CAS BACnet Stack as a git submodule**
  (private; requires a license - see above). Its sources are compiled into the
  executable, so there is no library or DLL to build, ship, or install.

## Prerequisites

- A C++17 compiler (MSVC, GCC, or Clang).
- CMake >= 3.15.
- Git (to fetch the stack submodule).

### Windows

- **C++ compiler** - install
  [Visual Studio Community](https://visualstudio.microsoft.com/downloads/)
  (free) and select the **"Desktop development with C++"** workload.
- **CMake** - from <https://cmake.org/download/>, or `winget install Kitware.CMake`.

### Linux / macOS

- Debian/Ubuntu: `sudo apt install build-essential cmake git`
- macOS: `xcode-select --install` and `brew install cmake`

## Build

CMake only, and the same two commands on every platform:

```bash
git clone --recursive https://github.com/chipkin/BACnetProfileExample-B-BBMD-CPP.git
cd BACnetProfileExample-B-BBMD-CPP

cmake -B build -S .
cmake --build build --config Release
```

Already cloned without `--recursive`? Run `git submodule update --init --recursive`
first - the build needs the stack submodule.

> **The first build takes a few minutes** - it compiles the entire CAS BACnet
> Stack (~600 source files) into the executable. Rebuilds after that are
> incremental and take seconds.

If your CAS BACnet Stack lives somewhere other than the bundled submodule, point
CMake at it: `cmake -B build -S . -D CAS_STACK_DIR=/path/to/cas-bacnet-stack`.

More: [Building the examples](https://bacnetstack.com/documentation/getting-started/building-the-examples/)
and [stack presets](https://bacnetstack.com/documentation/configuration/presets/)
on bacnetstack.com. This example builds with the stack's default options. For a
smaller build, the `STACK_OPTION_PROFILE_B_BBMD` preset turns on the BBMD
function and the Network Port object, but not DeviceCommunicationControl or
ReinitializeDevice, which this example also uses: define
`STACK_OPTION_DM_DCC_DEVICE_COMMUNICATION_CONTROL` and
`STACK_OPTION_DM_RD_REINITIALIZE_DEVICE` as well, and choose its other object
types (Analog, Binary and Multi-State Input and Output) yourself.

## Run

```bash
# Linux / macOS
./build/BACnetExampleBBBMD

# Windows
.\build\Release\BACnetExampleBBBMD.exe
```

Expected output:

```
BACnet B-BBMD (BACnet Broadcast Management Device) Example - C++ v1.4.0
CAS BACnet Stack version: 6.4.0.0
Common helper (common/) version: 3.7.0
FYI: Listening for BACnet/IP on UDP port 47808 (Network Port 1).
FYI: this device is a BBMD. Broadcast Distribution Table:
      [0] 192.168.3.64:47808  mask 255.255.255.255   <- this device
      [1] 192.168.2.10:47808  mask 255.255.255.255
      (the Foreign Device Table starts empty and fills in as remote
       devices send Register-Foreign-Device to this BBMD.)
TX 21 bytes to 192.168.3.255:47808 (broadcast) (Network Port 1) - Unconfirmed: I-Am
TX 27 bytes to 192.168.2.10:47808 (Network Port 1) - Unconfirmed: I-Am
FYI: Device 389020 ("Chipkin Example B-BBMD") ready. Vendor ID 389. Press 'h' for help.
```

(run with `--bdt 192.168.2.10`). The first `TX` line is the start-up I-Am the
device broadcasts to announce itself, on the **local subnet broadcast** address
(here `192.168.3.255`, computed from the Network Port's interface). The second
is the BBMD at work: the same broadcast, forwarded to the peer BBMD as a
Forwarded-NPDU. As clients talk to the device you'll see `RX ... bytes from ...`
and `TX ... bytes to ...` lines showing the traffic.

Entry `[0]` is this device. Its mask is `255.255.255.255` ("two-hop", like the
peers) on purpose: the stack reads its **own** entry's mask to decide whether a
Forwarded-NPDU from a peer must be re-broadcast on this subnet (Annex J.4.5),
and J.4.3.2 requires every BDT to give one subnet the same mask. To use one-hop
for this subnet, list this device's own address with `--bdt` and the subnet
mask.

The device listens on UDP **47808** (BACnet/IP). Allow that port through your
firewall. To use a different port, pass `--port` (see below).

> **Red `Error:` lines while it runs are mostly the stack's own debug logging**,
> for example when a peer BBMD is unreachable or a foreign device's
> registration is refused. [TUTORIAL.md](TUTORIAL.md#troubleshooting) explains
> them. More: [Troubleshooting](https://bacnetstack.com/documentation/getting-started/troubleshooting/)
> and [debug logging](https://bacnetstack.com/documentation/using-the-stack/debug-logging/)
> on bacnetstack.com.

### Command-line options

| Option | Default | Meaning |
|--------|---------|---------|
| `--port <n>` | `47808` | UDP port to listen on (BACnet/IP). |
| `--deviceID <n>` | `389020` | The device's BACnet instance number (BACnet requires this to be configurable). |
| `--deviceName <text>` | `Chipkin Example B-BBMD` | The Device object's `Object_Name`: 1..255 bytes, no control characters. It must be unique across the BACnet internetwork, so give every unit its own - BACnet requires it to be configurable, like the instance. An invalid value prints a warning and keeps the default. |
| `--dcc-password <string>` | `""` (none) | The password DeviceCommunicationControl and ReinitializeDevice require. Empty accepts any request. It crosses the wire in plaintext: a guard against accidents, not security. |
| `--bdt <ip>[:<port>][/<mask>]` | none | A peer BBMD for the Broadcast Distribution Table; repeat once per peer. Port defaults to 47808, mask to `255.255.255.255` (two-hop). This device's own entry is added for you. |
| `--xml` | off | Print every received and sent BACnet message as an indented XML block instead of a one-line summary - very verbose, for protocol debugging. |
| `--no-bbmd` | off | Start as a plain BACnet/IP device (`BACnet_IP_Mode` = `normal`), not a BBMD. |
| `--help`, `-h` | - | Show usage and exit. |
| `--version` | - | Print the example, stack, and `common/` helper versions, then exit. |

### Interactive commands

While the example runs, these keys are available:

| Key | Action |
|-----|--------|
| `h` | Show the version information and this command list. |
| `q` | Quit. |
| up arrow | Increase Analog Input 1 (`Bronze`) by 1.1. |
| down arrow | Decrease Analog Input 1 (`Bronze`) by 1.1. |

The up/down keys change the live `Present_Value` of the analog input, so a
client re-reading it sees the new value.

## Verify

Use a BACnet client such as the
[**CAS BACnet Explorer**](https://store.chipkin.com/products/tools/cas-bacnet-explorer):

1. **Who-Is** -> an I-Am from device **389020**, vendor **389**. It also
   broadcasts an I-Am at start-up.
2. **ReadProperty** `Network Port 1` `BACnet_IP_Mode` -> `bbmd` (2). Every
   other example in this series reports `normal` (0) here; this is the
   difference.
3. **ReadProperty** `Network Port 1` `BBMD_Broadcast_Distribution_Table` -> the
   same entries printed at start-up.
4. **Read a sensor** - ReadProperty Analog Input `1` -> `Present_Value`
   returns `21.5`; `Units` returns `degrees-Celsius`. Repeat for Binary Input
   `1` and Multi-State Input `1`.
5. **WriteProperty** the outputs - e.g. Analog Output `1`'s `Present_Value` to
   any REAL value at a priority 1-16; ReadProperty it back and confirm it
   changed. Writing `NULL` relinquishes that priority slot.
6. **DeviceCommunicationControl** `disable-initiation` -> accepted; the device
   stops initiating but still answers reads. (The plain `disable` is answered
   `service-request-denied` at Protocol_Revision >= 20 - a deprecation the
   stack applies, not a quirk of this example.)
7. **Read-Broadcast-Distribution-Table** / **Read-Foreign-Device-Table** (the
   BVLL messages; the CAS BACnet Explorer's BBMD tools send them) -> the BDT
   above, and every foreign device registered with it.

For a property-by-property review against the conformance statement, see
[TUTORIAL.md](TUTORIAL.md).

## Wire Tests

The **Wire Tests** are the checks above, automated: Python scripts that start the
example and act as a BACnet client, talking to it over BACnet/IP (UDP) from
outside, as a real controller and management station would. Here the clients are
foreign devices and stand-in peer BBMDs, all Python, never another example's
binary; they put hand-built Annex J frames on the wire and check the octets that
come back. They fail when the example's BBMD function is removed. Python 3
standard library only. Build the example, then from the repository root:

```bash
python3 tests/run_wire_tests.py --exe build/BACnetExampleBBBMD
```

It ends with `ALL WIRE TESTS PASSED` (exit 0) after about two minutes - one
test waits out a foreign device's 30-second grace period. The `release.yml`
workflow runs the same command on Linux after the smoke test. What each script
proves, and the run that showed each check fails without its feature, is in
[tests/README.md](tests/README.md). In short:

- **Discovery** (`discovery_test.py`): Who-Is, then every property of every
  object reads as a value, the way a client such as BACnet Explorer discovers
  the device.
- **Configuration** (`configuration_test.py`): `--deviceID` and `--deviceName`
  set the Device's instance and Object_Name at start-up (Who-Is, ReadProperty,
  Who-Has and the ready line all see them); a WriteProperty of the Object_Name
  is refused; an invalid name keeps the default.
- **What a B-BBMD is for** (`forwarding_test.py`): two instances, BBMD A and
  BBMD B, peered two-hop. A Python foreign device F1 registered with A sends a
  Who-Is as Distribute-Broadcast-To-Network; Python foreign device F2,
  registered with B, receives it from B as a Forwarded-NPDU carrying F1's
  address. B's own device answers with an I-Am that reaches F2 and, through A,
  F1. A third instance shows the K.6.6 minimums: five peer BBMDs and five
  foreign devices.
- **Managing the tables** (`tables_test.py`): Read-BDT and Read-FDT replies,
  Delete-FDT-Entry, Write-BDT NAKed X'0010', `BACnet_IP_Mode` = `bbmd`, and a
  WriteProperty of `BBMD_Broadcast_Distribution_Table` followed by
  ReinitializeDevice ACTIVATE_CHANGES, after which the next broadcast reaches
  the new peer.
- **When it fails** (`failure_modes_test.py`): a foreign device that stops
  re-registering is purged after its Time-to-Live plus 30 seconds and its
  broadcasts are refused (NAK X'0060'); a full Foreign Device Table refuses the
  next registration (NAK X'0030'); `BBMD_Accept_FD_Registrations` written
  FALSE and activated with ReinitializeDevice ACTIVATE_CHANGES refuses every
  registration (NAK X'0030') until it is written TRUE again; and `--no-bbmd`
  answers every BBMD message with the NAK Annex J requires of a non-BBMD.
- **The extra, DM-DCC-B** (`dcc_test.py`): started with `--dcc-password`, a
  wrong or missing password is refused with `password-failure` (ReinitializeDevice
  too), the deprecated `disable` with `service-request-denied`;
  `disable-initiation` and `enable` with the right password are accepted, and
  the device keeps answering reads and Who-Is. Started without it, no password
  is needed.
- **Two BBMDs on one subnet** (`forwarding_test.py`): peered at the shared LAN
  address, B still passes A's Forwarded-NPDU to its foreign device (J.4.5).

What the Wire Tests do **not** show:

- **B re-broadcasting onto its own subnet.** On Linux/macOS the test captures
  it; Windows refuses the second socket on B's port that capturing needs. The
  stack's own tests also cover the re-broadcast logic. A real two-subnet
  test - two BBMDs on two IP subnets, a device behind each - is done by hand
  when needed.

The tests repeat any request that gets no answer, as a real client would,
because UDP is lossy.

## The BACnet profile example series

<!-- PROFILE-TABLE:BEGIN (the same table is in every example repository: change them all together) -->
There is one example repository per standardized device profile in ASHRAE 135-2024 Annex L. An example marked ⛔ is blocked: the stack cannot yet perform that profile's function through its public API, and the example's README says what it does today. Pick the profile your device claims, then the language you build in. "Ask" means the example hasn't been built yet for that language - [contact Chipkin](https://store.chipkin.com/contact-us) if you need one.

### Controllers (Annex L.4)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-SS**](https://bacnetstack.com/documentation/profiles/b-ss/) Smart Sensor | [B-SS-CPP](https://github.com/chipkin/BACnetProfileExample-B-SS-CPP) | [B-SS-Node](https://github.com/chipkin/BACnetProfileExample-B-SS-Node) | [B-SS-CS](https://github.com/chipkin/BACnetProfileExample-B-SS-CS) | [B-SS-Rust](https://github.com/chipkin/BACnetProfileExample-B-SS-Rust) | [B-SS-Python](https://github.com/chipkin/BACnetProfileExample-B-SS-Python) | [B-SS-Go](https://github.com/chipkin/BACnetProfileExample-B-SS-Go) |
| [**B-SA**](https://bacnetstack.com/documentation/profiles/b-sa/) Smart Actuator | [B-SA-CPP](https://github.com/chipkin/BACnetProfileExample-B-SA-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-ASC**](https://bacnetstack.com/documentation/profiles/b-asc/) Application Specific Controller | [B-ASC-CPP](https://github.com/chipkin/BACnetProfileExample-B-ASC-CPP) | [B-ASC-Node](https://github.com/chipkin/BACnetProfileExample-B-ASC-Node) | [B-ASC-CS](https://github.com/chipkin/BACnetProfileExample-B-ASC-CS) | Ask | [B-ASC-Python](https://github.com/chipkin/BACnetProfileExample-B-ASC-Python) | Ask |
| [**B-AAC**](https://bacnetstack.com/documentation/profiles/b-aac/) Advanced Application Controller | [B-AAC-CPP](https://github.com/chipkin/BACnetProfileExample-B-AAC-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-BC**](https://bacnetstack.com/documentation/profiles/b-bc/) Building Controller | [B-BC-CPP](https://github.com/chipkin/BACnetProfileExample-B-BC-CPP) | Ask | [B-BC-CS](https://github.com/chipkin/BACnetProfileExample-B-BC-CS) | Ask | [B-BC-Python](https://github.com/chipkin/BACnetProfileExample-B-BC-Python) | Ask |

### Life safety controllers (Annex L.5)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-LSC**](https://bacnetstack.com/documentation/profiles/b-lsc/) Life Safety Controller | [B-LSC-CPP](https://github.com/chipkin/BACnetProfileExample-B-LSC-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-ALSC**](https://bacnetstack.com/documentation/profiles/b-alsc/) Advanced Life Safety Controller | [B-ALSC-CPP](https://github.com/chipkin/BACnetProfileExample-B-ALSC-CPP) | Ask | Ask | Ask | Ask | Ask |

### Access control controllers (Annex L.6)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-ACC**](https://bacnetstack.com/documentation/profiles/b-acc/) Access Control Controller | [B-ACC-CPP](https://github.com/chipkin/BACnetProfileExample-B-ACC-CPP) ⛔ blocked on stack #2150, #2044 | Ask | Ask | Ask | Ask | Ask |
| [**B-AACC**](https://bacnetstack.com/documentation/profiles/b-aacc/) Advanced Access Control Controller | [B-AACC-CPP](https://github.com/chipkin/BACnetProfileExample-B-AACC-CPP) ⛔ blocked on stack #2150, #2044 | Ask | Ask | Ask | Ask | Ask |

### Lighting controllers (Annex L.11)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-LD**](https://bacnetstack.com/documentation/profiles/b-ld/) Lighting Device | [B-LD-CPP](https://github.com/chipkin/BACnetProfileExample-B-LD-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-LS**](https://bacnetstack.com/documentation/profiles/b-ls/) Lighting Supervisor | [B-LS-CPP](https://github.com/chipkin/BACnetProfileExample-B-LS-CPP) | Ask | Ask | Ask | Ask | Ask |

### Elevator controllers (Annex L.13)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-EM**](https://bacnetstack.com/documentation/profiles/b-em/) Elevator Monitor | [B-EM-CPP](https://github.com/chipkin/BACnetProfileExample-B-EM-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-EC**](https://bacnetstack.com/documentation/profiles/b-ec/) Elevator Controller | [B-EC-CPP](https://github.com/chipkin/BACnetProfileExample-B-EC-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-AEC**](https://bacnetstack.com/documentation/profiles/b-aec/) Advanced Elevator Controller | [B-AEC-CPP](https://github.com/chipkin/BACnetProfileExample-B-AEC-CPP) | Ask | Ask | Ask | Ask | Ask |

### Authentication and authorization (Annex L.14)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-AS**](https://bacnetstack.com/documentation/profiles/b-as/) Authorization Server | [B-AS-CPP](https://github.com/chipkin/BACnetProfileExample-B-AS-CPP) ⛔ blocked on stack #2043 | Ask | Ask | Ask | Ask | Ask |

### Miscellaneous (Annex L.7, combinable with any one family)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-BBMD**](https://bacnetstack.com/documentation/profiles/b-bbmd/) Broadcast Management Device | [B-BBMD-CPP](https://github.com/chipkin/BACnetProfileExample-B-BBMD-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-ACDC**](https://bacnetstack.com/documentation/profiles/b-acdc/) Access Control Door Controller | [B-ACDC-CPP](https://github.com/chipkin/BACnetProfileExample-B-ACDC-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-ACCR**](https://bacnetstack.com/documentation/profiles/b-accr/) Access Control Credential Reader | [B-ACCR-CPP](https://github.com/chipkin/BACnetProfileExample-B-ACCR-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-RTR**](https://bacnetstack.com/documentation/profiles/b-rtr/) Router | [B-RTR-CPP](https://github.com/chipkin/BACnetProfileExample-B-RTR-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-GW**](https://bacnetstack.com/documentation/profiles/b-gw/) Gateway | [B-GW-CPP](https://github.com/chipkin/BACnetProfileExample-B-GW-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-DAP**](https://bacnetstack.com/documentation/profiles/b-dap/) Device Address Proxy | [B-DAP-CPP](https://github.com/chipkin/BACnetProfileExample-B-DAP-CPP) ⛔ blocked on stack #2032 | Ask | Ask | Ask | Ask | Ask |
| [**B-SCHUB**](https://bacnetstack.com/documentation/profiles/b-schub/) BACnet/SC Hub | [B-SCHUB-CPP](https://github.com/chipkin/BACnetProfileExample-B-SCHUB-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-GENERAL**](https://bacnetstack.com/documentation/profiles/b-general/) General device (Annex L.8) | *(satisfied by every example above)* | — | — | — | — | — |

### Operator interfaces and workstations (Annex L.1–L.3, L.9–L.10, L.12)

Client-side profiles.

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-OD**](https://bacnetstack.com/documentation/profiles/b-od/) Operator Display | [B-OD-CPP](https://github.com/chipkin/BACnetProfileExample-B-OD-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-OWS**](https://bacnetstack.com/documentation/profiles/b-ows/) Operator Workstation | planned | — | — | — | — | — |
| [**B-AWS**](https://bacnetstack.com/documentation/profiles/b-aws/) Advanced Operator Workstation | planned | — | — | — | — | — |
| [**B-XAWS**](https://bacnetstack.com/documentation/profiles/b-xaws/) Extended Advanced Operator Workstation | planned | — | — | — | — | — |
| [**B-LSAP**](https://bacnetstack.com/documentation/profiles/b-lsap/) Life Safety Annunciator Panel | planned | — | — | — | — | — |
| [**B-LSWS**](https://bacnetstack.com/documentation/profiles/b-lsws/) Life Safety Workstation | planned | — | — | — | — | — |
| [**B-ALSWS**](https://bacnetstack.com/documentation/profiles/b-alsws/) Advanced Life Safety Workstation | planned | — | — | — | — | — |
| [**B-ACSD**](https://bacnetstack.com/documentation/profiles/b-acsd/) Access Control Security Display | planned | — | — | — | — | — |
| [**B-ACWS**](https://bacnetstack.com/documentation/profiles/b-acws/) Access Control Workstation | planned | — | — | — | — | — |
| [**B-AACWS**](https://bacnetstack.com/documentation/profiles/b-aacws/) Advanced Access Control Workstation | planned | — | — | — | — | — |
| [**B-LOD**](https://bacnetstack.com/documentation/profiles/b-lod/) Lighting Operator Display | planned | — | — | — | — | — |
| [**B-ALWS**](https://bacnetstack.com/documentation/profiles/b-alws/) Advanced Lighting Workstation | planned | — | — | — | — | — |
| [**B-LCS**](https://bacnetstack.com/documentation/profiles/b-lcs/) Lighting Control Station | planned | — | — | — | — | — |
| [**B-ALCS**](https://bacnetstack.com/documentation/profiles/b-alcs/) Advanced Lighting Control Station | planned | — | — | — | — | — |
| [**B-ED**](https://bacnetstack.com/documentation/profiles/b-ed/) Elevator Display | planned | — | — | — | — | — |
| [**B-EWS**](https://bacnetstack.com/documentation/profiles/b-ews/) Elevator Workstation | planned | — | — | — | — | — |
| [**B-AEWS**](https://bacnetstack.com/documentation/profiles/b-aews/) Advanced Elevator Workstation | planned | — | — | — | — | — |

⛔ = Blocked Example (blocked on the named stack gap). "Ask" = not yet built for that language; contact Chipkin if you need it. Profile definitions: ANSI/ASHRAE 135-2024 Annex L, and each profile's page on <https://bacnetstack.com/profiles/>. BIBB definitions: Annex K. Get the stack: <https://store.chipkin.com/services/stacks/bacnet-stack>.
<!-- PROFILE-TABLE:END -->

## References

- **ANSI/ASHRAE Standard 135** (BACnet) - the protocol standard. Object model
  (Clause 12), services (Clause 15), BACnet/IP and BBMDs (Annex J), device
  profiles (Annex L). Purchase / preview via the
  [ASHRAE store](https://www.ashrae.org/technical-resources/standards-and-guidelines).
- **What is BACnet?** - the BACnet primer:
  <https://bacnetstack.com/documentation/getting-started/bacnet-primer/>.
- **CAS BACnet Stack documentation** - <https://bacnetstack.com/documentation/>.
- **CAS BACnet Stack** - product page:
  <https://store.chipkin.com/services/stacks/bacnet-stack>.
- **CAS BACnet Explorer** - client for testing this device:
  <https://store.chipkin.com/products/tools/cas-bacnet-explorer>.
- **Shared helper used by this example** - [`common/README.md`](common/README.md).

See also [TUTORIAL.md](TUTORIAL.md), [docs/PICS.md](docs/PICS.md),
[CHANGELOG.md](CHANGELOG.md) and [TODO.md](TODO.md) (known gaps).
