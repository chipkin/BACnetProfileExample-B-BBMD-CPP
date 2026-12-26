# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Changed

- Updated to CAS BACnet Stack 6.x `1cafa459` (6.4.0, 2026-12-25); no example code
  changed. The PICS Firmware Revision is now 6.4.0.0.
- **VeriBACnet project** refreshed on stack 6.4.0: 69 tests selected, was 68. The run on 2026-12-25 (VeriBACnet 0.22.0, unattended): 49 PASS, 19 SKIP, 1 FAIL.
  `tests/veribacnet/RESULTS.md` still describes an earlier run.

## [1.4.0] - 2026-12-09

### Added

- **`--dcc-password <string>`** sets the DeviceCommunicationControl and
  ReinitializeDevice password at start-up (default "": none required). It
  replaces the `DCC_PASSWORD` constant in `main.cpp`. When one is set, the
  console says so (not what it is).
- **`tests/dcc_test.py`**: DM-DCC-B (an extra B-BBMD does not require) with
  `--dcc-password` end to end - a wrong or missing password is refused with
  SECURITY / PASSWORD_FAILURE (ReinitializeDevice too), the deprecated DISABLE
  with SERVICE_REQUEST_DENIED, DISABLE_INITIATION and ENABLE are accepted and
  the device keeps answering; without the option no password is needed.

### Changed

- `common/` updated to 3.7.0 (shared password check, `--help` hook).
- **`--help` lists every option the example reads**, `--dcc-password` and this
  example's own `--bdt` / `--no-bbmd` included: `PrintExampleOptions()` is
  registered with `CASExampleHelper::SetExampleOptionsHelp` instead of
  `main()` re-scanning the command line after the shared help.
- **The password compare is `CASExampleHelper::PasswordMatches()`** (common/
  3.7.0) for both DeviceCommunicationControl and ReinitializeDevice; the local
  `PasswordAccepted()` is gone.
- `tests/discovery_test.py` describes the three Network Port reads it checks by
  name instead of citing issue numbers.

- Updated to CAS BACnet Stack 6.x `343774c8` (6.3.0, 2026-12-09). The PICS
  Firmware Revision is now 6.3.0.0, and the VeriBACnet project (device snapshot,
  EPICS and IUT description) is re-captured from the 6.3.0 build.
- **README in the series order:** "What is the B-BBMD profile?" comes first
  (it takes in "Why BBMDs exist"), then the device, "The scenario" (with the run
  modes and "Two BBMDs on one host"), what it supports, build, run, verify and
  the Wire Tests. The README names the `STACK_OPTION_PROFILE_B_BBMD` preset and
  the two options this example needs on top of it.
- **DM-DCC-B is marked as an extra.** B-BBMD requires five BIBBs; Annex L.7
  gives DM-DCC-B only to B-ACDC and B-ACCR. The README, PICS, `main.cpp` and
  AGENTS.md said B-BBMD required it.
- **Links to the stack documentation on bacnetstack.com:** the profile and BIBB
  pages, BBMD and foreign devices, the BBMD API, BACnet/IP practical notes,
  DeviceCommunicationControl, ReinitializeDevice, building the examples and
  presets, troubleshooting and debug logging, the new-device checklist, serving
  property values, the property callbacks, the Network Port and the
  `BACnetStack_Tick()` lifecycle. "What is BACnet?" now points to the BACnet
  primer.
- **The profile example table** links each profile to its bacnetstack.com page,
  and names the stack issues blocked examples wait on without linking them.
- **`main.cpp` sections are numbered 1..8** by what they do, and the file header
  says which sections are the BBMD part (2, 6 and 7). The `--bdt` parsing moved
  after the configuration section. Section titles no longer name other examples.
- **One password for DeviceCommunicationControl and ReinitializeDevice:** the
  same check now guards both (see `--dcc-password` above).
- **Plain words instead of undefined terms** ("Simulation", "Failure Mode",
  "Peer", "Profile Function"); the README defines the Wire Tests.
- Private stack issue links, history notes and stack source file names are gone
  from code comments, README, TUTORIAL, TODO and `tests/`.
- `common/` 3.7.0 also keeps the device clock it hands the stack
  (`SetClockOffsetSeconds`, `GetDeviceTime`), for the examples that execute
  TimeSynchronization; this example does not, so nothing changes here.
- `wiretest/` (the series' shared test harness) updated from 0.6.0 to 0.7.0. It
  only adds helpers; the Wire Tests are unchanged.
- CI: the checkout no longer leaves the access token in `.git/config`
  (`persist-credentials: false`). The Wire Tests step's comment no longer uses
  internal terms.
- docs/PICS.md gives Firmware Revision 6.1.2.0, the stack this example is built
  on.

### Fixed

- The DeviceCommunicationControl section header was cut off mid-sentence.
- The DeviceCommunicationControl comments said an unset `errorCode` sends
  `SERVICES` / `success(84)`. With stack 6.1.2 it sends `SECURITY` /
  `password-failure`, and any code other than
  optional-functionality-not-supported or service-request-denied goes out as
  `SECURITY` / `password-failure`. The comment also referred to an accumulator
  loop that was not there, and said "rev 24" where the device is revision 30.
- A declined `Object_Name` reads back as `"Object <type>,<instance>"`, not
  `"undefined"` (code comment and TUTORIAL).
- `GetPropertyUnsignedInteger` no longer has a branch for the Network Port's
  `APDU_Length`: the stack answers it for a BACnet/IP port.
- `BACnetStack_AddBDTEntry` with a wrong length: `main.cpp` said the stack
  ignores the length and AGENTS.md said the error shows up at `SetBBMD`. With
  stack 6.1.2 the lengths must be exactly 6 and 4, and any other length makes
  `AddBDTEntry` return false. `main.cpp`, TUTORIAL and AGENTS.md now say so.
- TUTORIAL's table of contents linked a "Three traps" heading that is "Two traps".
- **The VeriBACnet projects match this build again**, so their 7.1.1 and 7.1.3
  pass (they failed). The device snapshots are re-captured; the EPICS and IUT
  descriptions give Firmware_Revision 6.1.2.0 (they had 6.0.23.0), and the
  `--no-bbmd` EPICS lists the Network Port's three BBMD_* properties, which
  stack 6.1.2 lists on every BACnet/IP port it can make a BBMD (Table 12-71.3,
  footnote 4).

## [1.3.1] - 2026-11-02

Built on CAS BACnet Stack 6.x (`1e7dffe2b`).

### Changed

- **CAS BACnet Stack moved to 6.x `1e7dffe2b`.**
- **Vendored `common/` updated to 3.6.1** (see `common/CHANGELOG.md`). At this
  stack revision the example chooses the address of a broadcast the stack sends
  without a destination address, such as the I-Am that answers a Who-Is. Such a
  broadcast now also goes, as a unicast, to the last peer that sent from a UDP
  port other than the example's own, so a client on the same computer but on
  another port hears the answer. Only frames the stack addresses itself are
  copied (network layer messages, I-Am and I-Have). A Forwarded-NPDU this BBMD
  re-broadcasts on its subnet is never copied, so a foreign device does not get
  its own broadcast back (Annex J.4.5).
- **README**: the profile example table is the same in every example (each
  blocked example names its open stack issue).

### Fixed

- **VeriBACnet project files** (`tests/veribacnet/`, both the BBMD and the
  `--no-bbmd` project): the description, device snapshot and Test Plan
  Information declared Application_Software_Version 1.2.0 while the device
  reported 1.3.0; they now declare the device's version. Project files only; no
  device change.

## [1.3.0] - 2026-10-27

Built on CAS BACnet Stack 6.x (69b6249f).

### Added

- **`--deviceName <text>`**: sets the Device's Object_Name at start-up, like
  `--deviceID` sets its instance. Object_Name must be unique on a BACnet
  internetwork, so two units no longer have to share the built-in name. The
  default is unchanged (`Chipkin Example B-BBMD`). A name must be 1 to 255
  bytes with no control characters, otherwise the example warns and keeps the
  default. The name cannot be changed over the network.
- **Automated self-test** `tests/configuration_test.py` checks `--deviceID` and `--deviceName`.

### Changed

- **A written Broadcast Distribution Table now waits for ReinitializeDevice.**
  `Changes_Pending` reads TRUE and the old table stays in force until
  ACTIVATE_CHANGES or WARMSTART, as cl. 12.56.38 requires. README, TUTORIAL and
  PICS describe this.
- **ReinitializeDevice END_BACKUP and ABORT_RESTORE** (backup and restore are not
  supported) are answered with an Error (OPTIONAL_FUNCTIONALITY_NOT_SUPPORTED)
  instead of an Abort, per cl. 16.4.
- **`--help` lists only the options the example reads.** It no longer lists
  `--dcc-password` (the password is `DCC_PASSWORD` in `main.cpp`). `--xml`, which
  was listed but did nothing, now prints each received and sent frame as XML.
- **Self-tests** default to UDP port 47837 (was 47900).
- **Documentation**: PICS now claims segmentation in both directions
  (`Max_Segments_Accepted` 16) and lists Database_Revision as 8 in both run
  modes. Binary Input 1 "Emerald" is documented as fixed at active. The PICS
  objects tables cite the stack's property profiles.
- Vendored `common/` updated to 3.5.0 (see `common/CHANGELOG.md`).

### Fixed

- **Requests no longer go unanswered on Windows.** A request that arrived just as
  the socket's short receive timeout expired could be silently dropped. The
  receive loop now waits with `select()` (vendored `common/` 3.4.1).

## [1.2.0] - 2026-10-16

The example now carries broadcasts between the BBMDs it is told about. It has two
run modes: the default BBMD mode, and `--no-bbmd`, which runs a plain BACnet/IP
device. Built on CAS BACnet Stack 6.x (64b2cfac5, reports 6.0.23).

### Added

- **`--bdt <ip>[:<port>][/<mask>]`** (repeatable) lists the peer BBMDs of the
  Broadcast Distribution Table. Port defaults to 47808 and mask to
  255.255.255.255 (two-hop). Listing this device's own address sets the mask of
  its own entry.
- **`--no-bbmd`** starts the example as a plain BACnet/IP device:
  `BACnet_IP_Mode` is `normal` and every BBMD message is refused (Annex L.7.3).
- **ReinitializeDevice** (ACTIVATE_CHANGES and WARMSTART; other states refused)
  is supported and listed in `Protocol_Services_Supported`. A written
  `BBMD_Broadcast_Distribution_Table` takes effect on these two states (cl. 12.56.38).
- **`BBMD_Accept_FD_Registrations` is writable** (cl. 12.56.39). Writing FALSE
  and activating the change makes the BBMD refuse foreign-device registrations
  with NAK X'0030'.
- **Automated self-tests** under `tests/` (Python standard library only), run with
  `python3 tests/run_wire_tests.py --exe build/BACnetExampleBBBMD`. They cover
  broadcast forwarding between BBMDs, table reads and writes, foreign-device
  expiry and refusal, and `--no-bbmd`.
- `TODO.md` lists the known gaps and what to re-check when the stack changes.

### Changed

- **Device renamed** from the placeholder "Rainbow" to "Chipkin Example B-BBMD",
  so examples in this series can be told apart on one network. Sub-object names
  are unchanged.
- **This device's own BDT entry is two-hop (255.255.255.255)**, not the subnet
  mask, so Forwarded-NPDUs from peers are re-broadcast on the local subnet
  (Annex J.4.5).
- **Two BBMDs on one IP subnet** now pass a peer's Forwarded-NPDU to their foreign devices.
- The unreachable placeholder peers (192.0.2.10 and 192.0.2.20) are gone. The
  table holds this device plus the `--bdt` peers, and is printed before the
  `ready` line.
- **`BACnet_IP_Mode` is set by the stack.** The three BBMD Network Port properties
  are enabled when the BBMD is set up.
- **Protocol_Revision is 30** (docs said 24). `Application_Software_Version`
  and `Firmware_Revision` now report the running build and linked stack version
  instead of a fixed "1.0.0".
- **Build**: the documented and released build compiles the stack from source
  with two commands (`cmake -B build -S .`, `cmake --build build --config Release`)
  on every platform. The prebuilt static library step is gone.
- **Documentation**: README is now this example only; configuration guidance
  and troubleshooting moved to a new `TUTORIAL.md`; a new `docs/PICS.md` lists
  the objects and properties.
- Vendored `common/` updated to 3.4.0 (see `common/CHANGELOG.md`).

### Compatibility

- Peers are now given with `--bdt`; the built-in placeholder peers no longer exist.

## [1.1.0] - 2026-09-15

First tagged release: a B-BBMD (BACnet Broadcast Management Device) example. It is
the B-ASC example plus the BBMD function: Network Port 1 reports `BACnet_IP_Mode`
= `bbmd`, a seeded Broadcast Distribution Table lists the peer BBMDs, and the
stack handles forwarding, table reads and foreign-device registration. Built on
CAS BACnet Stack 6.x (abd4cee1, reports 6.0.21).

### Changed

- The released build links a prebuilt static stack library
  (`tools/build-stack-static.sh`, `-DCAS_BACNET_STACK_LINK=STATIC`); see the
  README's "Link mode" section.
- Updated for the 6.0.21 stack API (network port and BDT function signatures;
  Get callbacks can name a specific BACnet error).
- Vendored `common/` updated to 2.1.0.

### Documentation

- README documents two API traps: a BDT entry address is 6 octets (IP and UDP
  port), and the BDT, including this device's own entry, must be filled in before
  the BBMD is enabled.
