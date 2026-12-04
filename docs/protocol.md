# Glint native messaging protocol

The native messaging bridge and the desktop process exchange one UTF-8 JSON
message per frame. A frame is a four-byte unsigned little-endian payload length
followed by that many bytes. Empty payloads, invalid UTF-8, and payloads over
1 MiB are rejected. `FrameReader` accepts partial reads and can emit more than
one message for one read.

Every browser profile owns a bridge connection. The desktop assigns a local
`connectionId`; `tabId` and `windowId` are only unique inside that connection.
The bridge sends a new `hello` after every reconnect, followed by a complete
`snapshot`.

The browser-owned native host remains alive while the desktop is stopped.
Native host → extension control frames use:

```json
{"type":"desktop_status","version":1,"state":"waiting"}
{"type":"desktop_status","version":1,"state":"connected","generation":1}
```

`waiting` keeps the native port alive and sends no tab metadata. Each
`connected` session requires a fresh hello and snapshot. The extension attaches
`desktopGeneration` to its outgoing messages; the host forwards only the current
generation and discards offline/stale messages instead of queuing them. This
field is local to the bridge and is separate from desktop connection IDs.
The extension UI distinguishes a native port from a connected desktop.

```json
{"type":"hello","version":1,"sessionId":"runtime-session",
 "profileId":"profile-id","browser":"Chrome","profileLabel":"Default","extensionVersion":"0.1.7"}
```

`profileLabel` is optional because an extension cannot reliably discover the
browser profile's display name. The bridge may provide a configured label.

`extensionVersion` identifies the running worker, not the native protocol. Missing, invalid or older triplets require a manual reload; they do not prevent synchronization. No reload command is sent.

The desktop replies to every accepted `hello` with its current language and
broadcasts changes to every connected profile:

```json
{"type":"language_settings","version":1,"preference":"system","language":"zh-CN","expectedExtensionVersion":"0.1.7"}
```

`preference` is `system`, `en`, or `zh-CN`; `language` is the resolved `en` or
`zh-CN` value. A `system` preference resolves against Windows on the desktop,
so extensions agree even when the browser UI uses a different language.
Extensions accept these settings only during an active desktop session, update
their UI, and cache the latest language for offline use. Explicit preferences
must match the resolved language. Older extensions ignore this additive v1
message; reloading the updated extension enables synchronization.

```json
{"type":"snapshot","tabs":[
 {"tabId":3,"windowId":1,"index":0,"title":"Docs",
  "url":"https://example.test/docs","active":true,"pinned":false,"incognito":false}]}
```

An incremental update uses the same tab fields in a nested `tab` object:

Tabs may include `lastAccessed`, a nonnegative integer timestamp in epoch
milliseconds. Missing or zero means no successful Glint activation has been
recorded. This additive v1 field lets the desktop rank open tabs that the user
activated from a Glint result alongside desktop windows. Browser events,
browser-provided access times, and metadata refreshes do not create a new visit.
Older extensions remain compatible and contribute tabs with an unknown access time.

```json
{"type":"upsert","tab":{"tabId":3,"windowId":1,"index":0,
 "title":"Docs","url":"https://example.test/docs","active":true,"incognito":false}}
{"type":"remove","tabId":3,"reason":"closed"}
```

`remove.reason` classifies why a live tab left the index. Both `closed` and
`window_closed` report a real `tabs.onRemoved` event and are eligible for
history. The latter means the tab closed with its window; a window disappearing
without a per-tab event is not evidence of a tab close.
`replaced`, `unavailable`, and `unclassified` must not be
archived. Older clients may omit `reason`, which is treated as unclassified.
Extensions exclude incognito tabs from snapshots and updates; unknown privacy
metadata is not eligible for archival. Only HTTP(S) URLs without embedded
credentials may be archived. The desktop independently checks that the last
indexed snapshot or upsert explicitly contained `incognito:false`. The remove
frame never supplies a title or URL. Snapshot replacement, reconnect and
disconnect never generate history entries.

Each accepted removal retires that tab from its connection. For an eligible
close, the desktop compares the removed URL with the remaining indexed URLs
across all synchronized connections, including the sender. It ignores only the
fragment. If any copy remains, history is unchanged; otherwise the URL's close
count increases by one (starting at one for a new record).

The desktop requests activation through the bridge (the request may include
`requestId`, `tabId`, and `windowId`). The bridge reports the result as:

```json
{"type":"activate_result","requestId":"42","ok":true}
{"type":"activate_result","requestId":"42","ok":false,
 "error":"tab no longer exists"}
```

An unsuccessful activation may also include an optional `errorCode` so the
desktop can display Glint-owned failures in its selected language. Current
codes are `invalid_tab_id`, `invalid_window_id`, `activation_failed`,
`window_not_focused`, and `activation_superseded`; the desktop uses
`send_failed` for its own delivery failures. Unknown codes and browser API
errors retain the original `error` diagnostic. This optional field is
backward-compatible with protocol version 1.

`TabIndex` requires `hello` and then `snapshot` before accepting `upsert` or
`remove`. A malformed message is rejected without changing the existing
connection state. `disconnect(connectionId)` removes all tabs for that
connection.
