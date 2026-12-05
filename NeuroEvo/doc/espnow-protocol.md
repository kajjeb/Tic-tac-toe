# ESP-NOW protocol, project 1 (Tic-Tac-Toe)

Messages between the gateway (ESP32-S3 N16R8) and the two player nodes (ESP32-S3 SuperMini).
Code: `lib/TttLink/src/TttMessages.h` (layouts, encode, decode) and `lib/TttLink/src/Reliable.h` (retries, duplicates).
Tests: `test/test_link/` (`pio test -e native -f test_link`).

Items marked **(guess)** are first choices to be checked on the boards. Items marked **(open)** wait for Karl's decision.

## Ground rules

- Weights never go over the air. Each node trains its own network; only boards, moves, modes and scores are sent.
- Every message fits one ESP-NOW packet (250 bytes). The largest is 33 bytes.
- Multi-byte fields are little-endian (ESP32 and PC both are). Structs are packed and their sizes are fixed by `static_assert`, so a layout change fails the build instead of the link.
- Every message starts with the same 5-byte header. A packet with another magic byte or version is dropped silently, so two firmware versions never misread each other. Bump `kVersion` whenever any layout or meaning changes.
- The sender's identity is its MAC address, which ESP-NOW hands to the receive callback. There is no node id in the payload.

### Header (5 bytes)

| Offset | Field | Type | Meaning |
|---|---|---|---|
| 0 | magic | u8 | `0x54` ('T'), project 1 |
| 1 | version | u8 | protocol version, now 1 |
| 2 | type | u8 | 1 MoveRequest, 2 MoveReply, 3 StatusReport, 4 ModeCommand, 5 Ack |
| 3 | seq | u16 | sender's sequence number, kept the same on a retry |

## Messages

### 1. MoveRequest, gateway to node (19 bytes)

| Field | Type | Meaning |
|---|---|---|
| gameId | u16 | counts up per game, wraps |
| ply | u8 | pieces on the board, 0..9 |
| you | i8 | +1 you play X, -1 you play O |
| game | u8 | 0 playing, 1 X wins, 2 O wins, 3 draw (same values as `ttt::Status`) |
| board | i8[9] | +1 X, -1 O, 0 empty, row-major (same as `lib/TicTacToe`) |

- With `game` = 0 it goes to the side to move, which answers with a MoveReply. This is the "whose turn it is" message.
- With `game` other than 0 it is an end-of-game notice with the final board, answered with an Ack. It goes to both nodes. **(open)** See the open question below: the gateway can skip it.
- Decode rejects a board that cannot happen: bad cell values, O ahead of X, `ply` not matching the board, or a move asked of the wrong side.

### 2. MoveReply, node to gateway (11 bytes)

| Field | Type | Meaning |
|---|---|---|
| reqSeq | u16 | seq of the MoveRequest it answers |
| gameId | u16 | copied from the request |
| ply | u8 | copied from the request |
| cell | u8 | 0..8 |

### 3. StatusReport, node to gateway (33 bytes)

| Field | Type | Meaning |
|---|---|---|
| mode | u8 | 0 train, 1 play |
| phase | u8 | curriculum phase, 1 or 2 |
| name | char[12] | player name ("Vegeta", "Goku"), NUL-padded |
| generation | u32 | generations trained |
| defence | u16 | champion vs perfect play, 0..10000 |
| randomScore | u16 | champion vs random, 0..1000 (0 in phase 1) |
| uptimeS | u32 | seconds since boot |
| freeHeapKb | u16 | free heap, to catch leaks on the node |

Sent at boot, after every mode change, and every 30 s while training **(guess)**. Not sent during a tournament, so it never delays a move.

### 4. ModeCommand, gateway to node (22 bytes)

| Field | Type | Meaning |
|---|---|---|
| mode | u8 | 0 train, 1 play |
| tournamentId | u16 | counts up per tournament |
| tick | u32 | the gateway's tick count, for logs |
| hasSummary | u8 | 1 if the fields below are filled |
| games, wins, draws, losses | u16 each | this node's tournament result |
| rank | u8 | 1 = best win percentage |

- Play: the node finishes the current generation, keeps its champion, and waits for MoveRequests. It does not train in play mode.
- Train: the node goes back to evolving. When sent at the end of a tournament it may carry the node's result (summary fields). **(open)** See below.

### 5. Ack, either direction (11 bytes)

| Field | Type | Meaning |
|---|---|---|
| ackSeq | u16 | seq of the message confirmed |
| ackType | u8 | its type |
| code | u8 | 0 ok, 1 illegal move, 2 stale (other game or move), 3 wrong mode |
| game | u8 | after a MoveReply: the game state after that move |
| nextTurn | i8 | after a MoveReply: +1 X, -1 O, 0 game over |

The Ack to a MoveReply is the gateway's verdict: move accepted or not, the result so far and whose turn is next.

## Delivery: sequence numbers and retries

ESP-NOW loses packets, and its own delivery callback only says the radio heard the packet, not that the program acted on it. So the protocol confirms at the application level, stop-and-wait style: one message in flight per peer.

| Message | Confirmed by | Retried by |
|---|---|---|
| MoveRequest (game on) | MoveReply with matching `reqSeq` | gateway |
| MoveRequest (game over) | Ack | gateway |
| MoveReply | Ack, or any newer MoveRequest | node |
| StatusReport | Ack | node |
| ModeCommand | Ack | gateway |
| Ack | nothing | never |

- `Outbox`: sends at once, then again every 100 ms, 5 tries in all **(guess: a round trip should take a few ms; measure it)**. After the last try it reports failure and the caller decides (the gateway can count it as a lost game for that node, see Refereeing).
- `Inbox`: keeps the last seq received from each peer and the answer sent back. A retry with the same seq gets the same answer again and is not acted on twice. This matters for moves: picking again could give another cell when several moves tie.
- A new MoveRequest confirms the node's previous MoveReply, because the gateway only moves on after getting it. Without this rule a lost Ack leaves the node stuck retrying an old move (the lossy-link test found this).
- Sequence numbers wrap at 65535; only equality is compared. Each sender starts at a random value (`esp_random()`) so a rebooted peer is not taken as repeating its last message.
- Retries were simulated with every 3rd, 4th or 5th packet lost: every move is played exactly once and both nodes learn the result. At 50 percent loss 5 tries are not always enough.

## A tournament, end to end

1. Boot: each node broadcasts a StatusReport. The gateway answers with an Ack, adds the node as an ESP-NOW peer, and the node learns the gateway's MAC from that Ack. **(guess: discovery by broadcast, so no MAC addresses are hard-coded)**
2. Between tournaments the nodes train and report status every 30 s. The gateway shows it.
3. At the TICK (for example on the hour) the gateway sends ModeCommand(play) to both nodes and waits for both Acks.
4. Each game: the gateway picks who plays X (alternating, so both sides are played equally), then sends MoveRequest to the side to move, gets a MoveReply, checks it, applies it and Acks it with the result and next turn. Repeat until the game ends.
5. The tournament ends after a set number of games or a time limit (for example 15 minutes). The best win percentage wins. The gateway counts everything itself.
6. The gateway sends ModeCommand(train) to both nodes, and the nodes go back to training.

## Refereeing

- The gateway owns the board. A node only proposes a cell.
- A MoveReply for another game or ply gets Ack code 2 (stale) and changes nothing. One that arrives from the wrong node, or names a taken cell, gets code 1 (illegal) **(guess: the mover loses the game; a trained network masks taken cells, so this means a bug)**.
- A node that does not answer after 5 tries loses that game **(guess)**. If it misses several in a row the gateway can stop the tournament.

## WiFi channel

Both sides use the same fixed channel, 1 **(guess)**. If the gateway later joins WiFi for the results site (step g), ESP-NOW must use the access point's channel, and the nodes must follow it: either set the same channel on both or have the nodes scan for the gateway.

## Open questions

1. **(open, from the project instructions)** Does the gateway only need to send the nodes an end-of-tournament message? The gateway referees and counts wins itself, and the nodes learn from exact fitness, not from games played, so they need no per-game result today. The protocol supports both choices without a version change:
   - Minimal: no end-of-game notices; ModeCommand(train) at the end without a summary.
   - Fuller: end-of-game notices to both nodes, and the summary in ModeCommand(train). Useful if step e (keep improving between games) ends up using real game results, or if a node should log its own record.
   Until decided, the gateway firmware should keep both behind a setting.
2. What a node does with a tournament result, if anything (ties to step e).
3. Whether the gateway should also poll a node's status on demand, rather than wait for the 30 s report.
