// cc -std=c11 -Wall -Wextra -I firmware/probe firmware/probe/tests/test_acl_size.c
// IPICO-193 regression for IPICO-78: the HCI ACL packet size is 1021 bytes of payload (+4 header), not the 255 of the
// BTstack default. The phone adapts its AAC frames to the ACL size; a smaller value brought the bitrate down to ~80 kbit/s.
// Checks the constants in btstack_config.h (the configuration the firmware builds with).
#include <stdio.h>

#include "btstack_config.h"

static int failures;
#define CHECK(c, ...)                              \
    do {                                           \
        if (!(c)) {                                \
            failures++;                            \
            printf("FAIL %d: ", __LINE__);         \
            printf(__VA_ARGS__);                   \
            printf("\n");                          \
        }                                          \
    } while (0)

int main(void) {
    // IPICO-78: the payload of one ACL packet is 1021 + 4 bytes in the controller and in the host configuration.
    CHECK(HCI_ACL_PAYLOAD_SIZE == 1021 + 4, "HCI_ACL_PAYLOAD_SIZE %d, want 1025", (int)HCI_ACL_PAYLOAD_SIZE);
    CHECK(HCI_HOST_ACL_PACKET_LEN == 1021 + 4, "HCI_HOST_ACL_PACKET_LEN %d, want 1025", (int)HCI_HOST_ACL_PACKET_LEN);
    CHECK(HCI_HOST_ACL_PACKET_LEN == HCI_ACL_PAYLOAD_SIZE, "host packet length %d differs from the payload size %d",
          (int)HCI_HOST_ACL_PACKET_LEN, (int)HCI_ACL_PAYLOAD_SIZE);
    // The chunks are 4-byte aligned, and the buffer count keeps the three links (phone LE, Mac LE, phone Classic) working.
    CHECK(HCI_ACL_CHUNK_SIZE_ALIGNMENT == 4, "HCI_ACL_CHUNK_SIZE_ALIGNMENT %d, want 4", (int)HCI_ACL_CHUNK_SIZE_ALIGNMENT);
    CHECK(HCI_HOST_ACL_PACKET_NUM >= 3, "HCI_HOST_ACL_PACKET_NUM %d, want at least 3", (int)HCI_HOST_ACL_PACKET_NUM);

    if (!failures) printf("OK: all ACL size tests passed\n");
    return failures ? 1 : 0;
}
