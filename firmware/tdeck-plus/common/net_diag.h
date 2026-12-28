// SPDX-License-Identifier: GPL-3.0-or-later
//
// "HTTP -1 (connection refused)" is what the HTTP library says when it never
// opened a socket, and it says the same for a DNS that did not answer and for a
// server that reset the connection. This probes the two steps one at a time, so
// an app can tell the user which of them broke and print the details to the
// serial log.
#pragma once

#include <stddef.h>
#include <stdint.h>

// Checks, in order: the Wi-Fi link, the DNS answer for `host`, and a TCP
// connection to `host:port`. Writes a short reason into `err` when a step
// fails and returns false; returns true when all three work. Prints each step
// to the serial log with the board's own addresses, so a capture shows the
// network it was on. Blocking: up to about 15 s.
bool netDiag(const char* host, uint16_t port, char* err, size_t errLen);
