# WeRead on-demand reading: initial design

Status: Phase 1 foreground prototype implemented; Plus target build and related host tests passed. Physical validation pending.
No firmware has been flashed.
Base revision: `be89a884d786d16c928b688b39f14ca6f579692f`.
Initial target: Metalio E-Ink4 Plus (ESP32-S31). Keep other targets unchanged.

## Existing implementation and evidence

- `lib/WeReadWebApi/src/WeReadClient.h:32` defines whole-book and selected-range downloads. `Operation::setChapterRange` at line 102 provides a starting point for bounded chapter downloads.
- `lib/WeReadWebApi/src/WeReadClient.cpp:2363` selects the normal final EPUB path. The packaging path at line 4320 replaces that output, so selected-range downloads cannot safely double as rolling reading windows without separate destinations.
- `src/activities/reader/EpubReaderActivity.h:243` saves local spine/page progress. Chapter navigation and content positions at lines 250–264 need an explicit mapping to the original book when a window starts after chapter zero.
- `src/activities/apps/weread/webapi/WeReadActivity.cpp:1432` restarts into the reader after a download. This requires a different lifecycle for seamless window transitions; do not simply remove the restart without measuring memory.
- `docs/engineering/network-memory-validation.md` describes C3 statistics release/reboot requirements. `docs/engineering/metalio-eink4-plus.md` describes the Plus radio and PSRAM constraints. PSRAM capacity does not prove sufficient contiguous internal memory for Wi-Fi/TLS and reader allocations.
- Historical PR https://github.com/0x1abin/crossmux/pull/54 describes a removed experimental implementation. This proposal does not claim to restore that unavailable code.

Line references must be rechecked if the base revision changes.

## Phase 1: foreground on-demand loading

Use the existing authenticated chapter pipeline and local EPUB renderer. A browser engine is unnecessary.

1. Open the full table of contents and restore a canonical reading position.
2. Fetch a bounded chapter range around the target. Start with the target chapter; tune the range only after measurements. A chapter-count limit alone does not bound large chapters, image bytes, or latency.
3. Generate an immutable window EPUB under a dedicated on-demand cache namespace, never the normal `/WeRead` export path.
4. Save a window manifest mapping each local spine entry to its original chapter UID and text-offset basis.
5. Open the window with the existing reader. At an uncached boundary, persist the canonical position, suspend/release reader resources as required, fetch the next window, then restore reading.
6. When offline, continue through cached content. At a missing chapter, offer retry or return without losing position.

The first version may show a loading screen at window boundaries. It must not advertise background prefetch or uninterrupted online reading.

## Identity, progress, and statistics

- Canonical identity: account namespace + WeRead book ID, independent of window file names.
- Position: original chapter UID + text offset + explicit offset basis, not a global percentage or a window-local page number.
- Reuse the existing remote-progress mapping; do not assume a UTF-8 byte offset equals a UTF-16 or visible-text offset.
- Maintain one recent-book record and one statistics identity per source book. Changing windows must not count as opening or finishing a new book.
- Mark finished only at the source book's actual end. A window end is not a book end.
- Persist data formats with explicit versions and migration behavior.

## Storage and recovery

- Distinct output destinations for exported offline EPUBs and on-demand windows.
- Write new files to temporary paths, validate, then atomically publish a manifest referencing completed immutable files.
- Keep the last valid manifest/window until the new generation is committed. Never replace an EPUB while the reader holds its ZIP or section handles.
- Cancellation, storage-full errors, and power loss must leave prior readable data intact.
- Cache quotas and eviction protect the active window, saved resume window, session files, and offline exports. Logout prevents cross-account cache reuse.
- If a title is available only as a whole EPUB, offer whole-book caching instead of pretending incremental loading is available.

## Phase 2: measured prefetch

After Phase 1 is stable on the Plus, add a lifecycle-owned prefetch coordinator with a bounded request queue. Render code must never perform network I/O. Respect existing network-startup/BLE ownership, cancellation, storage locking, and sleep policies. Use one TLS connection and existing fixed-size streaming buffers where possible. Justify additional allocations and record largest internal free blocks as well as total heap.

Publish a ready immutable window only after download, conversion, and validation finish. The UI consumes completion events. Changing books, logout, and sleep must stop work before owned objects are destroyed. An existing `Operation::step()` call can still block in HTTP/DNS: calling it from the UI loop is not automatically nonblocking.

Wi-Fi should reconnect using stored credentials when an operation requires it. Do not promise simultaneous BLE page turning until device admission and radio behavior have been tested.

## Acceptance before a flashable release

- Single- and multi-chapter reading, forward/backward boundaries, and arbitrary TOC jumps.
- Correct resume after font/rotation changes, window transitions, reboot, and power loss during each commit stage.
- Wi-Fi loss, expired login, inaccessible chapters, cancellation, storage full, and full-EPUB-only titles.
- Stable whole-book percentage, remote progress mapping, statistics, and recent-book identity across windows.
- Host tests for window mapping, manifests, eviction, recovery, and account isolation; normal offline reading remains unchanged.
- Build the Plus target with the pinned SDK; initialize submodules before building. Physical acceptance must measure memory, boundary latency, sleep/wake, radio interactions, and battery impact. No performance or reliability claims before measurements.


## Prototype scope and verification

On the Plus only, the previously disabled Online reading entry can fetch one chapter and
open the local reader. Crossing a chapter boundary saves the current display-committed
visible offset, replaces the reader with a foreground download owner, and opens the next
immutable chapter package. Cached chapters work without Wi-Fi. A viewport-backed source
TOC permits jumps to uncached chapters. Stored chapter UIDs are resolved again after a
network TOC refresh, rather than blindly applying an old index to a reordered TOC.

The recent-book and statistics identity is `book.wrd`, independent of individual EPUBs.
Source-wide percentage uses TOC word-count weights with a chapter-count fallback. Window
ends do not finish the book; only the last source chapter can do so. Offset resume survives
font/rotation reflow. Backward transitions request the previous chapter's last page. The completed foreground
load explicitly resets the reader inactivity timer; standby power-saving behavior is unchanged.

A bounded prefetch owner now downloads the next source chapter once the reader reaches about
one third of the current chapter. It runs on its own FreeRTOS task, uses a separate
`WeReadClient::Operation`, and publishes only a completed immutable window; it never renders,
never switches activities, and every input frame discards a pending automatic chapter switch.
The retry budget is two attempts per `WeReadPrefetchPolicy`, and failure keeps the current
page with a log line instead of a popup. Chapter boundaries then open from cache. Wi-Fi for
both the foreground read and prefetch comes from stored credentials through
`SilentWifi::Connection`; the network-selection page is no longer shown for WeRead on the
Plus. Missing or failed networks surface as a status, not as a repeated page.

Cloud progress sync is still absent. The sync action explains that progress is local.
Percent navigation opens the source TOC. Ordinary offline
EPUB behavior remains unchanged. Cached generation selection is bounded to 16 versions
per chapter UID/image policy; automatic eviction and a dedicated cache-management UI are
not implemented. Downloaded chapters remain on SD; storage errors preserve the prior
committed resume record. Clear experimental files via file transfer if those slots fill.

Host checks:

```sh
python3 -m unittest discover -s scripts/tests -p 'test_weread_*.py'
cmake --build build/test --target WeReadOnDemandTest WeReadProtocolTest WeReadStoreTest WeReadEpubPackageTest WeReadTouchGeometryTest
ctest --test-dir build/test --output-on-failure -R 'WeRead'
```

The dependency-free on-demand test compiles the production store and injects short writes,
failed renames/removes, corrupt records, and failure after EPUB publication but before
sidecar publication. These tests do not establish device latency, radio behavior, input
responsiveness during synchronous requests, or physical SD power-loss behavior.


### Verified build

The foreground-only build compiled and linked on 2026-12-03, then the subsequent
prefetch/silent-Wi-Fi build did the same. For the latter the CMake/CTest group passed 92
tests and the WeRead script group passed 20. Build output reports 122,580 bytes static RAM
and 6,445,724 bytes Flash (98.4% of the 6,553,600-byte app slot). These are link-time totals,
not runtime heap measurements. Logs, source overlay, checksums, and the application image are
in the ignored `build/weread-prefetch/` directory.

The prefetch image was written to the inactive `app0` slot over USB and independently read
back with a matching SHA-256 (`69cfc5c1…959198`); the `ota_1` slot keeps the earlier
foreground-only build as a rollback and the pre-upgrade 16 MiB flash dump is retained. The
boot log shows `metalio_eink4_plus` detection, the epdiy panel completing a full refresh, and
`Running image confirmed after startup display`, with no panic or reboot loop. Chapter
prefetch, silent reconnect, and sleep interaction still require physical reading tests; no
latency or battery claim follows from this build.


### First on-device crash and its fix

The first prefetch/silent-Wi-Fi boot read the shelf, entered the WeRead detail view, and
panicked inside `udp_new_ip_type` (`Required to lock TCPIP core functionality`). The flash
coredump decoded on the build host gave the exact chain:

```
loopTask -> NetworkManager::hostByName -> dns_clear_cache -> sntp_dns_found
         -> sntp_request -> dns_gethostbyname -> udp_new_ip_type  (assert)
```

Two facts combine here. Arduino's `NetworkManager::hostByName()` clears the lwIP DNS cache on
the calling thread the first time it observes that the interface gained an address, and the
silent-Wi-Fi path started SNTP (clock sync) and issued the HTTPS request ~11 ms apart, so an
SNTP lookup was still pending when that clear ran. The foreground-only build survived only
because user navigation left seconds between connect and the first request.

`NetworkStartup::absorbDnsStateChange()` now performs that one-time transition as soon as the
station reports `WL_CONNECTED` with an address, before any caller can start SNTP. It resolves
a literal address, so no DNS traffic is generated, and the later `hostByName()` calls see an
unchanged interface state and never clear the cache underneath an SNTP lookup. Silent Wi-Fi
owns the transition, so the reader, the foreground job, progress sync, and prefetch all
inherit the fix. The same crash can still be triggered by flows that start SNTP before a
manual Wi-Fi connection reaches `hostByName`; that pre-existing path was left unchanged.
