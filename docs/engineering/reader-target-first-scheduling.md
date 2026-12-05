# Target-first reader scheduling

Incremental foreground builds request one page so a distant lookahead does not delay the requested page. Idle parser work runs after input dispatch under RenderLock, with a one-page target and an 8 ms cooperative budget. Expat can suspend at a page boundary and resume its buffered input without dropping text. A parser step or finalization can exceed the budget; this is not a hard real-time limit.

No new task or persistent page buffer is allocated. C3 Bluetooth builds retain their partial-cache lookahead policy. Font idle scans also run only after input dispatch.

## Validation

Run `python3 test/reader_build_failure/check_reader_work.py clang++`, the reader failure harness, and ChapterHtmlSlimParser host tests (including suspended buffered-input continuation). Device acceptance should compare cold chapter entry, rapid button/touch turns and Bluetooth resume on C3 and Plus; host tests establish correctness, not device latency gains.
