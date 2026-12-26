// Names of the Bluetooth status codes in the log (IPICO-203): a bare "status 0x06" was read as the advertising
// flags 0x06. Two tables: HCI and BTstack codes (connections, pairing, A2DP, AVRCP) and ATT codes (GATT answers,
// AMS and ANCS). The names carry no lowercase failure word ("error", "failed", "rejected", "overflow"): the log level
// of a line (loglevel.c) must not change because of the name.
#ifndef BT_CODES_H
#define BT_CODES_H

#include <stdint.h>

// HCI status (Bluetooth Core, Vol 1 Part F) and BTstack's own codes 0x50-0x99 (src/bluetooth.h): L2CAP, SDP, GATT client.
static inline const char *bt_status_name(uint8_t s) {
    switch (s) {
        case 0x00: return "OK";
        case 0x01: return "Unknown HCI Command";
        case 0x02: return "Unknown Connection";
        case 0x03: return "Hardware Fault";
        case 0x04: return "Page Timeout";
        case 0x05: return "Authentication Failure";
        case 0x06: return "PIN or Key Missing";
        case 0x07: return "Memory Full";
        case 0x08: return "Connection Timeout";
        case 0x09: return "Connection Limit";
        case 0x0B: return "Connection Already Exists";
        case 0x0C: return "Command Disallowed";
        case 0x0D: return "Refused: Limited Resources";
        case 0x0E: return "Refused: Security";
        case 0x0F: return "Refused: Address";
        case 0x10: return "Accept Timeout";
        case 0x11: return "Unsupported Feature";
        case 0x12: return "Invalid Parameters";
        case 0x13: return "Remote User Ended";
        case 0x14: return "Remote Low Resources";
        case 0x15: return "Remote Power Off";
        case 0x16: return "Ended by This Device";
        case 0x17: return "Repeated Attempts";
        case 0x18: return "Pairing Not Allowed";
        case 0x1A: return "Unsupported Remote Feature";
        case 0x1F: return "Unspecified";
        case 0x22: return "Link Response Timeout";
        case 0x23: return "Transaction Collision";
        case 0x25: return "Encryption Mode Not Acceptable";
        case 0x26: return "Link Key Cannot Change";
        case 0x29: return "Unit Key Not Supported";
        case 0x2F: return "Insufficient Security";
        case 0x37: return "SSP Not Supported by Host";
        case 0x38: return "Host Busy Pairing";
        case 0x3A: return "Controller Busy";
        case 0x3B: return "Unacceptable Connection Parameters";
        case 0x3D: return "MIC Check Ended Connection";
        case 0x3E: return "Connection Not Established";
        case 0x55: return "BTstack Busy";
        case 0x56: return "BTstack Memory Full";
        case 0x57: return "ACL Buffers Full";
        case 0x63: return "L2CAP: PIN or Link Key Missing";
        case 0x64: return "L2CAP: Pending";
        case 0x65: return "L2CAP: Refused PSM";
        case 0x66: return "L2CAP: Refused Security";
        case 0x67: return "L2CAP: Refused Resources";
        case 0x69: return "L2CAP: RTX Timeout";
        case 0x6A: return "L2CAP: Baseband Disconnect";
        case 0x6F: return "L2CAP: Unknown";
        case 0x82: return "SDP: Service Not Found";
        case 0x84: return "SDP: Query Busy";
        case 0x93: return "GATT: Not Connected";
        case 0x94: return "GATT: Busy";
        case 0x95: return "GATT: Wrong State";
        case 0x97: return "GATT: Value Too Long";
        case 0x98: return "GATT: Notify Not Supported";
        case 0x99: return "GATT: Indicate Not Supported";
        default:   return "?";
    }
}

// ATT status (Bluetooth Core, Vol 3 Part F) and the Apple codes of AMS and ANCS (0xA0-0xA3).
static inline const char *att_status_name(uint8_t s) {
    switch (s) {
        case 0x00: return "OK";
        case 0x01: return "Invalid Handle";
        case 0x02: return "Read Not Permitted";
        case 0x03: return "Write Not Permitted";
        case 0x04: return "Invalid PDU";
        case 0x05: return "Insufficient Authentication";
        case 0x06: return "Request Not Supported";
        case 0x07: return "Invalid Offset";
        case 0x08: return "Insufficient Authorization";
        case 0x09: return "Prepare Queue Full";
        case 0x0A: return "Attribute Not Found";
        case 0x0B: return "Attribute Not Long";
        case 0x0C: return "Key Size Too Short";
        case 0x0D: return "Invalid Value Length";
        case 0x0E: return "Unlikely";
        case 0x0F: return "Insufficient Encryption";
        case 0x10: return "Unsupported Group Type";
        case 0x11: return "Insufficient Resources";
        case 0x13: return "Value Not Allowed";
        case 0x1F: return "Disconnected";
        case 0xA0: return "Apple: Invalid State or Unknown Command";
        case 0xA1: return "Apple: Invalid Command";
        case 0xA2: return "Apple: Absent Attribute or Invalid Parameter";
        case 0xA3: return "Apple: Action Failed";
        default:   return "?";
    }
}

#endif
