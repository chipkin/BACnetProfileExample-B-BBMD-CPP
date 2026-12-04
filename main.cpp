// SPDX-License-Identifier: CC0-1.0
// Public-domain example code (CC0) - see LICENSE. The CAS BACnet Stack itself is
// a separate, commercially licensed product and is not covered by CC0.
// =============================================================================
// BACnet Profile Example - B-BBMD (BACnet Broadcast Management Device) - C++
//
// This example implements the BACnet "B-BBMD" (Broadcast Management Device)
// profile with the CAS BACnet Stack. It is a small controller - three inputs and
// three commandable outputs - plus the one capability the profile exists for: this
// device is a BBMD.
//
// WHY BBMDs EXIST. BACnet/IP leans on broadcasts - Who-Is, I-Am, Who-Has are all
// broadcast to the local subnet. But IP routers do not forward subnet broadcasts,
// so a plain BACnet/IP device can only ever discover devices on its OWN subnet. A
// BBMD fixes that: one BBMD sits on each subnet, they all know about each other
// through a Broadcast Distribution Table (BDT), and when a BBMD sees a local
// broadcast it forwards it as a UNICAST to every other BBMD in its BDT, which
// each re-broadcast it on their own subnet. The result is a BACnet internetwork
// that behaves as if every device were on one wire. A BBMD also keeps a Foreign
// Device Table (FDT) of remote devices that registered with it directly rather
// than sitting behind a BBMD of their own.
//
// A B-BBMD (ANSI/ASHRAE 135, Annex L.7 - Miscellaneous) must support:
//
//     DS-RP-B     - respond to ReadProperty requests,
//     DS-WP-B     - allow other devices to WriteProperty its objects,
//     DM-DDB-B    - answer Who-Is with I-Am          (handled by the stack),
//     DM-DOB-B    - answer Who-Has with I-Have       (handled by the stack),
//     NM-BBMDC-B  - BE a BBMD: forward broadcasts per the BDT, accept
//                   foreign-device registrations into the FDT, and let a client
//                   read/manage those tables.
//
// This example also supports DM-DCC-B (respond to DeviceCommunicationControl),
// which B-BBMD does not require: Annex L.7 gives it only to B-ACDC and B-ACCR.
// B-BBMD does NOT require COV, alarms, scheduling, or trending, so this example leaves
// those off. Note that Annex L lets a Miscellaneous profile be COMBINED with one
// other family - a real product is often "B-BC + B-BBMD". This example claims only
// B-BBMD, so it demonstrates the BBMD function on the smallest device that can
// carry it.
//
// THE BBMD FUNCTION IS THE STACK'S JOB, NOT THE APPLICATION'S. That is the main
// thing to take away. You do not write forwarding logic: you tell the stack "this
// Network Port is a BBMD" (BACnetStack_SetBBMD) and seed the BDT
// (BACnetStack_AddBDTEntry). From then on the stack does the Forwarded-NPDU work,
// answers Read-Broadcast-Distribution-Table / Read-Foreign-Device-Table, and
// maintains the FDT as foreign devices register and expire. The application's only
// job is configuration (below).
//   https://bacnetstack.com/documentation/data-links/bacnet-ip/bbmd/
//
// WHERE THE BBMD CODE IS. Sections 2 (the --bdt command line), 6
// (ReinitializeDevice, which makes a written BDT effective) and 7 (SetUpBbmd())
// are the BBMD part, with the "Turn this device into a BBMD" step in main().
// Sections 1, 3, 4 and 5 are the small controller the BBMD runs on - its
// objects, their ReadProperty / WriteProperty callbacks, and
// DeviceCommunicationControl. A real product puts the BBMD function on its own
// device the same way.
//
// THE PEER BBMDs COME FROM THE COMMAND LINE: one --bdt <ip>[:<port>][/<mask>] per
// peer (repeat it). Without any --bdt the device is a BBMD with no peers - it still
// accepts foreign devices and distributes their broadcasts locally and to each
// other. A client can replace the table later by writing the Network Port's
// BBMD_Broadcast_Distribution_Table property (Annex J.4.4). --no-bbmd starts it as
// a plain BACnet/IP device instead (Annex L.7.3: a device that is a BBMD "along
// with some other BACnet functionality" must be able to be reconfigured as a
// non-BBMD).
//
// The device has three read-only sensor inputs and three commandable outputs a
// client drives with WriteProperty. Each object has a colour name (the convention
// shared across this example series):
//
//     Device 389020            "Chipkin Example B-BBMD"     (instance configurable with --deviceID,
//                                                           Object_Name with --deviceName)
//     Analog Input  1          "Bronze"      (REAL, degrees Celsius; read-only)
//     Binary Input  1          "Emerald"     (active / inactive; read-only)
//     Multi-State Input 1      "Hot Pink"    (state 1..3; read-only)
//     Analog Output 1          "Chartreuse"  (REAL setpoint; WRITABLE, commandable)
//     Binary Output 1          "Fuchsia"     (active / inactive; WRITABLE, commandable)
//     Multi-State Output 1     "Indigo"      (state 1..3; WRITABLE, commandable)
//     Network Port 1           "Vermilion"   (the BACnet/IP port - required)
//
// Output objects are COMMANDABLE: their Present_Value is driven by a 16-slot
// BACnet Priority_Array. A WriteProperty(Present_Value, value, priority) sets a
// slot; writing NULL relinquishes it; the stack reports the highest-priority
// non-null slot (or Relinquish_Default) as the effective Present_Value. The app
// stores the priority array (see the Commandable struct below) and serves it; the
// stack computes Present_Value from it.
//
// To be a conformant BACnet device (Protocol_Revision 30) each object must
// expose its full set of REQUIRED properties. Most are generated by the stack
// (Object_Identifier, Object_Type, Status_Flags, Object_List, Protocol_*).
// Event_State is NOT generated - with no alarming configured it simply reads its
// datatype default of normal(0), correct by coincidence, not because the stack
// computes it. The handful that the application must supply are served by the
// Get*Property callbacks below, and a few are turned on with SetPropertyEnabled.
//
// Interactive keys (handled by the shared helper): h = help, q = quit,
// up/down = nudge Analog Input 1 by +/-1.1. Command line: --port <n>,
// --deviceID <n>, --deviceName <text>, --xml, --bdt <ip>[:<port>][/<mask>]
// (repeatable), --no-bbmd.
//
// All the UDP/stack plumbing lives in common/CASExampleHelper so this file can
// stay focused on the BACnet logic.
// =============================================================================

#include "CASExampleHelper.h"
#include "CASBACnetStackExampleConstants.h"
#include "CASBACnetStackAdapter.h" // the CAS BACnet Stack C API (BACnetStack_*); call
                                    // LoadBACnetFunctions() before any BACnetStack_* call -
                                    // see the top of main() below.

#include <stdio.h>
#include <stdlib.h>  // strtoul()
#include <string.h>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <windows.h> // Sleep()
#else
#include <unistd.h>  // usleep()
#endif

using namespace CASBACnetStackExampleConstants;

// -----------------------------------------------------------------------------
// 1. Configuration: the device's identity, its objects and their values
// -----------------------------------------------------------------------------
static const char* APP_NAME = "BACnet B-BBMD (BACnet Broadcast Management Device) Example - C++";
static const char* APP_VERSION = "1.3.1";

// The device instance. BACnet requires this to be configurable, so it defaults
// to 389020 and can be overridden on the command line with --deviceID. Keep it
// configurable in your product: it must be unique across the internetwork.
static uint32_t g_deviceInstance = 389020;

// ---- Device identity: CHANGE ALL OF THIS BEFORE YOU SHIP --------------------
// Everything in this block is read by clients and shown to the operator in every
// discovery tool on the network. Left as-is, your product will appear on a real
// site announcing itself as a Chipkin demo. None of it is cosmetic:
// Object_Name must be unique across the BACnet internetwork, and Model_Name /
// Vendor_Identifier are what a building operator uses to identify your device.
//
// This block is the ship checklist. Every constant below has a note saying what
// to change it to; nothing here is safe to leave at its example value.
// The full checklist for a new device:
//   https://bacnetstack.com/documentation/getting-started/new-device-checklist/
// -----------------------------------------------------------------------------

// Your BACnet Vendor Identifier. 389 = Chipkin Automation Systems; change this
// to YOUR company's vendor ID before shipping a product. Vendor IDs are assigned
// by ASHRAE - request one (free) at https://bacnet.org/assigned-vendor-ids/.
// Update VENDOR_NAME below to match.
static const uint32_t VENDOR_IDENTIFIER = 389;

// Your device's Object_Name - the DEFAULT one. Object_Name MUST BE UNIQUE ACROSS
// THE BACNET INTERNETWORK (cl. 12.1.1.4) - two devices answering with the same
// Object_Name is a spec violation, and nothing on the wire flags it as an error.
// So it must be per-unit configurable, exactly like the instance: this example
// takes it at start-up with --deviceName <text>; DEVICE_NAME is only what a unit
// announces when nobody configured it.
// In your product, configure the name per unit (a serial number, DIP switches, a
// config file, or this argument) and change the default below to something that
// says "not configured yet".
static const char* DEVICE_NAME = "Chipkin Example B-BBMD";
static const char* g_deviceName = DEVICE_NAME; // --deviceName, or the default

// The Device object's Description. Change it to what YOUR device actually is;
// this string describes this tutorial.
static const char* DEVICE_DESCRIPTION =
    "Chipkin CAS BACnet Stack example - B-BBMD (BACnet Broadcast Management Device) "
    "profile. Demonstrates NM-BBMDC-B: forwards BACnet/IP broadcasts between subnets "
    "via a Broadcast Distribution Table and accepts foreign-device registrations.";

// VENDOR_NAME must match VENDOR_IDENTIFIER; MODEL_NAME is what an operator reads
// to identify your device. Application_Software_Version serves APP_VERSION, and
// Firmware_Revision serves the stack's version (g_firmwareRevision, set in main()).
static const char* VENDOR_NAME = "Chipkin Automation Systems";
static const char* MODEL_NAME = "CAS BACnet Stack Example - B-BBMD";

// DeviceCommunicationControl and ReinitializeDevice password. A management
// station may include a password with either request; the device accepts the
// command only if it matches. "" = no password required (accept any request). Set
// this to your device's secret before shipping. It crosses the wire in PLAINTEXT -
// a guard against accidents, not a security boundary. PasswordAccepted() in
// section 5 does the compare.
static const char* DCC_PASSWORD = "";  // "" = no password required

static std::string g_firmwareRevision;

// The sensor objects (all instance 1) and their colour names.
static const uint32_t ANALOG_INPUT_INSTANCE = 1;       // "Bronze"
static const uint32_t BINARY_INPUT_INSTANCE = 1;       // "Emerald"
static const uint32_t MULTI_STATE_INPUT_INSTANCE = 1;  // "Hot Pink"
static const uint32_t MULTI_STATE_INPUT_NUMBER_OF_STATES = 3;

// The Network Port object - every BACnet device must have one. It represents
// the BACnet/IP port this device communicates on.
static const uint32_t NETWORK_PORT_INSTANCE = 1;       // "Vermilion"

// BACnet/IP addressing the Network Port reports. The IP address and subnet mask
// are filled in at start-up from the host's primary interface; the gateway is
// left unset (0.0.0.0) for this example. The stack also uses IP_Address +
// BACnet_IP_UDP_Port to build the port's MAC_Address automatically.
static uint8_t g_ipAddress[4] = { 0, 0, 0, 0 };
static uint8_t g_ipSubnetMask[4] = { 0, 0, 0, 0 };
static uint8_t g_ipDefaultGateway[4] = { 0, 0, 0, 0 };
static uint16_t g_bacnetIpUdpPort = 47808;

// Analog Input 1's live present value (degrees Celsius). Starts at 21.5 and is
// nudged by the up/down arrow keys. A real sensor would update this from
// hardware instead.
static float g_analogInput1Value = 21.5f;

// The commandable OUTPUT objects (all instance 1) and their colour names.
// Clients drive them with WriteProperty (DS-WP-B).
static const uint32_t ANALOG_OUTPUT_INSTANCE = 1;        // "Chartreuse"
static const uint32_t BINARY_OUTPUT_INSTANCE = 1;        // "Fuchsia"
static const uint32_t MULTI_STATE_OUTPUT_INSTANCE = 1;   // "Indigo"
static const uint32_t MULTI_STATE_OUTPUT_NUMBER_OF_STATES = 3;
static const uint32_t BACNET_PRIORITY_ARRAY_SIZE = 16;

// A BACnet commandable value: a 16-slot Priority_Array plus a Relinquish_Default.
// Each slot is either null (relinquished) or holds a commanded value. A real
// device would map the resolved Present_Value onto its physical output; here we
// just store the commands. The values are kept as double and cast per object
// type (REAL for AO, 0/1 for BO, state number for MSO).
struct Commandable {
    bool isSet[16];          // is slot i (1..16) commanded?
    double value[16];        // the commanded value at slot i
    double relinquishDefault; // used when every slot is null
};

// The { { false }, { 0 }, default } initializer zero-fills all 16 slots of isSet
// and value (C++ aggregate rules: the remaining elements are value-initialized),
// so every priority slot starts null and Present_Value reports relinquishDefault.
static Commandable g_analogOutput = { { false }, { 0 }, 20.0 }; // setpoint, default 20.0 C
static Commandable g_binaryOutput = { { false }, { 0 }, 0.0 };  // default inactive (0)
static Commandable g_multiStateOutput = { { false }, { 0 }, 1.0 }; // default state 1

// A WriteProperty to a commandable Present_Value carries a priority 1..16. When a
// client omits it, BACnet uses 16 (the lowest priority) - so normalise anything
// out of range to 16, matching the stack's own behaviour.
static uint8_t EffectivePriority(uint8_t priority) {
    return (priority >= 1 && priority <= BACNET_PRIORITY_ARRAY_SIZE) ? priority : 16;
}

// Store a commanded value at a priority slot (a WriteProperty of a value).
static void CommandWrite(Commandable* c, uint8_t priority, double value) {
    const uint8_t p = EffectivePriority(priority);
    c->isSet[p - 1] = true;
    c->value[p - 1] = value;
}

// Relinquish (clear) a priority slot - i.e. a WriteProperty of NULL.
static void CommandRelinquish(Commandable* c, uint8_t priority) {
    const uint8_t p = EffectivePriority(priority);
    c->isSet[p - 1] = false;
}

// Resolve which Commandable an (objectType, objectInstance) maps to, or NULL.
static Commandable* GetCommandable(uint16_t objectType, uint32_t objectInstance) {
    if (objectType == OBJECT_TYPE_ANALOG_OUTPUT && objectInstance == ANALOG_OUTPUT_INSTANCE) {
        return &g_analogOutput;
    }
    if (objectType == OBJECT_TYPE_BINARY_OUTPUT && objectInstance == BINARY_OUTPUT_INSTANCE) {
        return &g_binaryOutput;
    }
    if (objectType == OBJECT_TYPE_MULTI_STATE_OUTPUT && objectInstance == MULTI_STATE_OUTPUT_INSTANCE) {
        return &g_multiStateOutput;
    }
    return NULL;
}

// Is this read a single Priority_Array element (Priority_Array[1..16])? If so,
// report whether that slot is commanded (*slotIsSet) and its value (*slotValue).
// The typed Get callbacks use this to serve a commandable object's Priority_Array
// and to let the stack compute Present_Value from the highest non-null slot.
static bool ReadPrioritySlot(const Commandable* c, uint32_t propertyIdentifier,
                             bool useArrayIndex, uint32_t propertyArrayIndex,
                             bool* slotIsSet, double* slotValue) {
    if (propertyIdentifier != PROPERTY_IDENTIFIER_PRIORITY_ARRAY || !useArrayIndex ||
        propertyArrayIndex < 1 || propertyArrayIndex > BACNET_PRIORITY_ARRAY_SIZE) {
        return false;
    }
    *slotIsSet = c->isSet[propertyArrayIndex - 1];
    *slotValue = c->value[propertyArrayIndex - 1];
    return true;
}

// -----------------------------------------------------------------------------
// 2. The BBMD configuration: the peer BBMDs from the command line (--bdt)
//
// The constants below are specific to this profile, so they live here rather
// than in the shared common/CASBACnetStackExampleConstants.h. main() parses the
// --bdt options into g_bdtCommandLineEntries; SetUpBbmd() (section 7) builds the
// Broadcast Distribution Table from them.
// -----------------------------------------------------------------------------

// -- ReinitializeDevice 'Reinitialized State of Device' (cl. 16.4.1.1.1) -------
//    The shared constants carry COLDSTART (0) and WARMSTART (1); a written BDT
//    becomes effective on ACTIVATE_CHANGES (7) or WARMSTART (cl. 12.56.38).
static const uint32_t REINITIALIZE_STATE_ACTIVATE_CHANGES = 7;

// The default UDP port of a peer BBMD named without one (X'BAC0', Annex J.5.2).
static const uint16_t DEFAULT_BACNET_IP_UDP_PORT = 47808;

// The broadcast distribution mask for "two-hop" distribution (Annex J.4.3.2): all
// 1's. The BBMD sends a peer a unicast Forwarded-NPDU and the peer re-broadcasts it
// on its own subnet. It is what --bdt uses when no /<mask> is given, and what this
// device's OWN entry uses (see SetUpBbmd()).
static const uint8_t TWO_HOP_DISTRIBUTION_MASK[4] = { 255, 255, 255, 255 };

// One Broadcast Distribution Table entry as given on the command line.
struct BdtCommandLineEntry {
    uint8_t ipAddress[4];
    uint16_t udpPort;
    uint8_t distributionMask[4];
};

// Reads "a.b.c.d" from the start of text into octets; parseEnd is left just after
// it. False if text does not start with four dot-separated values 0..255.
static bool ParseDottedQuad(const char* text, const char** parseEnd, uint8_t octets[4]) {
    const char* cursor = text;
    for (int octetIndex = 0; octetIndex < 4; ++octetIndex) {
        if (octetIndex > 0) {
            if (*cursor != '.') {
                return false;
            }
            ++cursor;
        }
        if (*cursor < '0' || *cursor > '9') {
            return false;
        }
        char* numberEnd = NULL;
        const unsigned long parsedValue = strtoul(cursor, &numberEnd, 10);
        if (parsedValue > 255) {
            return false;
        }
        octets[octetIndex] = (uint8_t)parsedValue;
        cursor = numberEnd;
    }
    *parseEnd = cursor;
    return true;
}

// Parses one --bdt value: <ip>[:<port>][/<mask>], for example
//     192.168.2.10              -> 192.168.2.10:47808 mask 255.255.255.255 (two-hop)
//     192.168.2.10:47809        -> a peer BBMD on a non-default port
//     192.168.2.10/255.255.255.0 -> one-hop: directed broadcast onto that subnet
static bool ParseBdtArgument(const char* text, BdtCommandLineEntry* entry) {
    const char* cursor = text;
    if (!ParseDottedQuad(cursor, &cursor, entry->ipAddress)) {
        return false;
    }
    entry->udpPort = DEFAULT_BACNET_IP_UDP_PORT;
    if (*cursor == ':') {
        ++cursor;
        if (*cursor < '0' || *cursor > '9') {
            return false;
        }
        char* portEnd = NULL;
        const unsigned long parsedPort = strtoul(cursor, &portEnd, 10);
        if (parsedPort == 0 || parsedPort > 65535) {
            return false;
        }
        entry->udpPort = (uint16_t)parsedPort;
        cursor = portEnd;
    }
    memcpy(entry->distributionMask, TWO_HOP_DISTRIBUTION_MASK, 4);
    if (*cursor == '/') {
        ++cursor;
        if (!ParseDottedQuad(cursor, &cursor, entry->distributionMask)) {
            return false;
        }
    }
    return *cursor == '\0'; // nothing may follow the entry
}

// Set from the command line in main(): the peer BBMDs (--bdt), and whether this
// device performs the BBMD function at all (--no-bbmd turns it off).
static std::vector<BdtCommandLineEntry> g_bdtCommandLineEntries;
static bool g_isBbmd = true;

// -----------------------------------------------------------------------------
// 3. Property Get callbacks: answer a client's ReadProperty
//    https://bacnetstack.com/documentation/using-the-stack/serving-property-values/
//
// The stack calls these when a client reads a property, one callback per data
// type. Return true (and fill *value) for an (object, property) pair you serve,
// and false for anything else.
//
// A false return is not always an error on the wire. The stack answers an error
// only for the few properties it will not invent (Present_Value,
// Number_Of_States, Relinquish_Default, Local_Date, Local_Time). For any other
// property it substitutes a default: Object_Name "Object <type>,<instance>",
// Units no-units, otherwise a zero value. Required Device properties such as
// Max_APDU_Length_Accepted are answered that way, so do not end a callback with
// an error. The last argument, errorCode, is read only when you return false:
// set it only where this device knows the read is wrong (here, only State_Text
// with an index past the end).
//
// Adding an object? Most callbacks match on type AND instance (directly, or via
// GetCommandable()), so a new instance falls through them silently. TUTORIAL.md
// "Extending the example" lists the edits, and why the result must be read back
// and compared.
// -----------------------------------------------------------------------------

// REAL (floating point) - the Analog Input's Present_Value.
bool GetPropertyReal(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     float* value, const bool useArrayIndex,
                     const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)errorCode; // declines without naming an error (see the section 3 header)
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    if (objectType == OBJECT_TYPE_ANALOG_INPUT &&
        objectInstance == ANALOG_INPUT_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        // ON REAL HARDWARE: return the live sensor reading here. Read it from a
        // cached variable that your hardware updates (as g_analogInput1Value is),
        // NOT directly from a slow/blocking device (I2C, SPI, ADC conversion):
        // this callback runs on the BACnetStack_Tick() thread, so blocking it
        // delays all BACnet processing. Sample the sensor on a timer/another
        // thread and just hand back the latest value from here.
        *value = g_analogInput1Value;
        return true;
    }
    // Analog Output (commandable): serve its Priority_Array slots and
    // Relinquish_Default. The stack reads each slot to compute Present_Value and
    // to answer a ReadProperty of the whole array. For a null (relinquished) slot
    // we return false - the stack then takes the "slot is null" answer from
    // GetPropertyBool below.
    const Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && objectType == OBJECT_TYPE_ANALOG_OUTPUT) {
        bool slotIsSet = false;
        double slotValue = 0.0;
        if (ReadPrioritySlot(c, propertyIdentifier, useArrayIndex, propertyArrayIndex,
                             &slotIsSet, &slotValue)) {
            if (!slotIsSet) {
                return false;
            }
            *value = (float)slotValue;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_RELINQUISH_DEFAULT) {
            *value = (float)c->relinquishDefault;
            return true;
        }
    }
    return false;
}

// ENUMERATED - the Binary Input's Present_Value (0 = inactive, 1 = active) and
// the Analog Input's Units (degrees Celsius).
bool GetPropertyEnumerated(const uint32_t deviceInstance, const uint16_t objectType,
                           const uint32_t objectInstance, const uint32_t propertyIdentifier,
                           uint32_t* value, const bool useArrayIndex,
                           const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)errorCode; // declines without naming an error (see the section 3 header)
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    if (objectType == OBJECT_TYPE_BINARY_INPUT &&
        objectInstance == BINARY_INPUT_INSTANCE) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
            *value = 1; // active
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_POLARITY) {
            *value = POLARITY_NORMAL; // required property of a Binary Input
            return true;
        }
    }
    // Binary Output (commandable): Present_Value is an enumerated active/inactive
    // driven through the Priority_Array. Serve the array slots and Relinquish_Default
    // (plus its required Polarity).
    const Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && objectType == OBJECT_TYPE_BINARY_OUTPUT) {
        bool slotIsSet = false;
        double slotValue = 0.0;
        if (ReadPrioritySlot(c, propertyIdentifier, useArrayIndex, propertyArrayIndex,
                             &slotIsSet, &slotValue)) {
            if (!slotIsSet) {
                return false;
            }
            *value = (uint32_t)slotValue;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_RELINQUISH_DEFAULT) {
            *value = (uint32_t)c->relinquishDefault;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_POLARITY) {
            *value = POLARITY_NORMAL; // required property of a Binary Output
            return true;
        }
    }
    // Units is REQUIRED on an Analog Input AND on an Analog Output. Serve BOTH.
    // If you only serve the input's, the output does not error - it silently
    // reports no-units(95), the default the stack substitutes (see the section 3
    // header). A setpoint that reads back "no
    // units" next to a degC sensor is the kind of thing nobody notices until
    // commissioning.
    if (propertyIdentifier == PROPERTY_IDENTIFIER_UNITS &&
        ((objectType == OBJECT_TYPE_ANALOG_INPUT && objectInstance == ANALOG_INPUT_INSTANCE) ||
         (objectType == OBJECT_TYPE_ANALOG_OUTPUT && objectInstance == ANALOG_OUTPUT_INSTANCE))) {
        *value = ENGINEERING_UNITS_DEGREES_CELSIUS;
        return true;
    }
    // Network Port 1's BACnet_IP_Mode is NOT served here. It reads `bbmd` - how a
    // client discovers that this port performs the BBMD function and so has a
    // readable BDT / FDT - but the stack reports that itself once SetBBMD has
    // made the port a BBMD, and `normal` when started with --no-bbmd. Serving it
    // from this callback would only let the two disagree.
    return false;
}

// UNSIGNED INTEGER - the Multi-State Input's Present_Value, and the Device's
// Vendor_Identifier (the stack also uses Vendor_Identifier to build I-Am).
bool GetPropertyUnsignedInteger(const uint32_t deviceInstance, const uint16_t objectType,
                                const uint32_t objectInstance, const uint32_t propertyIdentifier,
                                uint32_t* value, const bool useArrayIndex,
                                const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)errorCode; // declines without naming an error (see the section 3 header)
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    if (objectType == OBJECT_TYPE_MULTI_STATE_INPUT &&
        objectInstance == MULTI_STATE_INPUT_INSTANCE) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
            *value = 1; // state 1 (valid range is 1..Number_Of_States)
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_NUMBER_OF_STATES) {
            *value = MULTI_STATE_INPUT_NUMBER_OF_STATES; // required property
            return true;
        }
        // State_Text is an array. The stack asks for its LENGTH here (array
        // index 0) before reading each element via GetPropertyCharString.
        if (propertyIdentifier == PROPERTY_IDENTIFIER_STATE_TEXT &&
            useArrayIndex && propertyArrayIndex == 0) {
            *value = MULTI_STATE_INPUT_NUMBER_OF_STATES;
            return true;
        }
    }
    if (objectType == OBJECT_TYPE_DEVICE && objectInstance == g_deviceInstance &&
        propertyIdentifier == PROPERTY_IDENTIFIER_VENDOR_IDENTIFIER) {
        *value = VENDOR_IDENTIFIER;
        return true;
    }
    if (objectType == OBJECT_TYPE_NETWORK_PORT && objectInstance == NETWORK_PORT_INSTANCE) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_REFERENCE_PORT) {
            *value = NETWORK_PORT_REFERENCE_PORT_NONE;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_BACNET_IP_UDP_PORT) {
            *value = g_bacnetIpUdpPort;
            return true;
        }
    }
    // Multi-State Output (commandable): Present_Value is an unsigned state number
    // driven through the Priority_Array. Serve the array slots, Relinquish_Default,
    // and the required Number_Of_States.
    const Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && objectType == OBJECT_TYPE_MULTI_STATE_OUTPUT) {
        bool slotIsSet = false;
        double slotValue = 0.0;
        if (ReadPrioritySlot(c, propertyIdentifier, useArrayIndex, propertyArrayIndex,
                             &slotIsSet, &slotValue)) {
            if (!slotIsSet) {
                return false;
            }
            *value = (uint32_t)slotValue;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_RELINQUISH_DEFAULT) {
            *value = (uint32_t)c->relinquishDefault;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_NUMBER_OF_STATES) {
            *value = MULTI_STATE_OUTPUT_NUMBER_OF_STATES;
            return true;
        }
    }
    return false;
}

// BOOLEAN - Out_Of_Service is a required property of every input object and of
// the Network Port. This is a read-only sensor, so nothing is ever out of
// service: always false.
bool GetPropertyBool(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     bool* value, const bool useArrayIndex,
                     const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)errorCode; // declines without naming an error (see the section 3 header)
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    // Commandable outputs: the stack asks "is this Priority_Array slot null?" with
    // the boolean getter. Answer true (1) for a relinquished slot, false (0) for a
    // commanded one. This is how the stack knows which slots to skip when computing
    // Present_Value and how it encodes the NULLs in a ReadProperty of the array.
    const Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && propertyIdentifier == PROPERTY_IDENTIFIER_PRIORITY_ARRAY &&
        useArrayIndex && propertyArrayIndex >= 1 &&
        propertyArrayIndex <= BACNET_PRIORITY_ARRAY_SIZE) {
        *value = !c->isSet[propertyArrayIndex - 1];
        return true;
    }
    // Out_Of_Service is a required property of every input and output object and of
    // the Network Port. This example never takes anything out of service: false.
    if (propertyIdentifier == PROPERTY_IDENTIFIER_OUT_OF_SERVICE &&
        (objectType == OBJECT_TYPE_ANALOG_INPUT ||
         objectType == OBJECT_TYPE_BINARY_INPUT ||
         objectType == OBJECT_TYPE_MULTI_STATE_INPUT ||
         objectType == OBJECT_TYPE_ANALOG_OUTPUT ||
         objectType == OBJECT_TYPE_BINARY_OUTPUT ||
         objectType == OBJECT_TYPE_MULTI_STATE_OUTPUT ||
         objectType == OBJECT_TYPE_NETWORK_PORT)) {
        *value = false;
        return true;
    }
    return false;
}

// OCTET STRING - the Network Port's BACnet/IP addressing. The stack cannot know
// the host's IP, so the application must supply IP_Address and IP_Subnet_Mask
// (and IP_Default_Gateway). Each is four octets. The stack also reads IP_Address
// (with BACnet_IP_UDP_Port) to build the port's six-octet MAC_Address.
bool GetPropertyOctetString(const uint32_t deviceInstance, const uint16_t objectType,
                            const uint32_t objectInstance, const uint32_t propertyIdentifier,
                            uint8_t* value, uint32_t* valueElementCount,
                            const uint32_t maxElementCount, const bool useArrayIndex,
                            const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    (void)errorCode; // declines without naming an error (see the section 3 header)
    if (deviceInstance != g_deviceInstance ||
        objectType != OBJECT_TYPE_NETWORK_PORT ||
        objectInstance != NETWORK_PORT_INSTANCE ||
        maxElementCount < 4) {
        return false;
    }
    const uint8_t* source = NULL;
    switch (propertyIdentifier) {
        case PROPERTY_IDENTIFIER_IP_ADDRESS:         source = g_ipAddress; break;
        case PROPERTY_IDENTIFIER_IP_SUBNET_MASK:     source = g_ipSubnetMask; break;
        case PROPERTY_IDENTIFIER_IP_DEFAULT_GATEWAY: source = g_ipDefaultGateway; break;
        default: return false;
    }
    memcpy(value, source, 4);
    *valueElementCount = 4;
    return true;
}

// Small helper: copy a C string into the stack's character-string buffer and
// set the element count + encoding. Returns true (so callers can `return`).
static bool ReturnCharacterString(const char* text, char* value,
                                  uint32_t* valueElementCount,
                                  const uint32_t maxElementCount,
                                  uint8_t* encodingType) {
    uint32_t length = (uint32_t)strlen(text);
    // The stack holds at most maxElementCount - 1 octets: a string that fills the
    // whole buffer is refused, so cut it one octet shorter.
    if (maxElementCount > 0 && length >= maxElementCount) {
        // Truncate SILENTLY to fit the stack's buffer. maxElementCount is
        // MAX_CHARACTER_STRING_SIZE (256 in this build), and our longest string
        // (DEVICE_DESCRIPTION) fits with room to spare - so this never trips
        // here. But if you build with STACK_OPTION_TARGET_EMBEDDED, that limit drops to
        // 64, and a long Object_Name or Description would be clipped mid-word
        // with nothing on the wire or console to tell you. If you lengthen any
        // served string, check it against MAX_CHARACTER_STRING_SIZE for your
        // target, or make this truncation loud.
        length = maxElementCount - 1;
    }
    memcpy(value, text, length);
    *valueElementCount = length;
    *encodingType = CHARACTER_STRING_ENCODING_UTF8;
    return true;
}

// CHARACTER STRING - Object_Name for each object, and the device Description.
bool GetPropertyCharString(const uint32_t deviceInstance, const uint16_t objectType,
                           const uint32_t objectInstance, const uint32_t propertyIdentifier,
                           char* value, uint32_t* valueElementCount,
                           const uint32_t maxElementCount, uint8_t* encodingType,
                           const bool useArrayIndex, const uint32_t propertyArrayIndex,
                           uint32_t* errorCode) {
    if (deviceInstance != g_deviceInstance) {
        return false;
    }

    // State_Text (optional) - one label per state of the Multi-State Input. It is
    // a BACnet array, so the stack asks for one element at a time by index
    // (1..Number_Of_States). Present_Value 1 -> "On", 2 -> "Off", 3 -> "Auto".
    if (objectType == OBJECT_TYPE_MULTI_STATE_INPUT &&
        objectInstance == MULTI_STATE_INPUT_INSTANCE &&
        propertyIdentifier == PROPERTY_IDENTIFIER_STATE_TEXT && useArrayIndex) {
        static const char* const stateText[] = { "On", "Off", "Auto" };
        if (propertyArrayIndex >= 1 && propertyArrayIndex <= MULTI_STATE_INPUT_NUMBER_OF_STATES) {
            return ReturnCharacterString(stateText[propertyArrayIndex - 1], value,
                                         valueElementCount, maxElementCount, encodingType);
        }
        // The one place in this file where naming an error is clearly right: the
        // client asked for State_Text[n] and this object has no element n. That
        // is not "no opinion" - it is a wrong read, and the spec has a code for
        // it. Without this the client would silently receive an empty string.
        *errorCode = ERROR_CODE_INVALID_ARRAY_INDEX;
        return false;
    }

    // Object_Name - the colour name for each object.
    if (propertyIdentifier == PROPERTY_IDENTIFIER_OBJECT_NAME) {
        if (objectType == OBJECT_TYPE_DEVICE && objectInstance == g_deviceInstance) {
            return ReturnCharacterString(g_deviceName, value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_ANALOG_INPUT && objectInstance == ANALOG_INPUT_INSTANCE) {
            return ReturnCharacterString("Bronze", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_BINARY_INPUT && objectInstance == BINARY_INPUT_INSTANCE) {
            return ReturnCharacterString("Emerald", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_MULTI_STATE_INPUT && objectInstance == MULTI_STATE_INPUT_INSTANCE) {
            return ReturnCharacterString("Hot Pink", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_ANALOG_OUTPUT && objectInstance == ANALOG_OUTPUT_INSTANCE) {
            return ReturnCharacterString("Chartreuse", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_BINARY_OUTPUT && objectInstance == BINARY_OUTPUT_INSTANCE) {
            return ReturnCharacterString("Fuchsia", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_MULTI_STATE_OUTPUT && objectInstance == MULTI_STATE_OUTPUT_INSTANCE) {
            return ReturnCharacterString("Indigo", value, valueElementCount, maxElementCount, encodingType);
        }
        if (objectType == OBJECT_TYPE_NETWORK_PORT && objectInstance == NETWORK_PORT_INSTANCE) {
            return ReturnCharacterString("Vermilion", value, valueElementCount, maxElementCount, encodingType);
        }
    }

    // The remaining strings are all on the Device object - its identity, read
    // by clients and used to populate the device's I-Am / object list.
    if (objectType == OBJECT_TYPE_DEVICE && objectInstance == g_deviceInstance) {
        switch (propertyIdentifier) {
            case PROPERTY_IDENTIFIER_DESCRIPTION:
                return ReturnCharacterString(DEVICE_DESCRIPTION, value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_VENDOR_NAME:
                return ReturnCharacterString(VENDOR_NAME, value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_MODEL_NAME:
                return ReturnCharacterString(MODEL_NAME, value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_FIRMWARE_REVISION:
                return ReturnCharacterString(g_firmwareRevision.c_str(), value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_APPLICATION_SOFTWARE_VERSION:
                return ReturnCharacterString(APP_VERSION, value, valueElementCount, maxElementCount, encodingType);
            default:
                break;
        }
    }

    return false;
}

// -----------------------------------------------------------------------------
// 4. Property Set callbacks: accept a client's WriteProperty (DS-WP-B)
//    https://bacnetstack.com/documentation/api-reference/property-callbacks/
//    https://bacnetstack.com/documentation/bibbs/ds-wp-b/
//
// The stack calls these when a client sends WriteProperty to a commandable
// output's Present_Value. The value arrives already decoded into the matching
// data type, together with the priority (1..16) the client wrote at. We store it
// in the object's Priority_Array; the stack recomputes Present_Value from the
// array on the next read. A WriteProperty of NULL relinquishes a slot and arrives
// through SetPropertyNull instead.
//
// Return true when we accept the write; return false (optionally setting
// *errorCode) to reject it, and the stack answers with a BACnet Error-PDU.
// -----------------------------------------------------------------------------

// REAL write - Analog Output 1 (Chartreuse) Present_Value.
bool SetPropertyReal(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     const float value, const bool useArrayIndex,
                     const uint32_t propertyArrayIndex, const uint8_t priority,
                     uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    (void)errorCode;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && objectType == OBJECT_TYPE_ANALOG_OUTPUT &&
        propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        // An Analog Output accepts any REAL here. A real device that models the
        // optional Min_Pres_Value / Max_Pres_Value properties would reject an
        // out-of-band value with value-out-of-range, exactly as the Binary and
        // Multi-State Output setters below do for their fixed ranges:
        //     if (value < g_min || value > g_max) {
        //         *errorCode = ERROR_CODE_VALUE_OUT_OF_RANGE; return false;
        //     }
        CommandWrite(c, priority, (double)value);
        printf("WriteProperty: Analog Output %u (Chartreuse) <- %.2f @ priority %u\n",
               objectInstance, value, EffectivePriority(priority));
        return true;
    }
    return false;
}

// ENUMERATED write - Binary Output 1 (Fuchsia) Present_Value (0/1).
bool SetPropertyEnumerated(const uint32_t deviceInstance, const uint16_t objectType,
                           const uint32_t objectInstance, const uint32_t propertyIdentifier,
                           const uint32_t value, const bool useArrayIndex,
                           const uint32_t propertyArrayIndex, const uint8_t priority,
                           uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && objectType == OBJECT_TYPE_BINARY_OUTPUT &&
        propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        // A Binary Output's Present_Value is 0 (inactive) or 1 (active). Reject
        // anything else with value-out-of-range - validating the written value is
        // part of being a conformant DS-WP-B device.
        if (value > 1) {
            *errorCode = ERROR_CODE_VALUE_OUT_OF_RANGE;
            return false;
        }
        CommandWrite(c, priority, (double)value);
        printf("WriteProperty: Binary Output %u (Fuchsia) <- %s @ priority %u\n",
               objectInstance, value ? "active" : "inactive", EffectivePriority(priority));
        return true;
    }
    return false;
}

// UNSIGNED write - Multi-State Output 1 (Indigo) Present_Value (state 1..3).
bool SetPropertyUnsignedInteger(const uint32_t deviceInstance, const uint16_t objectType,
                                const uint32_t objectInstance, const uint32_t propertyIdentifier,
                                const uint32_t value, const bool useArrayIndex,
                                const uint32_t propertyArrayIndex, const uint8_t priority,
                                uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && objectType == OBJECT_TYPE_MULTI_STATE_OUTPUT &&
        propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        // A Multi-State Output's Present_Value is a state number in 1..Number_Of_States.
        // Reject anything outside that range with value-out-of-range.
        if (value < 1 || value > MULTI_STATE_OUTPUT_NUMBER_OF_STATES) {
            *errorCode = ERROR_CODE_VALUE_OUT_OF_RANGE;
            return false;
        }
        CommandWrite(c, priority, (double)value);
        printf("WriteProperty: Multi-State Output %u (Indigo) <- state %u @ priority %u\n",
               objectInstance, value, EffectivePriority(priority));
        return true;
    }
    return false;
}

// NULL write - relinquish a commandable output's Present_Value at a priority. The
// stack routes a WriteProperty of NULL here (one callback for every data type).
bool SetPropertyNull(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     const bool useArrayIndex, const uint32_t propertyArrayIndex,
                     const uint8_t priority, uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    (void)errorCode;
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    Commandable* c = GetCommandable(objectType, objectInstance);
    if (c != NULL && propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        CommandRelinquish(c, priority);
        printf("WriteProperty: relinquished %s %u @ priority %u\n",
               objectType == OBJECT_TYPE_ANALOG_OUTPUT ? "Analog Output" :
               objectType == OBJECT_TYPE_BINARY_OUTPUT ? "Binary Output" :
               "Multi-State Output",
               objectInstance, EffectivePriority(priority));
        return true;
    }
    return false;
}

// -----------------------------------------------------------------------------
// 5. DeviceCommunicationControl: a management station silences and resumes the
//    device (DM-DCC-B, which this example supports but B-BBMD does not require)
//    https://bacnetstack.com/documentation/using-the-stack/device-communication-control/
//    https://bacnetstack.com/documentation/bibbs/dm-dcc-b/
//
// A management station sends DeviceCommunicationControl to tell a device to stop
// or resume initiating messages - useful to quiet a noisy device during
// commissioning. The CAS BACnet Stack runs the enable/disable state machine (and
// the optional re-enable timer); this callback checks the optional password and
// tells the application what was asked.
//
// Return true to accept. On a false return, set *errorCode to the error you
// mean, on every path. If you leave it unset, the request is answered
// SECURITY / password-failure (the stack presets that code). The stack sends
// optional-functionality-not-supported and service-request-denied as SERVICES
// errors, and any other code as SECURITY / password-failure. This differs from
// the SetProperty* callbacks, which fall back to write-access-denied.
// -----------------------------------------------------------------------------

// The password check both DeviceCommunicationControl and ReinitializeDevice
// (section 6) use. A device with no configured password (DCC_PASSWORD == "")
// accepts any request. The stack hands over the password with its length; compare the length
// first, then the bytes - never strcmp a BACnet CharacterString, which may
// legitimately contain a NUL. The byte loop does not stop at the first wrong
// byte, but do not read it as a security measure: the password crosses the wire
// in PLAINTEXT, so it is a guard against accidents, not a security boundary. If
// you need real protection, use BACnet/SC.
static bool PasswordAccepted(const char* password, uint32_t passwordLength) {
    const uint32_t requiredLength = (uint32_t)strlen(DCC_PASSWORD);
    if (requiredLength == 0) {
        return true; // no password required
    }
    if (password == NULL || passwordLength != requiredLength) {
        return false;
    }
    unsigned diff = 0;
    for (uint32_t i = 0; i < requiredLength; ++i) {
        diff |= (unsigned)((unsigned char)password[i] ^ (unsigned char)DCC_PASSWORD[i]);
    }
    return diff == 0;
}

// DeviceCommunicationControl (DM-DCC-B).
//
//   enableDisable: 0 = enable (resume), 1 = disable (stop initiating AND
//                  responding), 2 = disable-initiation (keep responding).
//   useTimeDuration/timeDuration: if set, the device auto-re-enables after
//                  timeDuration minutes. The stack handles that timer.
//
// NOTE (Protocol_Revision >= 20): the plain "disable" value (1) is DEPRECATED.
// Even if this callback accepts it, the stack rejects the request with
// service-request-denied - the standard now expects "disable-initiation" (2)
// (the device keeps answering reads but stops initiating). So at revision 30
// only enable (0) and disable-initiation (2) actually take effect.
bool DeviceCommunicationControl(const uint32_t deviceInstance, const uint8_t enableDisable,
                                const char* password, const uint8_t passwordLength,
                                const bool useTimeDuration, const uint16_t timeDuration,
                                uint32_t* errorCode) {
    if (deviceInstance != g_deviceInstance) {
        // Not our device. Set *errorCode on every false return (section 5 header).
        *errorCode = ERROR_CODE_OPTIONAL_FUNCTIONALITY_NOT_SUPPORTED;
        return false;
    }
    // On a mismatch, password-failure: the stack pairs that code with Error Class
    // SECURITY (clause 16.1.1.3.1).
    if (!PasswordAccepted(password, passwordLength)) {
        printf("DeviceCommunicationControl: REJECTED (password failure)\n");
        *errorCode = ERROR_CODE_PASSWORD_FAILURE;
        return false;
    }

    // NOTE: the stack applies the deprecation rule AFTER this callback. For the
    // deprecated plain "disable" (1) at Protocol_Revision >= 20 it overrides our
    // acceptance and answers service-request-denied - so the line we print for
    // that case reflects the request received, not a state the device entered.
    const char* action = (enableDisable == DCC_ENABLE) ? "enable (resume communication)" :
                         (enableDisable == DCC_DISABLE) ? "disable (1) - DEPRECATED, the stack will reject this" :
                         (enableDisable == DCC_DISABLE_INITIATION) ? "disable-initiation (keep responding)" :
                         "unknown";
    if (useTimeDuration) {
        printf("DeviceCommunicationControl: %s for %u minute(s)\n", action, timeDuration);
    } else {
        printf("DeviceCommunicationControl: %s (indefinitely)\n", action);
    }
    // Accept. Nothing to write to *errorCode on the success path.
    return true;
}

// -----------------------------------------------------------------------------
// 6. ReinitializeDevice: makes a written Broadcast Distribution Table effective
//    https://bacnetstack.com/documentation/using-the-stack/reinitialize-device/
//
// A BBMD's BBMD_Broadcast_Distribution_Table is writable, and cl. 12.56.38 says
// "A value written to this property shall become effective when the device
// receives a ReinitializeDevice service request with a 'Reinitialized State of
// Device' of ACTIVATE_CHANGES or WARMSTART" (BBMD_Accept_FD_Registrations,
// cl. 12.56.39, the same). So a B-BBMD has to execute ReinitializeDevice for
// those two states, even though no Annex L.7 BIBB names DM-RD-B.
//
// The stack calls this BEFORE it activates its own pending Network Port changes
// and does that itself when we return true; this example holds no state of its
// own to apply. The process is not restarted: "warm start" here means "apply
// the pending changes". Other states (COLDSTART, the backup/restore ones) are
// refused. The password is the DeviceCommunicationControl one (DCC_PASSWORD,
// checked by PasswordAccepted() in section 5). Set *errorCode on every false
// return: left unset, the stack answers SERVICES / service-request-denied.
//
// The application does NOT call BACnetStack_ActivateNetworkPortPendingChanges
// here: that export is for the host to activate its OWN start-up
// configuration, it runs the same pass this ReinitializeDevice is about to, and
// its contract says not to call it from inside a stack callback.
//
// A written BBMD_Accept_FD_Registrations waits for this: write it
// FALSE and registrations are still accepted until ACTIVATE_CHANGES. The stack
// refuses that write (Abort) if no ReinitializeDevice callback is registered,
// because nothing could ever activate it. A written BBMD_Broadcast_Distribution_Table
// waits for it the same way (cl. 12.56.38): Changes_Pending reads TRUE and the
// old table stays in force until ACTIVATE_CHANGES or WARMSTART. The Wire Tests
// check both.
// -----------------------------------------------------------------------------
bool ReinitializeDevice(const uint32_t deviceInstance, const uint32_t reinitializedState,
                        const char* password, const uint32_t passwordLength, uint32_t* errorCode) {
    if (deviceInstance != g_deviceInstance) {
        *errorCode = ERROR_CODE_OPTIONAL_FUNCTIONALITY_NOT_SUPPORTED;
        return false;
    }
    if (!PasswordAccepted(password, passwordLength)) {
        printf("ReinitializeDevice: REJECTED (password failure)\n");
        *errorCode = ERROR_CODE_PASSWORD_FAILURE;
        return false;
    }
    if (reinitializedState != REINITIALIZE_STATE_ACTIVATE_CHANGES &&
        reinitializedState != REINITIALIZE_STATE_WARMSTART) {
        printf("ReinitializeDevice: state %u not supported (only WARMSTART and ACTIVATE_CHANGES).\n",
               reinitializedState);
        *errorCode = ERROR_CODE_OPTIONAL_FUNCTIONALITY_NOT_SUPPORTED;
        return false;
    }
    printf("ReinitializeDevice %s: the stack activates the pending Network Port changes.\n",
           reinitializedState == REINITIALIZE_STATE_WARMSTART ? "WARMSTART" : "ACTIVATE_CHANGES");
    return true;
}

// -----------------------------------------------------------------------------
// 7. SetUpBbmd(): make Network Port 1 a BBMD (NM-BBMDC-B)
//    https://bacnetstack.com/documentation/data-links/bacnet-ip/bbmd/
//    https://bacnetstack.com/documentation/api-reference/bbmd/
//
// Called from main() unless --no-bbmd was given. Returns false (after printing
// why) if the stack refused any step; main() then exits non-zero.
// -----------------------------------------------------------------------------
static bool SetUpBbmd() {
    // The stack owns the BBMD machinery: it forwards local broadcasts to every BDT
    // peer as a Forwarded-NPDU, re-broadcasts what arrives from peers, answers
    // Read-Broadcast-Distribution-Table / Read-Foreign-Device-Table, and adds,
    // ages out, and removes FDT entries as foreign devices register and expire.
    // Our job is only to build the table and then hand the port over.
    //
    // ORDER MATTERS, AND IT IS THE OPPOSITE OF WHAT YOU MIGHT EXPECT. Build the
    // WHOLE BDT *first*, then call SetBBMD last. SetBBMD looks through the BDT for
    // the host device's own entry and fails outright if it is not already there:
    //     Error: Broadcast Distribution Table is not configured with host device entry
    //     Error: Failed to UpdateHostBDTIndex, aborting BBMD setup
    // The stack does NOT add the self-entry for you.
    //
    // A BDT entry is an IP + a broadcast-distribution mask. The mask chooses HOW
    // that peer delivers what we send it:
    //   255.255.255.255 = "two-hop": we unicast to the peer, and the peer
    //                     re-broadcasts onto its own subnet. This is the normal,
    //                     router-friendly choice and what we use for peers here.
    //   <the peer's real subnet mask> = "one-hop": we send a directed broadcast
    //                     straight onto the peer's subnet. It needs the intervening
    //                     routers to forward directed broadcasts, which most are
    //                     configured not to do.
    //
    // A BDT entry's address is a 6-octet BACnet/IP ("B/IP") address: the 4 IP
    // octets followed by the 2-octet UDP port, most-significant byte first - NOT
    // the bare 4-octet IP. Same 6-octet layout the Network Port's MAC_Address uses.
    //
    // AddBDTEntry takes a leading networkPortInstance so a multi-port device can
    // target the specific IPv4 Network Port whose table is being built; a single
    // -port example like this one always passes NETWORK_PORT_INSTANCE.
    //
    // The lengths are exact, not maximums: the address must be 6 and the mask 4.
    // AddBDTEntry refuses any other length (it returns false and adds nothing),
    // so a bare 4-octet IP fails at the call below, not later. Build the 6-octet
    // address with MakeBip below rather than passing a raw IP and a length.
    struct BipAddress { uint8_t octet[6]; };
    struct MakeBip {
        static BipAddress From(const uint8_t ip[4], uint16_t udpPort) {
            BipAddress a;
            memcpy(a.octet, ip, 4);
            a.octet[4] = (uint8_t)(udpPort >> 8);   // port, high byte first
            a.octet[5] = (uint8_t)(udpPort & 0xFF);
            return a;
        }
    };

    // 1) OUR OWN entry, first - per Annex J.4.3.2 a BBMD's BDT includes itself
    //    ("one entry for the address of the BBMD for the local IP subnet"), and as
    //    above the stack requires it before SetBBMD will succeed. The stack finds
    //    it by reading this Network Port's IP_Address + BACnet_IP_UDP_Port (via our
    //    Get callbacks) and looking for a BDT entry with that exact B/IP address -
    //    so the port here must be the port we are actually listening on.
    //
    //    ITS MASK MATTERS MORE THAN IT LOOKS. The stack reads its OWN entry's mask to
    //    decide how a Forwarded-NPDU from a peer arrived (Annex J.4.5): all 1's means
    //    "a peer unicast it to me" (two-hop), so the BBMD re-broadcasts it onto this
    //    subnet; anything else means "it arrived as a directed broadcast", so every
    //    device here already has it and the BBMD does NOT re-broadcast. Peers that
    //    list this BBMD two-hop must therefore see all 1's here too - J.4.3.2: "The
    //    broadcast distribution masks referring to the same IP subnet shall be
    //    identical in each BDT." Two-hop is the default; to use one-hop for this
    //    subnet, list this device's own address with --bdt and the subnet mask.
    uint8_t hostMask[4];
    memcpy(hostMask, TWO_HOP_DISTRIBUTION_MASK, 4);
    for (size_t entryIndex = 0; entryIndex < g_bdtCommandLineEntries.size(); ++entryIndex) {
        const BdtCommandLineEntry& entry = g_bdtCommandLineEntries[entryIndex];
        if (memcmp(entry.ipAddress, g_ipAddress, 4) == 0 && entry.udpPort == g_bacnetIpUdpPort) {
            memcpy(hostMask, entry.distributionMask, 4);
        }
    }
    const BipAddress hostBip = MakeBip::From(g_ipAddress, g_bacnetIpUdpPort);
    if (!BACnetStack_AddBDTEntry(NETWORK_PORT_INSTANCE, hostBip.octet, sizeof(hostBip.octet), hostMask, 4)) {
        printf("Error: Failed to add this device's own BDT entry (%u.%u.%u.%u:%u).\n",
               g_ipAddress[0], g_ipAddress[1], g_ipAddress[2], g_ipAddress[3], g_bacnetIpUdpPort);
        return false;
    }
    uint16_t bdtEntryCount = 1;

    // 2) The PEER BBMDs - one per remote subnet we want broadcasts to reach, from
    //    the --bdt options (main() parsed them). A real product would load this
    //    table from its own configuration store the same way.
    //
    //    Over BACnet, Annex J.4.4 says the BDT "shall be supplied by writing to the
    //    BBMD_Broadcast_Distribution_Table property of the Network Port Object" -
    //    i.e. WriteProperty, NOT the Write-Broadcast-Distribution-Table BVLL message:
    //    J.4.4.2 requires every B/IP device to answer that message with a BVLC-Result
    //    of X'0010' (NAK), and the stack does. The stack makes that property writable
    //    on its own (cl. 12.56.38 requires it), so a client can replace this table at
    //    run time, then send ReinitializeDevice ACTIVATE_CHANGES to make it effective
    //    (cl. 12.56.38; see section 6). The replacement must keep this
    //    device's own entry, or the stack refuses it (value-out-of-range).
    for (size_t entryIndex = 0; entryIndex < g_bdtCommandLineEntries.size(); ++entryIndex) {
        const BdtCommandLineEntry& entry = g_bdtCommandLineEntries[entryIndex];
        if (memcmp(entry.ipAddress, g_ipAddress, 4) == 0 && entry.udpPort == g_bacnetIpUdpPort) {
            continue; // this device's own entry - already added above
        }
        const BipAddress peerBip = MakeBip::From(entry.ipAddress, entry.udpPort);
        if (!BACnetStack_AddBDTEntry(NETWORK_PORT_INSTANCE, peerBip.octet, sizeof(peerBip.octet), entry.distributionMask, 4)) {
            printf("Error: Failed to add the BDT entry for peer BBMD %u.%u.%u.%u:%u.\n",
                   entry.ipAddress[0], entry.ipAddress[1], entry.ipAddress[2], entry.ipAddress[3],
                   entry.udpPort);
            return false;
        }
        ++bdtEntryCount;
    }

    // 3) Now hand the port over - say WHICH Network Port performs the BBMD
    //    function. A device can have several ports; the BBMD function belongs to a
    //    specific BACnet/IP one. This must come AFTER the BDT is populated.
    if (!BACnetStack_SetBBMD(g_deviceInstance, NETWORK_PORT_INSTANCE)) {
        printf("Error: Failed to make Network Port 1 (Vermilion) a BBMD.\n");
        return false;
    }

    // SetBBMD also does the two things a client needs to SEE that this port is a
    // BBMD: BACnet_IP_Mode reads `bbmd`, and the three BBMD
    // properties - BBMD_Broadcast_Distribution_Table, BBMD_Foreign_Device_Table
    // and BBMD_Accept_FD_Registrations - are enabled, so ReadProperty and
    // WriteProperty reach them. They are optional on a Network Port in general
    // but required on a BBMD (Table 12-71.3, cl. 12.56.38-40); no
    // SetPropertyEnabled call is needed for them.

    // Print the BDT the stack is actually holding, read back through the stack's
    // own getter rather than from the --bdt list - so what you see is what the BBMD
    // will really use. Entry [0] is this device itself.
    printf("FYI: this device is a BBMD. Broadcast Distribution Table:\n");
    // Iterate exactly the entries we added (our own + the peers). Do NOT probe
    // upwards until GetBDTEntry fails: an out-of-range index is a real error to
    // the stack and it logs one, so a probe loop prints a spurious error at the
    // end of an otherwise healthy start-up.
    //
    // GetBDTEntry returns the number of bytes written to ipAddress (always 6 on
    // success), or 0 on failure (out-of-range index, a NULL pointer, a wrong
    // length, or a networkPortInstance that does not match any claimed IPv4
    // Network Port). Compare the result to 0.
    for (uint16_t i = 0; i < bdtEntryCount; ++i) {
        uint8_t bip[6] = { 0, 0, 0, 0, 0, 0 }; // 6 octets: IP[4] + UDP port[2]
        uint8_t mask[4] = { 0, 0, 0, 0 };
        if (BACnetStack_GetBDTEntry(NETWORK_PORT_INSTANCE, i, bip, sizeof(bip), mask, sizeof(mask)) == 0) {
            printf("      [%u] <could not be read back>\n", i);
            continue;
        }
        const uint16_t peerPort = (uint16_t)((bip[4] << 8) | bip[5]);
        printf("      [%u] %u.%u.%u.%u:%u  mask %u.%u.%u.%u%s\n", i,
               bip[0], bip[1], bip[2], bip[3], peerPort,
               mask[0], mask[1], mask[2], mask[3],
               (i == 0) ? "   <- this device" : "");
    }
    printf("      (the Foreign Device Table starts empty and fills in as remote\n"
           "       devices send Register-Foreign-Device to this BBMD.)\n");
    return true;
}

// -----------------------------------------------------------------------------
// 8. main(): load the stack, create the device and its objects, make it a BBMD,
//    then run it
// -----------------------------------------------------------------------------
int main(int argc, char** argv) {
    // Show printf output immediately, even when stdout is piped to a file.
    setvbuf(stdout, NULL, _IONBF, 0);

    // --- Load the CAS BACnet Stack -------------------------------------------
    // Required in every link mode (source/static/DLL) before any other
    // BACnetStack_* call - see CASBACnetStackAdapter.h. In DLL mode this is the
    // step that actually resolves the symbols; skipping it there is a null-pointer
    // call, not a silent no-op, so it comes before even --version (which calls
    // BACnetStack_GetAPIMajorVersion() to print the linked stack's version).
    if (!LoadBACnetFunctions()) {
        fprintf(stderr, "Error: failed to load the CAS BACnet Stack: %s\n",
                CASBACnetStackAdapter_LastError());
        return 1;
    }

    // Firmware_Revision is the stack's version (Application_Software_Version is
    // APP_VERSION). Set it after LoadBACnetFunctions(), which loads these getters.
    {
        char buf[32];
        snprintf(buf, sizeof(buf), "%u.%u.%u.%u",
                 BACnetStack_GetAPIMajorVersion(), BACnetStack_GetAPIMinorVersion(),
                 BACnetStack_GetAPIPatchVersion(), BACnetStack_GetAPIBuildVersion());
        g_firmwareRevision = buf;
    }

    // --- Command line + version --------------------------------------------
    // --help / --version print and exit, so handle them before we bind a socket
    // or touch the stack.
    // The help lists only the options this example reads: no --dcc-password (the
    // DeviceCommunicationControl / ReinitializeDevice password is DCC_PASSWORD in
    // this file, not a command-line option), and --deviceName (read below).
    if (CASExampleHelper::HandleHelpAndVersionArgs(argc, argv, APP_NAME, APP_VERSION,
                                                   false,   // no --dcc-password
                                                   true)) { // --deviceName
        // The shared helper prints the options every example has; these two are
        // this example's own.
        for (int argumentIndex = 1; argumentIndex < argc; ++argumentIndex) {
            if (strcmp(argv[argumentIndex], "--version") == 0) {
                return 0;
            }
        }
        printf("B-BBMD options:\n");
        printf("  --bdt <ip>[:<port>][/<mask>]\n");
        printf("                    A peer BBMD for the Broadcast Distribution Table. Repeat it\n");
        printf("                    once per peer. Port defaults to 47808; mask defaults to\n");
        printf("                    255.255.255.255 (two-hop). This device's own entry is added\n");
        printf("                    for you (two-hop), unless you list its address yourself.\n");
        printf("  --no-bbmd         Start as a plain BACnet/IP device, not a BBMD.\n");
        return 0;
    }
    const uint16_t port = CASExampleHelper::ParsePortArg(argc, argv, 47808);
    g_deviceInstance = CASExampleHelper::ParseDeviceIdArg(argc, argv, g_deviceInstance);
    g_deviceName = CASExampleHelper::ParseDeviceNameArg(argc, argv, DEVICE_NAME);
    CASExampleHelper::ParseXmlLogArg(argc, argv); // --xml: dump every RX/TX frame as XML instead of one line (off by default)
    for (int argumentIndex = 1; argumentIndex < argc; ++argumentIndex) {
        if (strcmp(argv[argumentIndex], "--no-bbmd") == 0) {
            g_isBbmd = false;
        } else if (strcmp(argv[argumentIndex], "--bdt") == 0) {
            BdtCommandLineEntry entry;
            if (argumentIndex + 1 >= argc || !ParseBdtArgument(argv[argumentIndex + 1], &entry)) {
                printf("Error: --bdt expects <ip>[:<port>][/<mask>], e.g. 192.168.2.10:47808/255.255.255.255\n");
                return 1;
            }
            g_bdtCommandLineEntries.push_back(entry);
            ++argumentIndex;
        }
    }
    if (!g_isBbmd && !g_bdtCommandLineEntries.empty()) {
        printf("Error: --bdt has no effect with --no-bbmd (a plain BACnet/IP device has no BDT).\n");
        return 1;
    }
    CASExampleHelper::PrintVersion(APP_NAME, APP_VERSION);

    // --- Bind the BACnet/IP socket -----------------------------------------
    if (!CASExampleHelper::SetupUDP(port)) {
        return 1;
    }

    // Capture the BACnet/IP addressing the Network Port object will report.
    g_bacnetIpUdpPort = port;
    if (!CASExampleHelper::GetLocalIPv4(g_ipAddress, g_ipSubnetMask)) {
        printf("FYI: could not read a local IPv4 address; Network Port IP_Address "
               "will report 0.0.0.0.\n");
    }

    // --- Register callbacks -------------------------------------------------
    // Tell the helper which Network Port object owns the socket it just bound.
    // The stack identifies a link by its Network Port INSTANCE, so the transport
    // callbacks (and the start-up I-Am) have to name the one added below.
    CASExampleHelper::SetNetworkPortInstance(NETWORK_PORT_INSTANCE);
    // The transport + time callbacks are shared boilerplate.
    CASExampleHelper::RegisterCommonCallbacks();
    // The property callbacks are specific to this example (sections 3 and 4).
    // https://bacnetstack.com/documentation/api-reference/property-callbacks/
    BACnetStack_RegisterCallbackGetPropertyReal(GetPropertyReal);
    BACnetStack_RegisterCallbackGetPropertyEnumerated(GetPropertyEnumerated);
    BACnetStack_RegisterCallbackGetPropertyUnsignedInteger(GetPropertyUnsignedInteger);
    BACnetStack_RegisterCallbackGetPropertyCharacterString(GetPropertyCharString);
    BACnetStack_RegisterCallbackGetPropertyBool(GetPropertyBool);
    BACnetStack_RegisterCallbackGetPropertyOctetString(GetPropertyOctetString);
    // The "set" callbacks accept WriteProperty (DS-WP-B) to the commandable
    // outputs. One callback per written data type, plus the NULL callback that
    // relinquishes a priority slot.
    BACnetStack_RegisterCallbackSetPropertyReal(SetPropertyReal);
    BACnetStack_RegisterCallbackSetPropertyEnumerated(SetPropertyEnumerated);
    BACnetStack_RegisterCallbackSetPropertyUnsignedInteger(SetPropertyUnsignedInteger);
    BACnetStack_RegisterCallbackSetPropertyNull(SetPropertyNull);
    // The DeviceCommunicationControl callback adds DM-DCC-B (section 5).
    BACnetStack_RegisterCallbackDeviceCommunicationControl(DeviceCommunicationControl);
    // ReinitializeDevice ACTIVATE_CHANGES / WARMSTART makes a written BDT effective
    // (cl. 12.56.38; section 6).
    BACnetStack_RegisterCallbackReinitializeDevice(ReinitializeDevice);

    // --- Create the device --------------------------------------------------
    if (!BACnetStack_AddDevice(g_deviceInstance)) {
        printf("Error: Failed to add the Device %u.\n", g_deviceInstance);
        return 1;
    }

    // Enable the services this device executes: ReadProperty (DS-RP-B) and
    // WriteProperty (DS-WP-B), which B-BBMD requires; DeviceCommunicationControl
    // (DM-DCC-B), which this example adds; and ReinitializeDevice, which makes a
    // written BDT effective (section 6). We set them explicitly to make the
    // profile requirements obvious.
    //
    // We deliberately do NOT enable ReadPropertyMultiple, SubscribeCOV, or any
    // alarm/event service: a Broadcast Management Device does not require them,
    // so a faithful B-BBMD example leaves them off.
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_READ_PROPERTY, true)) {
        printf("Error: Failed to enable the ReadProperty service.\n");
        return 1;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_WRITE_PROPERTY, true)) {
        printf("Error: Failed to enable the WriteProperty service.\n");
        return 1;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_DEVICE_COMMUNICATION_CONTROL, true)) {
        printf("Error: Failed to enable the DeviceCommunicationControl service.\n");
        return 1;
    }
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_REINITIALIZE_DEVICE, true)) {
        printf("Error: Failed to enable the ReinitializeDevice service.\n");
        return 1;
    }

    // Discovery: Who-Is/I-Am (DM-DDB-B) and Who-Has/I-Have (DM-DOB-B).
    //
    // These need enabling even though the device already ANSWERS them. The
    // stack's service defaults are whoIs + whoHas + readProperty only - iAm and
    // iHave are left FALSE. Who-Is is answered and the start-up I-Am is sent
    // regardless, because neither is gated on the bit; but
    // Protocol_Services_Supported is built from those same settings, so
    // without these calls the device DOES I-Am and I-Have while telling every
    // client it supports neither. The README claims DM-DDB-B and DM-DOB-B; this
    // is what makes the claim true on the wire.
    if (!BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_WHO_IS, true) ||
        !BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_I_AM, true) ||
        !BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_WHO_HAS, true) ||
        !BACnetStack_SetServiceEnabled(g_deviceInstance, SERVICE_I_HAVE, true)) {
        printf("Error: Failed to enable the discovery services (Who-Is/I-Am, Who-Has/I-Have).\n");
        return 1;
    }
    // --- Add the read-only sensor objects -----------------------------------
    // Every stack setup call returns a bool; a real device should always check
    // it, so this example does too.
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_ANALOG_INPUT, ANALOG_INPUT_INSTANCE)) {
        printf("Error: Failed to add Analog Input %u (Bronze).\n", ANALOG_INPUT_INSTANCE);
        return 1;
    }
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_BINARY_INPUT, BINARY_INPUT_INSTANCE)) {
        printf("Error: Failed to add Binary Input %u (Emerald).\n", BINARY_INPUT_INSTANCE);
        return 1;
    }
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_MULTI_STATE_INPUT, MULTI_STATE_INPUT_INSTANCE)) {
        printf("Error: Failed to add Multi-State Input %u (Hot Pink).\n", MULTI_STATE_INPUT_INSTANCE);
        return 1;
    }

    // --- Add the commandable OUTPUT objects ---------------------------------
    // These accept WriteProperty. We make each one commandable below.
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_ANALOG_OUTPUT, ANALOG_OUTPUT_INSTANCE)) {
        printf("Error: Failed to add Analog Output %u (Chartreuse).\n", ANALOG_OUTPUT_INSTANCE);
        return 1;
    }
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_BINARY_OUTPUT, BINARY_OUTPUT_INSTANCE)) {
        printf("Error: Failed to add Binary Output %u (Fuchsia).\n", BINARY_OUTPUT_INSTANCE);
        return 1;
    }
    if (!BACnetStack_AddObject(g_deviceInstance, OBJECT_TYPE_MULTI_STATE_OUTPUT, MULTI_STATE_OUTPUT_INSTANCE)) {
        printf("Error: Failed to add Multi-State Output %u (Indigo).\n", MULTI_STATE_OUTPUT_INSTANCE);
        return 1;
    }

    // --- Add the Network Port object ----------------------------------------
    // https://bacnetstack.com/documentation/data-links/bacnet-ip/network-port/
    // Every BACnet device (Protocol_Revision 17+) must have at least one Network
    // Port object describing the port it talks on. This one is the BACnet/IP
    // application port; it is the lowest layer, so its reference port is "none".
    // networkNumber 0 with quality "unknown" describes a local port that has not
    // learned its network number - the right answer for a device that is not a
    // router and has not been told one.
    if (!BACnetStack_AddNetworkPortObject(
            g_deviceInstance, NETWORK_PORT_INSTANCE,
            NETWORK_PORT_NETWORK_TYPE_IPV4,
            NETWORK_PORT_PROTOCOL_LEVEL_BACNET_APPLICATION,
            0,  // networkNumber: not configured
            NETWORK_NUMBER_QUALITY_UNKNOWN,
            NETWORK_PORT_REFERENCE_PORT_NONE)) {
        printf("Error: Failed to add Network Port 1 (Vermilion).\n");
        return 1;
    }

    // --- Enable the OPTIONAL properties we choose to expose ------------------
    // The stack automatically enables an object's REQUIRED properties when the
    // object is added (AddObject / AddNetworkPortObject) - so Units, Polarity,
    // Number_Of_States, Out_Of_Service, and the Network Port's BACnet/IP
    // addressing (IP_Address, IP_Subnet_Mask, BACnet_IP_UDP_Port, ...) are
    // already enabled; our Get* callbacks just supply their values. Only
    // OPTIONAL properties need SetPropertyEnabled. State_Text is optional on a
    // Multi-State Input, so we enable it here (and serve it in GetPropertyCharString).
    //
    // The Device's Description is optional too, and it is an easy one to get
    // wrong: serving it from a Get callback is NOT enough. The stack checks
    // IsPropertyEnabled BEFORE it ever reaches the callbacks, and for an optional
    // property that check falls back to "is it required?" - which is false. So a
    // Description branch in the callback without this enable is DEAD CODE, and
    // the client reads back Error: unknown-property.
    if (!BACnetStack_SetPropertyEnabled(g_deviceInstance, OBJECT_TYPE_DEVICE,
                                        g_deviceInstance, PROPERTY_IDENTIFIER_DESCRIPTION, true)) {
        printf("Error: Failed to enable Description on the Device object.\n");
        return 1;
    }

    if (!BACnetStack_SetPropertyEnabled(g_deviceInstance, OBJECT_TYPE_MULTI_STATE_INPUT,
                                        MULTI_STATE_INPUT_INSTANCE, PROPERTY_IDENTIFIER_STATE_TEXT, true)) {
        printf("Error: Failed to enable State_Text on Multi-State Input 1 (Hot Pink).\n");
        return 1;
    }

    // --- Make the output objects commandable --------------------------------
    // A commandable object's Present_Value is resolved from a 16-slot
    // Priority_Array plus a Relinquish_Default: a WriteProperty sets a slot,
    // writing NULL relinquishes it, and the highest-priority non-null slot (or
    // Relinquish_Default) wins.
    //
    // On an Output object these calls only repeat what the stack already does.
    // They matter when you copy the pattern to a Value object (Analog, Binary or
    // Multi-State Value): there Priority_Array and Relinquish_Default are optional,
    // and the object is commandable only once both are enabled - so enable them on
    // the exact type AND instance you mean. TUTORIAL.md "What each object type
    // needs you to serve" lists what a commandable object needs; more:
    // https://bacnetstack.com/documentation/using-the-stack/serving-property-values/
    struct CommandableObject { uint16_t type; uint32_t instance; };
    const CommandableObject outputs[] = {
        { OBJECT_TYPE_ANALOG_OUTPUT,      ANALOG_OUTPUT_INSTANCE },
        { OBJECT_TYPE_BINARY_OUTPUT,      BINARY_OUTPUT_INSTANCE },
        { OBJECT_TYPE_MULTI_STATE_OUTPUT, MULTI_STATE_OUTPUT_INSTANCE },
    };
    for (size_t i = 0; i < sizeof(outputs) / sizeof(outputs[0]); ++i) {
        if (!BACnetStack_SetPropertyEnabled(g_deviceInstance, outputs[i].type, outputs[i].instance,
                                            PROPERTY_IDENTIFIER_PRIORITY_ARRAY, true) ||
            !BACnetStack_SetPropertyEnabled(g_deviceInstance, outputs[i].type, outputs[i].instance,
                                            PROPERTY_IDENTIFIER_RELINQUISH_DEFAULT, true) ||
            !BACnetStack_SetPropertyWritable(g_deviceInstance, outputs[i].type, outputs[i].instance,
                                             PROPERTY_IDENTIFIER_PRESENT_VALUE, true)) {
            printf("Error: Failed to make object type %u instance %u commandable.\n",
                   outputs[i].type, outputs[i].instance);
            return 1;
        }
    }

    // --- Turn this device into a BBMD (NM-BBMDC-B) ---------------------------
    // See SetUpBbmd() in section 7. With --no-bbmd it stays a plain BACnet/IP device
    // (BACnet_IP_Mode = normal) - the "reconfigured as a non-BBMD" case of
    // Annex L.7.3.
    if (g_isBbmd) {
        if (!SetUpBbmd()) {
            return 1;
        }
    } else {
        printf("FYI: started with --no-bbmd: a plain BACnet/IP device, not a BBMD.\n");
    }

    // Who-Is is answered automatically. The spec also requires a device to
    // announce itself on start-up, so broadcast an unsolicited I-Am now (to the
    // local subnet broadcast - the Network Port's own network).
    CASExampleHelper::SendIAm(g_deviceInstance);

    printf("FYI: Device %u (\"%s\") ready. Vendor ID %u. Press 'h' for help.\n",
           g_deviceInstance, g_deviceName, VENDOR_IDENTIFIER);

    // --- Run the stack ------------------------------------------------------
    // BACnetStack_Tick() processes incoming messages and timers. Call it
    // continuously, and poll the keyboard for interactive commands.
    // https://bacnetstack.com/documentation/using-the-stack/lifecycle/
    bool running = true;
    while (running) {
        BACnetStack_Tick();

        switch (CASExampleHelper::PollKey()) {
            case CASExampleHelper::KeyCommand::Help:
                CASExampleHelper::PrintHelp(APP_NAME, APP_VERSION);
                break;
            case CASExampleHelper::KeyCommand::Quit:
                running = false;
                break;
            case CASExampleHelper::KeyCommand::ArrowUp:
                g_analogInput1Value += 1.1f;
                printf("Analog Input 1 (Bronze) = %.1f C\n", g_analogInput1Value);
                break;
            case CASExampleHelper::KeyCommand::ArrowDown:
                g_analogInput1Value -= 1.1f;
                printf("Analog Input 1 (Bronze) = %.1f C\n", g_analogInput1Value);
                break;
            case CASExampleHelper::KeyCommand::None:
            default:
                break;
        }

#if defined(_WIN32)
        Sleep(1); // 1 ms - be a good citizen, don't spin the CPU
#else
        usleep(1000);
#endif
    }

    CASExampleHelper::RestoreInput();
    CASExampleHelper::ShutdownUDP();
    return 0;
}
