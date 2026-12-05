# ESP-NOW protocol, project 1 (Tic-Tac-Toe)

Messages between the gateway (ESP32-S3 N16R8) and the two player nodes (ESP32-S3 SuperMini).
Code: `lib/TttLink/src/TttMessages.h` (layouts, encode, decode) and `lib/TttLink/src/Reliable.h` (retries, duplicates).
Tests: `test/test_link/` (`pio test -e native -f test_link`).

Items marked **(guess)** are first choices to be checked on the boards. Items marked **(confirmed)** were approved by Karl on 2026-12-05. 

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
- With `game` other than 0 it is an end-of-game notice with the final board, answered with an Ack. It goes to both nodes. A gateway setting can turn it off (see End-of-game and end-of-tournament messages); on by default.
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

Sent at boot, after every mode change, and on a timer while training **(confirmed)**, every 30 s **(guess)**. Not sent during a tournament, so it never delays a move.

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
- Train: the node goes back to evolving. When sent at the end of a tournament it carries the node's result (summary fields) unless the gateway setting turns that off; see below.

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

1. Boot: each node broadcasts a StatusReport. The gateway answers with an Ack, adds the node as an ESP-NOW peer, and the node learns the gateway's MAC from that Ack. **(confirmed: discovery by broadcast, so no MAC addresses are hard-coded)** The broadcast also finds the gateway's channel, see WiFi channel.
2. Between tournaments the nodes train and report status every 30 s. The gateway shows it.
3. At the TICK (for example on the hour) the gateway sends ModeCommand(play) to both nodes and waits for both Acks.
4. Each game: the gateway picks who plays X (alternating, so both sides are played equally), then sends MoveRequest to the side to move, gets a MoveReply, checks it, applies it and Acks it with the result and next turn. Repeat until the game ends.
5. The tournament ends after a set number of games or a time limit (for example 15 minutes). The best win percentage wins. The gateway counts everything itself.
6. The gateway sends ModeCommand(train) to both nodes, and the nodes go back to training.

## Refereeing

- The gateway owns the board. A node only proposes a cell.
- A MoveReply for another game or ply gets Ack code 2 (stale) and changes nothing. One that arrives from the wrong node, or names a taken cell, gets code 1 (illegal) and the mover loses the game **(confirmed)**. A trained network masks taken cells, so this means a bug.
- A node that does not answer after 5 tries loses that game **(confirmed)**. If it misses several in a row the gateway can stop the tournament.

## WiFi channel

ESP-NOW and WiFi share one radio, so they always use the same channel. When the gateway joins the router, the router's channel becomes the ESP-NOW channel too. The nodes do not join WiFi, so they must find that channel.

The gateway reports to the website once an hour the way Karl's earlier gateway code does: switch to `WIFI_AP_STA`, join the router (with a timeout), POST the JSON, disconnect, back to `WIFI_STA`. Fitted to this protocol:

- **Gateway, at boot:** join the router once to learn its channel, then stay on that channel for ESP-NOW (`esp_wifi_set_channel`). Without a router (no credentials, or the join times out) use channel 1. **(guess)**
- **Nodes:** find the gateway by channel scan. Broadcast the boot StatusReport on channel 1, wait for the Ack, and if none comes try channels 2 to 13. Keep the channel that answered in NVS and try it first at the next boot. No message format change is needed. **(guess)**
- **Lost gateway:** if a node's messages fail 5 tries in a row, three times running, it scans again **(guess)**. This also covers a router that changed channel.
- **When to upload:** right after a tournament ends and the nodes are back in training. During the upload (a few seconds, up to about 10 s with the 20 x 500 ms join timeout) the gateway does not answer, so only status reports are lost, and nodes simply send the next one 30 s later. Never upload during a tournament.
- **Joining:** stay in `WIFI_STA`; `WIFI_AP_STA` also starts a soft access point the gateway does not need. Pass the known channel (and BSSID) to `WiFi.begin(ssid, pass, channel, bssid)` so the join does not scan other channels, which would take the radio away from the nodes while it searches. **(guess)**
- **After the upload:** `WiFi.disconnect(true)` switches the WiFi driver off, which can stop ESP-NOW or reset the channel. Use `WiFi.disconnect(false)` and stay in `WIFI_STA`, or re-run `esp_now_init` and re-add the peers afterwards. Check on the board that ESP-NOW still works after the first upload. **(guess)**
- **If the router's channel changed** since boot, the gateway's channel moves with it and the nodes rescan (see Lost gateway). The gateway can also refuse to join a router on a different channel and wait for the next hour; choose on the board.

## End-of-game and end-of-tournament messages

Karl's answers to the open questions, 2026-12-05:

1. **Keep both versions for now, leaning to the fuller one.** The gateway firmware keeps a setting for each:
   - Minimal: no end-of-game notices; ModeCommand(train) at the end without a summary.
   - Fuller (the default): end-of-game notices to both nodes, and the node's result in ModeCommand(train). Results from fully trained, independent nodes could feed back into training.
2. **What a node does with its results:** same idea. A node keeps a log of its games and its tournament result for training and for the report below.
3. **Status reports stay time-based** (30 s while training is still a guess) **(confirmed)**. The gateway does not poll.

## Planned: post-tournament report (steps f and g)

After a tournament, each node sends the gateway a report built from its own log. The gateway uses the winner's report to write a BobNet journal entry, a blog post from the victor with some emotional bravado, and uploads it with the hourly results.

This needs a sixth message type, so the protocol version goes to 2 when it is added. A log may not fit in one 250-byte packet, so it likely goes in numbered parts (part n of m), each acknowledged like a StatusReport. The contents are to be designed with steps f and g.
