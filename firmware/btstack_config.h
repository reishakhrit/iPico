// Settings BTstack for probe: Bluetooth LE only (no classic Bluetooth means,
// No hands-free and headset profiles: see the project memory bt-no-handsfree).
#ifndef BTSTACK_CONFIG_H
#define BTSTACK_CONFIG_H

#ifndef ENABLE_BLE
#define ENABLE_BLE  // pico_btstack_ble also sets
#endif
#ifndef ENABLE_CLASSIC
#define ENABLE_CLASSIC  // A2DP (SBC) sound only; no hands-free profiles (pico_btstack_classic also specifies)
#endif
#define ENABLE_LE_PERIPHERAL
#define ENABLE_A2DP_EXPLICIT_CONFIG  // On our connection the application selects the codec (a2dp/a2dp_codec.c: AAC, otherwise SBC), not BTstack.
#define ENABLE_LE_SECURE_CONNECTIONS
#define ENABLE_CROSS_TRANSPORT_KEY_DERIVATION  // Classic pairing gives both the LE key (AMS) and vice versa.
#define ENABLE_MICRO_ECC_FOR_LE_SECURE_CONNECTIONS
#define ENABLE_SOFTWARE_AES128
#define ENABLE_LE_DATA_LENGTH_EXTENSION

#define ENABLE_PRINTF_HEXDUMP
#define ENABLE_LOG_ERROR

#define HCI_OUTGOING_PRE_BUFFER_SIZE 4
#define HCI_ACL_PAYLOAD_SIZE (1021 + 4)
#define HCI_ACL_CHUNK_SIZE_ALIGNMENT 4
#define MAX_NR_CONTROLLER_ACL_BUFFERS 3
#define MAX_NR_CONTROLLER_SCO_PACKETS 3
#define ENABLE_HCI_CONTROLLER_TO_HOST_FLOW_CONTROL
#define HCI_HOST_ACL_PACKET_LEN (1021 + 4)
#define HCI_HOST_ACL_PACKET_NUM 3
#define HCI_HOST_SCO_PACKET_LEN 120
#define HCI_HOST_SCO_PACKET_NUM 3

#define MAX_NR_HCI_CONNECTIONS 3  // phone LE (AMS) + Mac LE (log) + phone Classic (sound)
#define MAX_NR_GATT_CLIENTS 2
#define MAX_NR_SM_LOOKUP_ENTRIES 3
#define MAX_NR_WHITELIST_ENTRIES 4
#define MAX_NR_LE_DEVICE_DB_ENTRIES 4
#ifndef PROBE_AVRCP_ABSVOL
#define PROBE_AVRCP_ABSVOL 0  // AVRCP target with absolute volume (IPICO-130). Set by CMake; 0 — not in the image
#endif
#if PROBE_AVRCP_ABSVOL
#define MAX_NR_L2CAP_CHANNELS 5  // AVDTP: signaling + media, AVRCP control (+ spare)
#define MAX_NR_L2CAP_SERVICES 4  // SDP, AVDTP, AVRCP (+ spare)
#else
#define MAX_NR_L2CAP_CHANNELS 4  // AVDTP: signaling + media (+ spare)
#define MAX_NR_L2CAP_SERVICES 3  // SDP, AVDTP (+ spare)
#endif
#define MAX_NR_RFCOMM_MULTIPLEXERS 0
#define MAX_NR_RFCOMM_SERVICES 0
#define MAX_NR_RFCOMM_CHANNELS 0
#define MAX_NR_BTSTACK_LINK_KEY_DB_MEMORY_ENTRIES 2
#define MAX_NR_BNEP_SERVICES 0
#define MAX_NR_BNEP_CHANNELS 0
#define MAX_NR_HFP_CONNECTIONS 0
#if PROBE_AVRCP_ABSVOL
#define MAX_NR_SERVICE_RECORD_ITEMS 3
#else
#define MAX_NR_SERVICE_RECORD_ITEMS 2
#endif
#define MAX_NR_AVDTP_STREAM_ENDPOINTS 2  // SBC + AAC
#define MAX_NR_AVDTP_CONNECTIONS 1
#if PROBE_AVRCP_ABSVOL
#define MAX_NR_AVRCP_CONNECTIONS 1  // AVRCP target: one phone
#else
#define MAX_NR_AVRCP_CONNECTIONS 0
#endif

#define NVM_NUM_DEVICE_DB_ENTRIES 4
#define NVM_NUM_LINK_KEYS 4

#define MAX_ATT_DB_SIZE 512
#define HAVE_EMBEDDED_TIME_MS
#define HAVE_ASSERT
#define HCI_RESET_RESEND_TIMEOUT_MS 1000

#endif
