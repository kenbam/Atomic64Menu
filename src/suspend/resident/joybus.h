/**
 * @file joybus.h
 * @brief Finds the command for a port in the 64 bytes that a game sends to the controllers
 * @ingroup suspend
 *
 * They have a command for each port: how many bytes to send and to receive, what it is, then room for the answer. 0 leaves a port
 * out, and 0xFF means nothing. libultra puts one before each command, others put none. stub.S does the same for port 1.
 */

#ifndef SUSPEND_JOYBUS_H__
#define SUSPEND_JOYBUS_H__

#include <stdint.h>

#define JOYBUS_SIZE             (64)
#define JOYBUS_RUN              (1)             /**< In the last byte */
#define JOYBUS_END              (0xFE)
#define JOYBUS_NOTHING          (0xC0)          /**< Bytes from here on are no command, and neither is 0 */
#define JOYBUS_LENGTH_MASK      (0x3F)          /**< The other bits are the errors of the last answer */
#define JOYBUS_ASK              (0)
#define JOYBUS_READ_BUTTONS     (1)
#define JOYBUS_READ_PAK         (2)
#define JOYBUS_WRITE_PAK        (3)
#define JOYBUS_PORTS            (4)

/** @brief Where the first byte of the command for a port is, from 0. Returns -1 if there is none. */
static inline int joybus_find (const uint8_t *block, int port) {
    int now = 0;
    for (int i = 0; (i < JOYBUS_SIZE - 3) && (block[i] != JOYBUS_END);) {
        if (block[i] >= JOYBUS_NOTHING) {
            i++;
        } else if (now == port) {
            return block[i] ? i : -1;
        } else {
            i += block[i] ? (2 + block[i] + (block[i + 1] & JOYBUS_LENGTH_MASK)) : 1;
            now++;
        }
    }
    return -1;
}

#endif // SUSPEND_JOYBUS_H__
